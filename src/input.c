/* LightTerm – inmatning: tangentbord, mus, sökning, urklipp, dialoger,
 * händelseloop och mottagning av kommandon från nya processer.
 * SPDX-License-Identifier: MIT
 */
#include "ui.h"

#include <X11/Xatom.h>
#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#ifdef __GLIBC__
#include <malloc.h>
#endif
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

static int g_sig_wr = -1;

static void win_hint_start(Win *w);
static void win_copy_output(Win *w);
static void win_prompt_jump(Win *w, int dir);
static void toggle_window(App *app);

static void
on_sigchld(int sig)
{
    (void)sig;
    if (g_sig_wr >= 0) {
        char c = 'x';
        ssize_t r = write(g_sig_wr, &c, 1);
        (void)r;
    }
}

static int
hit_rect(int x, int y, int rx, int ry, int rw, int rh)
{
    return x >= rx && x < rx + rw && y >= ry && y < ry + rh;
}

static unsigned
mods_of(unsigned state)
{
    unsigned m = 0;
    if (state & ShiftMask)
        m |= TM_SHIFT;
    if (state & ControlMask)
        m |= TM_CTRL;
    if (state & Mod1Mask)
        m |= TM_ALT;
    return m;
}

/* ------------------------------------------------------------------------- */
/* Sökning                                                                   */
/* ------------------------------------------------------------------------- */

typedef struct {
    const char *needle;
    int nlen;
    char *nlow;
    regex_t *re;
    int regex;
} Pat;

static int
pat_prepare(Pat *pt, const char *needle, int case_sens, int regex)
{
    memset(pt, 0, sizeof(*pt));
    pt->needle = needle;
    pt->nlen = (int)strlen(needle);
    pt->regex = regex;
    if (regex) {
        pt->re = malloc(sizeof(regex_t));
        if (pt->re == NULL)
            return -1;
        int flags = REG_EXTENDED;
        if (!case_sens)
            flags |= REG_ICASE;
        if (regcomp(pt->re, needle, flags) != 0) {
            free(pt->re);
            pt->re = NULL;
            return -1;
        }
    } else {
        pt->nlow = malloc((size_t)pt->nlen + 1);
        if (pt->nlow == NULL)
            return -1;
        for (int i = 0; i <= pt->nlen; i++) {
            unsigned char c = (unsigned char)needle[i];
            pt->nlow[i] = (char)(case_sens ? c : tolower(c));
        }
    }
    return 0;
}

static void
pat_free(Pat *pt)
{
    if (pt->re != NULL) {
        regfree(pt->re);
        free(pt->re);
    }
    free(pt->nlow);
}

/* Hittar nästa (dir > 0) eller föregående (dir < 0) träff. */
static int
search_find(Term *T, const Pat *pt, long start_line, int start_col, int dir, long *ol, int *oc,
            int *olen)
{
    long n = term_line_count(T);
    if (n <= 0)
        return 0;
    int bufsz = T->cols * 4 + 8;
    char *text = malloc((size_t)bufsz);
    char *low = malloc((size_t)bufsz);
    int *colmap = malloc(sizeof(int) * (size_t)(bufsz + 1));
    if (text == NULL || low == NULL || colmap == NULL) {
        free(text);
        free(low);
        free(colmap);
        return 0;
    }
    int found = 0;
    long fl = 0;
    int fc = 0, fw = 0;
    long l = start_line;
    if (l < 0)
        l = dir > 0 ? 0 : n - 1;
    if (l >= n)
        l = n - 1;

    for (long step = 0; step < n && !found; step++) {
        int len = term_line_text(T, l, text, bufsz, colmap, bufsz);
        int mincol = (l == start_line && dir > 0) ? start_col : 0;
        int maxcol = (l == start_line && dir < 0) ? start_col : INT_MAX;
        if (len > 0) {
            if (pt->regex) {
                int off = 0;
                regmatch_t pm;
                while (off <= len && regexec(pt->re, text + off, 1, &pm, 0) == 0) {
                    int s = off + (int)pm.rm_so;
                    int e = off + (int)pm.rm_eo;
                    if (e > s) {
                        int c0 = colmap[s];
                        int c1 = colmap[e];
                        if (dir > 0) {
                            if (c0 >= mincol) {
                                found = 1;
                                fl = l;
                                fc = c0;
                                fw = c1 - c0;
                                break;
                            }
                        } else if (c1 <= maxcol) {
                            found = 1;
                            fl = l;
                            fc = c0;
                            fw = c1 - c0;
                        }
                    }
                    if (pm.rm_eo == 0)
                        off++;
                    else
                        off = e;
                }
            } else {
                if (pt->nlen <= len) {
                    if (!pt->nlow[0] && pt->nlen == 0) {
                        /* tom sökning hanteras aldrig här */
                    }
                    int cs = (pt->nlow[0] == pt->needle[0]);
                    if (cs) {
                        memcpy(low, text, (size_t)len + 1);
                    } else {
                        for (int i = 0; i <= len; i++)
                            low[i] = (char)tolower((unsigned char)text[i]);
                    }
                    const char *p = low;
                    while ((p = strstr(p, pt->nlow)) != NULL) {
                        int s = (int)(p - low);
                        int e = s + pt->nlen;
                        int c0 = colmap[s];
                        int c1 = colmap[e];
                        if (dir > 0) {
                            if (c0 >= mincol) {
                                found = 1;
                                fl = l;
                                fc = c0;
                                fw = c1 - c0;
                                break;
                            }
                        } else if (c1 <= maxcol) {
                            found = 1;
                            fl = l;
                            fc = c0;
                            fw = c1 - c0;
                        }
                        p++;
                    }
                }
            }
        }
        if (found)
            break;
        if (dir > 0) {
            l++;
            if (l >= n)
                l = 0;
        } else {
            l--;
            if (l < 0)
                l = n - 1;
        }
    }
    free(text);
    free(low);
    free(colmap);
    if (found) {
        *ol = fl;
        *oc = fc;
        *olen = fw;
    }
    return found;
}

