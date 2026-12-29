/* LightTerm – Wayland-versionens inmatning: tangentbord, mus, sökning, menyer.
 * SPDX-License-Identifier: MIT
 */
#include "wl.h"

#include <ctype.h>
#include <errno.h>
#include <fcntl.h>

/* ------------------------------------------------------------------------- */
/* Sökning                                                                   */
/* ------------------------------------------------------------------------- */


/* Skriver sökstatus till LIGHTTERM_STATUS_FILE (för röktester). */
static void
search_status_debug(const char *status)
{
    const char *p = getenv("LIGHTTERM_STATUS_FILE");
    if (p == NULL || p[0] == '\0')
        return;
    FILE *f = fopen(p, "w");
    if (f == NULL)
        return;
    fprintf(f, "%s\n", status != NULL ? status : "");
    fclose(f);
}

void
wl_search_step(WlWin *w, int backward)
{
    WlTerm *t = w->active;
    Term *T = t != NULL ? &t->term : NULL;
    if (w->search_len == 0) {
        w->search_status[0] = '\0';
        w->search_err = 0;
        w->match_valid = 0;
        if (T != NULL)
            term_hl_clear(T);
        search_status_debug(w->search_status);
        w->dirty = 1;
        return;
    }
    if (T == NULL)
        return;
    LtPat pt;
    if (lt_pat_prepare(&pt, w->search_text, w->search_case, w->search_regex) != 0) {
        snprintf(w->search_status, sizeof(w->search_status), "%s", tr("Ogiltigt uttryck"));
        w->search_err = 1;
        w->match_valid = 0;
        term_hl_clear(T);
        search_status_debug(w->search_status);
        w->dirty = 1;
        return;
    }
    long sl;
    int sc;
    if (w->match_valid) {
        sl = w->match_line;
        sc = backward ? w->match_col : w->match_col + w->match_len;
    } else {
        long top = term_top_line(T);
        if (backward) {
            sl = top + T->rows - 1;
            sc = INT_MAX;
        } else {
            sl = top;
            sc = 0;
        }
    }
    long fl = 0;
    int fc = 0, fw = 0;
    if (lt_search_find(T, &pt, sl, sc, backward ? -1 : 1, &fl, &fc, &fw)) {
        w->match_line = fl;
        w->match_col = fc;
        w->match_len = fw;
        w->match_valid = 1;
        w->search_status[0] = '\0';
        w->search_err = 0;
        term_hl_set(T, fl, fc, fc + fw);
        term_ensure_visible(T, fl);
        int idx = 0;
        int total = term_search_count(T, w->search_text, w->search_case, w->search_regex, fl,
                                      fc, &idx);
        if (idx > 0 && total > 0)
            snprintf(w->search_status, sizeof(w->search_status), "%d %s %d", idx, tr("av"),
                     total);
    } else {
        w->match_valid = 0;
        snprintf(w->search_status, sizeof(w->search_status), "%s", tr("Inga träffar"));
        w->search_err = 1;
        term_hl_clear(T);
    }
    lt_pat_free(&pt);
    search_status_debug(w->search_status);
    w->dirty = 1;
}

void
wl_search_changed(WlWin *w)
{
    w->match_valid = 0;
    if (w->active != NULL)
        term_hl_clear(&w->active->term);
    if (w->search_len > 0)
        wl_search_step(w, 0);
    else {
        w->search_status[0] = '\0';
        w->search_err = 0;
    }
    w->dirty = 1;
}

void
wl_search_show(WlWin *w)
{
    if (w == NULL)
        return;
    if (!w->search_visible && w->active != NULL)
        w->search_view = w->active->term.view_off;
    w->search_visible = 1;
    w->search_focus = 1;
    w->search_selall = 1;
    w->search_cur = w->search_len;
    wl_layout(w);
    wl_search_changed(w);
    w->dirty = 1;
}

void
wl_search_hide(WlWin *w)
{
    if (w == NULL || !w->search_visible)
        return;
    if (w->active != NULL) {
        Term *T = &w->active->term;
        term_hl_clear(T);
        int hist = term_hist_lines(T);
        T->view_off = w->search_view;
        if (T->view_off > hist)
            T->view_off = hist;
        if (T->view_off < 0)
            T->view_off = 0;
        T->dirty = 1;
    }
    w->match_valid = 0;
    w->search_visible = 0;
    w->search_focus = 0;
    w->search_selall = 0;
    w->search_status[0] = '\0';
    w->search_err = 0;
    search_status_debug(w->search_status);
    wl_layout(w);
    w->dirty = 1;
}

/* ------------------------------------------------------------------------- */
/* Länkar och snabblänkar                                                    */
/* ------------------------------------------------------------------------- */

#define MAX_HINTS 48

static int
uri_allowed(const char *uri)
{
    if (uri == NULL || uri[0] == '\0')
        return 0;
    for (const char *p = uri; *p != '\0'; p++) {
        unsigned char c = (unsigned char)*p;
        if (c < 0x20 || c == 0x7F)
            return 0;
    }
    if (uri[0] == '/')
        return 1;
    const char *colon = strchr(uri, ':');
    if (colon == NULL || colon == uri)
        return 0;
    for (const char *p = uri; p < colon; p++) {
        unsigned char c = (unsigned char)*p;
        if (!isalnum(c) && c != '+' && c != '-' && c != '.')
            return 0;
    }
    return 1;
}

static char *
path_expand(const char *tok)
{
    if (tok[0] == '~' && (tok[1] == '/' || tok[1] == '\0')) {
        const char *home = getenv("HOME");
        if (home == NULL)
            return NULL;
        size_t n = strlen(home) + strlen(tok) + 2;
        char *p = malloc(n);
        if (p == NULL)
            return NULL;
        snprintf(p, n, "%s%s", home, tok + 1);
        return p;
    }
    if (tok[0] == '/')
        return strdup(tok);
    return NULL;
}

static char *
path_token_uri(const char *tok)
{
    char *p = path_expand(tok);
    if (p == NULL)
        return NULL;
    if (access(p, F_OK) == 0)
        return p;
    char *orig = strdup(p);
    if (orig == NULL) {
        free(p);
        return NULL;
    }
    int ok = 0;
    for (int pass = 0; pass < 2 && !ok; pass++) {
        char *c = strrchr(p, ':');
        if (c == NULL || c[1] == '\0')
            break;
        char *end = NULL;
        long v = strtol(c + 1, &end, 10);
        if (end == NULL || *end != '\0' || v <= 0)
            break;
        *c = '\0';
        if (access(p, F_OK) == 0)
            ok = 1;
    }
    free(p);
    if (!ok) {
        free(orig);
        return NULL;
    }
    return orig;
}

static int
link_delim(unsigned char c)
{
    return c == ' ' || c == '\t' || c == '"' || c == '\'' || c == '<' || c == '>' ||
           c == '(' || c == ')' || c == '[' || c == ']' || c == '{' || c == '}' ||
           c == '|' || c == '`';
}

static char *
token_uri(const char *tok)
{
    if (strncmp(tok, "http://", 7) == 0 || strncmp(tok, "https://", 8) == 0 ||
        strncmp(tok, "ftp://", 6) == 0 || strncmp(tok, "file://", 7) == 0 ||
        strncmp(tok, "mailto:", 7) == 0)
        return strdup(tok);
    if (strncmp(tok, "www.", 4) == 0 && strlen(tok) > 4) {
        size_t n = strlen(tok) + 8;
        char *u = malloc(n);
        if (u == NULL)
            return NULL;
        snprintf(u, n, "http://%s", tok);
        return u;
    }
    return path_token_uri(tok);
}

static void
row_links(Term *T, long line, WlLinkHint *arr, int *n, int max)
{
    Cell *l = term_line(T, line);
    if (l == NULL)
        return;
    int cols = T->cols;
    int x = 0;
    while (x < cols && *n < max) {
        uint8_t id = l[x].link;
        if (id == 0 || (l[x].flags & F_CONT)) {
            x++;
            continue;
        }
        int x0 = x;
        while (x < cols && l[x].link == id)
            x++;
        const char *uri = T->uris[id];
        if (uri != NULL && uri_allowed(uri)) {
            WlLinkHint *h = &arr[*n];
            memset(h, 0, sizeof(*h));
            h->line = line;
            h->col0 = x0;
            h->col1 = x;
            h->kind = 2;
            h->uri = strdup(uri);
            if (h->uri != NULL)
                (*n)++;
        }
    }
    int bufsz = cols * 4 + 8;
    char *text = malloc((size_t)bufsz);
    int *cmap = malloc(sizeof(int) * (size_t)(bufsz + 1));
    if (text == NULL || cmap == NULL) {
        free(text);
        free(cmap);
        return;
    }
    int len = term_line_text(T, line, text, bufsz, cmap, bufsz + 1);
    int i = 0;
    while (i < len && *n < max) {
        while (i < len && link_delim((unsigned char)text[i]))
            i++;
        int s = i;
        while (i < len && !link_delim((unsigned char)text[i]))
            i++;
        int e = i;
        while (e > s && strchr(".,;:!?", text[e - 1]) != NULL)
            e--;
        if (e <= s)
            continue;
        int c0 = cmap[s];
        int covered = 0;
        for (int k = 0; k < *n; k++) {
            if (arr[k].line == line && arr[k].kind == 2 && c0 >= arr[k].col0 &&
                c0 < arr[k].col1) {
                covered = 1;
                break;
            }
        }
        if (covered)
            continue;
        char tok[512];
        int tl = e - s;
        if (tl >= (int)sizeof(tok))
            tl = (int)sizeof(tok) - 1;
        memcpy(tok, text + s, (size_t)tl);
        tok[tl] = '\0';
        char *uri = token_uri(tok);
        if (uri == NULL)
            continue;
        WlLinkHint *h = &arr[*n];
        memset(h, 0, sizeof(*h));
        h->line = line;
        h->col0 = cmap[s];
        h->col1 = cmap[e];
        if (h->col1 <= h->col0)
            h->col1 = h->col0 + 1;
        h->kind = uri[0] == '/' ? 1 : 0;
        h->uri = uri;
        (*n)++;
    }
    free(text);
    free(cmap);
}