void
win_search_step(Win *w, int backward)
{
    Terminal *t = w->active;
    Term *T = t != NULL ? &t->term : NULL;
    if (w->search_len == 0) {
        w->search_status[0] = '\0';
        w->search_err = 0;
        w->match_valid = 0;
        if (T != NULL)
            term_hl_clear(T);
        w->dirty = 1;
        return;
    }
    if (T == NULL)
        return;
    Pat pt;
    if (pat_prepare(&pt, w->search_text, w->search_case, w->search_regex) != 0) {
        snprintf(w->search_status, sizeof(w->search_status), "%s", tr("Ogiltigt uttryck"));
        w->search_err = 1;
        w->match_valid = 0;
        term_hl_clear(T);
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
    if (search_find(T, &pt, sl, sc, backward ? -1 : 1, &fl, &fc, &fw)) {
        w->match_line = fl;
        w->match_col = fc;
        w->match_len = fw;
        w->match_valid = 1;
        w->search_status[0] = '\0';
        w->search_err = 0;
        term_hl_set(T, fl, fc, fc + fw);
        term_ensure_visible(T, fl);
    } else {
        w->match_valid = 0;
        snprintf(w->search_status, sizeof(w->search_status), "%s", tr("Inga träffar"));
        w->search_err = 1;
        term_hl_clear(T);
    }
    pat_free(&pt);
    w->dirty = 1;
}

void
win_search_changed(Win *w)
{
    w->match_valid = 0;
    if (w->active != NULL)
        term_hl_clear(&w->active->term);
    if (w->search_len > 0)
        win_search_step(w, 0);
    else {
        w->search_status[0] = '\0';
        w->search_err = 0;
    }
    w->dirty = 1;
}

void
win_search_show(Win *w)
{
    if (w == NULL)
        return;
    w->search_visible = 1;
    w->search_focus = 1;
    w->search_selall = 1;
    w->search_cur = w->search_len;
    win_layout(w);
    win_search_changed(w);
    w->dirty = 1;
}

void
win_search_hide(Win *w)
{
    if (w == NULL || !w->search_visible)
        return;
    if (w->active != NULL)
        term_hl_clear(&w->active->term);
    w->match_valid = 0;
    w->search_visible = 0;
    w->search_focus = 0;
    w->search_selall = 0;
    w->search_status[0] = '\0';
    w->search_err = 0;
    win_layout(w);
    w->dirty = 1;
}

/* ------------------------------------------------------------------------- */
/* Urklipp                                                                   */
/* ------------------------------------------------------------------------- */

static void
set_sel_text(App *app, Window owner, Atom sel, char **dst, int *dstlen, const char *txt, int len)
{
    char *copy = malloc((size_t)len + 1);
    if (copy == NULL)
        return;
    memcpy(copy, txt, (size_t)len);
    copy[len] = '\0';
    free(*dst);
    *dst = copy;
    *dstlen = len;
    if (owner != 0)
        XSetSelectionOwner(app->dpy, sel, owner, CurrentTime);
}

void
win_copy(Win *w)
{
    if (w == NULL || w->active == NULL)
        return;
    char *txt = NULL;
    int len = term_sel_text(&w->active->term, &txt);
    if (len > 0 && txt != NULL) {
        set_sel_text(w->app, w->xwin, w->app->clipboard, &w->app->clip_text, &w->app->clip_len,
                     txt, len);
    }
    free(txt);
    w->dirty = 1;
}

void
win_select_all(Win *w)
{
    if (w != NULL && w->active != NULL) {
        term_sel_all(&w->active->term);
        w->dirty = 1;
    }
}

void
win_clear(Win *w)
{
    if (w != NULL && w->active != NULL) {
        term_clear_scrollback(&w->active->term);
        w->dirty = 1;
    }
}

/* Kopierar utdata från senaste avslutade kommandot (kräver skalintegration). */
static void
win_copy_output(Win *w)
{
    if (w == NULL || w->active == NULL)
        return;
    char *txt = NULL;
    int len = term_cmd_output(&w->active->term, &txt);
    if (len > 0 && txt != NULL)
        set_sel_text(w->app, w->xwin, w->app->clipboard, &w->app->clip_text,
                     &w->app->clip_len, txt, len);
    free(txt);
    w->dirty = 1;
}

static void
win_prompt_jump(Win *w, int dir)
{
    if (w == NULL || w->active == NULL)
        return;
    Term *T = &w->active->term;
    (void)term_prompt_jump(T, term_top_line(T), dir);
    w->dirty = 1;
}

static void
sel_commit(Win *w, Terminal *t)
{
    char *txt = NULL;
    int len = term_sel_text(&t->term, &txt);
    if (len > 0 && txt != NULL) {
        set_sel_text(w->app, w->xwin, XA_PRIMARY, &w->app->prim_text, &w->app->prim_len, txt, len);
        if (w->app->config.copy_on_select)
            set_sel_text(w->app, w->xwin, w->app->clipboard, &w->app->clip_text, &w->app->clip_len,
                         txt, len);
    }
    free(txt);
}

/* Klistrar in text, men frågar först om texten har flera rader. */
void
win_paste_text(Win *w, const char *txt, size_t len)
{
    if (w == NULL || w->active == NULL || txt == NULL || len == 0)
        return;
    if (lt_text_has_newline(txt, len)) {
        char *copy = malloc(len + 1);
        if (copy == NULL)
            return;
        memcpy(copy, txt, len);
        copy[len] = '\0';
        free(w->paste_buf);
        w->paste_buf = copy;
        w->paste_len = (int)len;
        w->paste_lines = lt_count_lines(txt, len);
        w->popup = 0;
        w->overlay = OV_PASTE_CONFIRM;
        w->dirty = 1;
        return;
    }
    term_paste(&w->active->term, txt, len);
    term_flush(&w->active->term);
    w->dirty = 1;
}

void
win_paste_confirm(Win *w, int accept)
{
    if (w == NULL)
        return;
    if (accept && w->paste_buf != NULL && w->paste_len > 0 && w->active != NULL) {
        term_paste(&w->active->term, w->paste_buf, (size_t)w->paste_len);
        term_flush(&w->active->term);
    }
    free(w->paste_buf);
    w->paste_buf = NULL;
    w->paste_len = 0;
    w->paste_lines = 0;
    if (w->overlay == OV_PASTE_CONFIRM)
        w->overlay = OV_NONE;
    w->dirty = 1;
}

static void
paste_sel(Win *w, Atom sel)
{
    App *app = w->app;
    if (w->active == NULL)
        return;
    Window owner = XGetSelectionOwner(app->dpy, sel);
    if (owner == None)
        return;
    if (owner == w->xwin) {
        const char *txt = (sel == app->clipboard) ? app->clip_text : app->prim_text;
        int len = (sel == app->clipboard) ? app->clip_len : app->prim_len;
        if (txt != NULL && len > 0)
            win_paste_text(w, txt, (size_t)len);
        return;
    }
    XConvertSelection(app->dpy, sel, app->utf8_string, app->paste_prop, w->xwin, CurrentTime);
}

static void
handle_sel_request(App *app, XSelectionRequestEvent *req)
{
    XSelectionEvent ev;
    memset(&ev, 0, sizeof(ev));
    ev.type = SelectionNotify;
    ev.display = req->display;
    ev.requestor = req->requestor;
    ev.selection = req->selection;
    ev.target = req->target;
    ev.time = req->time;
    ev.property = None;
    Atom prop = req->property != None ? req->property : req->target;

    if (req->target == app->targets) {
        Atom targets[4] = {app->targets, app->utf8_string, app->text_atom, XA_STRING};
        XChangeProperty(app->dpy, req->requestor, prop, XA_ATOM, 32, PropModeReplace,
                        (unsigned char *)targets, 4);
        ev.property = prop;
    } else if (req->target == app->utf8_string || req->target == app->text_atom ||
               req->target == XA_STRING) {
        int is_clip = req->selection == app->clipboard;
        const char *txt = is_clip ? app->clip_text : app->prim_text;
        int len = is_clip ? app->clip_len : app->prim_len;
        if (txt == NULL) {
            txt = "";
            len = 0;
        }
        if (req->target == XA_STRING) {
            char *out = malloc((size_t)len * 2 + 1);
            if (out != NULL) {
                int n = 0;
                for (int i = 0; i < len;) {
                    uint32_t cp = 0;
                    int nb = 0;
                    lt_utf8_decode(txt + i, &cp, &nb);
                    if (nb < 1)
                        nb = 1;
                    out[n++] = (char)(cp < 256 ? (char)cp : '?');
                    i += nb;
                }
                XChangeProperty(app->dpy, req->requestor, prop, XA_STRING, 8, PropModeReplace,
                                (unsigned char *)out, n);
                ev.property = prop;
                free(out);
            }
        } else {
            XChangeProperty(app->dpy, req->requestor, prop, req->target, 8, PropModeReplace,
                            (const unsigned char *)txt, len);
            ev.property = prop;
        }
    }
    XSendEvent(app->dpy, req->requestor, False, 0, (XEvent *)&ev);
    XFlush(app->dpy);
}

static void
handle_sel_notify(App *app, XSelectionEvent *ev)
{
    if (ev->property == None)
        return;
    Win *w = ui_find_win(app, ev->requestor);
    if (w == NULL || w->active == NULL)
        return;
    Atom type;
    int format;
    unsigned long nitems = 0, after = 0;
    unsigned char *data = NULL;
    if (XGetWindowProperty(app->dpy, ev->requestor, ev->property, 0, 4 * 1024 * 1024, True,
                           AnyPropertyType, &type, &format, &nitems, &after, &data) != Success)
        return;
    if (data == NULL)
        return;
    if (type == app->utf8_string || type == app->text_atom) {
        if (nitems > 0)
            win_paste_text(w, (const char *)data, nitems);
    } else if (type == XA_STRING) {
        char *u = malloc(nitems * 2 + 1);
        if (u != NULL) {
            size_t n = 0;
            for (unsigned long i = 0; i < nitems; i++) {
                unsigned char c = data[i];
                if (c < 0x80) {
                    u[n++] = (char)c;
                } else {
                    u[n++] = (char)(0xC0 | (c >> 6));
                    u[n++] = (char)(0x80 | (c & 0x3F));
                }
            }
            win_paste_text(w, u, n);
            free(u);
        }
    }
    XFree(data);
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

/* Filväg, även med :rad eller :rad:kolumn sist (som i kompilatorfel). */
static char *
path_token_uri(const char *tok)
{
    char *p = path_expand(tok);
    if (p == NULL)
        return NULL;
    if (access(p, F_OK) == 0)
        return p;
    char *c = strrchr(p, ':');
    while (c != NULL) {
        if (c[1] == '\0')
            break;
        char *end = NULL;
        (void)strtol(c + 1, &end, 10);
        if (end == NULL || *end != '\0')
            break;
        *c = '\0';
        if (access(p, F_OK) == 0)
            return p;
        c = strrchr(p, ':');
    }
    free(p);
    return NULL;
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

/* Lägger till alla länkar på en rad: OSC 8-fält och URL:er/filvägar i texten. */
static void
row_links(Term *T, long line, LinkHint *arr, int *n, int max)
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
            LinkHint *h = &arr[*n];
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
            if (arr[k].line == line && arr[k].kind == 2 && c0 >= arr[k].col0 && c0 < arr[k].col1) {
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
        LinkHint *h = &arr[*n];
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

void
win_hint_stop(Win *w)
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
open_uri(Win *w, const char *uri)
{
    if (w == NULL || uri == NULL || !w->app->config.hyperlinks || !uri_allowed(uri))
        return;
    pid_t p = fork();
    if (p != 0)
        return;
    setsid();
    int dn = open("/dev/null", O_RDWR);
    if (dn >= 0) {
        dup2(dn, 0);
        dup2(dn, 1);
        dup2(dn, 2);
        if (dn > 2)
            close(dn);
    }
    int xfd = ConnectionNumber(w->app->dpy);
    if (xfd > 2)
        close(xfd);
    if (w->app->listen_fd > 2)
        close(w->app->listen_fd);
    if (w->app->sig_pipe[0] > 2)
        close(w->app->sig_pipe[0]);
    if (w->app->sig_pipe[1] > 2)
        close(w->app->sig_pipe[1]);
    execlp("xdg-open", "xdg-open", uri, (char *)NULL);
    _exit(127);
}

static void
win_hint_start(Win *w)
{
    win_hint_stop(w);
    if (!w->app->config.hyperlinks || w->active == NULL)
        return;
    Term *T = &w->active->term;
    w->hints = calloc(MAX_HINTS, sizeof(LinkHint));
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
hint_key(Win *w, KeySym ks, const char *buf, int ulen, int ctrl, int alt)
{
    if (ks == XK_Escape || ks == XK_Return || ks == XK_KP_Enter) {
        win_hint_stop(w);
        return;
    }
    if (ks == XK_BackSpace) {
        if (w->hint_len > 0) {
            w->hint_len--;
            w->hint_buf[w->hint_len] = '\0';
            w->dirty = 1;
        } else {
            win_hint_stop(w);
        }
        return;
    }
    if (ctrl || alt)
        return;
    if (ulen != 1) {
        if (ulen > 0)
            win_hint_stop(w);
        return;
    }
    char c = buf[0];
    if (c >= 'A' && c <= 'Z')
        c = (char)(c - 'A' + 'a');
    if (c < 'a' || c > 'z') {
        win_hint_stop(w);
        return;
    }
    int width = w->nhints > 26 ? 2 : 1;
    if (w->hint_len >= width) {
        win_hint_stop(w);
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
        win_hint_stop(w);
        return;
    }
    if (matches == 1 && w->hint_len == (int)strlen(w->hints[match].label)) {
        char *uri = w->hints[match].uri;
        w->hints[match].uri = NULL;
        win_hint_stop(w);
        open_uri(w, uri);
        free(uri);
        return;
    }
    w->dirty = 1;
}

/* Länken vid en cell (Ctrl+klick): OSC 8 eller URL/filväg i texten. */
static int
link_at_cell(Term *T, long line, int col, char *out, int outsz)
{
    LinkHint tmp[32];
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

void
win_menu_open(Win *w, int x, int y, int context)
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
        int tw = text_w(w, &w->uifont, 0, w->menu[i].label, -1) + 32;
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
        my = HDR_H;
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

void
win_menu_close(Win *w)
{
    w->popup = 0;
    w->menu_hover = -1;
    w->dirty = 1;
}

/* Visar eller döljer fönstret (för --toggle, som en rullgardinsterminal). */
static void
toggle_window(App *app)
{
    Win *w = app->windows;
    if (w == NULL)
        return;
    if (!w->hidden) {
        win_hint_stop(w);
        if (w->popup)
            win_menu_close(w);
        w->hidden = 1;
        XUnmapWindow(app->dpy, w->xwin);
    } else {
        w->hidden = 0;
        w->dirty = 1;
        XMapRaised(app->dpy, w->xwin);
        XSetInputFocus(app->dpy, w->xwin, RevertToPointerRoot, CurrentTime);
    }
    XFlush(app->dpy);
}

static int
menu_item_at(Win *w, int y)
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

static void
menu_key(Win *w, KeySym ks)
{
    if (ks == XK_Escape) {
        win_menu_close(w);
        return;
    }
    if (ks == XK_Down || ks == XK_Up) {
        int dir = ks == XK_Down ? 1 : -1;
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
            win_menu_close(w);
            win_do_action(w, action);
        }
    }
}

static void
menu_click(Win *w, XButtonEvent *e)
{
    if (e->button != 1) {
        win_menu_close(w);
        return;
    }
    int idx = -1;
    if (hit_rect(e->x, e->y, w->menu_x, w->menu_y, w->menu_w, w->menu_h))
        idx = menu_item_at(w, e->y);
    int action = -1;
    if (idx >= 0 && !w->menu[idx].sep)
        action = w->menu[idx].action;
    win_menu_close(w);
    if (action >= 0)
        win_do_action(w, action);
}

/* ------------------------------------------------------------------------- */
/* Inställningar, tangentkommandon och Om                                    */
/* ------------------------------------------------------------------------- */

void
win_prefs_open(Win *w)
{
    w->draft = w->app->config;
    snprintf(w->shell_edit, sizeof(w->shell_edit), "%s", w->draft.shell);
    w->shell_len = (int)strlen(w->shell_edit);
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

void
win_prefs_commit(Win *w)
{
    if (w->shell_len < 0)
        w->shell_len = 0;
    if (w->shell_len >= (int)sizeof(w->shell_edit))
        w->shell_len = (int)sizeof(w->shell_edit) - 1;
    w->shell_edit[w->shell_len] = '\0';
    trim_in_place(w->shell_edit);
    snprintf(w->draft.shell, sizeof(w->draft.shell), "%s", w->shell_edit);
    w->app->config = w->draft;
    config_save(&w->app->config);
    i18n_init(w->app->config.language);
    w->overlay = OV_NONE;
    w->prefs_dd = -1;
    w->prefs_focus = 0;
    win_apply_settings(w->app);
}

void
win_overlay_close(Win *w)
{
    if (w->overlay == OV_PASTE_CONFIRM) {
        win_paste_confirm(w, 0);
        return;
    }
    w->overlay = OV_NONE;
    w->prefs_dd = -1;
    w->prefs_focus = 0;
    w->dirty = 1;
}

void
win_do_action(Win *w, int action)
{
    App *app = w->app;
    switch (action) {
    case A_NEW_TAB:
        win_add_tab(w, NULL, NULL);
        break;
    case A_NEW_WINDOW: {
        char cwd[PATH_MAX];
        term_get_cwd(w->active, cwd, sizeof(cwd));
        ui_window_new(app, cwd, NULL);
        break;
    }
    case A_PREFS:
        win_prefs_open(w);
        break;
    case A_COPY:
        win_copy(w);
        break;
    case A_PASTE:
        paste_sel(w, app->clipboard);
        break;
    case A_SELECT_ALL:
        win_select_all(w);
        break;
    case A_FIND:
        win_search_show(w);
        break;
    case A_CLEAR:
        win_clear(w);
        break;
    case A_SPLIT_R:
        win_split(w, 0);
        break;
    case A_SPLIT_D:
        win_split(w, 1);
        break;
    case A_CLOSE_PANE:
        if (w->active != NULL)
            terminal_close(w->active);
        break;
    case A_CLOSE_TAB:
        win_close_tab(w, w->active_tab);
        break;
    case A_CLOSE_WIN:
        win_close(w);
        break;
    case A_ZOOM_IN:
        win_zoom_step(w, 1);
        break;
    case A_ZOOM_OUT:
        win_zoom_step(w, -1);
        break;
    case A_ZOOM_RESET:
        win_zoom_reset(w);
        break;
    case A_FULLSCREEN:
        win_set_fullscreen(w, !w->fullscreen);
        break;
    case A_TAB_NEXT:
        win_cycle_tab(w, 1);
        break;
    case A_TAB_PREV:
        win_cycle_tab(w, -1);
        break;
    case A_FOCUS_L:
        win_focus_dir(w, 0);
        break;
    case A_FOCUS_R:
        win_focus_dir(w, 1);
        break;
    case A_FOCUS_U:
        win_focus_dir(w, 2);
        break;
    case A_FOCUS_D:
        win_focus_dir(w, 3);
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
        win_hint_start(w);
        break;
    case A_COPY_OUTPUT:
        win_copy_output(w);
        break;
    case A_PROMPT_PREV:
        win_prompt_jump(w, -1);
        break;
    case A_PROMPT_NEXT:
        win_prompt_jump(w, 1);
        break;
    case A_SYNC_INPUT:
        w->sync_input = !w->sync_input;
        w->popup = 0;
        win_update_title(w);
        w->dirty = 1;
        break;
    default:
        break;
    }
}

static void
prefs_click(Win *w, int x, int y)
{
    Config *d = &w->draft;
    PrefsLayout L;
    prefs_layout(w, &L);
    if (w->prefs_dd >= 0) {
        const char *items[32];
        int n = 0, dx = 0, dy = 0, dw = 0;
        dropdown_geom(w, items, &n, &dx, &dy, &dw);
        if (hit_rect(x, y, dx, dy, dw, n * 22)) {
            int idx = (y - dy) / 22;
            if (w->prefs_dd == 0) {
                const Theme *th = theme_at(idx);
                if (th != NULL)
                    snprintf(d->theme, sizeof(d->theme), "%s", th->id);
            } else if (w->prefs_dd == 1) {
                const char *fam = font_family_at(idx);
                if (fam != NULL && fam[0] != '\0')
                    snprintf(d->font_family, sizeof(d->font_family), "%s", fam);
            } else if (w->prefs_dd == 2) {
                static const char *const ids[3] = {"block", "ibeam", "underline"};
                if (idx >= 0 && idx < 3)
                    snprintf(d->cursor_shape, sizeof(d->cursor_shape), "%s", ids[idx]);
            } else {
                if (idx >= 0 && idx < 3)
                    snprintf(d->language, sizeof(d->language), "%s", language_id(idx));
            }
        }
        w->prefs_dd = -1;
        w->dirty = 1;
        return;
    }
    if (hit_rect(x, y, L.theme_x, L.theme_y, L.theme_w, L.theme_h)) {
        w->prefs_dd = 0;
        w->prefs_focus = 0;
        w->dirty = 1;
        return;
    }
    if (hit_rect(x, y, L.font_x, L.font_y, L.font_w, L.font_h)) {
        w->prefs_dd = 1;
        w->prefs_focus = 0;
        w->dirty = 1;
        return;
    }
    if (hit_rect(x, y, L.cur_x, L.cur_y, L.cur_w, L.cur_h)) {
        w->prefs_dd = 2;
        w->prefs_focus = 0;
        w->dirty = 1;
        return;
    }
    if (hit_rect(x, y, L.lang_x, L.lang_y, L.lang_w, L.lang_h)) {
        w->prefs_dd = 3;
        w->prefs_focus = 0;
        w->dirty = 1;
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
    for (int i = 0; i < 8; i++) {
        if (hit_rect(x, y, L.sw_x, L.sw_y[i], L.sw_w + 6, 18)) {
            int *flag = i == 0 ? &d->cursor_blink : i == 1 ? &d->bold_is_bright :
                        i == 2 ? &d->copy_on_select : i == 3 ? &d->audible_bell :
                        i == 4 ? &d->hyperlinks : i == 5 ? &d->scroll_on_output :
                        i == 6 ? &d->scroll_on_keystroke : &d->allow_osc52;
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
    if (hit_rect(x, y, L.shell_x, L.shell_y, L.shell_w, L.shell_h)) {
        w->prefs_focus = 1;
        w->dirty = 1;
        return;
    }
    if (hit_rect(x, y, L.ok_x, L.ok_y, L.ok_w, L.ok_h)) {
        win_prefs_commit(w);
        return;
    }
    if (hit_rect(x, y, L.cancel_x, L.cancel_y, L.cancel_w, L.cancel_h)) {
        win_overlay_close(w);
        return;
    }
    w->prefs_focus = 0;
    w->dirty = 1;
}

static void
overlay_click(Win *w, XButtonEvent *e)
{
    if (w->overlay == OV_PREFS) {
        if (e->button == 1)
            prefs_click(w, e->x, e->y);
        return;
    }
    if (w->overlay == OV_PASTE_CONFIRM) {
        if (e->button == 1) {
            PasteLayout L;
            paste_layout(w, &L);
            if (hit_rect(e->x, e->y, L.ok_x, L.ok_y, L.bw, L.bh))
                win_paste_confirm(w, 1);
            else if (hit_rect(e->x, e->y, L.cancel_x, L.cancel_y, L.bw, L.bh))
                win_paste_confirm(w, 0);
        }
        return;
    }
    /* Tangentkommandon och Om stängs med ett klick, Esc eller Retur. */
    win_overlay_close(w);
}

static void
overlay_key(Win *w, KeySym ks, const char *buf, int ulen, int shift, int ctrl, int alt)
{
    (void)shift;
    if (w->overlay == OV_PASTE_CONFIRM) {
        if (ks == XK_Return || ks == XK_KP_Enter || ks == XK_y || ks == XK_Y)
            win_paste_confirm(w, 1);
        else if (ks == XK_Escape || ks == XK_n || ks == XK_N)
            win_paste_confirm(w, 0);
        return;
    }
    if (w->overlay == OV_PREFS) {
        if (ks == XK_Escape) {
            win_overlay_close(w);
            return;
        }
        if (ks == XK_Return || ks == XK_KP_Enter) {
            win_prefs_commit(w);
            return;
        }
        if (ks == XK_Tab) {
            w->prefs_focus = w->prefs_focus == 1 ? 0 : 1;
            w->prefs_dd = -1;
            w->dirty = 1;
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
    if (ks == XK_Escape || ks == XK_Return || ks == XK_KP_Enter || ks == XK_space)
        win_overlay_close(w);
}

/* ------------------------------------------------------------------------- */
/* Tangentbord                                                               */
/* ------------------------------------------------------------------------- */

static int
win_shortcut(Win *w, KeySym ks, int shift, int ctrl, int alt)
{
    if (ctrl && shift && !alt) {
        switch (ks) {
        case XK_t: case XK_T: win_do_action(w, A_NEW_TAB); return 1;
        case XK_n: case XK_N: win_do_action(w, A_NEW_WINDOW); return 1;
        case XK_c: case XK_C: win_do_action(w, A_COPY); return 1;
        case XK_v: case XK_V: win_do_action(w, A_PASTE); return 1;
        case XK_a: case XK_A: win_do_action(w, A_SELECT_ALL); return 1;
        case XK_f: case XK_F: win_do_action(w, A_FIND); return 1;
        case XK_k: case XK_K: win_do_action(w, A_CLEAR); return 1;
        case XK_u: case XK_U: win_do_action(w, A_HINT); return 1;
        case XK_o: case XK_O: win_do_action(w, A_COPY_OUTPUT); return 1;
        case XK_m: case XK_M: win_do_action(w, A_SYNC_INPUT); return 1;
        case XK_r: case XK_R: win_do_action(w, A_SPLIT_R); return 1;
        case XK_d: case XK_D: win_do_action(w, A_SPLIT_D); return 1;
        case XK_w: case XK_W: win_do_action(w, A_CLOSE_PANE); return 1;
        case XK_x: case XK_X: win_do_action(w, A_CLOSE_TAB); return 1;
        case XK_q: case XK_Q: win_do_action(w, A_CLOSE_WIN); return 1;
        case XK_Left: win_do_action(w, A_FOCUS_L); return 1;
        case XK_Right: win_do_action(w, A_FOCUS_R); return 1;
        case XK_Up: win_do_action(w, A_FOCUS_U); return 1;
        case XK_Down: win_do_action(w, A_FOCUS_D); return 1;
        default: break;
        }
    }
    if (ctrl && !alt) {
        switch (ks) {
        case XK_comma: win_do_action(w, A_PREFS); return 1;
        case XK_plus: case XK_equal: case XK_KP_Add: win_do_action(w, A_ZOOM_IN); return 1;
        case XK_minus: case XK_KP_Subtract: win_do_action(w, A_ZOOM_OUT); return 1;
        case XK_0: win_do_action(w, A_ZOOM_RESET); return 1;
        case XK_Page_Down: win_do_action(w, A_TAB_NEXT); return 1;
        case XK_Page_Up: win_do_action(w, A_TAB_PREV); return 1;
        default: break;
        }
    }
    if (!ctrl && !alt) {
        if (ks == XK_F1 && !shift) {
            win_do_action(w, A_SHORTCUTS);
            return 1;
        }
        if (ks == XK_F11 && !shift) {
            win_do_action(w, A_FULLSCREEN);
            return 1;
        }
        if (ks == XK_F3) {
            if (w->search_visible)
                win_search_step(w, shift);
            else
                win_do_action(w, A_FIND);
            return 1;
        }
        if (ks == XK_Escape && w->search_visible) {
            win_search_hide(w);
            return 1;
        }
    }
    if (alt && !ctrl && !shift && ks == XK_Page_Up) {
        win_do_action(w, A_PROMPT_PREV);
        return 1;
    }
    if (alt && !ctrl && !shift && ks == XK_Page_Down) {
        win_do_action(w, A_PROMPT_NEXT);
        return 1;
    }
    if (alt && !ctrl && !shift && ks >= XK_1 && ks <= XK_9) {
        win_select_tab(w, (int)(ks - XK_1));
        return 1;
    }
    return 0;
}

static void
search_key(Win *w, KeySym ks, const char *buf, int ulen, int shift, int ctrl, int alt)
{
    if (ks == XK_Escape) {
        win_search_hide(w);
        return;
    }
    if (ks == XK_Return || ks == XK_KP_Enter || ks == XK_F3) {
        win_search_step(w, shift);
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
            while (w->search_cur > 0 && ((unsigned char)w->search_text[w->search_cur] & 0xC0) == 0x80)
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
        win_search_changed(w);
    }
    w->dirty = 1;
}

static void
collect_tab_terms(Pane *p, Terminal **arr, int *n, int max)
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
win_handle_key(Win *w, XKeyEvent *ev)
{
    char buf[64];
    KeySym ks = NoSymbol;
    int ulen = 0;
    buf[0] = '\0';
    if (w->ic != NULL) {
        Status st;
        ulen = Xutf8LookupString(w->ic, ev, buf, (int)sizeof(buf) - 1, &ks, &st);
        if (st != XLookupChars && st != XLookupBoth)
            ulen = 0;
    } else {
        char b[16];
        int n = XLookupString(ev, b, (int)sizeof(b) - 1, &ks, NULL);
        if (n == 1 && (unsigned char)b[0] >= 0x80) {
            /* XLookupString ger Latin-1; gör om till UTF-8. */
            unsigned char c = (unsigned char)b[0];
            buf[0] = (char)(0xC0 | (c >> 6));
            buf[1] = (char)(0x80 | (c & 0x3F));
            ulen = 2;
        } else if (n > 0) {
            memcpy(buf, b, (size_t)n);
            ulen = n;
        }
        if (ulen == 0) {
            /* Tecken utanför Latin-1 kommer som keysym; gör om till UTF-8. */
            uint32_t cp = 0;
            if (ks >= 0x20 && ks <= 0x7E)
                cp = (uint32_t)ks;
            else if (ks >= 0xA0 && ks <= 0xFF)
                cp = (uint32_t)ks;
            else if (ks >= 0x01000100 && ks <= 0x0110FFFF)
                cp = (uint32_t)(ks & 0x00FFFFFF);
            if (cp != 0)
                ulen = lt_utf8_encode(cp, buf);
        }
    }
    if (ulen < 0)
        ulen = 0;
    buf[ulen] = '\0';
    int shift = (ev->state & ShiftMask) != 0;
    int ctrl = (ev->state & ControlMask) != 0;
    int alt = (ev->state & Mod1Mask) != 0;
    int mod5 = (ev->state & Mod5Mask) != 0;
    if (mod5 && !ctrl)
        alt = 0;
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
    if (w->hint_mode) {
        hint_key(w, ks, buf, ulen, ctrl, alt);
        return;
    }
    if (w->search_visible && w->search_focus) {
        search_key(w, ks, buf, ulen, shift, ctrl, alt);
        return;
    }
    if (win_shortcut(w, ks, shift, ctrl, alt))
        return;
    if (w->active != NULL) {
        Term *T = &w->active->term;
        unsigned mods = mods_of(ev->state);
        const char *u8 = ulen > 0 ? buf : NULL;
        if (w->sync_input && w->active_tab != NULL) {
            Terminal *arr[64];
            int n = 0;
            collect_tab_terms(w->active_tab->root, arr, &n, 64);
            for (int i = 0; i < n; i++) {
                Terminal *t2 = arr[i];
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
    }
}

/* ------------------------------------------------------------------------- */
/* Mus                                                                       */
/* ------------------------------------------------------------------------- */

static Terminal *
pane_at(Pane *p, int x, int y)
{
    if (p == NULL)
        return NULL;
    if (p->split) {
        Terminal *t = pane_at(p->a, x, y);
        return t != NULL ? t : pane_at(p->b, x, y);
    }
    if (x >= p->x && x < p->x + p->w && y >= p->y && y < p->y + p->h)
        return p->term;
    return NULL;
}

static Pane *
divider_at(Pane *p, int x, int y)
{
    if (p == NULL || !p->split)
        return NULL;
    Pane *r = divider_at(p->a, x, y);
    if (r != NULL)
        return r;
    r = divider_at(p->b, x, y);
    if (r != NULL)
        return r;
    if (p->dir == 0) {
        int dx = p->a->x + p->a->w;
        if (x >= dx && x < dx + DIV_W && y >= p->y && y < p->y + p->h)
            return p;
    } else {
        int dy = p->a->y + p->a->h;
        if (y >= dy && y < dy + DIV_W && x >= p->x && x < p->x + p->w)
            return p;
    }
    return NULL;
}

static void
cell_at(Win *w, Pane *p, int x, int y, int *col, int *row)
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
wheel_at(Win *w, int x, int y, int dir)
{
    if (w->active_tab == NULL)
        return;
    Terminal *t = pane_at(w->active_tab->root, x, y);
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
header_click(Win *w, XButtonEvent *e)
{
    int x = e->x, y = e->y;
    int fx, fy, fw, fh;
    hdr_find_rect(w, &fx, &fy, &fw, &fh);
    if (hit_rect(x, y, fx, fy, fw, fh)) {
        win_do_action(w, A_FIND);
        return;
    }
    int mx, my, mw, mh;
    hdr_menu_rect(w, &mx, &my, &mw, &mh);
    if (hit_rect(x, y, mx, my, mw, mh)) {
        if (w->popup)
            win_menu_close(w);
        else
            win_menu_open(w, 0, 0, 0);
        return;
    }
    /* Vänster: ny flik och menypil */
    if (e->button == 1 && hit_rect(x, y, 6, (HDR_H - 28) / 2, 28, 28)) {
        win_do_action(w, A_NEW_TAB);
        return;
    }
    if (e->button == 1 && hit_rect(x, y, 34, (HDR_H - 28) / 2, 22, 28)) {
        if (w->popup)
            win_menu_close(w);
        else
            win_menu_open(w, 0, 0, 0);
        return;
    }
    /* Fönsterknappar: minimera, maximera, stäng */
    for (int i = 0; i < 3; i++) {
        int bx, by, bw, bh;
        hdr_winbtn_rect(w, i, &bx, &by, &bw, &bh);
        if (!hit_rect(x, y, bx, by, bw, bh))
            continue;
        if (e->button != 1)
            return;
        if (i == 0) {
            XIconifyWindow(w->app->dpy, w->xwin, w->app->screen);
            XFlush(w->app->dpy);
        } else if (i == 1) {
            win_toggle_maximize(w);
        } else {
            win_close(w);
        }
        return;
    }
    Tab *tabs[32];
    int xs[32], ws[32], cxs[32], plus_x;
    int n = header_tabs_layout(w, tabs, xs, ws, cxs, &plus_x);
    for (int i = 0; i < n; i++) {
        if (ws[i] <= 0 || !hit_rect(x, y, xs[i], 5, ws[i], HDR_H - 11))
            continue;
        if (e->button == 2) {
            win_close_tab(w, tabs[i]);
            return;
        }
        if (e->button != 1)
            return;
        if (hit_rect(x, y, cxs[i], 6, 18, 20)) {
            win_close_tab(w, tabs[i]);
            return;
        }
        win_make_active(w, tabs[i]->active);
        return;
    }
}

static int
search_click(Win *w, XButtonEvent *e)
{
    if (e->y < HDR_H || e->y >= HDR_H + SEARCH_H)
        return 0;
    if (e->button != 1)
        return 1;
    SearchLayout r;
    search_layout(w, &r);
    int x = e->x, y = e->y;
    if (hit_rect(x, y, r.bx_close, r.by, 22, 22)) {
        win_search_hide(w);
        return 1;
    }
    if (hit_rect(x, y, r.bx_next, r.by, 22, 22)) {
        win_search_step(w, 0);
        return 1;
    }
    if (hit_rect(x, y, r.bx_prev, r.by, 22, 22)) {
        win_search_step(w, 1);
        return 1;
    }
    if (hit_rect(x, y, r.bx_regex, r.by, 26, 22)) {
        w->search_regex = !w->search_regex;
        win_search_changed(w);
        return 1;
    }
    if (hit_rect(x, y, r.bx_case, r.by, 26, 22)) {
        w->search_case = !w->search_case;
        win_search_changed(w);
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
scroll_press(Win *w, Terminal *t, int y)
{
    Term *T = &t->term;
    Pane *p = t->pane;
    int hist = term_hist_lines(T);
    if (hist <= 0)
        return;
    int th, maxpos, ty;
    win_scroll_geom(p, T, &th, &maxpos, &ty);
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
scroll_drag(Win *w, Terminal *t, int y)
{
    Term *T = &t->term;
    Pane *p = t->pane;
    int hist = term_hist_lines(T);
    if (hist <= 0)
        return;
    int th, maxpos, ty;
    win_scroll_geom(p, T, &th, &maxpos, &ty);
    int top = (y - p->y - w->drag_off) * hist / maxpos;
    if (top < 0)
        top = 0;
    if (top > hist)
        top = hist;
    term_scroll_to(T, hist - top);
    w->dirty = 1;
}

void
win_handle_button_press(Win *w, XButtonEvent *ev)
{
    int x = ev->x, y = ev->y;
    int button = ev->button;
    if (w->overlay != OV_NONE) {
        overlay_click(w, ev);
        return;
    }
    if (w->popup) {
        menu_click(w, ev);
        return;
    }
    if (w->hint_mode) {
        win_hint_stop(w);
        return;
    }
    if (button == 4 || button == 5) {
        int top = HDR_H + (w->search_visible ? SEARCH_H : 0);
        if (y >= top)
            wheel_at(w, x, y, button == 4 ? -1 : 1);
        return;
    }
    if (w->search_visible && search_click(w, ev))
        return;
    if (y < HDR_H) {
        header_click(w, ev);
        return;
    }
    if (w->active_tab == NULL || button > 3)
        return;
    Pane *div = divider_at(w->active_tab->root, x, y);
    if (div != NULL && button == 1) {
        w->drag = DRAG_DIVIDER;
        w->drag_pane = div;
        w->dirty = 1;
        return;
    }
    Terminal *t = pane_at(w->active_tab->root, x, y);
    if (t == NULL)
        return;
    win_make_active(w, t);
    w->search_focus = 0;
    Pane *p = t->pane;
    Term *T = &t->term;
    unsigned mods = mods_of(ev->state);

    if (x >= p->x + p->w - SB_W) {
        if (button == 1)
            scroll_press(w, t, y);
        return;
    }
    int col, row;
    cell_at(w, p, x, y, &col, &row);
    long logical = term_top_line(T) + row;

    /* Ctrl+klick öppnar en länk i webbläsaren eller standardprogrammet. */
    if (button == 1 && (ev->state & ControlMask) && w->app->config.hyperlinks) {
        char uri[1024];
        if (link_at_cell(T, logical, col, uri, sizeof(uri))) {
            open_uri(w, uri);
            return;
        }
    }
    if (term_mouse_active(T) && !(ev->state & ShiftMask)) {
        if (button >= 1 && button <= 3) {
            term_mouse(T, button, 1, col, row, mods);
            term_flush(T);
            w->mouse_term_btn = button;
        }
        w->dirty = 1;
        return;
    }
    if (button == 1) {
        if (ev->time - w->click_time < 400 && abs(x - w->click_x) < 4 &&
            abs(y - w->click_y) < 4) {
            w->click_count++;
        } else {
            w->click_count = 1;
        }
        w->click_time = ev->time;
        w->click_x = x;
        w->click_y = y;
        int mode = w->click_count == 1 ? 0 : (w->click_count == 2 ? 1 : 2);
        if (w->click_count > 3) {
            w->click_count = 1;
            mode = 0;
        }
        term_sel_start(T, logical, col, mode);
        w->drag = DRAG_SELECT;
        w->drag_term = t;
        w->dirty = 1;
    } else if (button == 2) {
        paste_sel(w, XA_PRIMARY);
    } else if (button == 3) {
        win_menu_open(w, x, y, 1);
    }
}

void
win_handle_button_release(Win *w, XButtonEvent *ev)
{
    if (ev->button == 4 || ev->button == 5)
        return;
    if (w->drag == DRAG_SELECT && w->drag_term != NULL) {
        Terminal *t = w->drag_term;
        if (!t->term.closing)
            sel_commit(w, t);
    }
    if (w->mouse_term_btn != 0 && w->active != NULL && !w->active->term.closing) {
        Terminal *t = w->active;
        Pane *p = t->pane;
        int col, row;
        cell_at(w, p, ev->x, ev->y, &col, &row);
        term_mouse(&t->term, w->mouse_term_btn, 0, col, row, mods_of(ev->state));
        term_flush(&t->term);
        w->mouse_term_btn = 0;
    }
    w->drag = DRAG_NONE;
    w->drag_term = NULL;
    w->drag_pane = NULL;
    w->dirty = 1;
}

void
win_handle_motion(Win *w, XMotionEvent *ev)
{
    int x = ev->x, y = ev->y;
    if (w->popup) {
        int h = hit_rect(x, y, w->menu_x, w->menu_y, w->menu_w, w->menu_h) ? menu_item_at(w, y) : -1;
        if (h != w->menu_hover && (h < 0 || !w->menu[h].sep)) {
            w->menu_hover = h;
            w->dirty = 1;
        }
        return;
    }
    if (w->drag == DRAG_SELECT && w->drag_term != NULL) {
        Terminal *t = w->drag_term;
        if (t->term.closing)
            return;
        Pane *p = t->pane;
        int col, row;
        cell_at(w, p, x, y, &col, &row);
        term_sel_update(&t->term, term_top_line(&t->term) + row, col);
        w->dirty = 1;
        return;
    }
    if (w->drag == DRAG_DIVIDER && w->drag_pane != NULL) {
        Pane *p = w->drag_pane;
        double r;
        if (p->dir == 0) {
            int avail = p->w - DIV_W;
            r = avail > 0 ? (double)(x - p->x) / (double)avail : 0.5;
        } else {
            int avail = p->h - DIV_W;
            r = avail > 0 ? (double)(y - p->y) / (double)avail : 0.5;
        }
        if (r < 0.05)
            r = 0.05;
        if (r > 0.95)
            r = 0.95;
        p->ratio = r;
        win_layout(w);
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
            Pane *p = w->active->pane;
            int col, row;
            cell_at(w, p, x, y, &col, &row);
            term_mouse_motion(T, w->mouse_term_btn, col, row, mods_of(ev->state));
            term_flush(T);
            w->dirty = 1;
        }
    }
}

/* ------------------------------------------------------------------------- */
/* Terminaldata, fönsterhändelser och händelseloop                           */
/* ------------------------------------------------------------------------- */

/* Verkställer en OSC 52-förfrågan om inställningen tillåter det. */
static void
term_take_clip(App *app, Terminal *t)
{
    Term *T = &t->term;
    if (T->clip_req == NULL)
        return;
    if (app->config.allow_osc52 && T->clip_req_len > 0 && t->win != NULL) {
        if (T->clip_req_sel == 1) {
            set_sel_text(app, t->win->xwin, XA_PRIMARY, &app->prim_text, &app->prim_len,
                         T->clip_req, T->clip_req_len);
        } else {
            set_sel_text(app, t->win->xwin, app->clipboard, &app->clip_text, &app->clip_len,
                         T->clip_req, T->clip_req_len);
        }
    }
    free(T->clip_req);
    T->clip_req = NULL;
    T->clip_req_len = 0;
    T->clip_req_sel = 0;
}

static int
pty_read(App *app, Terminal *t)
{
    char buf[16384];
    int rounds = 0;
    for (;;) {
        ssize_t n = read(t->term.fd, buf, sizeof(buf));
        if (n > 0) {
            term_feed(&t->term, buf, (size_t)n);
            term_take_clip(app, t);
            Win *w = t->win;
            if (!(w->active == t && w->focused) && t->tab != NULL) {
                if (t->term.bell)
                    t->tab->activity = 2;
                else if (t->tab->activity == 0)
                    t->tab->activity = 1;
            }
            if (t->term.bell) {
                if (app->config.audible_bell)
                    XBell(app->dpy, 0);
                t->term.bell = 0;
            }
            if (t->term.title_dirty) {
                t->term.title_dirty = 0;
                if (w->active == t)
                    win_update_title(w);
            }
            if (app->config.scroll_on_output && t->term.view_off > 0)
                t->term.view_off = 0;
            w->dirty = 1;
            if (++rounds >= 64)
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
    terminal_close(t);
    return 1;
}

static void
handle_event(App *app, XEvent *ev)
{
    Win *w = NULL;
    switch (ev->type) {
    case Expose:
        w = ui_find_win(app, ev->xexpose.window);
        if (w != NULL && ev->xexpose.count == 0) {
            if (w->dirty)
                win_paint(w);
            else {
                XCopyArea(app->dpy, w->back, w->xwin, w->gc, 0, 0, (unsigned)w->width,
                          (unsigned)w->height, 0, 0);
                XFlush(app->dpy);
            }
        }
        break;
    case ConfigureNotify:
        w = ui_find_win(app, ev->xconfigure.window);
        if (w != NULL) {
            int nw = ev->xconfigure.width;
            int nh = ev->xconfigure.height;
            if (nw != w->width || nh != w->height) {
                win_resize_back(w, nw, nh);
                win_layout(w);
                w->dirty = 1;
            }
        }
        break;
    case FocusIn:
        w = ui_find_win(app, ev->xfocus.window);
        if (w != NULL) {
            w->focused = 1;
            if (w->ic != NULL)
                XSetICFocus(w->ic);
            if (w->active_tab != NULL)
                w->active_tab->activity = 0;
            w->blink_on = 1;
            w->dirty = 1;
            if (w->active != NULL && w->active->term.focus_report) {
                term_write_str(&w->active->term, "\x1b[I");
                term_flush(&w->active->term);
            }
        }
        break;
    case FocusOut:
        w = ui_find_win(app, ev->xfocus.window);
        if (w != NULL) {
            w->focused = 0;
            if (w->ic != NULL)
                XUnsetICFocus(w->ic);
            if (w->active != NULL && w->active->term.focus_report) {
                term_write_str(&w->active->term, "\x1b[O");
                term_flush(&w->active->term);
            }
        }
        break;
    case KeyPress:
        w = ui_find_win(app, ev->xkey.window);
        if (w != NULL)
            win_handle_key(w, &ev->xkey);
        break;
    case ButtonPress:
        w = ui_find_win(app, ev->xbutton.window);
        if (w != NULL)
            win_handle_button_press(w, &ev->xbutton);
        break;
    case ButtonRelease:
        w = ui_find_win(app, ev->xbutton.window);
        if (w != NULL)
            win_handle_button_release(w, &ev->xbutton);
        break;
    case MotionNotify:
        w = ui_find_win(app, ev->xmotion.window);
        if (w != NULL)
            win_handle_motion(w, &ev->xmotion);
        break;
    case ClientMessage:
        w = ui_find_win(app, ev->xclient.window);
        if (w != NULL && ev->xclient.message_type == app->wm_protocols &&
            ev->xclient.data.l[0] == (long)app->wm_delete)
            win_close(w);
        break;
    case MappingNotify:
        XRefreshKeyboardMapping(&ev->xmapping);
        break;
    case SelectionRequest:
        handle_sel_request(app, &ev->xselectionrequest);
        break;
    case SelectionNotify:
        handle_sel_notify(app, &ev->xselection);
        break;
    case SelectionClear:
        break;
    default:
        break;
    }
}

static void
accept_client(App *app)
{
    int c = accept(app->listen_fd, NULL, NULL);
    if (c < 0)
        return;
    int fl = fcntl(c, F_GETFL, 0);
    if (fl >= 0)
        fcntl(c, F_SETFL, fl | O_NONBLOCK);
    char data[8192];
    size_t len = 0;
    for (int tries = 0; tries < 100 && len < sizeof(data) - 1; tries++) {
        ssize_t n = read(c, data + len, sizeof(data) - 1 - len);
        if (n > 0) {
            len += (size_t)n;
            continue;
        }
        if (n == 0)
            break;
        if (errno == EINTR)
            continue;
        if (errno == EAGAIN || errno == EWOULDBLOCK) {
            struct pollfd pfd;
            pfd.fd = c;
            pfd.events = POLLIN;
            pfd.revents = 0;
            if (poll(&pfd, 1, 100) <= 0)
                break;
            continue;
        }
        break;
    }
    close(c);
    if (len == 0)
        return;
    data[len] = '\0';
    size_t pos = 0;
    const char *cwd = data;
    pos = strlen(cwd) + 1;
    if (pos > len)
        return;
    if (strcmp(cwd, LIGHTTERM_TOGGLE_MSG) == 0) {
        toggle_window(app);
        return;
    }
    char *argv[64];
    int argc = 0;
    while (pos < len && data[pos] != '\0' && argc < 63) {
        argv[argc++] = data + pos;
        pos += strlen(data + pos) + 1;
    }
    argv[argc] = NULL;
    ui_window_new(app, cwd[0] != '\0' ? cwd : NULL, argc > 0 ? argv : NULL);
}

/* Asynkrona X-fel (t.ex. ett fönster som redan stängts) ska inte avsluta programmet. */
static int
x_error_ignore(Display *dpy, XErrorEvent *ev)
{
    (void)dpy;
    (void)ev;
    return 0;
}

int
ui_init(App *app)
{
    app->dpy = XOpenDisplay(NULL);
    if (app->dpy == NULL)
        return -1;
    XSetErrorHandler(x_error_ignore);
    app->screen = DefaultScreen(app->dpy);
    app->root = RootWindow(app->dpy, app->screen);
    app->visual = DefaultVisual(app->dpy, app->screen);
    app->depth = DefaultDepth(app->dpy, app->screen);
    app->cmap = DefaultColormap(app->dpy, app->screen);
    app->utf8_string = XInternAtom(app->dpy, "UTF8_STRING", False);
    app->clipboard = XInternAtom(app->dpy, "CLIPBOARD", False);
    app->targets = XInternAtom(app->dpy, "TARGETS", False);
    app->text_atom = XInternAtom(app->dpy, "TEXT", False);
    app->wm_protocols = XInternAtom(app->dpy, "WM_PROTOCOLS", False);
    app->wm_delete = XInternAtom(app->dpy, "WM_DELETE_WINDOW", False);
    app->net_wm_name = XInternAtom(app->dpy, "_NET_WM_NAME", False);
    app->net_wm_pid = XInternAtom(app->dpy, "_NET_WM_PID", False);
    app->net_wm_state = XInternAtom(app->dpy, "_NET_WM_STATE", False);
    app->net_wm_state_fs = XInternAtom(app->dpy, "_NET_WM_STATE_FULLSCREEN", False);
    app->paste_prop = XInternAtom(app->dpy, "LIGHTTERM_PASTE", False);
    app->theme = theme_get(app->config.theme);
    app->listen_fd = -1;
    app->im = XOpenIM(app->dpy, NULL, NULL, NULL);

    if (pipe(app->sig_pipe) == 0) {
        for (int i = 0; i < 2; i++) {
            int f = fcntl(app->sig_pipe[i], F_GETFL, 0);
            if (f >= 0)
                fcntl(app->sig_pipe[i], F_SETFL, f | O_NONBLOCK);
            fcntl(app->sig_pipe[i], F_SETFD, FD_CLOEXEC);
        }
        g_sig_wr = app->sig_pipe[1];
        struct sigaction sa;
        memset(&sa, 0, sizeof(sa));
        sa.sa_handler = on_sigchld;
        sa.sa_flags = SA_RESTART | SA_NOCLDSTOP;
        sigaction(SIGCHLD, &sa, NULL);
    }
    signal(SIGPIPE, SIG_IGN);
    return 0;
}

void
ui_set_listen_fd(App *app, int fd, const char *path)
{
    app->listen_fd = fd;
    snprintf(app->sock_path, sizeof(app->sock_path), "%s", path != NULL ? path : "");
}

void
ui_run(App *app)
{
    app->running = 1;
    int blink = 1;
    struct timespec last_busy;
    clock_gettime(CLOCK_MONOTONIC, &last_busy);
    struct timespec sess_due;
    sess_due.tv_sec = 0;
    sess_due.tv_nsec = 0;
    int sess_pending = 0;
    while (app->running) {
        while (XPending(app->dpy) > 0) {
            XEvent ev;
            XNextEvent(app->dpy, &ev);
            if (XFilterEvent(&ev, None))
                continue;
            handle_event(app, &ev);
            if (!app->running)
                break;
        }
        if (!app->running)
            break;

        Terminal *tarr[256];
        int tn = 0;
        ui_collect_terms(app, tarr, &tn, 256);
        for (int i = 0; i < tn; i++) {
            if (term_has_output(&tarr[i]->term)) {
                term_flush(&tarr[i]->term);
                clock_gettime(CLOCK_MONOTONIC, &last_busy);
            }
        }
        for (Win *w = app->windows; w != NULL; w = w->next) {
            if (w->dirty)
                win_paint(w);
        }
        if (app->session_dirty) {
            struct timespec now;
            clock_gettime(CLOCK_MONOTONIC, &now);
            if (!sess_pending) {
                sess_due = now;
                sess_pending = 1;
            }
            long ms = (now.tv_sec - sess_due.tv_sec) * 1000 +
                      (now.tv_nsec - sess_due.tv_nsec) / 1000000;
            if (ms >= 300) {
                session_save(app);
                sess_pending = 0;
            }
        } else {
            sess_pending = 0;
        }

        struct pollfd pfds[264];
        int tindex[256];
        pfds[0].fd = ConnectionNumber(app->dpy);
        pfds[0].events = POLLIN;
        pfds[0].revents = 0;
        pfds[1].fd = app->sig_pipe[0];
        pfds[1].events = POLLIN;
        pfds[1].revents = 0;
        pfds[2].fd = app->listen_fd;
        pfds[2].events = POLLIN;
        pfds[2].revents = 0;
        int pn = 3;
        for (int i = 0; i < tn; i++) {
            Terminal *t = tarr[i];
            if (t->term.fd < 0) {
                tindex[i] = -1;
                continue;
            }
            tindex[i] = pn;
            pfds[pn].fd = t->term.fd;
            pfds[pn].events = POLLIN | (term_has_output(&t->term) ? POLLOUT : 0);
            pfds[pn].revents = 0;
            pn++;
        }
        int timeout = app->config.cursor_blink ? 500 : -1;
        int wantcompact = 0;
        for (int i = 0; i < tn; i++) {
            if (term_compact_wants(&tarr[i]->term)) {
                wantcompact = 1;
                break;
            }
        }
        if (wantcompact && (timeout < 0 || timeout > 200))
            timeout = 200;
        int r = poll(pfds, (nfds_t)pn, timeout);
        if (r < 0) {
            if (errno == EINTR)
                continue;
            break;
        }
        if (r == 0) {
            blink = !blink;
            for (Win *w = app->windows; w != NULL; w = w->next) {
                if (w->active != NULL) {
                    w->blink_on = blink;
                    w->dirty = 1;
                }
            }
            /* Fönstret är stilla: komprimera scrollbacken en bit. */
            struct timespec now;
            clock_gettime(CLOCK_MONOTONIC, &now);
            long idle_ms = (now.tv_sec - last_busy.tv_sec) * 1000 +
                           (now.tv_nsec - last_busy.tv_nsec) / 1000000;
            if (idle_ms >= 700) {
                int did = 0;
                for (int i = 0; i < tn; i++)
                    did += term_compact(&tarr[i]->term, 512);
                (void)did;
#ifdef __GLIBC__
                malloc_trim(0);
#endif
            }
            continue;
        }
        if (pfds[1].revents & POLLIN) {
            char b[64];
            while (read(app->sig_pipe[0], b, sizeof(b)) > 0) {
            }
            while (waitpid(-1, NULL, WNOHANG) > 0) {
            }
        }
        if (app->listen_fd >= 0 && (pfds[2].revents & POLLIN))
            accept_client(app);
        int closed = 0;
        for (int i = 0; i < tn; i++) {
            int idx = tindex[i];
            if (idx < 0)
                continue;
            short re = pfds[idx].revents;
            if (re == 0)
                continue;
            Terminal *t = tarr[i];
            if (t->term.closing)
                continue;
            if (re & POLLOUT)
                term_flush(&t->term);
            if (re & (POLLIN | POLLHUP | POLLERR)) {
                clock_gettime(CLOCK_MONOTONIC, &last_busy);
                if (pty_read(app, t)) {
                    closed = 1;
                    break;
                }
            }
        }
        (void)closed;
    }
    if (app->listen_fd >= 0) {
        close(app->listen_fd);
        app->listen_fd = -1;
        if (app->sock_path[0] != '\0')
            unlink(app->sock_path);
    }
}