static void
wl_pane_equal(WlPane *p)
{
    if (p == NULL || !p->split)
        return;
    p->ratio = 0.5;
    wl_pane_equal(p->a);
    wl_pane_equal(p->b);
}

static void
wl_pane_adjust(WlWin *w, int dir, double delta)
{
    if (w->active == NULL || w->active->pane == NULL)
        return;
    WlPane *p = w->active->pane;
    while (p->parent != NULL && p->parent->dir != dir)
        p = p->parent;
    if (p->parent == NULL)
        return;
    WlPane *par = p->parent;
    double r = par->ratio + (par->a == p ? delta : -delta);
    if (r < 0.05)
        r = 0.05;
    if (r > 0.95)
        r = 0.95;
    par->ratio = r;
    wl_layout(w);
    w->dirty = 1;
}

void
wl_hint_stop(WlWin *w)
{
    if (w == NULL)
        return;
    if (w->hints != NULL) {
        for (int i = 0; i < w->nhints; i++)
            free(w->hints[i].uri);
        free(w->hints);
    }
    w->hints = NULL;
    w->nhints = 0;
    w->hint_mode = 0;
    w->hint_len = 0;
    w->hint_buf[0] = '\0';
    w->dirty = 1;
}

static void
wl_hint_start(WlWin *w)
{
    wl_hint_stop(w);
    if (!w->app->config.hyperlinks || w->active == NULL)
        return;
    Term *T = &w->active->term;
    w->hints = calloc(MAX_HINTS, sizeof(WlLinkHint));
    if (w->hints == NULL)
        return;
    int n = 0;
    long top = term_top_line(T);
    for (int y = 0; y < T->rows && n < MAX_HINTS; y++)
        row_links(T, top + y, w->hints, &n, MAX_HINTS);
    if (n == 0) {
        free(w->hints);
        w->hints = NULL;
        return;
    }
    w->nhints = n;
    int width = n > 26 ? 2 : 1;
    for (int i = 0; i < n; i++) {
        if (width == 1)
            snprintf(w->hints[i].label, sizeof(w->hints[i].label), "%c", 'a' + i);
        else
            snprintf(w->hints[i].label, sizeof(w->hints[i].label), "%c%c",
                     'a' + i / 26, 'a' + i % 26);
    }
    w->hint_mode = 1;
    w->hint_len = 0;
    w->hint_buf[0] = '\0';
    w->dirty = 1;
}

static void
hint_key(WlWin *w, KeySym ks, const char *buf, int ulen, int ctrl, int alt)
{
    if (ks == XK_Escape || ks == XK_Return || ks == XK_KP_Enter) {
        wl_hint_stop(w);
        return;
    }
    if (ks == XK_BackSpace) {
        if (w->hint_len > 0) {
            w->hint_len--;
            w->hint_buf[w->hint_len] = '\0';
            w->dirty = 1;
        } else {
            wl_hint_stop(w);
        }
        return;
    }
    if (ctrl || alt)
        return;
    if (ulen != 1) {
        if (ulen > 0)
            wl_hint_stop(w);
        return;
    }
    char c = buf[0];
    if (c >= 'A' && c <= 'Z')
        c = (char)(c - 'A' + 'a');
    if (c < 'a' || c > 'z') {
        wl_hint_stop(w);
        return;
    }
    int width = w->nhints > 26 ? 2 : 1;
    if (w->hint_len >= width) {
        wl_hint_stop(w);
        return;
    }
    w->hint_buf[w->hint_len++] = c;
    w->hint_buf[w->hint_len] = '\0';
    int match = -1, matches = 0;
    for (int i = 0; i < w->nhints; i++) {
        if (strncmp(w->hints[i].label, w->hint_buf, (size_t)w->hint_len) == 0) {
            match = i;
            matches++;
        }
    }
    if (matches == 0) {
        wl_hint_stop(w);
        return;
    }
    if (matches == 1 && w->hint_len == (int)strlen(w->hints[match].label)) {
        char *uri = w->hints[match].uri;
        w->hints[match].uri = NULL;
        wl_hint_stop(w);
        if (w->app->config.hyperlinks && uri != NULL && uri_allowed(uri))
            wl_platform_open_uri(w->app, uri);
        free(uri);
        return;
    }
    w->dirty = 1;
}

static int
link_at_cell(Term *T, long line, int col, char *out, int outsz)
{
    WlLinkHint tmp[32];
    int n = 0;
    row_links(T, line, tmp, &n, 32);
    int found = 0;
    for (int i = 0; i < n; i++) {
        if (col >= tmp[i].col0 && col < tmp[i].col1 && tmp[i].uri != NULL) {
            snprintf(out, (size_t)outsz, "%s", tmp[i].uri);
            found = 1;
            break;
        }
    }
    for (int i = 0; i < n; i++)
        free(tmp[i].uri);
    return found;
}

/* ------------------------------------------------------------------------- */
/* Meny                                                                      */
/* ------------------------------------------------------------------------- */

static const MenuItem main_items[] = {
    {"Ny flik", A_NEW_TAB, 0},
    {"Nytt fönster", A_NEW_WINDOW, 0},
    {"Inställningar", A_PREFS, 0},
    {NULL, 0, 1},
    {"Kopiera", A_COPY, 0},
    {"Klistra in", A_PASTE, 0},
    {"Markera allt", A_SELECT_ALL, 0},
    {"Sök…", A_FIND, 0},
    {"Öppna länk…", A_HINT, 0},
    {"Kopiera kommandots utdata", A_COPY_OUTPUT, 0},
    {"Föregående kommandoprompt", A_PROMPT_PREV, 0},
    {"Nästa kommandoprompt", A_PROMPT_NEXT, 0},
    {"Rensa scrollback", A_CLEAR, 0},
    {NULL, 0, 1},
    {"Dela höger", A_SPLIT_R, 0},
    {"Dela nedåt", A_SPLIT_D, 0},
    {"Synkronisera skrivning", A_SYNC_INPUT, 0},
    {"Byt namn på flik", A_RENAME_TAB, 0},
    {"Maximera panel", A_PANE_MAX, 0},
    {"Lika stora paneler", A_PANE_EQUAL, 0},
    {"Bredare panel", A_PANE_WIDER, 0},
    {"Smalare panel", A_PANE_NARROWER, 0},
    {"Högre panel", A_PANE_TALLER, 0},
    {"Kortare panel", A_PANE_SHORTER, 0},
    {"Stäng panel", A_CLOSE_PANE, 0},
    {"Stäng flik", A_CLOSE_TAB, 0},
    {"Stäng fönster", A_CLOSE_WIN, 0},
    {NULL, 0, 1},
    {"Zooma in", A_ZOOM_IN, 0},
    {"Zooma ut", A_ZOOM_OUT, 0},
    {"Återställ zoom", A_ZOOM_RESET, 0},
    {"Helskärm", A_FULLSCREEN, 0},
    {NULL, 0, 1},
    {"Tangentkommandon", A_SHORTCUTS, 0},
    {"Om LightTerm", A_ABOUT, 0},
    {NULL, 0, 0},
};

static const MenuItem ctx_items[] = {
    {"Kopiera", A_COPY, 0},
    {"Klistra in", A_PASTE, 0},
    {"Markera allt", A_SELECT_ALL, 0},
    {NULL, 0, 1},
    {"Sök…", A_FIND, 0},
    {"Öppna länk…", A_HINT, 0},
    {"Kopiera kommandots utdata", A_COPY_OUTPUT, 0},
    {"Föregående kommandoprompt", A_PROMPT_PREV, 0},
    {"Nästa kommandoprompt", A_PROMPT_NEXT, 0},
    {"Rensa scrollback", A_CLEAR, 0},
    {NULL, 0, 1},
    {"Dela höger", A_SPLIT_R, 0},
    {"Dela nedåt", A_SPLIT_D, 0},
    {"Synkronisera skrivning", A_SYNC_INPUT, 0},
    {"Stäng panel", A_CLOSE_PANE, 0},
    {NULL, 0, 1},
    {"Ny flik", A_NEW_TAB, 0},
    {"Nytt fönster", A_NEW_WINDOW, 0},
    {NULL, 0, 0},
};

static void
menu_open(WlWin *w, int x, int y, int context)
{
    const MenuItem *src = context ? ctx_items : main_items;
    int n = 0;
    while ((src[n].label != NULL || src[n].sep) && n < 39) {
        w->menu[n] = src[n];
        if (w->menu[n].label != NULL)
            w->menu[n].label = tr(w->menu[n].label);
        n++;
    }
    for (int i = 0; i < n; i++) {
        if (!w->menu[i].sep && w->menu[i].action == A_SYNC_INPUT && w->sync_input)
            w->menu[i].label = tr("✓ Synkronisera skrivning");
    }
    w->nmenu = n;
    int mw = 150;
    for (int i = 0; i < n; i++) {
        if (w->menu[i].sep)
            continue;
        int tw = wl_text_w(w, &w->uifont, 0, w->menu[i].label, -1) + 32;
        if (tw > mw)
            mw = tw;
    }
    if (mw > w->width - 4)
        mw = w->width - 4;
    int mh = 6;
    for (int i = 0; i < n; i++)
        mh += w->menu[i].sep ? 7 : 22;
    int mx, my;
    if (context) {
        mx = x;
        my = y;
    } else {
        mx = w->width - 8 - mw;
        my = W_HDR_H;
    }
    if (mx + mw > w->width)
        mx = w->width - mw;
    if (mx < 0)
        mx = 0;
    if (my + mh > w->height)
        my = w->height - mh;
    if (my < 0)
        my = 0;
    w->menu_x = mx;
    w->menu_y = my;
    w->menu_w = mw;
    w->menu_h = mh;
    w->menu_hover = -1;
    for (int i = 0; i < n; i++) {
        if (!w->menu[i].sep) {
            w->menu_hover = i;
            break;
        }
    }
    w->popup = 1;
    w->dirty = 1;
}

static void
menu_close(WlWin *w)
{
    w->popup = 0;
    w->menu_hover = -1;
    w->dirty = 1;
}

static int
menu_item_at(WlWin *w, int y)
{
    int cy = w->menu_y + 3;
    for (int i = 0; i < w->nmenu; i++) {
        if (w->menu[i].sep) {
            cy += 7;
            continue;
        }
        if (y >= cy && y < cy + 22)
            return i;
        cy += 22;
    }
    return -1;
}

static void wl_do_action(WlWin *w, int action);

static void
menu_key(WlWin *w, KeySym ks)
{
    if (ks == XK_Escape) {
        menu_close(w);
        return;
    }
    if (ks == XK_Down || ks == XK_Up || ks == XK_Tab || ks == XK_ISO_Left_Tab) {
        int dir = (ks == XK_Down || ks == XK_Tab) ? 1 : -1;
        int cur = w->menu_hover;
        for (int step = 0; step < w->nmenu; step++) {
            cur += dir;
            if (cur < 0)
                cur = w->nmenu - 1;
            if (cur >= w->nmenu)
                cur = 0;
            if (!w->menu[cur].sep) {
                w->menu_hover = cur;
                w->dirty = 1;
                break;
            }
        }
        return;
    }
    if (ks == XK_Return || ks == XK_KP_Enter || ks == XK_space) {
        if (w->menu_hover >= 0 && w->menu_hover < w->nmenu && !w->menu[w->menu_hover].sep) {
            int action = w->menu[w->menu_hover].action;
            menu_close(w);
            wl_do_action(w, action);
        }
    }
}

static void
menu_click(WlWin *w, int button, int x, int y)
{
    if (button != 1) {
        menu_close(w);
        return;
    }
    int idx = -1;
    if (x >= w->menu_x && x < w->menu_x + w->menu_w && y >= w->menu_y &&
        y < w->menu_y + w->menu_h)
        idx = menu_item_at(w, y);
    int action = -1;
    if (idx >= 0 && !w->menu[idx].sep)
        action = w->menu[idx].action;
    menu_close(w);
    if (action >= 0)
        wl_do_action(w, action);
}

/* ------------------------------------------------------------------------- */
/* Inställningar, åtgärder och dialoger                                      */
/* ------------------------------------------------------------------------- */

static void
prefs_open(WlWin *w)
{
    w->draft = w->app->config;
    snprintf(w->shell_edit, sizeof(w->shell_edit), "%s", w->draft.shell);
    w->shell_len = (int)strlen(w->shell_edit);
    snprintf(w->editor_edit, sizeof(w->editor_edit), "%s", w->draft.editor);
    w->editor_len = (int)strlen(w->editor_edit);
    w->theme_filter[0] = '\0';
    w->theme_filter_len = 0;
    w->prefs_dd = -1;
    w->prefs_focus = 0;
    w->popup = 0;
    w->overlay = OV_PREFS;
    w->dirty = 1;
}

static void
trim_in_place(char *s)
{
    char *p = s;
    while (*p == ' ' || *p == '\t' || *p == '\n')
        p++;
    if (p != s)
        memmove(s, p, strlen(p) + 1);
    size_t n = strlen(s);
    while (n > 0 && (s[n - 1] == ' ' || s[n - 1] == '\t' || s[n - 1] == '\n'))
        s[--n] = '\0';
}

static void
prefs_commit(WlWin *w)
{
    if (w->shell_len < 0)
        w->shell_len = 0;
    if (w->shell_len >= (int)sizeof(w->shell_edit))
        w->shell_len = (int)sizeof(w->shell_edit) - 1;
    w->shell_edit[w->shell_len] = '\0';
    trim_in_place(w->shell_edit);
    snprintf(w->draft.shell, sizeof(w->draft.shell), "%s", w->shell_edit);
    if (w->editor_len < 0)
        w->editor_len = 0;
    if (w->editor_len >= (int)sizeof(w->editor_edit))
        w->editor_len = (int)sizeof(w->editor_edit) - 1;
    w->editor_edit[w->editor_len] = '\0';
    trim_in_place(w->editor_edit);
    snprintf(w->draft.editor, sizeof(w->draft.editor), "%s", w->editor_edit);
    w->app->config = w->draft;
    config_save(&w->app->config);
    i18n_init(w->app->config.language);
    w->overlay = OV_NONE;
    w->prefs_dd = -1;
    w->prefs_focus = 0;
    w->rename_tab = NULL;
    w->close_action = 0;
    wl_app_apply_settings(w->app);
}

static void
overlay_close(WlWin *w)
{
    if (w->overlay == OV_PASTE_CONFIRM) {
        wl_win_paste_confirm(w, 0);
        return;
    }
    w->overlay = OV_NONE;
    w->prefs_dd = -1;
    w->prefs_focus = 0;
    w->rename_tab = NULL;
    w->close_action = 0;
    w->dirty = 1;
}

static int
wl_pane_tree_busy(WlPane *p)
{
    if (p == NULL)
        return 0;
    if (p->split)
        return wl_pane_tree_busy(p->a) || wl_pane_tree_busy(p->b);
    return p->term != NULL && lt_term_working(&p->term->term);
}

static void
wl_do_action(WlWin *w, int action)
{
    int force_close = w->close_ok;
    w->close_ok = 0;
    WlApp *app = w->app;
    switch (action) {
    case A_NEW_TAB:
        wl_add_tab(w, NULL, NULL);
        break;
    case A_NEW_WINDOW: {
        char cwd[PATH_MAX];
        wl_term_get_cwd(w->active, cwd, sizeof(cwd));
        wl_window_new(app, cwd, NULL, 0, 0, 0);
        break;
    }
    case A_PREFS:
        prefs_open(w);
        break;
    case A_COPY:
        if (w->active != NULL) {
            char *txt = NULL;
            int len = term_sel_text(&w->active->term, &txt);
            if (len > 0 && txt != NULL)
                wl_clipboard_set(app, txt, len);
            free(txt);
            w->dirty = 1;
        }
        break;
    case A_PASTE:
        wl_clipboard_paste(w);
        break;
    case A_SELECT_ALL:
        if (w->active != NULL) {
            term_sel_all(&w->active->term);
            w->dirty = 1;
        }
        break;
    case A_FIND:
        wl_search_show(w);
        break;
    case A_CLEAR:
        if (w->active != NULL) {
            term_clear_scrollback(&w->active->term);
            w->dirty = 1;
        }
        break;
    case A_SPLIT_R:
        wl_split(w, 0);
        break;
    case A_SPLIT_D:
        wl_split(w, 1);
        break;
    case A_CLOSE_PANE:
        if (!force_close && w->active != NULL && lt_term_busy(&w->active->term)) {
            w->close_action = A_CLOSE_PANE;
            w->overlay = OV_CLOSE_CONFIRM;
            w->dirty = 1;
            break;
        }
        if (w->active_tab != NULL && w->active != NULL && w->active_tab->max_pane == w->active->pane)
            w->active_tab->max_pane = NULL;
        if (w->active != NULL)
            wl_terminal_close(w->active);
        break;
    case A_CLOSE_TAB:
        if (!force_close && w->active_tab != NULL && wl_pane_tree_busy(w->active_tab->root)) {
            w->close_action = A_CLOSE_TAB;
            w->overlay = OV_CLOSE_CONFIRM;
            w->dirty = 1;
            break;
        }
        wl_close_tab(w, w->active_tab);
        break;
    case A_CLOSE_WIN:
        if (!force_close) {
            int busy = 0;
            for (WlTab *t = w->tabs; t != NULL; t = t->next) {
                if (wl_pane_tree_busy(t->root))
                    busy = 1;
            }
            if (busy) {
                w->close_action = A_CLOSE_WIN;
                w->overlay = OV_CLOSE_CONFIRM;
                w->dirty = 1;
                break;
            }
        }
        wl_win_close(w);
        break;
    case A_RENAME_TAB:
        if (w->active_tab != NULL) {
            w->rename_tab = w->active_tab;
            if (w->active_tab->custom[0] != '\0')
                snprintf(w->rename_text, sizeof(w->rename_text), "%s", w->active_tab->custom);
            else
                snprintf(w->rename_text, sizeof(w->rename_text), "%.120s",
                         w->active_tab->active != NULL && w->active_tab->active->term.title[0] != '\0'
                             ? w->active_tab->active->term.title : "Terminal");
            w->rename_len = (int)strlen(w->rename_text);
            w->rename_cur = w->rename_len;
            w->overlay = OV_RENAME;
            w->dirty = 1;
        }
        break;
    case A_PANE_MAX:
        if (w->active_tab != NULL && w->active != NULL) {
            w->active_tab->max_pane = w->active_tab->max_pane == NULL ? w->active->pane : NULL;
            wl_layout(w);
            w->dirty = 1;
        }
        break;
    case A_PANE_EQUAL:
        if (w->active_tab != NULL) {
            wl_pane_equal(w->active_tab->root);
            wl_layout(w);
            w->dirty = 1;
        }
        break;
    case A_PANE_WIDER: wl_pane_adjust(w, 0, 0.05); break;
    case A_PANE_NARROWER: wl_pane_adjust(w, 0, -0.05); break;
    case A_PANE_TALLER: wl_pane_adjust(w, 1, 0.05); break;
    case A_PANE_SHORTER: wl_pane_adjust(w, 1, -0.05); break;
    case A_ZOOM_IN:
        wl_zoom_step(w, 1);
        break;
    case A_ZOOM_OUT:
        wl_zoom_step(w, -1);
        break;
    case A_ZOOM_RESET:
        wl_zoom_reset(w);
        break;
    case A_FULLSCREEN:
        wl_platform_set_fullscreen(w, !w->fullscreen);
        break;
    case A_TAB_NEXT:
        wl_cycle_tab(w, 1);
        break;
    case A_TAB_PREV:
        wl_cycle_tab(w, -1);
        break;
    case A_FOCUS_L:
        wl_focus_dir(w, 0);
        break;
    case A_FOCUS_R:
        wl_focus_dir(w, 1);
        break;
    case A_FOCUS_U:
        wl_focus_dir(w, 2);
        break;
    case A_FOCUS_D:
        wl_focus_dir(w, 3);
        break;
    case A_SHORTCUTS:
        w->popup = 0;
        w->overlay = OV_SHORTCUTS;
        w->dirty = 1;
        break;
    case A_ABOUT:
        w->popup = 0;
        w->overlay = OV_ABOUT;
        w->dirty = 1;
        break;
    case A_HINT:
        wl_hint_start(w);
        break;
    case A_COPY_OUTPUT:
        if (w->active != NULL) {
            char *txt = NULL;
            int len = term_cmd_output(&w->active->term, &txt);
            if (len > 0 && txt != NULL)
                wl_clipboard_set(app, txt, len);
            free(txt);
            w->dirty = 1;
        }
        break;
    case A_PROMPT_PREV:
    case A_PROMPT_NEXT:
        if (w->active != NULL) {
            Term *T = &w->active->term;
            (void)term_prompt_jump(T, term_top_line(T), action == A_PROMPT_NEXT ? 1 : -1);
            w->dirty = 1;
        }
        break;
    case A_SYNC_INPUT:
        w->sync_input = !w->sync_input;
        w->popup = 0;
        wl_update_title(w);
        w->dirty = 1;
        break;
    default:
        break;
    }
}

static int
hit_rect(int x, int y, int rx, int ry, int rw, int rh)
{
    return x >= rx && x < rx + rw && y >= ry && y < ry + rh;
}

static int
wl_prefs_dd_count(WlWin *w)
{
    if (w->prefs_dd == 0) return theme_filter_count(w->theme_filter);
    if (w->prefs_dd == 1) return wl_font_family_count();
    return 3;
}

static int
wl_prefs_dd_current(WlWin *w)
{
    Config *d = &w->draft;
    if (w->prefs_dd == 0) {
        int n = theme_filter_count(w->theme_filter);
        for (int i = 0; i < n; i++) {
            const Theme *th = theme_at(theme_filter_at(w->theme_filter, i));
            if (th != NULL && strcmp(th->id, d->theme) == 0)
                return i;
        }
        return 0;
    }
    if (w->prefs_dd == 1) {
        int n = wl_font_family_count();
        for (int i = 0; i < n; i++)
            if (strcmp(wl_font_family_at(i), d->font_family) == 0)
                return i;
        return 0;
    }
    if (w->prefs_dd == 2)
        return wl_cursor_shape_index(d->cursor_shape);
    return wl_language_index(d->language);
}

static void
wl_prefs_dd_apply(WlWin *w, int idx)
{
    Config *d = &w->draft;
    if (idx < 0 || idx >= wl_prefs_dd_count(w))
        return;
    if (w->prefs_dd == 0) {
        const Theme *th = theme_at(theme_filter_at(w->theme_filter, idx));
        if (th != NULL)
            snprintf(d->theme, sizeof(d->theme), "%s", th->id);
    } else if (w->prefs_dd == 1) {
        const char *fam = wl_font_family_at(idx);
        if (fam != NULL && fam[0] != '\0')
            snprintf(d->font_family, sizeof(d->font_family), "%s", fam);
    } else if (w->prefs_dd == 2) {
        static const char *const cur_ids[3] = {"block", "ibeam", "underline"};
        if (idx >= 0 && idx < 3)
            snprintf(d->cursor_shape, sizeof(d->cursor_shape), "%s", cur_ids[idx]);
    } else if (idx >= 0 && idx < 3) {
        snprintf(d->language, sizeof(d->language), "%s", wl_language_id(idx));
    }
    w->dirty = 1;
}

static void
wl_prefs_dd_open(WlWin *w, int dd)
{
    w->prefs_dd = dd;
    w->prefs_dd_sel = wl_prefs_dd_current(w);
    w->dirty = 1;
}

static void
prefs_click(WlWin *w, int x, int y)
{
    Config *d = &w->draft;
    WlPrefsLayout L;
    wl_prefs_layout(w, &L);
    if (w->prefs_dd >= 0) {
        const char *items[32];
        int n = 0, dx = 0, dy = 0, dw = 0;
        wl_dropdown_geom(w, items, &n, &dx, &dy, &dw);
        if (hit_rect(x, y, dx, dy, dw, n * 22)) {
            int idx = (y - dy) / 22;
            wl_prefs_dd_apply(w, idx);
        }
        w->prefs_dd = -1;
        w->dirty = 1;
        return;
    }
    if (hit_rect(x, y, L.filter_x, L.filter_y, L.filter_w, L.filter_h)) {
        w->prefs_focus = 3;
        w->prefs_dd = -1;
        w->dirty = 1;
        return;
    }
    if (hit_rect(x, y, L.theme_x, L.theme_y, L.theme_w, L.theme_h)) {
        w->prefs_focus = 0;
        wl_prefs_dd_open(w, 0);
        return;
    }
    if (hit_rect(x, y, L.font_x, L.font_y, L.font_w, L.font_h)) {
        w->prefs_focus = 4;
        wl_prefs_dd_open(w, 1);
        return;
    }
    if (hit_rect(x, y, L.cur_x, L.cur_y, L.cur_w, L.cur_h)) {
        w->prefs_focus = 5;
        wl_prefs_dd_open(w, 2);
        return;
    }
    if (hit_rect(x, y, L.lang_x, L.lang_y, L.lang_w, L.lang_h)) {
        w->prefs_focus = 6;
        wl_prefs_dd_open(w, 3);
        return;
    }
    if (hit_rect(x, y, L.size_minus_x, L.size_y, L.size_btn, 24)) {
        if (d->font_size > 6)
            d->font_size--;
        w->dirty = 1;
        return;
    }
    if (hit_rect(x, y, L.size_plus_x, L.size_y, L.size_btn, 24)) {
        if (d->font_size < 48)
            d->font_size++;
        w->dirty = 1;
        return;
    }
    for (int i = 0; i < 11; i++) {
        if (hit_rect(x, y, L.sw_x, L.sw_y[i], L.sw_w + 6, 18)) {
            int *flag = i == 0 ? &d->cursor_blink : i == 1 ? &d->bold_is_bright :
                        i == 2 ? &d->copy_on_select : i == 3 ? &d->audible_bell :
                        i == 4 ? &d->hyperlinks : i == 5 ? &d->scroll_on_output :
                        i == 6 ? &d->scroll_on_keystroke : i == 7 ? &d->allow_osc52 :
                        i == 8 ? &d->notifications : i == 9 ? &d->visual_bell :
                        &d->restore_session;
            *flag = !*flag;
            w->dirty = 1;
            return;
        }
    }
    if (hit_rect(x, y, L.sb_minus_x, L.sb_y, L.sb_btn, 24)) {
        d->scrollback -= 500;
        if (d->scrollback < 0)
            d->scrollback = 0;
        w->dirty = 1;
        return;
    }
    if (hit_rect(x, y, L.sb_plus_x, L.sb_y, L.sb_btn, 24)) {
        d->scrollback += 500;
        if (d->scrollback > 200000)
            d->scrollback = 200000;
        w->dirty = 1;
        return;
    }
    if (hit_rect(x, y, L.reset_x, L.reset_y, L.reset_w, L.reset_h)) {
        config_set_defaults(d);
        snprintf(w->shell_edit, sizeof(w->shell_edit), "%s", d->shell);
        w->shell_len = (int)strlen(w->shell_edit);
        snprintf(w->editor_edit, sizeof(w->editor_edit), "%s", d->editor);
        w->editor_len = (int)strlen(w->editor_edit);
        w->prefs_focus = 0;
        w->dirty = 1;
        return;
    }
    if (hit_rect(x, y, L.ed_x, L.ed_y, L.ed_w, L.ed_h)) {
        w->prefs_focus = 2;
        w->dirty = 1;
        return;
    }
    if (hit_rect(x, y, L.osc_minus_x, L.osc_y, 24, 24)) {
        d->osc52_max -= 65536;
        if (d->osc52_max < 1024)
            d->osc52_max = 1024;
        w->dirty = 1;
        return;
    }
    if (hit_rect(x, y, L.osc_plus_x, L.osc_y, 24, 24)) {
        d->osc52_max += 65536;
        if (d->osc52_max > 16 * 1024 * 1024)
            d->osc52_max = 16 * 1024 * 1024;
        w->dirty = 1;
        return;
    }
    if (hit_rect(x, y, L.win_minus_x, L.win_w_y, 24, 24)) {
        d->window_width -= 40;
        if (d->window_width < 420)
            d->window_width = 420;
        w->dirty = 1;
        return;
    }
    if (hit_rect(x, y, L.win_plus_x, L.win_w_y, 24, 24)) {
        d->window_width += 40;
        if (d->window_width > 10000)
            d->window_width = 10000;
        w->dirty = 1;
        return;
    }
    if (hit_rect(x, y, L.win_minus_x, L.win_h_y, 24, 24)) {
        d->window_height -= 40;
        if (d->window_height < 280)
            d->window_height = 280;
        w->dirty = 1;
        return;
    }
    if (hit_rect(x, y, L.win_plus_x, L.win_h_y, 24, 24)) {
        d->window_height += 40;
        if (d->window_height > 10000)
            d->window_height = 10000;
        w->dirty = 1;
        return;
    }
    if (hit_rect(x, y, L.shell_x, L.shell_y, L.shell_w, L.shell_h)) {
        w->prefs_focus = 1;
        w->dirty = 1;
        return;
    }
    if (hit_rect(x, y, L.ok_x, L.ok_y, L.ok_w, L.ok_h)) {
        prefs_commit(w);
        return;
    }
    if (hit_rect(x, y, L.cancel_x, L.cancel_y, L.cancel_w, L.cancel_h)) {
        overlay_close(w);
        return;
    }
    w->prefs_focus = 0;
    w->dirty = 1;
}

static void
overlay_click(WlWin *w, int button, int x, int y)
{
    if (w->overlay == OV_PREFS) {
        if (button == 1)
            prefs_click(w, x, y);
        return;
    }
    if (w->overlay == OV_PASTE_CONFIRM) {
        if (button == 1) {
            WlPasteLayout L;
            wl_paste_layout(w, &L);
            if (hit_rect(x, y, L.ok_x, L.ok_y, L.bw, L.bh))
                wl_win_paste_confirm(w, 1);
            else if (hit_rect(x, y, L.cancel_x, L.cancel_y, L.bw, L.bh))
                wl_win_paste_confirm(w, 0);
        }
        return;
    }
    overlay_close(w);
}

static void
overlay_key(WlWin *w, KeySym ks, const char *buf, int ulen, int shift, int ctrl, int alt)
{
    if (w->overlay == OV_PASTE_CONFIRM) {
        if (ks == XK_Tab || ks == XK_ISO_Left_Tab || ks == XK_Left || ks == XK_Right) {
            w->paste_focus = !w->paste_focus;
            w->dirty = 1;
            return;
        }
        if (ks == XK_Return || ks == XK_KP_Enter || ks == XK_space) {
            wl_win_paste_confirm(w, w->paste_focus);
            return;
        }
        if (ks == XK_y || ks == XK_Y)
            wl_win_paste_confirm(w, 1);
        else if (ks == XK_Escape || ks == XK_n || ks == XK_N)
            wl_win_paste_confirm(w, 0);
        return;
    }
    if (w->overlay == OV_RENAME) {
        if (ks == XK_Escape) {
            overlay_close(w);
            return;
        }
        if (ks == XK_Return || ks == XK_KP_Enter) {
            if (w->rename_tab != NULL) {
                snprintf(w->rename_tab->custom, sizeof(w->rename_tab->custom), "%s", w->rename_text);
                search_status_debug(w->rename_tab->custom);
            }
            w->rename_tab = NULL;
            w->overlay = OV_NONE;
            w->dirty = 1;
            return;
        }
        if (ks == XK_BackSpace) {
            if (w->rename_len > 0) {
                w->rename_len--;
                while (w->rename_len > 0 && ((unsigned char)w->rename_text[w->rename_len] & 0xC0) == 0x80)
                    w->rename_len--;
                w->rename_text[w->rename_len] = '\0';
                w->dirty = 1;
            }
            return;
        }
        if (ctrl && (ks == XK_u || ks == XK_U)) {
            w->rename_len = 0;
            w->rename_text[0] = '\0';
            w->dirty = 1;
            return;
        }
        if (!ctrl && !alt && ulen > 0) {
            for (int i = 0; i < ulen; i++) {
                unsigned char ch = (unsigned char)buf[i];
                if (ch < 0x20 || ch == 0x7f)
                    continue;
                if (w->rename_len + 1 < (int)sizeof(w->rename_text)) {
                    w->rename_text[w->rename_len++] = (char)ch;
                    w->rename_text[w->rename_len] = '\0';
                }
            }
            w->dirty = 1;
        }
        return;
    }
    if (w->overlay == OV_CLOSE_CONFIRM) {
        if (ks == XK_Return || ks == XK_KP_Enter || ks == XK_y || ks == XK_Y) {
            int act = w->close_action;
            w->close_action = 0;
            w->close_ok = 1;
            w->overlay = OV_NONE;
            if (act != 0)
                wl_do_action(w, act);
            else
                w->dirty = 1;
        } else if (ks == XK_Escape || ks == XK_n || ks == XK_N) {
            w->overlay = OV_NONE;
            w->close_action = 0;
            w->dirty = 1;
        }
        return;
    }
    if (w->overlay == OV_PREFS) {
        if (w->prefs_dd >= 0) {
            if (ks == XK_Escape || ks == XK_Tab || ks == XK_ISO_Left_Tab) {
                w->prefs_dd = -1;
                w->dirty = 1;
                return;
            }
            if (ks == XK_Down || ks == XK_Up) {
                int n = wl_prefs_dd_count(w);
                if (n > 0) {
                    w->prefs_dd_sel += ks == XK_Down ? 1 : -1;
                    if (w->prefs_dd_sel < 0) w->prefs_dd_sel = n - 1;
                    if (w->prefs_dd_sel >= n) w->prefs_dd_sel = 0;
                }
                w->dirty = 1;
                return;
            }
            if (ks == XK_Return || ks == XK_KP_Enter || ks == XK_space) {
                wl_prefs_dd_apply(w, w->prefs_dd_sel);
                w->prefs_dd = -1;
                w->dirty = 1;
                return;
            }
            return;
        }
        if (ks == XK_Escape || ks == XK_Tab || ks == XK_ISO_Left_Tab) {
            int r = lt_prefs_key(&w->draft, &w->prefs_focus, &w->prefs_dd,
                                 &w->prefs_dd_sel, ks, shift);
            if (r == 2) overlay_close(w);
            else w->dirty = 1;
            return;
        }
        if (w->prefs_focus < 1 || w->prefs_focus > 3) {
            int r = lt_prefs_key(&w->draft, &w->prefs_focus, &w->prefs_dd,
                                 &w->prefs_dd_sel, ks, shift);
            if (r == 1) prefs_commit(w);
            else if (r == 2) overlay_close(w);
            else if (r == 3) {
                snprintf(w->shell_edit, sizeof(w->shell_edit), "%s", w->draft.shell);
                w->shell_len = (int)strlen(w->shell_edit);
                snprintf(w->editor_edit, sizeof(w->editor_edit), "%s", w->draft.editor);
                w->editor_len = (int)strlen(w->editor_edit);
                w->dirty = 1;
            } else if (r == 0) {
                if (w->prefs_dd >= 0)
                    w->prefs_dd_sel = wl_prefs_dd_current(w);
                w->dirty = 1;
            }
            return;
        }
        if (ks == XK_Return || ks == XK_KP_Enter) {
            prefs_commit(w);
            return;
        }
        if (w->prefs_focus == 3) {
            if (ks == XK_BackSpace) {
                if (w->theme_filter_len > 0) {
                    w->theme_filter_len--;
                    while (w->theme_filter_len > 0 &&
                           ((unsigned char)w->theme_filter[w->theme_filter_len] & 0xC0) == 0x80)
                        w->theme_filter_len--;
                    w->theme_filter[w->theme_filter_len] = '\0';
                    w->dirty = 1;
                }
                return;
            }
            if (ctrl && (ks == XK_a || ks == XK_A || ks == XK_u || ks == XK_U)) {
                w->theme_filter_len = 0;
                w->theme_filter[0] = '\0';
                w->dirty = 1;
                return;
            }
            if (ctrl || alt)
                return;
            if (ulen > 0) {
                if (w->theme_filter_len + ulen < (int)sizeof(w->theme_filter)) {
                    memcpy(w->theme_filter + w->theme_filter_len, buf, (size_t)ulen);
                    w->theme_filter_len += ulen;
                    w->theme_filter[w->theme_filter_len] = '\0';
                    w->dirty = 1;
                }
            }
            return;
        }
        if (w->prefs_focus == 1) {
            if (ks == XK_BackSpace) {
                if (w->shell_len > 0) {
                    w->shell_len--;
                    while (w->shell_len > 0 &&
                           ((unsigned char)w->shell_edit[w->shell_len] & 0xC0) == 0x80)
                        w->shell_len--;
                    w->shell_edit[w->shell_len] = '\0';
                    w->dirty = 1;
                }
                return;
            }
            if (ctrl && (ks == XK_a || ks == XK_A || ks == XK_u || ks == XK_U)) {
                w->shell_len = 0;
                w->shell_edit[0] = '\0';
                w->dirty = 1;
                return;
            }
            if (ctrl || alt)
                return;
            if (ulen > 0) {
                if (w->shell_len + ulen < (int)sizeof(w->shell_edit)) {
                    memcpy(w->shell_edit + w->shell_len, buf, (size_t)ulen);
                    w->shell_len += ulen;
                    w->shell_edit[w->shell_len] = '\0';
                    w->dirty = 1;
                }
            }
        }
        return;
    }
    if (w->prefs_focus == 2) {
        if (ks == XK_BackSpace) {
            if (w->editor_len > 0) {
                w->editor_len--;
                while (w->editor_len > 0 &&
                       ((unsigned char)w->editor_edit[w->editor_len] & 0xC0) == 0x80)
                    w->editor_len--;
                w->editor_edit[w->editor_len] = '\0';
                w->dirty = 1;
            }
            return;
        }
        if (ctrl && (ks == XK_a || ks == XK_A || ks == XK_u || ks == XK_U)) {
            w->editor_len = 0;
            w->editor_edit[0] = '\0';
            w->dirty = 1;
            return;
        }
        if (ctrl || alt)
            return;
        if (ulen > 0) {
            if (w->editor_len + ulen < (int)sizeof(w->editor_edit)) {
                memcpy(w->editor_edit + w->editor_len, buf, (size_t)ulen);
                w->editor_len += ulen;
                w->editor_edit[w->editor_len] = '\0';
                w->dirty = 1;
            }
        }
        return;
    }
    if (ks == XK_Escape || ks == XK_Return || ks == XK_KP_Enter || ks == XK_space)
        overlay_close(w);
}

/* ------------------------------------------------------------------------- */
/* Tangentbord                                                               */
/* ------------------------------------------------------------------------- */

static int
wl_shortcut(WlWin *w, KeySym ks, int shift, int ctrl, int alt)
{
    int action = keybind_action(&w->app->config, shift, ctrl, alt, 0, (uint32_t)ks);
    if (action >= 0) {
        wl_do_action(w, action);
        return 1;
    }
    if (!ctrl && !alt) {
        if (ks == XK_F3) {
            if (w->search_visible)
                wl_search_step(w, shift);
            else
                wl_do_action(w, A_FIND);
            return 1;
        }
        if (ks == XK_Escape && w->search_visible) {
            wl_search_hide(w);
            return 1;
        }
    }
    if (alt && !ctrl && !shift && ks >= XK_1 && ks <= XK_9) {
        wl_select_tab(w, (int)(ks - XK_1));
        return 1;
    }
    return 0;
}

static void
search_key(WlWin *w, KeySym ks, const char *buf, int ulen, int shift, int ctrl, int alt)
{
    if (ks == XK_Escape) {
        wl_search_hide(w);
        return;
    }
    if (ks == XK_Return || ks == XK_KP_Enter || ks == XK_F3) {
        wl_search_step(w, shift);
        return;
    }
    int changed = 0;
    if (ks == XK_BackSpace) {
        if (w->search_selall) {
            w->search_len = 0;
            w->search_cur = 0;
            w->search_selall = 0;
            changed = 1;
        } else if (w->search_cur > 0) {
            int c = w->search_cur - 1;
            while (c > 0 && ((unsigned char)w->search_text[c] & 0xC0) == 0x80)
                c--;
            memmove(w->search_text + c, w->search_text + w->search_cur,
                    (size_t)(w->search_len - w->search_cur + 1));
            w->search_len -= w->search_cur - c;
            w->search_cur = c;
            changed = 1;
        }
    } else if (ks == XK_Delete) {
        if (w->search_selall) {
            w->search_len = 0;
            w->search_cur = 0;
            w->search_selall = 0;
            changed = 1;
        } else if (w->search_cur < w->search_len) {
            int c = w->search_cur + 1;
            while (c < w->search_len && ((unsigned char)w->search_text[c] & 0xC0) == 0x80)
                c++;
            memmove(w->search_text + w->search_cur, w->search_text + c,
                    (size_t)(w->search_len - c + 1));
            w->search_len -= c - w->search_cur;
            changed = 1;
        }
    } else if (ks == XK_Left) {
        w->search_selall = 0;
        if (w->search_cur > 0) {
            w->search_cur--;
            while (w->search_cur > 0 &&
                   ((unsigned char)w->search_text[w->search_cur] & 0xC0) == 0x80)
                w->search_cur--;
        }
        w->dirty = 1;
    } else if (ks == XK_Right) {
        w->search_selall = 0;
        if (w->search_cur < w->search_len) {
            w->search_cur++;
            while (w->search_cur < w->search_len &&
                   ((unsigned char)w->search_text[w->search_cur] & 0xC0) == 0x80)
                w->search_cur++;
        }
        w->dirty = 1;
    } else if (ks == XK_Home || (ctrl && (ks == XK_a || ks == XK_A))) {
        if (ctrl)
            w->search_selall = 1;
        w->search_cur = 0;
        w->dirty = 1;
    } else if (ks == XK_End) {
        w->search_cur = w->search_len;
        w->search_selall = 0;
        w->dirty = 1;
    } else if (ctrl && (ks == XK_u || ks == XK_U)) {
        w->search_len = 0;
        w->search_cur = 0;
        w->search_selall = 0;
        w->search_text[0] = '\0';
        changed = 1;
    } else if (!ctrl && !alt && ulen > 0) {
        if (w->search_selall) {
            w->search_len = 0;
            w->search_cur = 0;
            w->search_selall = 0;
        }
        if (w->search_len + ulen < (int)sizeof(w->search_text) - 1) {
            memmove(w->search_text + w->search_cur + ulen, w->search_text + w->search_cur,
                    (size_t)(w->search_len - w->search_cur + 1));
            memcpy(w->search_text + w->search_cur, buf, (size_t)ulen);
            w->search_cur += ulen;
            w->search_len += ulen;
            changed = 1;
        }
    }
    if (changed) {
        w->match_valid = 0;
        wl_search_changed(w);
    }
    w->dirty = 1;
}

static void
collect_tab_terms(WlPane *p, WlTerm **arr, int *n, int max)
{
    if (p == NULL || *n >= max)
        return;
    if (p->split) {
        collect_tab_terms(p->a, arr, n, max);
        collect_tab_terms(p->b, arr, n, max);
    } else if (p->term != NULL) {
        arr[(*n)++] = p->term;
    }
}

void
wl_win_key(WlWin *w, KeySym ks, const char *buf, int ulen, int shift, int ctrl, int alt)
{
    if (w == NULL)
        return;
    if (buf == NULL)
        ulen = 0;
    if (ulen < 0)
        ulen = 0;
    if (ks == NoSymbol && ulen == 0)
        return;
    switch (ks) {
    case XK_Shift_L: case XK_Shift_R: case XK_Control_L: case XK_Control_R:
    case XK_Alt_L: case XK_Alt_R: case XK_Meta_L: case XK_Meta_R:
    case XK_Super_L: case XK_Super_R: case XK_Hyper_L: case XK_Hyper_R:
    case XK_Caps_Lock: case XK_Shift_Lock: case XK_Num_Lock: case XK_Scroll_Lock:
    case XK_ISO_Level3_Shift: case XK_ISO_Level5_Shift: case XK_Mode_switch:
        return;
    default:
        break;
    }

    if (w->overlay != OV_NONE) {
        overlay_key(w, ks, buf, ulen, shift, ctrl, alt);
        return;
    }
    if (w->popup) {
        menu_key(w, ks);
        return;
    }
    if (ks == XK_F10 && !ctrl && !alt) {
        menu_open(w, 0, 0, 0);
        return;
    }
    if (w->hint_mode) {
        hint_key(w, ks, buf, ulen, ctrl, alt);
        return;
    }
    if (w->search_visible && w->search_focus) {
        search_key(w, ks, buf, ulen, shift, ctrl, alt);
        return;
    }
    if (wl_shortcut(w, ks, shift, ctrl, alt))
        return;
    if (w->active != NULL) {
        Term *T = &w->active->term;
        unsigned mods = 0;
        if (shift)
            mods |= TM_SHIFT;
        if (ctrl)
            mods |= TM_CTRL;
        if (alt)
            mods |= TM_ALT;
        const char *u8 = ulen > 0 ? buf : NULL;
        if (w->sync_input && w->active_tab != NULL) {
            WlTerm *arr[64];
            int n = 0;
            collect_tab_terms(w->active_tab->root, arr, &n, 64);
            for (int i = 0; i < n; i++) {
                WlTerm *t2 = arr[i];
                if (t2 == w->active || t2->term.closing)
                    continue;
                if (w->app->config.scroll_on_keystroke && t2->term.view_off > 0)
                    term_scroll_to(&t2->term, 0);
                term_key(&t2->term, ks, u8, ulen, mods);
                if (t2->term.sel_active)
                    term_sel_clear(&t2->term);
            }
        }
        if (w->app->config.scroll_on_keystroke && T->view_off > 0)
            term_scroll_to(T, 0);
        w->search_focus = 0;
        term_key(T, ks, u8, ulen, mods);
        if (T->sel_active)
            term_sel_clear(T);
        w->blink_on = 1;
        w->dirty = 1;
        wl_text_input_sync(w);
    }
}

/* Text från en inmatningsmetod (text-input-v3): skicka som vanlig text. */
void
wl_win_commit_text(WlWin *w, const char *text)
{
    if (w == NULL || text == NULL || w->active == NULL || w->overlay != OV_NONE || w->popup)
        return;
    Term *T = &w->active->term;
    const char *p = text;
    while (*p != '\0') {
        uint32_t cp = 0;
        int nb = 0;
        lt_utf8_decode(p, &cp, &nb);
        if (nb < 1)
            nb = 1;
        if (cp >= 0x20 || cp == '\t') {
            if (w->app->config.scroll_on_keystroke && T->view_off > 0)
                term_scroll_to(T, 0);
            term_key(T, NoSymbol, p, nb, 0);
        }
        p += nb;
    }
    if (T->sel_active)
        term_sel_clear(T);
    w->blink_on = 1;
    w->dirty = 1;
    wl_text_input_sync(w);
}

/* ------------------------------------------------------------------------- */
/* Mus                                                                       */
/* ------------------------------------------------------------------------- */

static WlTerm *
pane_at(WlPane *p, int x, int y)
{
    if (p == NULL)
        return NULL;
    if (p->split) {
        WlTerm *t = pane_at(p->a, x, y);
        return t != NULL ? t : pane_at(p->b, x, y);
    }
    if (x >= p->x && x < p->x + p->w && y >= p->y && y < p->y + p->h)
        return p->term;
    return NULL;
}

static WlPane *
divider_at(WlPane *p, int x, int y)
{
    if (p == NULL || !p->split)
        return NULL;
    WlPane *r = divider_at(p->a, x, y);
    if (r != NULL)
        return r;
    r = divider_at(p->b, x, y);
    if (r != NULL)
        return r;
    if (p->dir == 0) {
        int dx = p->a->x + p->a->w;
        if (x >= dx && x < dx + W_DIV_W && y >= p->y && y < p->y + p->h)
            return p;
    } else {
        int dy = p->a->y + p->a->h;
        if (y >= dy && y < dy + W_DIV_W && x >= p->x && x < p->x + p->w)
            return p;
    }
    return NULL;
}

static void
cell_at(WlWin *w, WlPane *p, int x, int y, int *col, int *row)
{
    int c = (x - p->gx) / w->cw;
    int r = (y - p->gy) / w->ch;
    if (c < 0)
        c = 0;
    if (c >= p->cols)
        c = p->cols - 1;
    if (r < 0)
        r = 0;
    if (r >= p->rows)
        r = p->rows - 1;
    *col = c;
    *row = r;
}

static void
wheel_at(WlWin *w, int x, int y, int dir)
{
    if (w->active_tab == NULL)
        return;
    WlTerm *t = pane_at(w->active_tab->root, x, y);
    if (t == NULL)
        return;
    Term *T = &t->term;
    if (term_mouse_active(T)) {
        term_mouse(T, dir < 0 ? 4 : 5, 1, 0, 0, 0);
        term_flush(T);
        return;
    }
    if (T->in_alt && term_hist_lines(T) == 0) {
        for (int i = 0; i < 3; i++)
            term_key(T, dir < 0 ? XK_Up : XK_Down, NULL, 0, 0);
        term_flush(T);
        return;
    }
    term_scroll_view(T, dir < 0 ? 3 : -3);
    w->dirty = 1;
}

static void
header_click(WlWin *w, int button, int x, int y)
{
    int fx, fy, fw, fh;
    wl_hdr_find_rect(w, &fx, &fy, &fw, &fh);
    if (hit_rect(x, y, fx, fy, fw, fh)) {
        wl_do_action(w, A_FIND);
        return;
    }
    int mx, my, mw, mh;
    wl_hdr_menu_rect(w, &mx, &my, &mw, &mh);
    if (hit_rect(x, y, mx, my, mw, mh)) {
        if (w->popup)
            menu_close(w);
        else
            menu_open(w, 0, 0, 0);
        return;
    }
    if (button == 1 && hit_rect(x, y, 6, (W_HDR_H - 28) / 2, 28, 28)) {
        wl_do_action(w, A_NEW_TAB);
        return;
    }
    if (button == 1 && hit_rect(x, y, 34, (W_HDR_H - 28) / 2, 22, 28)) {
        if (w->popup)
            menu_close(w);
        else
            menu_open(w, 0, 0, 0);
        return;
    }
    for (int i = 0; i < 3; i++) {
        int bx, by, bw, bh;
        wl_hdr_winbtn_rect(w, i, &bx, &by, &bw, &bh);
        if (!hit_rect(x, y, bx, by, bw, bh))
            continue;
        if (button != 1)
            return;
        if (i == 0) {
            wl_platform_set_minimized(w);
        } else if (i == 1) {
            w->maxed = !w->maxed;
            wl_platform_set_maximized(w, w->maxed);
        } else {
            wl_win_close(w);
        }
        return;
    }
    WlTab *tabs[32];
    int xs[32], ws[32], cxs[32], plus_x;
    int n = wl_header_tabs_layout(w, tabs, xs, ws, cxs, &plus_x);
    for (int i = 0; i < n; i++) {
        if (ws[i] <= 0 || !hit_rect(x, y, xs[i], 5, ws[i], W_HDR_H - 11))
            continue;
        if (button == 2) {
            wl_close_tab(w, tabs[i]);
            return;
        }
        if (button != 1)
            return;
        if (hit_rect(x, y, cxs[i], 6, 18, 20)) {
            wl_close_tab(w, tabs[i]);
            return;
        }
        wl_make_active(w, tabs[i]->active);
        w->drag = DRAG_TAB;
        w->drag_tab = tabs[i];
        w->drag_tab_x = x;
        w->dirty = 1;
        return;
    }
}

/* Flyttar en flik till en ny plats i fliklistan (drag omlott i sidhuvudet). */
static void
wl_tab_reorder(WlWin *w, WlTab *tab, int target)
{
    WlTab *tabs[32];
    int xs[32], ws[32], cxs[32], plus_x;
    int n = wl_header_tabs_layout(w, tabs, xs, ws, cxs, &plus_x);
    int cur = -1;
    for (int i = 0; i < n; i++) {
        if (tabs[i] == tab)
            cur = i;
    }
    if (cur < 0 || target < 0 || target >= n || target == cur)
        return;
    WlTab *rest[32];
    int m = 0;
    for (int i = 0; i < n; i++) {
        if (tabs[i] != tab)
            rest[m++] = tabs[i];
    }
    if (tab->prev != NULL)
        tab->prev->next = tab->next;
    else
        w->tabs = tab->next;
    if (tab->next != NULL)
        tab->next->prev = tab->prev;
    else
        w->last_tab = tab->prev;
    WlTab *before = target < m ? rest[target] : NULL;
    tab->prev = before != NULL ? before->prev : w->last_tab;
    tab->next = before;
    if (before != NULL)
        before->prev = tab;
    else
        w->last_tab = tab;
    if (tab->prev != NULL)
        tab->prev->next = tab;
    else
        w->tabs = tab;
    w->dirty = 1;
    if (w->app != NULL)
        w->app->session_dirty = 1;
}

static int
search_click(WlWin *w, int button, int x, int y)
{
    if (y < W_HDR_H || y >= W_HDR_H + W_SEARCH_H)
        return 0;
    if (button != 1)
        return 1;
    WlSearchLayout r;
    wl_search_layout(w, &r);
    if (hit_rect(x, y, r.bx_close, r.by, 22, 22)) {
        wl_search_hide(w);
        return 1;
    }
    if (hit_rect(x, y, r.bx_next, r.by, 22, 22)) {
        wl_search_step(w, 0);
        return 1;
    }
    if (hit_rect(x, y, r.bx_prev, r.by, 22, 22)) {
        wl_search_step(w, 1);
        return 1;
    }
    if (hit_rect(x, y, r.bx_regex, r.by, 26, 22)) {
        w->search_regex = !w->search_regex;
        wl_search_changed(w);
        return 1;
    }
    if (hit_rect(x, y, r.bx_case, r.by, 26, 22)) {
        w->search_case = !w->search_case;
        wl_search_changed(w);
        return 1;
    }
    if (hit_rect(x, y, r.ex, r.ey, r.ew, r.eh)) {
        w->search_focus = 1;
        w->search_selall = 0;
        w->search_cur = w->search_len;
        w->dirty = 1;
        return 1;
    }
    w->search_focus = 0;
    w->dirty = 1;
    return 1;
}

static void
scroll_press(WlWin *w, WlTerm *t, int y)
{
    Term *T = &t->term;
    WlPane *p = t->pane;
    int hist = term_hist_lines(T);
    if (hist <= 0)
        return;
    int th, maxpos, ty;
    wl_scroll_geom(p, T, &th, &maxpos, &ty);
    if (y >= ty && y < ty + th) {
        w->drag = DRAG_SCROLL;
        w->drag_term = t;
        w->drag_off = y - ty;
    } else {
        int top = (y - p->y - th / 2) * hist / maxpos;
        if (top < 0)
            top = 0;
        if (top > hist)
            top = hist;
        term_scroll_to(T, hist - top);
    }
    w->dirty = 1;
}

static void
scroll_drag(WlWin *w, WlTerm *t, int y)
{
    Term *T = &t->term;
    WlPane *p = t->pane;
    int hist = term_hist_lines(T);
    if (hist <= 0)
        return;
    int th, maxpos, ty;
    wl_scroll_geom(p, T, &th, &maxpos, &ty);
    int top = (y - p->y - w->drag_off) * hist / maxpos;
    if (top < 0)
        top = 0;
    if (top > hist)
        top = hist;
    term_scroll_to(T, hist - top);
    w->dirty = 1;
}

void
wl_win_pointer_enter(WlWin *w, double x, double y)
{
    (void)w;
    (void)x;
    (void)y;
}

void
wl_win_pointer_motion(WlWin *w, double dx, double dy, unsigned mods)
{
    if (w == NULL)
        return;
    int x = (int)dx, y = (int)dy;
    if (w->popup) {
        int h = hit_rect(x, y, w->menu_x, w->menu_y, w->menu_w, w->menu_h) ?
                menu_item_at(w, y) : -1;
        if (h != w->menu_hover && (h < 0 || !w->menu[h].sep)) {
            w->menu_hover = h;
            w->dirty = 1;
        }
        return;
    }
    if (w->drag == DRAG_TAB && w->drag_tab != NULL) {
        WlTab *tabs[32];
        int xs[32], ws[32], cxs[32], plus_x;
        int n = wl_header_tabs_layout(w, tabs, xs, ws, cxs, &plus_x);
        for (int i = 0; i < n; i++) {
            if (tabs[i] != w->drag_tab)
                continue;
            if (x > xs[i] + ws[i] && i + 1 < n) {
                wl_tab_reorder(w, w->drag_tab, i + 1);
                return;
            }
            if (x < xs[i] && i > 0) {
                wl_tab_reorder(w, w->drag_tab, i - 1);
                return;
            }
            break;
        }
        return;
    }
    if (w->drag == DRAG_SELECT && w->drag_term != NULL) {
        WlTerm *t = w->drag_term;
        if (t->term.closing)
            return;
        WlPane *p = t->pane;
        int col, row;
        cell_at(w, p, x, y, &col, &row);
        term_sel_update(&t->term, term_top_line(&t->term) + row, col);
        w->dirty = 1;
        return;
    }
    if (w->drag == DRAG_DIVIDER && w->drag_pane != NULL) {
        WlPane *p = w->drag_pane;
        double r;
        if (p->dir == 0) {
            int avail = p->w - W_DIV_W;
            r = avail > 0 ? (double)(x - p->x) / (double)avail : 0.5;
        } else {
            int avail = p->h - W_DIV_W;
            r = avail > 0 ? (double)(y - p->y) / (double)avail : 0.5;
        }
        if (r < 0.05)
            r = 0.05;
        if (r > 0.95)
            r = 0.95;
        p->ratio = r;
        wl_layout(w);
        w->dirty = 1;
        return;
    }
    if (w->drag == DRAG_SCROLL && w->drag_term != NULL) {
        if (!w->drag_term->term.closing)
            scroll_drag(w, w->drag_term, y);
        return;
    }
    if (w->active != NULL && !w->active->term.closing) {
        Term *T = &w->active->term;
        if (term_mouse_active(T) &&
            (T->mouse_mode == 1003 || (T->mouse_mode == 1002 && w->mouse_term_btn != 0))) {
            WlPane *p = w->active->pane;
            int col, row;
            cell_at(w, p, x, y, &col, &row);
            term_mouse_motion(T, w->mouse_term_btn, col, row, mods);
            term_flush(T);
            w->dirty = 1;
        }
    }
}

void
wl_win_pointer_button(WlWin *w, int button, int pressed, double dx, double dy, unsigned mods,
                      uint32_t time)
{
    if (w == NULL)
        return;
    int x = (int)dx, y = (int)dy;
    if (!pressed) {
        if (w->drag == DRAG_SELECT && w->drag_term != NULL)
            wl_sel_commit(w, w->drag_term, 0);
        if (w->mouse_term_btn != 0 && w->active != NULL && !w->active->term.closing) {
            WlTerm *t = w->active;
            WlPane *p = t->pane;
            int col, row;
            cell_at(w, p, x, y, &col, &row);
            term_mouse(&t->term, w->mouse_term_btn, 0, col, row, mods);
            term_flush(&t->term);
            w->mouse_term_btn = 0;
        }
        w->drag = DRAG_NONE;
        w->drag_term = NULL;
        w->drag_pane = NULL;
        w->drag_tab = NULL;
        w->dirty = 1;
        return;
    }
    if (w->overlay != OV_NONE) {
        overlay_click(w, button, x, y);
        return;
    }
    if (w->popup) {
        menu_click(w, button, x, y);
        return;
    }
    if (w->hint_mode) {
        wl_hint_stop(w);
        return;
    }
    if (w->search_visible && search_click(w, button, x, y))
        return;
    if (y < W_HDR_H) {
        header_click(w, button, x, y);
        return;
    }
    if (w->active_tab == NULL || button > 3)
        return;
    WlPane *div = divider_at(w->active_tab->root, x, y);
    if (div != NULL && button == 1) {
        w->drag = DRAG_DIVIDER;
        w->drag_pane = div;
        w->dirty = 1;
        return;
    }
    WlTerm *t = pane_at(w->active_tab->root, x, y);
    if (t == NULL)
        return;
    wl_make_active(w, t);
    w->search_focus = 0;
    WlPane *p = t->pane;
    Term *T = &t->term;

    if (x >= p->x + p->w - W_SB_W) {
        if (button == 1)
            scroll_press(w, t, y);
        return;
    }
    int col, row;
    cell_at(w, p, x, y, &col, &row);
    long logical = term_top_line(T) + row;

    if (button == 1 && (mods & TM_CTRL) && w->app->config.hyperlinks) {
        char uri[1024];
        if (link_at_cell(T, logical, col, uri, sizeof(uri))) {
            wl_platform_open_uri(w->app, uri);
            return;
        }
    }
    if (term_mouse_active(T) && !(mods & TM_SHIFT)) {
        if (button >= 1 && button <= 3) {
            term_mouse(T, button, 1, col, row, mods);
            term_flush(T);
            w->mouse_term_btn = button;
        }
        w->dirty = 1;
        return;
    }
    if (button == 1) {
        if ((uint32_t)(time - w->click_time) < 400 && abs(x - w->click_x) < 4 &&
            abs(y - w->click_y) < 4) {
            w->click_count++;
        } else {
            w->click_count = 1;
        }
        w->click_time = time;
        w->click_x = x;
        w->click_y = y;
        int mode = w->click_count == 1 ? 0 : (w->click_count == 2 ? 1 : 2);
        if (w->click_count > 3) {
            w->click_count = 1;
            mode = 0;
        }
        if (mods & TM_ALT)
            mode = 3;
        term_sel_start(T, logical, col, mode);
        w->drag = DRAG_SELECT;
        w->drag_term = t;
        w->dirty = 1;
    } else if (button == 2) {
        wl_primary_selection_paste(w);
    } else if (button == 3) {
        menu_open(w, x, y, 1);
    }
}

void
wl_win_pointer_axis(WlWin *w, double dx, double dy, int dir)
{
    (void)dx;
    if (w == NULL)
        return;
    int x = (int)dx, y = (int)dy;
    int top = W_HDR_H + (w->search_visible ? W_SEARCH_H : 0);
    if (y < W_HDR_H) {
        w->tab_scroll += dir > 0 ? 1 : -1;
        if (w->tab_scroll < 0)
            w->tab_scroll = 0;
        w->tab_scroll_manual = 1;
        w->dirty = 1;
    } else if (y >= top) {
        wheel_at(w, x, y, dir);
    }
}

/* ------------------------------------------------------------------------- */
/* Terminaldata och urklipp från terminalen                                  */
/* ------------------------------------------------------------------------- */

void
wl_take_clip(WlApp *app, WlTerm *t)
{
    Term *T = &t->term;
    if (T->clip_req == NULL)
        return;
    if (app->config.allow_osc52 && T->clip_req_len > 0 && t->win != NULL)
        wl_clipboard_set(app, T->clip_req, T->clip_req_len);
    free(T->clip_req);
    T->clip_req = NULL;
    T->clip_req_len = 0;
    T->clip_req_sel = 0;
}

int
wl_pty_read(WlApp *app, WlTerm *t)
{
    char buf[16384];
    int rounds = 0;
    /* Högst 64 kB per varv så inmatning hinner emellan. */
    for (;;) {
        ssize_t n = read(t->term.fd, buf, sizeof(buf));
        if (n > 0) {
            term_feed(&t->term, buf, (size_t)n);
            wl_take_clip(app, t);
            WlWin *w = t->win;
            int visible = (w->active == t && w->focused);
            if (!visible && t->tab != NULL) {
                if (t->term.bell)
                    t->tab->activity = 2;
                else if (t->tab->activity == 0)
                    t->tab->activity = 1;
            }
            if (t->term.notify_pending) {
                t->term.notify_pending = 0;
                if (app->config.notifications && !visible)
                    lt_notify(t->term.notify_title, t->term.notify_body);
            }
            if (t->term.cmd_done_pending) {
                t->term.cmd_done_pending = 0;
                if (app->config.notifications && !visible) {
                    char nb[96];
                    snprintf(nb, sizeof(nb),
                             i18n_is_sv() ? "Kommandot klart, status %d" : "Command finished, status %d",
                             t->term.last_exit);
                    lt_notify(t->term.title[0] != '\0' ? t->term.title : LIGHTTERM_NAME, nb);
                }
            }
            if (t->term.bell) {
                if (app->config.visual_bell) {
                    w->bell_until = (long long)lt_now_ms() + 150;
                    w->dirty = 1;
                }
                t->term.bell = 0;
            }
            if (t->term.title_dirty) {
                t->term.title_dirty = 0;
                if (w->active == t)
                    wl_update_title(w);
            }
            if (app->config.scroll_on_output && t->term.view_off > 0)
                t->term.view_off = 0;
            w->dirty = 1;
            if (++rounds >= 4)
                return 0;
            continue;
        }
        if (n == 0)
            break;
        if (errno == EINTR)
            continue;
        if (errno == EAGAIN || errno == EWOULDBLOCK)
            return 0;
        break;
    }
    wl_terminal_close(t);
    return 1;
}
