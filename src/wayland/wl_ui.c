/* LightTerm – Wayland-versionens gränssnitt: fönster, flikar, paneler, ritning.
 * SPDX-License-Identifier: MIT
 */
#include "wl.h"

#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/wait.h>

int
wl_is_directory(const char *path)
{
    if (path == NULL || path[0] == '\0')
        return 0;
    struct stat st;
    return stat(path, &st) == 0 && S_ISDIR(st.st_mode);
}

/* ------------------------------------------------------------------------- */
/* Teman, teckensnitt och etiketter                                          */
/* ------------------------------------------------------------------------- */

static const char *const wl_font_families[] = {
    "DejaVu Sans Mono", "Liberation Mono", "Noto Sans Mono", "Ubuntu Mono",
    "Fira Code", "JetBrains Mono", "Source Code Pro", "Hack", "FreeMono",
    "Courier New",
};

int
wl_font_family_count(void)
{
    return (int)(sizeof(wl_font_families) / sizeof(wl_font_families[0]));
}

const char *
wl_font_family_at(int idx)
{
    if (idx < 0 || idx >= wl_font_family_count())
        return "";
    return wl_font_families[idx];
}

const char *
wl_theme_label_at(int idx)
{
    const Theme *t = theme_at(idx);
    return t != NULL ? TR(t->label) : "";
}

static const char *const wl_cursor_ids[3] = {"block", "ibeam", "underline"};
static const char *const wl_cursor_labels[3] = {"Block", "I-balk", "Understrykning"};

int
wl_cursor_shape_index(const char *shape)
{
    for (int i = 0; i < 3; i++) {
        if (shape != NULL && strcmp(shape, wl_cursor_ids[i]) == 0)
            return i;
    }
    return 0;
}

const char *
wl_cursor_shape_label(int idx)
{
    if (idx < 0 || idx >= 3)
        idx = 0;
    return TR(wl_cursor_labels[idx]);
}

static const char *const wl_language_ids[3] = {"auto", "en", "sv"};
static const char *const wl_language_labels[3] = {"Automatisk", "English", "Svenska"};

int
wl_language_index(const char *id)
{
    if (id != NULL) {
        if (strcmp(id, "sv") == 0)
            return 2;
        if (strcmp(id, "en") == 0)
            return 1;
    }
    return 0;
}

const char *
wl_language_id(int idx)
{
    if (idx < 0 || idx >= 3)
        return "auto";
    return wl_language_ids[idx];
}

const char *
wl_language_label(int idx)
{
    if (idx < 0 || idx >= 3)
        idx = 0;
    return TR(wl_language_labels[idx]);
}

static void
pal_make(const Theme *th, Pal *P)
{
    memset(P, 0, sizeof(*P));
    for (int i = 0; i < 16; i++)
        P->pal[i] = color_parse_hex(th->palette[i], 0xCCCCCC);
    P->dark = th->dark;
    P->bg = color_parse_hex(th->bg, 0x000000);
    P->fg = color_parse_hex(th->fg, 0xFFFFFF);
    P->cursor = color_parse_hex(th->cursor, 0xFFFFFF);
    P->sel_bg = color_parse_hex(th->selection_bg, 0x444444);
    P->sel_fg = color_parse_hex(th->selection_fg, 0xFFFFFF);
    P->hdr = P->bg;
    P->hdr_active = wl_rgb_mix(P->bg, P->fg, 0.12);
    P->panel = wl_rgb_mix(P->bg, P->fg, 0.09);
    P->btn = wl_rgb_mix(P->bg, P->fg, 0.13);
    P->btn_hover = wl_rgb_mix(P->bg, P->fg, 0.22);
    P->entry = wl_rgb_mix(P->bg, P->fg, 0.16);
    P->border = wl_rgb_mix(P->bg, P->fg, 0.28);
    P->dim = wl_rgb_mix(P->bg, P->fg, 0.55);
    P->accent = P->pal[4];
    {
        int lum = (((P->accent >> 16) & 255) * 299 + ((P->accent >> 8) & 255) * 587 +
                   (P->accent & 255) * 114) / 1000;
        P->accent_fg = lum > 150 ? (P->dark ? P->bg : 0x101418) : 0xFFFFFF;
    }
    P->err = P->pal[1];
    P->hl_bg = P->pal[3];
    P->hl_fg = P->bg;
}

/* ------------------------------------------------------------------------- */
/* Teckensnitt per fönster                                                   */
/* ------------------------------------------------------------------------- */

static void
wl_load_fonts(WlWin *w, int terminal_only)
{
    WlApp *app = w->app;
    double sz = w->zoom > 0 ? w->zoom : app->config.font_size;
    wl_font_free(&w->font);
    wl_font_load(app, &w->font, app->config.font_family, (int)(sz + 0.5));
    w->cw = w->font.cw;
    w->ch = w->font.ch;
    w->asc = w->font.asc;
    if (!terminal_only) {
        wl_font_free(&w->uifont);
        double us = app->config.ui_scale > 0 ? app->config.ui_scale : 1.0;
        int ufs = (int)(13.0 * us + 0.5);
        if (ufs < 6) ufs = 6;
        if (ufs > 96) ufs = 96;
        wl_font_load(app, &w->uifont, "Sans", ufs);
    }
}

/* ------------------------------------------------------------------------- */
/* Layouter                                                                  */
/* ------------------------------------------------------------------------- */

void
wl_hdr_find_rect(WlWin *w, int *x, int *y, int *ww, int *hh)
{
    *ww = 24;
    *hh = 24;
    *x = w->width - 146;
    *y = (W_HDR_H - 24) / 2;
}

void
wl_hdr_menu_rect(WlWin *w, int *x, int *y, int *ww, int *hh)
{
    *ww = 24;
    *hh = 24;
    *x = w->width - 118;
    *y = (W_HDR_H - 24) / 2;
}

void
wl_hdr_winbtn_rect(WlWin *w, int which, int *x, int *y, int *ww, int *hh)
{
    int cx = w->width - 78 + which * 28;
    int cy = W_HDR_H / 2;
    *x = cx - 10;
    *y = cy - 10;
    *ww = 20;
    *hh = 20;
}

int
wl_header_tabs_layout(WlWin *w, WlTab **tabs, int *xs, int *ws, int *cxs, int *plus_x)
{
    int fx, fy, fw, fh;
    wl_hdr_find_rect(w, &fx, &fy, &fw, &fh);
    int x0 = 56;
    int avail = fx - 8 - x0;
    if (avail < 60)
        avail = 60;
    WlTab *all[32];
    int n = 0;
    for (WlTab *t = w->tabs; t != NULL && n < 32; t = t->next)
        all[n++] = t;
    *plus_x = 10;
    if (n <= 1) {
        for (int i = 0; i < n; i++) {
            tabs[i] = all[i];
            xs[i] = 0;
            ws[i] = 0;
            cxs[i] = 0;
        }
        w->tab_scroll = 0;
        w->tab_scroll_manual = 0;
        return n;
    }
    int want[32], widths[32];
    int active = 0;
    for (int i = 0; i < n; i++) {
        char title[160];
        wl_tab_title_of(all[i], title, sizeof(title));
        int tw = wl_text_w(w, &w->uifont, 0, title, -1);
        int wi = tw + 36;
        if (wi < 76)
            wi = 76;
        if (wi > 180)
            wi = 180;
        want[i] = wi;
        if (all[i] == w->active_tab)
            active = i;
    }
    int first = w->tab_scroll;
    int vis = lt_tab_layout(want, n, avail, w->tab_scroll_manual ? -1 : active, &first, widths);
    w->tab_scroll = first;
    int x = x0;
    int cnt = 0;
    for (int i = 0; i < vis; i++) {
        int idx = first + i;
        tabs[cnt] = all[idx];
        xs[cnt] = x;
        ws[cnt] = widths[idx];
        cxs[cnt] = x + widths[idx] - 20;
        x += widths[idx] + 2;
        cnt++;
    }
    return cnt;
}

void
wl_search_layout(WlWin *w, WlSearchLayout *r)
{
    int y = W_HDR_H;
    int right = w->width - 6;
    r->bs = 22;
    r->by = y + (W_SEARCH_H - 22) / 2;
    r->bx_close = right - 22;
    right = r->bx_close - 2;
    r->bx_next = right - 22;
    right = r->bx_next - 2;
    r->bx_prev = right - 22;
    right = r->bx_prev - 2;
    r->bx_regex = right - 26;
    right = r->bx_regex - 2;
    r->bx_case = right - 26;
    right = r->bx_case - 4;
    int sw = 0;
    if (w->search_status[0] != '\0') {
        sw = wl_text_w(w, &w->uifont, 0, w->search_status, -1) + 8;
        if (sw > 210)
            sw = 210;
    }
    r->sw = sw;
    r->sx = right - sw;
    int ex = 6;
    int ew = right - sw - 4 - ex;
    if (ew < 40)
        ew = 40;
    r->ex = ex;
    r->ey = y + 4;
    r->ew = ew;
    r->eh = 22;
}

void
wl_prefs_layout(WlWin *w, WlPrefsLayout *L)
{
    int pw = 600, ph = 700;
    int px = (w->width - pw) / 2;
    if (px < 0)
        px = 0;
    int py = (w->height - ph) / 2;
    if (py < 4)
        py = 4;
    L->px = px;
    L->py = py;
    L->pw = pw;
    L->ph = ph;
    int cx = px + 252;
    L->theme_x = cx; L->theme_y = py + 62; L->theme_w = 310; L->theme_h = 24;
    L->font_x = cx; L->font_y = py + 92; L->font_w = 212; L->font_h = 24;
    L->size_btn = 24;
    L->size_minus_x = cx + 220;
    L->size_y = py + 92;
    L->size_val_x = cx + 248;
    L->size_val_w = 36;
    L->size_plus_x = cx + 288;
    L->cur_x = cx; L->cur_y = py + 122; L->cur_w = 190; L->cur_h = 24;
    L->lang_x = cx; L->lang_y = py + 152; L->lang_w = 190; L->lang_h = 24;
    L->sw_x = cx;
    L->sw_w = 34;
    L->sw_h = 16;
    for (int i = 0; i < 2; i++)
        L->sw_y[i] = py + 184 + i * 21;
    for (int i = 2; i < 8; i++)
        L->sw_y[i] = py + 277 + (i - 2) * 21;
    for (int i = 8; i < 11; i++)
        L->sw_y[i] = py + 405 + (i - 8) * 21;
    L->sb_btn = 24;
    L->sb_y = py + 247;
    L->sb_minus_x = cx;
    L->sb_val_x = cx + 28;
    L->sb_val_w = 56;
    L->sb_plus_x = cx + 88;
    L->shell_x = cx; L->shell_y = py + 476; L->shell_w = 310; L->shell_h = 24;
    L->ed_x = cx; L->ed_y = py + 506; L->ed_w = 310; L->ed_h = 24;
    L->osc_minus_x = cx; L->osc_val_x = cx + 28; L->osc_val_w = 80;
    L->osc_plus_x = cx + 112; L->osc_y = py + 536;
    L->win_minus_x = cx; L->win_val_x = cx + 28; L->win_val_w = 60;
    L->win_plus_x = cx + 92; L->win_w_y = py + 566; L->win_h_y = py + 596;
    L->reset_x = px + 20; L->reset_y = py + ph - 42; L->reset_w = 150; L->reset_h = 26;
    L->filter_x = px + 20; L->filter_y = py + 78; L->filter_w = 208; L->filter_h = 24;
    L->preview_x = px + 20; L->preview_y = py + 114; L->preview_w = 208; L->preview_h = 92;
    L->ok_w = 80; L->ok_h = 26;
    L->ok_x = px + pw - 20 - 80;
    L->ok_y = py + ph - 42;
    L->cancel_w = 80; L->cancel_h = 26;
    L->cancel_x = L->ok_x - 8 - 80;
    L->cancel_y = L->ok_y;
}

void
wl_paste_layout(WlWin *w, WlPasteLayout *L)
{
    int pw = 460, ph = 176;
    int px = (w->width - pw) / 2;
    if (px < 0)
        px = 0;
    int py = (w->height - ph) / 2;
    if (py < 4)
        py = 4;
    L->px = px;
    L->py = py;
    L->pw = pw;
    L->ph = ph;
    L->bw = 80;
    L->bh = 26;
    L->ok_x = px + pw - 20 - L->bw;
    L->ok_y = py + ph - 40;
    L->cancel_x = L->ok_x - 8 - L->bw;
    L->cancel_y = L->ok_y;
}

int
wl_dropdown_geom(WlWin *w, const char **items, int *n, int *x, int *y, int *wide)
{
    if (w->prefs_dd < 0)
        return 0;
    WlPrefsLayout L;
    wl_prefs_layout(w, &L);
    int cx, cy, cw, ch;
    if (w->prefs_dd == 0) {
        cx = L.theme_x; cy = L.theme_y; cw = L.theme_w; ch = L.theme_h;
        *n = theme_filter_count(w->theme_filter);
        for (int i = 0; i < *n && i < 32; i++) {
            int ti = theme_filter_at(w->theme_filter, i);
            items[i] = ti >= 0 ? wl_theme_label_at(ti) : "";
        }
    } else if (w->prefs_dd == 1) {
        cx = L.font_x; cy = L.font_y; cw = L.font_w; ch = L.font_h;
        *n = wl_font_family_count();
        for (int i = 0; i < *n && i < 16; i++)
            items[i] = wl_font_family_at(i);
    } else if (w->prefs_dd == 2) {
        cx = L.cur_x; cy = L.cur_y; cw = L.cur_w; ch = L.cur_h;
        *n = 3;
        for (int i = 0; i < 3; i++)
            items[i] = wl_cursor_shape_label(i);
    } else {
        cx = L.lang_x; cy = L.lang_y; cw = L.lang_w; ch = L.lang_h;
        *n = 3;
        for (int i = 0; i < 3; i++)
            items[i] = wl_language_label(i);
    }
    if (*n > 32)
        *n = 32;
    int h = *n * 22;
    int y0 = cy + ch;
    if (y0 + h > w->height)
        y0 = cy - h;
    if (y0 < 0)
        y0 = 0;
    *x = cx;
    *y = y0;
    *wide = cw;
    return 1;
}

void
wl_scroll_geom(WlPane *p, Term *T, int *th, int *maxpos, int *ty)
{
    int hist = term_hist_lines(T);
    if (hist < 1)
        hist = 1;
    int track = p->h;
    int h = track * T->rows / (T->rows + hist);
    if (h < 24)
        h = 24;
    if (h > track)
        h = track;
    int mp = track - h;
    if (mp < 1)
        mp = 1;
    int top_line = hist - T->view_off;
    if (top_line < 0)
        top_line = 0;
    if (top_line > hist)
        top_line = hist;
    *th = h;
    *maxpos = mp;
    *ty = p->y + mp * top_line / hist;
}

/* ------------------------------------------------------------------------- */
/* Terminaler, flikar, paneler, fönster                                      */
/* ------------------------------------------------------------------------- */

static void
collect_panes(WlPane *p, WlPane **arr, int *n, int max)
{
    if (p == NULL)
        return;
    if (p->split) {
        collect_panes(p->a, arr, n, max);
        collect_panes(p->b, arr, n, max);
    } else if (*n < max) {
        arr[(*n)++] = p;
    }
}

static void
layout_pane(WlWin *w, WlPane *p, int x, int y, int ww, int hh)
{
    p->x = x;
    p->y = y;
    p->w = ww;
    p->h = hh;
    if (p->split) {
        if (p->dir == 0) {
            int avail = ww - W_DIV_W;
            if (avail < 2)
                avail = 2;
            int a = (int)(avail * p->ratio + 0.5);
            int minpart = avail / 8;
            if (minpart < 16)
                minpart = 16;
            if (minpart > avail / 2)
                minpart = avail / 2;
            if (a < minpart)
                a = minpart;
            if (a > avail - minpart)
                a = avail - minpart;
            if (a < 1)
                a = 1;
            p->ratio = (double)a / (double)avail;
            layout_pane(w, p->a, x, y, a, hh);
            layout_pane(w, p->b, x + a + W_DIV_W, y, avail - a, hh);
        } else {
            int avail = hh - W_DIV_W;
            if (avail < 2)
                avail = 2;
            int a = (int)(avail * p->ratio + 0.5);
            int minpart = avail / 8;
            if (minpart < 12)
                minpart = 12;
            if (minpart > avail / 2)
                minpart = avail / 2;
            if (a < minpart)
                a = minpart;
            if (a > avail - minpart)
                a = avail - minpart;
            if (a < 1)
                a = 1;
            p->ratio = (double)a / (double)avail;
            layout_pane(w, p->a, x, y, ww, a);
            layout_pane(w, p->b, x, y + a + W_DIV_W, ww, avail - a);
        }
        return;
    }
    WlTerm *t = p->term;
    if (t == NULL)
        return;
    int padx = w->app->config.padding;
    int pada = w->app->config.padding / 2;
    int gw = ww - W_SB_W - padx;
    if (gw < 1)
        gw = 1;
    int gh = hh - padx - pada;
    if (gh < 1)
        gh = 1;
    int cols = gw / w->cw;
    int rows = gh / w->ch;
    if (cols < 1)
        cols = 1;
    if (rows < 1)
        rows = 1;
    p->gx = x + padx;
    p->gy = y + padx;
    p->gw = gw;
    p->gh = gh;
    p->cols = cols;
    p->rows = rows;
    term_set_size(&t->term, cols, rows);
}

void
wl_layout(WlWin *w)
{
    if (w->cw < 1 || w->ch < 1)
        return;
    int top = W_HDR_H + (w->search_visible ? W_SEARCH_H : 0);
    int h = w->height - top;
    if (h < 1)
        h = 1;
    for (WlTab *tb = w->tabs; tb != NULL; tb = tb->next) {
        layout_pane(w, tb->root, 0, top, w->width, h);
        if (tb == w->active_tab && tb->max_pane != NULL) {
            WlPane *ps[64];
            int pn = 0;
            collect_panes(tb->root, ps, &pn, 64);
            layout_pane(w, tb->max_pane, 0, top, w->width, h);
            for (int i = 0; i < pn; i++) {
                if (ps[i] == tb->max_pane)
                    continue;
                ps[i]->x = ps[i]->y = -20000;
                ps[i]->w = ps[i]->h = 0;
            }
        }
    }
    /* Reflow kan ha flyttat sökträffen; behåll markeringen på rätt rad. */
    if (w->search_visible && w->search_len > 0 && w->match_valid && w->active != NULL) {
        Term *T = &w->active->term;
        if (T->hl_line >= 0) {
            w->match_line = T->hl_line;
            w->match_col = T->hl_col0;
            w->match_len = T->hl_col1 - T->hl_col0;
        } else {
            w->match_valid = 0;
        }
    }
    if (w->app != NULL && !w->app->session_loading)
        w->app->session_dirty = 1;
}

static int
split_words(const char *s, char *out[], int max)
{
    int n = 0;
    const char *p = s;
    char buf[512];
    while (*p != '\0') {
        while (*p == ' ' || *p == '\t' || *p == '\n')
            p++;
        if (*p == '\0')
            break;
        int len = 0;
        while (*p != '\0' && *p != ' ' && *p != '\t' && *p != '\n') {
            if (*p == '\'' || *p == '"') {
                char q = *p++;
                while (*p != '\0' && *p != q) {
                    if (len < (int)sizeof(buf) - 1)
                        buf[len++] = *p;
                    p++;
                }
                if (*p != q) {
                    for (int i = 0; i < n; i++)
                        free(out[i]);
                    return -1;
                }
                p++;
            } else if (*p == '\\' && p[1] != '\0') {
                p++;
                if (len < (int)sizeof(buf) - 1)
                    buf[len++] = *p++;
            } else {
                if (len < (int)sizeof(buf) - 1)
                    buf[len++] = *p;
                p++;
            }
        }
        if (n >= max) {
            for (int i = 0; i < n; i++)
                free(out[i]);
            return -1;
        }
        buf[len] = '\0';
        out[n] = malloc((size_t)len + 1);
        if (out[n] == NULL) {
            for (int i = 0; i < n; i++)
                free(out[i]);
            return -1;
        }
        memcpy(out[n], buf, (size_t)len + 1);
        n++;
    }
    return n;
}

static void
free_argv(char **argv, int argc)
{
    for (int i = 0; i < argc; i++)
        free(argv[i]);
    free(argv);
}

static char **
build_argv(const Config *cfg, char **cmd, int *out_argc)
{
    char **argv = NULL;
    int argc = 0;
    if (cmd != NULL && cmd[0] != NULL) {
        while (cmd[argc] != NULL)
            argc++;
        argv = calloc((size_t)argc + 1, sizeof(char *));
        for (int i = 0; i < argc; i++)
            argv[i] = strdup(cmd[i]);
        *out_argc = argc;
        return argv;
    }
    if (cfg->shell[0] != '\0') {
        char *parts[32];
        int n = split_words(cfg->shell, parts, 31);
        if (n > 0) {
            argv = calloc((size_t)n + 1, sizeof(char *));
            for (int i = 0; i < n; i++)
                argv[i] = parts[i];
            *out_argc = n;
            return argv;
        }
    }
    const char *shell = getenv("SHELL");
    if (shell == NULL || shell[0] == '\0')
        shell = "/bin/sh";
    argv = calloc(2, sizeof(char *));
    argv[0] = strdup(shell);
    *out_argc = 1;
    return argv;
}

void
wl_term_get_cwd(WlTerm *t, char *buf, size_t sz)
{
    if (t == NULL) {
        const char *h = getenv("HOME");
        snprintf(buf, sz, "%s", h != NULL ? h : "/");
        return;
    }
    int fd = t->term.fd;
    if (fd >= 0) {
        pid_t pg = tcgetpgrp(fd);
        if (pg > 0) {
            char link[64];
            snprintf(link, sizeof(link), "/proc/%ld/cwd", (long)pg);
            ssize_t n = readlink(link, buf, sz - 1);
            if (n > 0) {
                buf[n] = '\0';
                if (wl_is_directory(buf))
                    return;
            }
        }
    }
    if (t->term.osc_cwd[0] != '\0' && wl_is_directory(t->term.osc_cwd)) {
        snprintf(buf, sz, "%s", t->term.osc_cwd);
        return;
    }
    if (t->cwd[0] != '\0' && wl_is_directory(t->cwd)) {
        snprintf(buf, sz, "%s", t->cwd);
        return;
    }
    const char *h = getenv("HOME");
    snprintf(buf, sz, "%s", h != NULL ? h : "/");
}

static void
title_for_dir(const char *cwd, char *out, size_t outsz)
{
    const char *home = getenv("HOME");
    if (cwd == NULL || cwd[0] == '\0') {
        snprintf(out, outsz, "Terminal");
        return;
    }
    if (home != NULL && strcmp(cwd, home) == 0) {
        snprintf(out, outsz, "~");
        return;
    }
    const char *base = strrchr(cwd, '/');
    if (base != NULL && base[1] != '\0')
        snprintf(out, outsz, "%s", base + 1);
    else
        snprintf(out, outsz, "Terminal");
}

/* Startar en brygga i panelen mot en beständig session på servern. */
static WlTerm *
term_ui_new_bridge(WlWin *w, WlTab *tab, WlPane *pane, const char *pane_name,
                   char *const extra_cmd[])
{
    WlApp *app = w->app;
    WlTerm *t = calloc(1, sizeof(*t));
    if (t == NULL)
        abort();
    t->win = w;
    t->tab = tab;
    t->pane = pane;
    snprintf(t->sess, sizeof(t->sess), "%s", pane_name);
    const char *home = getenv("HOME");
    const char *cwd = home != NULL ? home : "/";
    snprintf(t->cwd, sizeof(t->cwd), "%s", cwd);
    term_init(&t->term, 80, 24, app->config.scrollback);
    term_set_osc52_max(&t->term, (size_t)app->config.osc52_max);
    term_set_theme(&t->term, app->theme);
    title_for_dir(cwd, t->term.title, sizeof(t->term.title));
    char *argv[34];
    int an = 0;
    argv[an++] = app->self_path[0] != '\0' ? app->self_path : (char *)LIGHTTERM_CMD "-wayland";
    argv[an++] = (char *)"--session-bridge";
    argv[an++] = (char *)pane_name;
    if (extra_cmd != NULL) {
        for (int i = 0; extra_cmd[i] != NULL && an < 33; i++)
            argv[an++] = extra_cmd[i];
    }
    argv[an] = NULL;
    if (term_spawn(&t->term, argv, cwd, app->config.term_name) != 0) {
        fprintf(stderr, "%s: Kunde inte starta terminalen i %s: %s\n", LIGHTTERM_NAME, cwd,
                strerror(errno));
    }
    return t;
}

static WlTerm *
term_ui_new(WlWin *w, WlTab *tab, WlPane *pane, const char *cwd, char **cmd)
{
    WlApp *app = w->app;
    if (cmd == NULL && w->session[0] != '\0') {
        char pname[SESS_NAME_MAX];
        if (session_new_pane_name(w->session, pname, sizeof(pname)) == 0)
            return term_ui_new_bridge(w, tab, pane, pname, NULL);
    }
    WlTerm *t = calloc(1, sizeof(*t));
    if (t == NULL)
        abort();
    t->win = w;
    t->tab = tab;
    t->pane = pane;
    snprintf(t->cwd, sizeof(t->cwd), "%s", cwd);
    term_init(&t->term, 80, 24, app->config.scrollback);
    term_set_osc52_max(&t->term, (size_t)app->config.osc52_max);
    term_set_theme(&t->term, app->theme);
    title_for_dir(cwd, t->term.title, sizeof(t->term.title));
    int argc = 0;
    char **argv = build_argv(&app->config, cmd, &argc);
    if (term_spawn(&t->term, argv, cwd, app->config.term_name) != 0) {
        fprintf(stderr, "%s: Kunde inte starta terminalen i %s: %s\n", LIGHTTERM_NAME, cwd,
                strerror(errno));
    }
    free_argv(argv, argc);
    return t;
}

static void
pane_destroy(WlPane *p)
{
    if (p == NULL)
        return;
    if (p->split) {
        pane_destroy(p->a);
        pane_destroy(p->b);
    } else if (p->term != NULL) {
        p->term->term.closing = 1;
        term_free(&p->term->term);
        free(p->term);
    }
    free(p);
}

/* ------------------------------------------------------------------------- */
/* Beständiga sessionsfönster: layout till och från servern                   */
/* ------------------------------------------------------------------------- */

static void
layout_buf_add(char **buf, size_t *len, size_t *cap, const char *txt)
{
    size_t n = strlen(txt);
    if (*len + n + 1 > *cap) {
        size_t nc = *cap == 0 ? 256 : *cap;
        while (nc < *len + n + 1)
            nc *= 2;
        char *nb = realloc(*buf, nc);
        if (nb == NULL)
            return;
        *buf = nb;
        *cap = nc;
    }
    memcpy(*buf + *len, txt, n);
    *len += n;
    (*buf)[*len] = '\0';
}

static void
session_pane_write(WlPane *p, char **buf, size_t *len, size_t *cap)
{
    if (p == NULL)
        return;
    char line[SESS_NAME_MAX + 32];
    if (p->split) {
        snprintf(line, sizeof(line), "S %d %.4f\n", p->dir, p->ratio);
        layout_buf_add(buf, len, cap, line);
        session_pane_write(p->a, buf, len, cap);
        session_pane_write(p->b, buf, len, cap);
    } else if (p->term != NULL) {
        if (p->term->sess[0] != '\0')
            snprintf(line, sizeof(line), "L %s\n", p->term->sess);
        else
            snprintf(line, sizeof(line), "L -\n");
        layout_buf_add(buf, len, cap, line);
    }
}

static char *
wl_win_session_layout(WlWin *w)
{
    if (w == NULL || w->session[0] == '\0' || w->tabs == NULL)
        return NULL;
    char *buf = NULL;
    size_t len = 0, cap = 0;
    int active = 0, idx = 0;
    for (WlTab *t = w->tabs; t != NULL; t = t->next, idx++)
        if (t == w->active_tab)
            active = idx;
    char line[320];
    snprintf(line, sizeof(line), "A %d\n", active);
    layout_buf_add(&buf, &len, &cap, line);
    for (WlTab *t = w->tabs; t != NULL; t = t->next) {
        WlPane *ps[64];
        int pn = 0, aleaf = 0;
        collect_panes(t->root, ps, &pn, 64);
        for (int i = 0; i < pn; i++)
            if (ps[i]->term == t->active)
                aleaf = i;
        if (t->custom[0] != '\0') {
            char enc[300];
            lt_pct_encode(t->custom, enc, sizeof(enc));
            snprintf(line, sizeof(line), "T %d %s\n", aleaf, enc);
        } else {
            snprintf(line, sizeof(line), "T %d\n", aleaf);
        }
        layout_buf_add(&buf, &len, &cap, line);
        session_pane_write(t->root, &buf, &len, &cap);
    }
    layout_buf_add(&buf, &len, &cap, "E\n");
    return buf;
}

static void
wl_session_sync(WlWin *w)
{
    if (w == NULL || w->session[0] == '\0' || w->tabs == NULL)
        return;
    char *lay = wl_win_session_layout(w);
    if (lay == NULL)
        return;
    (void)session_layout_set(w->session, lay, strlen(lay));
    free(lay);
}

static void
wl_session_kill_panes(WlWin *w)
{
    for (WlTab *t = w->tabs; t != NULL; t = t->next) {
        WlPane *ps[64];
        int pn = 0;
        collect_panes(t->root, ps, &pn, 64);
        for (int i = 0; i < pn; i++) {
            if (ps[i]->term != NULL && ps[i]->term->sess[0] != '\0')
                (void)session_kill_pane(ps[i]->term->sess);
        }
    }
}

void
wl_tab_title_of(WlTab *tab, char *out, size_t outsz)
{
    if (outsz == 0)
        return;
    const char *src = "Terminal";
    if (tab != NULL && tab->custom[0] != '\0')
        src = tab->custom;
    else if (tab != NULL && tab->active != NULL && tab->active->term.title[0] != '\0')
        src = tab->active->term.title;
    Term *tm = (tab != NULL && tab->active != NULL) ? &tab->active->term : NULL;
    char extra[24];
    extra[0] = '\0';
    if (tm != NULL && tm->progress_state != 0) {
        if (tm->progress_state == 2)
            snprintf(extra, sizeof(extra), "%s", TR(" fel"));
        else
            snprintf(extra, sizeof(extra), " %d%%", tm->progress);
    }
    size_t n = strlen(src);
    size_t maxn = outsz - 1;
    if (extra[0] != '\0') {
        maxn = outsz - 1 - strlen(extra);
        if (maxn > 9)
            maxn = 9;
    }
    if (n > maxn) {
        n = maxn;
        while (n > 0 && ((unsigned char)src[n] & 0xC0) == 0x80)
            n--;
    }
    memcpy(out, src, n);
    out[n] = '\0';
    if (extra[0] != '\0') {
        size_t cur = strlen(out);
        size_t el = strlen(extra);
        if (cur + el < outsz)
            memcpy(out + cur, extra, el + 1);
    }
}

void
wl_update_title(WlWin *w)
{
    char buf[320];
    const char *title = (w->active != NULL) ? w->active->term.title : "";
    if (title[0] == '\0' || strcmp(title, "Terminal") == 0)
        snprintf(buf, sizeof(buf), "%s", LIGHTTERM_NAME);
    else
        snprintf(buf, sizeof(buf), "%s — %s", title, LIGHTTERM_NAME);
    if (w->sync_input) {
        size_t bl = strlen(buf);
        snprintf(buf + bl, sizeof(buf) - bl, "%s", TR(" [synk]"));
    }
    if (w->toplevel != NULL)
        wl_platform_set_title(w, buf);
    w->dirty = 1;
}

void
wl_make_active(WlWin *w, WlTerm *t)
{
    if (w == NULL || t == NULL || t->term.closing)
        return;
    w->tab_scroll_manual = 0;
    if (t->tab != NULL)
        t->tab->activity = 0;
    if (w->active != t) {
        wl_hint_stop(w);
        if (w->active != NULL)
            term_hl_clear(&w->active->term);
        w->active = t;
        t->tab->active = t;
        w->active_tab = t->tab;
        if (w->search_visible && w->search_len > 0 && !w->search_err && w->match_valid) {
            w->match_valid = 0;
            wl_search_step(w, 0);
        }
    }
    wl_update_title(w);
    if (w->app != NULL && !w->app->session_loading)
        w->app->session_dirty = 1;
    w->dirty = 1;
}

WlTab *
wl_add_tab(WlWin *w, const char *cwd_in, char **cmd)
{
    char cwd[PATH_MAX];
    if (cwd_in != NULL && wl_is_directory(cwd_in))
        snprintf(cwd, sizeof(cwd), "%s", cwd_in);
    else if (w->active != NULL)
        wl_term_get_cwd(w->active, cwd, sizeof(cwd));
    else {
        const char *h = getenv("HOME");
        snprintf(cwd, sizeof(cwd), "%s", h != NULL ? h : "/");
    }
    WlTab *tab = calloc(1, sizeof(*tab));
    if (tab == NULL)
        abort();
    tab->win = w;
    WlPane *root = calloc(1, sizeof(*root));
    if (root == NULL)
        abort();
    root->ratio = 0.5;
    tab->root = root;
    root->term = term_ui_new(w, tab, root, cwd, cmd);
    tab->active = root->term;

    tab->prev = w->last_tab;
    tab->next = NULL;
    if (w->last_tab != NULL)
        w->last_tab->next = tab;
    else
        w->tabs = tab;
    w->last_tab = tab;

    wl_layout(w);
    wl_make_active(w, tab->active);
    wl_session_sync(w);
    return tab;
}

void
wl_win_close(WlWin *w)
{
    if (w == NULL || w->closed)
        return;
    WlApp *app = w->app;
    int was_session = w->session[0] != '\0';
    if (was_session && w->tabs != NULL) {
        if (getenv("LIGHTTERM_SESSION_KILL_ON_CLOSE") != NULL)
            wl_session_kill_panes(w);
        else
            wl_session_sync(w);
    }
    w->closed = 1;
    if (!w->fullscreen) {
        if (w->width >= 420 && w->height >= 280) {
            app->config.window_width = w->width;
            app->config.window_height = w->height;
        }
    }
    config_save(&app->config);

    WlTab *tb = w->tabs;
    while (tb != NULL) {
        WlTab *n = tb->next;
        pane_destroy(tb->root);
        free(tb);
        tb = n;
    }
    w->tabs = w->last_tab = w->active_tab = NULL;
    w->active = NULL;
    wl_hint_stop(w);
    free(w->paste_buf);
    w->paste_buf = NULL;

    WlWin **pp = &app->windows;
    while (*pp != NULL && *pp != w)
        pp = &(*pp)->next;
    if (*pp == w)
        *pp = w->next;

    wl_font_free(&w->font);
    wl_font_free(&w->uifont);
    wl_platform_window_destroy(w);
    free(w);
    if (app->windows == NULL) {
        app->running = 0;
        if (!app->session_loading && !was_session)
            wl_session_clear();
    } else if (!app->session_loading) {
        app->session_dirty = 1;
    }
}

void
wl_close_tab(WlWin *w, WlTab *tab)
{
    if (w == NULL || tab == NULL)
        return;
    WlTab *nxt = tab->next != NULL ? tab->next : tab->prev;
    if (w->rename_tab == tab) {
        /* Skalet avslutades medan fliken döptes om. */
        w->rename_tab = NULL;
        if (w->overlay == OV_RENAME)
            w->overlay = OV_NONE;
    }
    if (w->drag_term != NULL && w->drag_term->tab == tab) {
        w->drag = DRAG_NONE;
        w->drag_term = NULL;
    }
    if (w->active_tab == tab) {
        w->active_tab = NULL;
        w->active = NULL;
    }
    if (tab->prev != NULL)
        tab->prev->next = tab->next;
    else
        w->tabs = tab->next;
    if (tab->next != NULL)
        tab->next->prev = tab->prev;
    else
        w->last_tab = tab->prev;
    if (w->session[0] != '\0') {
        WlPane *ps[64];
        int pn = 0;
        collect_panes(tab->root, ps, &pn, 64);
        for (int i = 0; i < pn; i++)
            if (ps[i]->term != NULL && ps[i]->term->sess[0] != '\0')
                (void)session_kill_pane(ps[i]->term->sess);
    }
    pane_destroy(tab->root);
    free(tab);
    if (w->tabs == NULL) {
        wl_win_close(w);
        return;
    }
    if (w->active_tab == NULL && nxt != NULL)
        wl_make_active(w, nxt->active);
    wl_layout(w);
    wl_session_sync(w);
    w->dirty = 1;
}

void
wl_terminal_close(WlTerm *t)
{
    if (t == NULL || t->term.closing)
        return;
    WlWin *w = t->win;
    WlTab *tab = t->tab;
    WlPane *leaf = t->pane;
    wl_hint_stop(w);
    t->term.closing = 1;
    if (w->session[0] != '\0' && t->sess[0] != '\0')
        (void)session_kill_pane(t->sess);
    if (w->drag_term == t) {
        w->drag = DRAG_NONE;
        w->drag_term = NULL;
    }
    if (w->active == t)
        w->active = NULL;
    if (tab->active == t)
        tab->active = NULL;

    if (leaf->parent == NULL) {
        wl_close_tab(w, tab);
        return;
    }
    WlPane *parent = leaf->parent;
    WlPane *sib = (parent->a == leaf) ? parent->b : parent->a;
    WlPane *gp = parent->parent;
    if (gp == NULL)
        tab->root = sib;
    else if (gp->a == parent)
        gp->a = sib;
    else
        gp->b = sib;
    sib->parent = gp;
    if (w->drag_pane == parent) {
        w->drag = DRAG_NONE;
        w->drag_pane = NULL;
    }
    if (tab->max_pane == leaf)
        tab->max_pane = NULL;
    term_free(&t->term);
    free(t);
    free(leaf);
    free(parent);

    WlTerm *next = tab->active;
    if (next == NULL || next->term.closing) {
        WlPane *ps[64];
        int pn = 0;
        collect_panes(tab->root, ps, &pn, 64);
        next = pn > 0 ? ps[0]->term : NULL;
    }
    tab->active = next;
    if (w->active_tab == tab)
        wl_make_active(w, next);
    wl_layout(w);
    wl_session_sync(w);
    w->dirty = 1;
}

void
wl_split(WlWin *w, int dir)
{
    WlTerm *cur = w->active;
    if (cur == NULL || cur->term.closing)
        return;
    WlTab *tab = cur->tab;
    WlPane *leaf = cur->pane;
    char cwd[PATH_MAX];
    wl_term_get_cwd(cur, cwd, sizeof(cwd));

    WlPane *old_parent = leaf->parent;
    int was_first = (old_parent != NULL && old_parent->a == leaf);

    WlPane *sp = calloc(1, sizeof(*sp));
    if (sp == NULL)
        abort();
    sp->split = 1;
    sp->dir = dir;
    sp->ratio = 0.5;
    sp->parent = old_parent;
    if (old_parent == NULL)
        tab->root = sp;
    else if (was_first)
        old_parent->a = sp;
    else
        old_parent->b = sp;

    WlPane *nl = calloc(1, sizeof(*nl));
    if (nl == NULL)
        abort();
    nl->parent = sp;
    nl->ratio = 0.5;
    sp->a = leaf;
    sp->b = nl;
    leaf->parent = sp;

    nl->term = term_ui_new(w, tab, nl, cwd, NULL);
    wl_layout(w);
    wl_make_active(w, nl->term);
    wl_session_sync(w);
    w->dirty = 1;
}

void
wl_zoom_step(WlWin *w, int delta)
{
    if (w == NULL)
        return;
    double nz = w->zoom + delta;
    if (nz < 6)
        nz = 6;
    if (nz > 48)
        nz = 48;
    if (nz == w->zoom)
        return;
    w->zoom = nz;
    wl_load_fonts(w, 1);
    wl_layout(w);
    w->dirty = 1;
}

void
wl_zoom_reset(WlWin *w)
{
    if (w == NULL)
        return;
    w->zoom = w->app->config.font_size;
    wl_load_fonts(w, 1);
    wl_layout(w);
    w->dirty = 1;
}

void
wl_cycle_tab(WlWin *w, int dir)
{
    if (w == NULL || w->active_tab == NULL)
        return;
    WlTab *cur = w->active_tab;
    WlTab *next = dir > 0 ? cur->next : cur->prev;
    if (next == NULL)
        next = dir > 0 ? w->tabs : w->last_tab;
    if (next == cur || next == NULL)
        return;
    wl_make_active(w, next->active);
}

void
wl_select_tab(WlWin *w, int index)
{
    int i = 0;
    for (WlTab *tb = w->tabs; tb != NULL; tb = tb->next, i++) {
        if (i == index) {
            wl_make_active(w, tb->active);
            return;
        }
    }
}

void
wl_focus_dir(WlWin *w, int dir)
{
    WlTab *tab = w->active_tab;
    if (tab == NULL || w->active == NULL || tab->max_pane != NULL)
        return;
    WlPane *from = w->active->pane;
    WlPane *arr[64];
    int n = 0;
    collect_panes(tab->root, arr, &n, 64);
    double fx = from->x + from->w / 2.0;
    double fy = from->y + from->h / 2.0;
    WlPane *best = NULL;
    double bestscore = 0;
    for (int i = 0; i < n; i++) {
        WlPane *p = arr[i];
        if (p == from)
            continue;
        double dx = p->x + p->w / 2.0 - fx;
        double dy = p->y + p->h / 2.0 - fy;
        double primary = 0, secondary = 0;
        int ok = 0;
        switch (dir) {
        case 0: primary = -dx; secondary = dy < 0 ? -dy : dy; ok = dx < -2.0; break;
        case 1: primary = dx; secondary = dy < 0 ? -dy : dy; ok = dx > 2.0; break;
        case 2: primary = -dy; secondary = dx < 0 ? -dx : dx; ok = dy < -2.0; break;
        default: primary = dy; secondary = dx < 0 ? -dx : dx; ok = dy > 2.0; break;
        }
        if (!ok)
            continue;
        double score = primary + 2.0 * secondary;
        if (best == NULL || score < bestscore) {
            best = p;
            bestscore = score;
        }
    }
    if (best != NULL && best->term != NULL)
        wl_make_active(w, best->term);
}

void
wl_collect_terms(WlApp *app, WlTerm **arr, int *n, int max)
{
    *n = 0;
    for (WlWin *w = app->windows; w != NULL; w = w->next) {
        for (WlTab *tb = w->tabs; tb != NULL; tb = tb->next) {
            WlPane *ps[64];
            int pn = 0;
            collect_panes(tb->root, ps, &pn, 64);
            for (int i = 0; i < pn && *n < max; i++) {
                if (ps[i]->term != NULL)
                    arr[(*n)++] = ps[i]->term;
            }
        }
    }
}

/* ------------------------------------------------------------------------- */
/* Session                                                                   */
/* ------------------------------------------------------------------------- */

static void
session_path(char *buf, size_t sz)
{
    const char *base = getenv("XDG_CONFIG_HOME");
    char fallback[512];
    if (base == NULL || base[0] == '\0') {
        const char *home = getenv("HOME");
        snprintf(fallback, sizeof(fallback), "%s/.config", home != NULL ? home : ".");
        base = fallback;
    }
    snprintf(buf, sz, "%s/lightterm/session", base);
}

void
wl_session_clear(void)
{
    char path[700];
    session_path(path, sizeof(path));
    unlink(path);
}

static void
session_write_pane(FILE *fp, WlPane *p)
{
    if (p == NULL)
        return;
    if (p->split) {
        fprintf(fp, "S %d %.4f\n", p->dir, p->ratio);
        session_write_pane(fp, p->a);
        session_write_pane(fp, p->b);
    } else if (p->term != NULL) {
        char cwd[PATH_MAX];
        wl_term_get_cwd(p->term, cwd, sizeof(cwd));
        for (char *q = cwd; *q != '\0'; q++) {
            if (*q == '\n' || *q == '\r')
                *q = ' ';
        }
        fprintf(fp, "L %s\n", cwd);
    }
}

void
wl_session_save(WlApp *app)
{
    if (app == NULL || app->session_loading)
        return;
    app->session_dirty = 0;
    int local = 0;
    for (WlWin *w = app->windows; w != NULL; w = w->next) {
        if (w->tabs == NULL)
            continue;
        if (w->session[0] != '\0')
            wl_session_sync(w);
        else
            local = 1;
    }
    char path[700], tmp[720];
    session_path(path, sizeof(path));
    if (!local) {
        if (app->windows == NULL)
            unlink(path);
        return;
    }
    {
        const char *base = getenv("XDG_CONFIG_HOME");
        char fb[512];
        if (base == NULL || base[0] == '\0') {
            const char *home = getenv("HOME");
            snprintf(fb, sizeof(fb), "%s/.config", home != NULL ? home : ".");
            base = fb;
        }
        char dir[640];
        snprintf(dir, sizeof(dir), "%s/lightterm", base);
        mkdir(base, 0700);
        mkdir(dir, 0700);
    }
    snprintf(tmp, sizeof(tmp), "%s.tmp", path);
    FILE *fp = fopen(tmp, "w");
    if (fp == NULL)
        return;
    fprintf(fp, "lightterm-session 1\n");
    for (WlWin *w = app->windows; w != NULL; w = w->next) {
        if (w->tabs == NULL || w->session[0] != '\0')
            continue;
        int active = 0, idx = 0;
        for (WlTab *t = w->tabs; t != NULL; t = t->next, idx++) {
            if (t == w->active_tab)
                active = idx;
        }
        fprintf(fp, "W %d %d %d\n", w->width, w->height, active);
        for (WlTab *t = w->tabs; t != NULL; t = t->next) {
            WlPane *ps[64];
            int pn = 0, aleaf = 0;
            collect_panes(t->root, ps, &pn, 64);
            for (int i = 0; i < pn; i++) {
                if (ps[i]->term == t->active)
                    aleaf = i;
            }
            if (t->custom[0] != '\0') {
                char enc[300];
                lt_pct_encode(t->custom, enc, sizeof(enc));
                fprintf(fp, "T %d %s\n", aleaf, enc);
            } else {
                fprintf(fp, "T %d\n", aleaf);
            }
            session_write_pane(fp, t->root);
        }
        fprintf(fp, "E\n");
    }
    if (fclose(fp) != 0 || rename(tmp, path) != 0) {
        remove(tmp);
        return;
    }
}

static WlPane *
session_read_pane(FILE *fp, WlWin *w, WlTab *tab, WlTerm **leaves, int *n, int depth)
{
    if (depth >= 64)
        return NULL;
    char line[PATH_MAX + 64];
    if (fgets(line, sizeof(line), fp) == NULL)
        return NULL;
    size_t l = strlen(line);
    while (l > 0 && (line[l - 1] == '\n' || line[l - 1] == '\r'))
        line[--l] = '\0';
    if (line[0] == 'L' && line[1] == ' ') {
        if (*n >= 64)
            return NULL;
        WlPane *p = calloc(1, sizeof(*p));
        if (p == NULL)
            abort();
        p->ratio = 0.5;
        char dir[PATH_MAX];
        if (wl_is_directory(line + 2)) {
            snprintf(dir, sizeof(dir), "%.*s", (int)sizeof(dir) - 1, line + 2);
        } else {
            const char *h = getenv("HOME");
            snprintf(dir, sizeof(dir), "%s", h != NULL ? h : "/");
        }
        p->term = term_ui_new(w, tab, p, dir, NULL);
        leaves[(*n)++] = p->term;
        return p;
    }
    if (line[0] == 'S' && line[1] == ' ') {
        int dir = 0;
        double ratio = 0.5;
        if (sscanf(line + 2, "%d %lf", &dir, &ratio) != 2 || (dir != 0 && dir != 1))
            return NULL;
        if (!(ratio >= 0.05))
            ratio = 0.05;
        if (ratio > 0.95)
            ratio = 0.95;
        WlPane *sp = calloc(1, sizeof(*sp));
        if (sp == NULL)
            abort();
        sp->split = 1;
        sp->dir = dir;
        sp->ratio = ratio;
        sp->a = session_read_pane(fp, w, tab, leaves, n, depth + 1);
        if (sp->a == NULL) {
            free(sp);
            return NULL;
        }
        sp->b = session_read_pane(fp, w, tab, leaves, n, depth + 1);
        if (sp->b == NULL) {
            sp->split = 0;
            pane_destroy(sp->a);
            free(sp);
            return NULL;
        }
        sp->a->parent = sp;
        sp->b->parent = sp;
        return sp;
    }
    return NULL;
}

int
wl_session_restore(WlApp *app)
{
    char path[700];
    session_path(path, sizeof(path));
    FILE *fp = fopen(path, "r");
    if (fp == NULL)
        return 0;
    char line[PATH_MAX + 64];
    if (fgets(line, sizeof(line), fp) == NULL || strncmp(line, "lightterm-session 1", 19) != 0) {
        fclose(fp);
        return 0;
    }
    app->session_loading = 1;
    int wins = 0;
    while (fgets(line, sizeof(line), fp) != NULL) {
        if (line[0] != 'W' || line[1] != ' ')
            continue;
        int ww = 0, wh = 0, active = 0;
        if (sscanf(line + 2, "%d %d %d", &ww, &wh, &active) != 3)
            break;
        if (ww < 420 || ww > 10000 || wh < 280 || wh > 10000) {
            ww = app->config.window_width;
            wh = app->config.window_height;
        }
        WlWin *w = wl_window_new(app, NULL, NULL, ww, wh, 1);
        int tab_idx = 0, have_tabs = 0;
        while (fgets(line, sizeof(line), fp) != NULL) {
            if (line[0] == 'E')
                break;
            if (line[0] != 'T' || line[1] != ' ')
                continue;
            int aleaf = 0;
            char ename[256];
            ename[0] = '\0';
            sscanf(line + 2, "%d %255s", &aleaf, ename);
            WlTab *tab = calloc(1, sizeof(*tab));
            if (tab == NULL)
                abort();
            tab->win = w;
            if (ename[0] != '\0')
                lt_pct_decode(ename, tab->custom, sizeof(tab->custom));
            WlTerm *leaves[64];
            int nleaves = 0;
            WlPane *root = session_read_pane(fp, w, tab, leaves, &nleaves, 0);
            if (root == NULL || nleaves == 0) {
                if (root != NULL)
                    pane_destroy(root);
                free(tab);
                continue;
            }
            tab->root = root;
            if (aleaf < 0 || aleaf >= nleaves)
                aleaf = 0;
            tab->active = leaves[aleaf];
            tab->prev = w->last_tab;
            tab->next = NULL;
            if (w->last_tab != NULL)
                w->last_tab->next = tab;
            else
                w->tabs = tab;
            w->last_tab = tab;
            if (tab_idx == active)
                w->active_tab = tab;
            tab_idx++;
            have_tabs++;
        }
        if (!have_tabs) {
            wl_add_tab(w, NULL, NULL);
        } else {
            if (w->active_tab == NULL)
                w->active_tab = w->tabs;
            wl_layout(w);
            wl_make_active(w, w->active_tab->active);
        }
        wins++;
    }
    fclose(fp);
    app->session_loading = 0;
    app->session_dirty = 0;
    if (wins == 0)
        wl_session_clear();
    return wins;
}

/* ------------------------------------------------------------------------- */
/* Ritning: knappar, sidhuvud, sökfält                                       */
/* ------------------------------------------------------------------------- */

static void
draw_button(WlWin *w, const Pal *P, int x, int y, int ww, int hh, const char *label, int primary)
{
    wl_fill(w, x, y, ww, hh, primary ? P->accent : P->btn);
    int tw = wl_text_w(w, &w->uifont, 0, label, -1);
    int base = y + (hh - w->uifont.ch) / 2 + w->uifont.asc;
    wl_draw_text(w, &w->uifont, 0, 0, primary ? P->accent_fg : P->fg, x + (ww - tw) / 2, base,
                 label, -1);
}

static void
draw_combo(WlWin *w, const Pal *P, int x, int y, int ww, int hh, const char *text)
{
    wl_fill(w, x, y, ww, hh, P->entry);
    wl_fill(w, x, y + hh - 1, ww, 1, P->border);
    char tmp[160];
    wl_ellipsize(w, &w->uifont, text, ww - 28, tmp, sizeof(tmp));
    int base = y + (hh - w->uifont.ch) / 2 + w->uifont.asc;
    wl_draw_text(w, &w->uifont, 0, 0, P->fg, x + 8, base, tmp, -1);
    int cx = x + ww - 14, cy = y + hh / 2 - 2;
    wl_fill(w, cx, cy, 7, 1, P->dim);
    wl_fill(w, cx + 1, cy + 1, 5, 1, P->dim);
    wl_fill(w, cx + 2, cy + 2, 3, 1, P->dim);
    wl_fill(w, cx + 3, cy + 3, 1, 1, P->dim);
}

static void
render_header(WlWin *w, const Pal *P)
{
    wl_fill(w, 0, 0, w->width, W_HDR_H, P->hdr);
    int cy = W_HDR_H / 2;
    int base = (W_HDR_H - w->uifont.ch) / 2 + w->uifont.asc;
    uint32_t ico = wl_rgb_mix(P->bg, P->fg, 0.80);

    int ix = 14, iy = cy - 8;
    wl_fill(w, ix + 2, iy, 12, 1, ico);
    wl_fill(w, ix + 2, iy + 15, 12, 1, ico);
    wl_fill(w, ix, iy + 2, 1, 12, ico);
    wl_fill(w, ix + 15, iy + 2, 1, 12, ico);
    wl_fill(w, ix + 1, iy + 1, 1, 1, ico);
    wl_fill(w, ix + 1, iy + 14, 1, 1, ico);
    wl_fill(w, ix + 14, iy + 1, 1, 1, ico);
    wl_fill(w, ix + 14, iy + 14, 1, 1, ico);
    wl_fill(w, ix + 4, iy + 8, 8, 1, ico);
    wl_fill(w, ix + 8, iy + 4, 1, 8, ico);
    wl_fill(w, 41, cy - 2, 7, 1, ico);
    wl_fill(w, 42, cy - 1, 5, 1, ico);
    wl_fill(w, 43, cy, 3, 1, ico);
    wl_fill(w, 44, cy + 1, 1, 1, ico);

    int sx = w->width - 134;
    wl_disc(w, sx, cy - 1, 5, ico);
    wl_disc(w, sx, cy - 1, 4, P->hdr);
    for (int k = 0; k < 4; k++)
        wl_fill(w, sx + 4 + k, cy + 2 + k, 1, 2, ico);

    int dx = w->width - 106;
    for (int k = -1; k <= 1; k++)
        wl_disc(w, dx, cy + k * 6, 2, ico);

    static const uint32_t wb_col[3] = {0xf9e2af, 0xa6e3a1, 0xf38ba8};
    for (int i = 0; i < 3; i++)
        wl_disc(w, w->width - 78 + i * 28, cy, 7, wb_col[i]);

    WlTab *tabs[32];
    int xs[32], ws[32], cxs[32], plus_x;
    int n = wl_header_tabs_layout(w, tabs, xs, ws, cxs, &plus_x);
    if (n == 1 && tabs[0] != NULL) {
        char raw[160], title[160];
        wl_tab_title_of(tabs[0], raw, sizeof(raw));
        int left = 56;
        int availw = (w->width - 146 - 6) - left;
        if (availw > 0) {
            wl_ellipsize(w, &w->uifont, raw, availw, title, sizeof(title));
            int tw = wl_text_w(w, &w->uifont, 1, title, -1);
            int tx = left + (availw - tw) / 2;
            wl_draw_text(w, &w->uifont, 1, 0, P->fg, tx, base, title, -1);
            if (tabs[0]->activity)
                wl_fill(w, tx + tw + 8, cy - 3, 6, 6,
                        tabs[0]->activity == 2 ? P->err : P->accent);
        }
        return;
    }
    for (int i = 0; i < n; i++) {
        int active = tabs[i] == w->active_tab;
        if (active)
            wl_fill(w, xs[i], 5, ws[i], W_HDR_H - 11, P->hdr_active);
        char raw[160], title[160];
        wl_tab_title_of(tabs[i], raw, sizeof(raw));
        wl_ellipsize(w, &w->uifont, raw, ws[i] - 32, title, sizeof(title));
        wl_draw_text(w, &w->uifont, 0, 0, active ? P->fg : P->dim, xs[i] + 8, base, title, -1);
        if (tabs[i]->activity)
            wl_fill(w, cxs[i] - 11, cy - 3, 6, 6, tabs[i]->activity == 2 ? P->err : P->accent);
        wl_draw_text(w, &w->uifont, 0, 0, active ? P->fg : P->dim, cxs[i] + 3, base, "×", -1);
    }
}

static void
render_search(WlWin *w, const Pal *P)
{
    int y = W_HDR_H;
    wl_fill(w, 0, y, w->width, W_SEARCH_H, P->hdr);
    wl_fill(w, 0, y + W_SEARCH_H - 1, w->width, 1, P->border);

    WlSearchLayout r;
    wl_search_layout(w, &r);
    wl_fill(w, r.ex, r.ey, r.ew, r.eh, P->entry);
    wl_fill(w, r.ex, r.ey + r.eh - 1, r.ew, 1, w->search_focus ? P->accent : P->border);
    int base = r.ey + (r.eh - w->uifont.ch) / 2 + w->uifont.asc;
    if (w->search_len == 0) {
        wl_draw_text(w, &w->uifont, 0, 0, P->dim, r.ex + 8, base, TR("Sök i terminalen"), -1);
    } else {
        wl_clip_rect(w, r.ex, r.ey, r.ew, r.eh);
        wl_draw_text(w, &w->uifont, 0, 0, P->fg, r.ex + 8, base, w->search_text, w->search_len);
        wl_clip_clear(w);
        if (w->search_focus) {
            int n = w->search_cur;
            if (n > w->search_len)
                n = w->search_len;
            int cx = r.ex + 8 + wl_text_w(w, &w->uifont, 0, w->search_text, n);
            wl_fill(w, cx, r.ey + 3, 1, r.eh - 6, P->fg);
        }
    }
    if (w->search_status[0] != '\0') {
        char st[80];
        wl_ellipsize(w, &w->uifont, w->search_status, r.sw - 4, st, sizeof(st));
        wl_draw_text(w, &w->uifont, 0, 0, w->search_err ? P->err : P->dim, r.sx + 4, base, st, -1);
    }
    struct {
        int x, ww;
        const char *label;
        int on;
    } btns[5] = {
        {r.bx_case, 26, "Aa", w->search_case},
        {r.bx_regex, 26, ".*", w->search_regex},
        {r.bx_prev, 22, "↑", 0},
        {r.bx_next, 22, "↓", 0},
        {r.bx_close, 22, "×", 0},
    };
    for (int i = 0; i < 5; i++) {
        wl_fill(w, btns[i].x, r.by, btns[i].ww, 22, btns[i].on ? P->accent : P->btn);
        int tw = wl_text_w(w, &w->uifont, 0, btns[i].label, -1);
        wl_draw_text(w, &w->uifont, 0, 0, btns[i].on ? P->accent_fg : P->fg,
                     btns[i].x + (btns[i].ww - tw) / 2,
                     r.by + (22 - w->uifont.ch) / 2 + w->uifont.asc, btns[i].label, -1);
    }
}

/* ------------------------------------------------------------------------- */
/* Ritning: terminalen                                                       */
/* ------------------------------------------------------------------------- */

typedef struct {
    uint32_t fg, bg, ul;
    int bold, italic, under, strike, ulstyle;
} Style;

static Style
style_for(WlWin *w, const Pal *P, Term *T, const Cell *c, int selected, int hl)
{
    uint32_t fg = T->colors[c->fg];
    uint32_t bg = T->colors[c->bg];
    int flags = c->flags;
    if ((flags & F_BOLD) && w->app->config.bold_is_bright && c->fg < 8)
        fg = T->colors[c->fg + 8];
    if (flags & F_DIM)
        fg = wl_rgb_mix(fg, bg, 0.5);
    if (flags & F_REVERSE) {
        uint32_t t = fg;
        fg = bg;
        bg = t;
    }
    if (selected) {
        fg = P->sel_fg;
        bg = P->sel_bg;
    } else if (hl) {
        fg = P->hl_fg;
        bg = P->hl_bg;
    }
    Style s;
    s.fg = fg;
    s.bg = bg;
    s.ul = (flags & F_ULCOLOR) && !selected && !hl ? T->colors[c->ulcolor] : fg;
    s.ulstyle = c->ulstyle;
    s.bold = (flags & F_BOLD) != 0 && !selected && !hl;
    s.italic = (flags & F_ITALIC) != 0;
    s.under = (flags & F_UNDER) != 0 && !selected && !hl;
    s.strike = (flags & F_STRIKE) != 0 && !selected && !hl;
    return s;
}

static int
cell_selected(const Term *T, long lineno, int x)
{
    if (!T->sel_active)
        return 0;
    if (T->sel_block)
        return lineno >= T->sel_line0 && lineno < T->sel_line1 && x >= T->sel_col0 &&
               x < T->sel_col1;
    if (lineno < T->sel_line0)
        return 0;
    if (lineno == T->sel_line0 && x < T->sel_col0)
        return 0;
    if (lineno > T->sel_line1)
        return 0;
    if (lineno == T->sel_line1 && x >= T->sel_col1)
        return 0;
    return 1;
}

static int
cell_highlighted(const Term *T, long lineno, int x)
{
    return T->hl_line >= 0 && lineno == T->hl_line && x >= T->hl_col0 && x < T->hl_col1;
}

#define STYLE_FLAGS (F_BOLD | F_DIM | F_ITALIC | F_UNDER | F_STRIKE | F_REVERSE)

/* Sant om teckensnittet (med reserv) har en glyf för tecknet. */
static int
wl_has_glyph(WlWin *w, uint32_t cp)
{
    if (w->app == NULL || w->app->layout == NULL)
        return 1;
    PangoLayout *L = w->app->layout;
    pango_layout_set_font_description(L, w->font.d[0]);
    char tmp[4];
    int n = lt_utf8_encode(cp, tmp);
    pango_layout_set_text(L, tmp, n);
    return pango_layout_get_unknown_glyphs_count(L) == 0;
}

/* Bildbaserad emoji-reserv med Cairo när teckensnitten saknar tecknet. */
static int
draw_emoji_sprite(WlWin *w, uint32_t cp, int x, int y, int ww, int hh)
{
    const char *const *rows = NULL;
    if (w == NULL || w->cr == NULL || ww <= 0 || hh <= 0 || !lt_emoji_art(cp, &rows))
        return 0;
    cairo_surface_t *s = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, 16, 16);
    if (s == NULL || cairo_surface_status(s) != CAIRO_STATUS_SUCCESS) {
        if (s != NULL)
            cairo_surface_destroy(s);
        return 0;
    }
    cairo_surface_flush(s);
    unsigned char *data = cairo_image_surface_get_data(s);
    int stride = cairo_image_surface_get_stride(s);
    for (int ry = 0; ry < 16; ry++) {
        uint32_t *row = (uint32_t *)(data + ry * stride);
        for (int rx = 0; rx < 16; rx++) {
            uint32_t col = lt_emoji_pixel(rows[ry][rx]);
            row[rx] = col != 0 ? (0xFF000000u | col) : 0;
        }
    }
    cairo_surface_mark_dirty(s);
    cairo_save(w->cr);
    cairo_translate(w->cr, x, y);
    cairo_scale(w->cr, (double)ww / 16.0, (double)hh / 16.0);
    cairo_set_source_surface(w->cr, s, 0, 0);
    cairo_paint(w->cr);
    cairo_restore(w->cr);
    cairo_surface_destroy(s);
    return 1;
}

static void
draw_images_wl(WlWin *w, Term *T, WlPane *p, long top)
{
    if (T->in_alt || T->images == NULL || w->cr == NULL || w->cw < 1 || w->ch < 1)
        return;
    cairo_save(w->cr);
    cairo_rectangle(w->cr, p->gx, p->gy, p->gw, p->gh);
    cairo_clip(w->cr);
    for (TermImage *im = T->images; im != NULL; im = im->next) {
        int iw = im->w, ih = im->h;
        if (iw <= 0 || ih <= 0 || im->rgba == NULL)
            continue;
        int x = p->gx + im->col * w->cw;
        int y = p->gy + (int)(im->line - top) * w->ch;
        if (x >= p->gx + p->gw || y >= p->gy + p->gh || x + iw <= p->gx || y + ih <= p->gy)
            continue;
        uint32_t *pix = malloc((size_t)iw * (size_t)ih * sizeof(uint32_t));
        if (pix == NULL)
            continue;
        for (int yy = 0; yy < ih; yy++) {
            for (int xx = 0; xx < iw; xx++) {
                const unsigned char *s = &im->rgba[((size_t)yy * (size_t)iw + (size_t)xx) * 4];
                unsigned a = s[3];
                unsigned r = (s[0] * a + 127) / 255;
                unsigned g = (s[1] * a + 127) / 255;
                unsigned b = (s[2] * a + 127) / 255;
                pix[(size_t)yy * (size_t)iw + (size_t)xx] =
                    (a << 24) | (r << 16) | (g << 8) | b;
            }
        }
        cairo_surface_t *s = cairo_image_surface_create_for_data(
            (unsigned char *)pix, CAIRO_FORMAT_ARGB32, iw, ih, iw * 4);
        if (cairo_surface_status(s) == CAIRO_STATUS_SUCCESS) {
            cairo_set_source_surface(w->cr, s, x, y);
            cairo_paint(w->cr);
        }
        cairo_surface_destroy(s);
        free(pix);
    }
    cairo_restore(w->cr);
}

static void
render_term(WlWin *w, WlTerm *t, const Pal *P)
{
    Term *T = &t->term;
    WlPane *p = t->pane;
    uint32_t defbg = T->colors[COLOR_DEF_BG];
    if (w->app->config.opacity < 0.999)
        wl_fill_alpha(w, p->x, p->y, p->w, p->h, defbg, w->app->config.opacity);
    else
        wl_fill(w, p->x, p->y, p->w, p->h, defbg);
    int cw = w->cw, ch = w->ch, asc = w->asc;
    if (cw < 1 || ch < 1)
        return;
    long top = term_top_line(T);
    draw_images_wl(w, T, p, top);
    char run[1024];
    int sel_any = T->sel_active;

    for (int y = 0; y < T->rows; y++) {
        long lineno = top + y;
        Cell *l = term_line(T, lineno);
        if (l == NULL)
            continue;
        int selrow = sel_any && lineno >= T->sel_line0 && lineno <= T->sel_line1;
        int hlrow = T->hl_line == lineno;
        int py = p->gy + y * ch;
        int base = py + asc;
        int x = 0;
        while (x < T->cols) {
            const Cell *c = &l[x];
            if (c->flags & F_CONT) {
                x++;
                continue;
            }
            int sel = selrow && cell_selected(T, lineno, x);
            int hl = hlrow && cell_highlighted(T, lineno, x);
            Style s = style_for(w, P, T, c, sel, hl);
            uint8_t cls = (uint8_t)(c->flags & STYLE_FLAGS);
            uint8_t cul = c->ulstyle;
            uint8_t cuc = (c->flags & F_ULCOLOR) ? c->ulcolor : 0;
            uint8_t cfg = c->fg, cbg = c->bg;
            int wide = (c->flags & F_WIDE) && (x + 1 < T->cols);
            int xe = x + (wide ? 2 : 1);
            if (!wide) {
                while (xe < T->cols) {
                    const Cell *n = &l[xe];
                    if (n->flags & F_CONT) {
                        xe++;
                        continue;
                    }
                    if (n->flags & F_WIDE)
                        break;
                    if (n->fg != cfg || n->bg != cbg || (n->flags & STYLE_FLAGS) != cls ||
                        n->ulstyle != cul || ((n->flags & F_ULCOLOR) ? n->ulcolor : 0) != cuc)
                        break;
                    if (selrow && cell_selected(T, lineno, xe) != sel)
                        break;
                    if (hlrow && cell_highlighted(T, lineno, xe) != hl)
                        break;
                    xe++;
                }
            }
            int rx = p->gx + x * cw;
            int rw = (xe - x) * cw;
            if (rw > p->gw - x * cw)
                rw = p->gw - x * cw;
            if (rw > 0 && s.bg != defbg)
                wl_fill(w, rx, py, rw, ch, s.bg);

            if (wide) {
                if (c->ch != 0 && c->ch != ' ' && rw > 0) {
                    char tmp[4];
                    int n = lt_utf8_encode(c->ch, tmp);
                    if (!wl_has_glyph(w, c->ch) && draw_emoji_sprite(w, c->ch, rx, py, rw, ch))
                        ;
                    else {
                        int gw = wl_text_w(w, &w->font, s.bold, tmp, n);
                        int fx = rx + (rw - gw) / 2;
                        if (fx < rx)
                            fx = rx;
                        wl_draw_text(w, &w->font, s.bold, s.italic, s.fg, fx, base, tmp, n);
                    }
                }
            } else {
                int blen = 0;
                int run_start = x;
                int ink = 0;
                for (int k = x; k < xe; k++) {
                    const Cell *q = &l[k];
                    if (q->flags & F_CONT)
                        continue;
                    uint32_t cp = q->ch != 0 ? q->ch : ' ';
                    char tmp[4];
                    int n = lt_utf8_encode(cp, tmp);
                    if (cp >= 0x2000 && lt_emoji_art(cp, NULL) && !wl_has_glyph(w, cp)) {
                        if (ink && blen > 0) {
                            run[blen] = '\0';
                            wl_draw_text(w, &w->font, s.bold, s.italic, s.fg,
                                         p->gx + run_start * cw, base, run, blen);
                        }
                        ink = 0;
                        blen = 0;
                        run_start = k + 1;
                        if (!draw_emoji_sprite(w, cp, p->gx + k * cw, py, cw, ch))
                            ink = 0;
                        continue;
                    }
                    if (cp != ' ')
                        ink = 1;
                    if (blen + n > (int)sizeof(run) - 8) {
                        if (ink) {
                            wl_draw_text(w, &w->font, s.bold, s.italic, s.fg,
                                         p->gx + run_start * cw, base, run, blen);
                            ink = 0;
                        }
                        blen = 0;
                        run_start = k;
                    }
                    memcpy(run + blen, tmp, (size_t)n);
                    blen += n;
                }
                if (blen > 0 && ink) {
                    run[blen] = '\0';
                    wl_draw_text(w, &w->font, s.bold, s.italic, s.fg, p->gx + run_start * cw,
                                 base, run, blen);
                }
                if (rw > 0 && s.under) {
                    if (s.ulstyle == 1) {
                        wl_fill(w, rx, py + ch - 4, rw, 1, s.ul);
                        wl_fill(w, rx, py + ch - 1, rw, 1, s.ul);
                    } else if (s.ulstyle == 2) {
                        for (int xx = 0; xx < rw; xx += 4) {
                            wl_fill(w, rx + xx, py + ch - 3, 2, 1, s.ul);
                            wl_fill(w, rx + xx + 2, py + ch - 2, 2, 1, s.ul);
                        }
                    } else if (s.ulstyle == 3) {
                        for (int xx = 0; xx < rw; xx += 2)
                            wl_fill(w, rx + xx, py + ch - 2, 1, 1, s.ul);
                    } else if (s.ulstyle == 4) {
                        for (int xx = 0; xx < rw; xx += 6)
                            wl_fill(w, rx + xx, py + ch - 2, 3, 1, s.ul);
                    } else {
                        wl_fill(w, rx, py + ch - 2, rw, 1, s.ul);
                    }
                }
                if (rw > 0 && s.strike)
                    wl_fill(w, rx, py + asc + 1, rw, 1, s.fg);
            }
            x = xe;
        }
    }

    /* Markör */
    if (T->cursor_visible && T->view_off == 0 && w->blink_on && T->cx >= 0 && T->cx < T->cols &&
        T->cy >= 0 && T->cy < T->rows) {
        int px = p->gx + T->cx * cw;
        int py = p->gy + T->cy * ch;
        const char *shape = T->cursor_style == 1 ? "block" :
                            T->cursor_style == 2 ? "underline" :
                            T->cursor_style == 3 ? "ibeam" : w->app->config.cursor_shape;
        if (strcmp(shape, "ibeam") == 0) {
            wl_fill(w, px + 1, py, 2, ch, P->cursor);
        } else if (strcmp(shape, "underline") == 0) {
            wl_fill(w, px, py + ch - 2, cw, 2, P->cursor);
        } else {
            wl_fill(w, px, py, cw, ch, P->cursor);
            Cell *l = term_line(T, top + T->cy);
            if (l != NULL && T->cx < T->cols && l[T->cx].ch != 0 && l[T->cx].ch != ' ') {
                char tmp[4];
                int n = lt_utf8_encode(l[T->cx].ch, tmp);
                wl_draw_text(w, &w->font, 0, 0, T->colors[COLOR_DEF_BG], px, py + asc, tmp, n);
            }
        }
    }

    /* Rullningslist */
    int hist = term_hist_lines(T);
    if (hist > 0) {
        int th, maxpos, ty;
        wl_scroll_geom(p, T, &th, &maxpos, &ty);
        int sx = p->x + p->w - W_SB_W + 1;
        int sw = W_SB_W - 2;
        if (sw < 2)
            sw = 2;
        wl_fill(w, sx, ty, sw, th, wl_rgb_mix(P->bg, P->fg, 0.32));
    }

    /* Etiketter för snabblänkar */
    if (w->hint_mode && w->active == t && w->hints != NULL) {
        for (int i = 0; i < w->nhints; i++) {
            WlLinkHint *h = &w->hints[i];
            if (h->line < top || h->line >= top + T->rows)
                continue;
            int hy = (int)(h->line - top);
            int hx = h->col0;
            if (hx < 0)
                hx = 0;
            if (hx >= T->cols)
                hx = T->cols - 1;
            int rx = p->gx + hx * cw;
            int ry = p->gy + hy * ch;
            int lw = wl_text_w(w, &w->uifont, 0, h->label, -1) + 6;
            int lh = w->uifont.ch + 2;
            if (ry + lh > p->gy + p->gh)
                ry = p->gy + p->gh - lh;
            wl_fill(w, rx, ry, lw, lh, P->accent);
            wl_draw_text(w, &w->uifont, 0, 0, P->accent_fg, rx + 3, ry + 1 + w->uifont.asc,
                         h->label, -1);
        }
    }
}

static void
render_pane(WlWin *w, WlPane *p, const Pal *P)
{
    if (p == NULL)
        return;
    if (p->split) {
        render_pane(w, p->a, P);
        render_pane(w, p->b, P);
        if (p->dir == 0)
            wl_fill(w, p->a->x + p->a->w, p->y, W_DIV_W, p->h, P->border);
        else
            wl_fill(w, p->x, p->a->y + p->a->h, p->w, W_DIV_W, P->border);
        return;
    }
    if (p->term != NULL)
        render_term(w, p->term, P);
}

/* ------------------------------------------------------------------------- */
/* Ritning: meny, dialoger, rullgardinslistor                                */
/* ------------------------------------------------------------------------- */

static void
render_menu(WlWin *w, const Pal *P)
{
    wl_fill(w, w->menu_x, w->menu_y, w->menu_w, w->menu_h, P->panel);
    wl_fill(w, w->menu_x, w->menu_y, w->menu_w, 1, P->border);
    wl_fill(w, w->menu_x, w->menu_y + w->menu_h - 1, w->menu_w, 1, P->border);
    wl_fill(w, w->menu_x, w->menu_y, 1, w->menu_h, P->border);
    wl_fill(w, w->menu_x + w->menu_w - 1, w->menu_y, 1, w->menu_h, P->border);
    int y = w->menu_y + 3;
    for (int i = 0; i < w->nmenu; i++) {
        MenuItem *m = &w->menu[i];
        if (m->sep) {
            wl_fill(w, w->menu_x + 8, y + 3, w->menu_w - 16, 1, P->border);
            y += 7;
            continue;
        }
        if (i == w->menu_hover)
            wl_fill(w, w->menu_x + 2, y, w->menu_w - 4, 22, P->btn_hover);
        int base = y + (22 - w->uifont.ch) / 2 + w->uifont.asc;
        wl_draw_text(w, &w->uifont, 0, 0, P->fg, w->menu_x + 14, base, m->label, -1);
        y += 22;
    }
}

static void
render_dropdown(WlWin *w, const Pal *P)
{
    const char *items[32];
    int n = 0, x = 0, y = 0, wide = 0;
    if (!wl_dropdown_geom(w, items, &n, &x, &y, &wide))
        return;
    int h = n * 22;
    wl_fill(w, x, y, wide, h, P->panel);
    wl_fill(w, x, y, wide, 1, P->border);
    wl_fill(w, x, y + h - 1, wide, 1, P->border);
    wl_fill(w, x, y, 1, h, P->border);
    wl_fill(w, x + wide - 1, y, 1, h, P->border);
    const char *current = "";
    if (w->prefs_dd == 0)
        current = theme_get(w->draft.theme)->id;
    for (int i = 0; i < n; i++) {
        int selected = 0;
        if (w->prefs_dd == 0) {
            int ti = theme_filter_at(w->theme_filter, i);
            selected = ti >= 0 && strcmp(theme_at(ti)->id, current) == 0;
        } else if (w->prefs_dd == 1)
            selected = strcmp(items[i], w->draft.font_family) == 0;
        else if (w->prefs_dd == 2)
            selected = wl_cursor_shape_index(w->draft.cursor_shape) == i;
        else
            selected = wl_language_index(w->draft.language) == i;
        int iy = y + i * 22;
        if (i == w->prefs_dd_sel)
            wl_fill(w, x + 2, iy, wide - 4, 22, P->btn_hover);
        if (selected)
            wl_fill(w, x + 2, iy, wide - 4, 2, P->accent);
        int base = iy + (22 - w->uifont.ch) / 2 + w->uifont.asc;
        wl_draw_text(w, &w->uifont, 0, 0, selected ? P->accent_fg : P->fg, x + 8, base,
                     items[i], -1);
    }
}

static void
draw_switch(WlWin *w, const Pal *P, int x, int y, int on)
{
    int ww = 34, hh = 16;
    wl_fill(w, x, y, ww, hh, on ? P->accent : wl_rgb_mix(P->bg, P->fg, 0.28));
    int kx = on ? x + ww - 14 : x + 2;
    wl_fill(w, kx, y + 2, 12, hh - 4, on ? P->accent_fg : P->fg);
}

static void
render_prefs(WlWin *w, const Pal *P)
{
    WlPrefsLayout L;
    wl_prefs_layout(w, &L);
    wl_fill(w, L.px + 4, L.py + 4, L.pw, L.ph, wl_rgb_mix(P->bg, 0x000000, 0.35));
    wl_fill(w, L.px, L.py, L.pw, L.ph, P->panel);
    wl_fill(w, L.px, L.py, L.pw, 1, P->border);
    wl_fill(w, L.px, L.py + L.ph - 1, L.pw, 1, P->border);
    wl_fill(w, L.px, L.py, 1, L.ph, P->border);
    wl_fill(w, L.px + L.pw - 1, L.py, 1, L.ph, P->border);

    int lx = L.px + 20;
    int ua = w->uifont.asc;
    int uh = w->uifont.ch;
    int mid = (24 - uh) / 2 + ua;
    wl_draw_text(w, &w->uifont, 1, 0, P->fg, lx, L.py + 30, TR("Inställningar"), -1);
    wl_draw_text(w, &w->uifont, 1, 0, P->accent, lx, L.py + 52, TR("Utseende"), -1);
    wl_draw_text(w, &w->uifont, 1, 0, P->accent, lx, L.py + 237, TR("Beteende"), -1);
    wl_draw_text(w, &w->uifont, 1, 0, P->accent, lx, L.py + 462, TR("Start"), -1);

    /* Temafilter och förhandsvisning */
    wl_fill(w, L.filter_x, L.filter_y, L.filter_w, L.filter_h, P->entry);
    wl_fill(w, L.filter_x, L.filter_y + L.filter_h - 1, L.filter_w, 1,
            w->prefs_focus == 3 ? P->accent : P->border);
    if (w->theme_filter_len == 0 && w->prefs_focus != 3) {
        wl_draw_text(w, &w->uifont, 0, 0, P->dim, L.filter_x + 8, L.filter_y + mid,
                     TR("Filtrera teman…"), -1);
    } else {
        wl_draw_text(w, &w->uifont, 0, 0, P->fg, L.filter_x + 8, L.filter_y + mid,
                     w->theme_filter, w->theme_filter_len);
        if (w->prefs_focus == 3) {
            int cxp = L.filter_x + 8 + wl_text_w(w, &w->uifont, 0, w->theme_filter,
                                                 w->theme_filter_len);
            wl_fill(w, cxp, L.filter_y + 3, 1, L.filter_h - 6, P->fg);
        }
    }
    {
        const Theme *pv = theme_get(w->draft.theme);
        int vx = L.preview_x, vy = L.preview_y, vw = L.preview_w;
        uint32_t pbg = color_parse_hex(pv->bg, 0x000000);
        uint32_t pfg = color_parse_hex(pv->fg, 0xFFFFFF);
        uint32_t pcur = color_parse_hex(pv->cursor, 0xFFFFFF);
        wl_fill(w, vx, vy, vw, 36, pbg);
        wl_fill(w, vx + 6, vy + 9, 54, 4, pfg);
        wl_fill(w, vx + 6, vy + 19, 34, 3, pfg);
        wl_fill(w, vx + 68, vy + 8, 8, 13, pcur);
        for (int i = 0; i < 16; i++) {
            int col = i % 8, row = i / 8;
            wl_fill(w, vx + 6 + col * 25, vy + 44 + row * 20, 21, 14,
                    color_parse_hex(pv->palette[i], 0xCCCCCC));
        }
        wl_fill(w, vx, vy, vw, 1, P->border);
        wl_fill(w, vx, vy + 35, vw, 1, P->border);
        wl_fill(w, vx, vy, 1, 36, P->border);
        wl_fill(w, vx + vw - 1, vy, 1, 36, P->border);
    }

    wl_draw_text(w, &w->uifont, 0, 0, P->fg, lx, L.theme_y + mid, TR("Tema"), -1);
    draw_combo(w, P, L.theme_x, L.theme_y, L.theme_w, L.theme_h,
               theme_get(w->draft.theme)->label);
    wl_draw_text(w, &w->uifont, 0, 0, P->fg, lx, L.font_y + mid, TR("Teckensnitt"), -1);
    draw_combo(w, P, L.font_x, L.font_y, L.font_w, L.font_h, w->draft.font_family);
    int sy = L.size_y;
    draw_button(w, P, L.size_minus_x, sy, L.size_btn, 24, "−", 0);
    char num[16];
    snprintf(num, sizeof(num), "%d", w->draft.font_size);
    int tw = wl_text_w(w, &w->uifont, 0, num, -1);
    wl_draw_text(w, &w->uifont, 0, 0, P->fg, L.size_val_x + (L.size_val_w - tw) / 2, sy + mid,
                 num, -1);
    draw_button(w, P, L.size_plus_x, sy, L.size_btn, 24, "+", 0);
    wl_draw_text(w, &w->uifont, 0, 0, P->fg, lx, L.cur_y + mid, TR("Markörform"), -1);
    draw_combo(w, P, L.cur_x, L.cur_y, L.cur_w, L.cur_h,
               wl_cursor_shape_label(wl_cursor_shape_index(w->draft.cursor_shape)));
    wl_draw_text(w, &w->uifont, 0, 0, P->fg, lx, L.lang_y + mid, TR("Språk"), -1);
    draw_combo(w, P, L.lang_x, L.lang_y, L.lang_w, L.lang_h,
               wl_language_label(wl_language_index(w->draft.language)));

    static const char *const sw_labels[11] = {
        "Markören blinkar", "Fet text ger ljusare färg", "Kopiera vid markering",
        "Hörbar klocka", "Klickbara länkar", "Rulla vid ny utdata", "Rulla vid tangenttryck",
        "Tillåt OSC 52 (urklipp)", "Skrivbordsaviseringar", "Visuell klocka", "Återställ session",
    };
    int on[11] = {
        w->draft.cursor_blink, w->draft.bold_is_bright, w->draft.copy_on_select,
        w->draft.audible_bell, w->draft.hyperlinks, w->draft.scroll_on_output,
        w->draft.scroll_on_keystroke, w->draft.allow_osc52, w->draft.notifications,
        w->draft.visual_bell, w->draft.restore_session,
    };
    for (int i = 0; i < 11; i++) {
        int sby = L.sw_y[i] + (18 - uh) / 2 + ua;
        wl_draw_text(w, &w->uifont, 0, 0, P->fg, lx, sby, TR(sw_labels[i]), -1);
        draw_switch(w, P, L.sw_x, L.sw_y[i], on[i]);
    }

    wl_draw_text(w, &w->uifont, 0, 0, P->fg, lx, L.sb_y + mid, TR("Scrollback (rader)"), -1);
    draw_button(w, P, L.sb_minus_x, L.sb_y, L.sb_btn, 24, "−", 0);
    snprintf(num, sizeof(num), "%d", w->draft.scrollback);
    tw = wl_text_w(w, &w->uifont, 0, num, -1);
    wl_draw_text(w, &w->uifont, 0, 0, P->fg, L.sb_val_x + (L.sb_val_w - tw) / 2, L.sb_y + mid,
                 num, -1);
    draw_button(w, P, L.sb_plus_x, L.sb_y, L.sb_btn, 24, "+", 0);

    wl_draw_text(w, &w->uifont, 0, 0, P->fg, lx, L.shell_y + mid, TR("Skal"), -1);
    wl_fill(w, L.shell_x, L.shell_y, L.shell_w, L.shell_h, P->entry);
    wl_fill(w, L.shell_x, L.shell_y + L.shell_h - 1, L.shell_w, 1,
            w->prefs_focus == 1 ? P->accent : P->border);
    if (w->shell_len == 0 && w->prefs_focus != 1) {
        wl_draw_text(w, &w->uifont, 0, 0, P->dim, L.shell_x + 8, L.shell_y + mid,
                     TR("standard: $SHELL"), -1);
    } else {
        wl_clip_rect(w, L.shell_x, L.shell_y, L.shell_w, L.shell_h);
        wl_draw_text(w, &w->uifont, 0, 0, P->fg, L.shell_x + 8, L.shell_y + mid, w->shell_edit,
                     w->shell_len);
        if (w->prefs_focus == 1) {
            int cxp = L.shell_x + 8 + wl_text_w(w, &w->uifont, 0, w->shell_edit, w->shell_len);
            wl_fill(w, cxp, L.shell_y + 3, 1, L.shell_h - 6, P->fg);
        }
        wl_clip_clear(w);
    }


    /* Redigerare */
    wl_draw_text(w, &w->uifont, 0, 0, P->fg, lx, L.ed_y + mid, TR("Redigerare"), -1);
    wl_fill(w, L.ed_x, L.ed_y, L.ed_w, L.ed_h, P->entry);
    wl_fill(w, L.ed_x, L.ed_y + L.ed_h - 1, L.ed_w, 1,
            w->prefs_focus == 2 ? P->accent : P->border);
    if (w->editor_len == 0 && w->prefs_focus != 2) {
        wl_draw_text(w, &w->uifont, 0, 0, P->dim, L.ed_x + 8, L.ed_y + mid,
                     TR("standard: $VISUAL / $EDITOR"), -1);
    } else {
        wl_draw_text(w, &w->uifont, 0, 0, P->fg, L.ed_x + 8, L.ed_y + mid, w->editor_edit,
                     w->editor_len);
        if (w->prefs_focus == 2) {
            int cxp = L.ed_x + 8 + wl_text_w(w, &w->uifont, 0, w->editor_edit, w->editor_len);
            wl_fill(w, cxp, L.ed_y + 3, 1, L.ed_h - 6, P->fg);
        }
    }
    wl_draw_text(w, &w->uifont, 0, 0, P->fg, lx, L.osc_y + mid, TR("OSC 52-gräns (byte)"), -1);
    draw_button(w, P, L.osc_minus_x, L.osc_y, 24, 24, "−", 0);
    snprintf(num, sizeof(num), "%d", w->draft.osc52_max);
    tw = wl_text_w(w, &w->uifont, 0, num, -1);
    wl_draw_text(w, &w->uifont, 0, 0, P->fg, L.osc_val_x + (L.osc_val_w - tw) / 2, L.osc_y + mid, num, -1);
    draw_button(w, P, L.osc_plus_x, L.osc_y, 24, 24, "+", 0);
    wl_draw_text(w, &w->uifont, 0, 0, P->fg, lx, L.win_w_y + mid, TR("Fönsterbredd"), -1);
    draw_button(w, P, L.win_minus_x, L.win_w_y, 24, 24, "−", 0);
    snprintf(num, sizeof(num), "%d", w->draft.window_width);
    tw = wl_text_w(w, &w->uifont, 0, num, -1);
    wl_draw_text(w, &w->uifont, 0, 0, P->fg, L.win_val_x + (L.win_val_w - tw) / 2, L.win_w_y + mid, num, -1);
    draw_button(w, P, L.win_plus_x, L.win_w_y, 24, 24, "+", 0);
    wl_draw_text(w, &w->uifont, 0, 0, P->fg, lx, L.win_h_y + mid, TR("Fönsterhöjd"), -1);
    draw_button(w, P, L.win_minus_x, L.win_h_y, 24, 24, "−", 0);
    snprintf(num, sizeof(num), "%d", w->draft.window_height);
    tw = wl_text_w(w, &w->uifont, 0, num, -1);
    wl_draw_text(w, &w->uifont, 0, 0, P->fg, L.win_val_x + (L.win_val_w - tw) / 2, L.win_h_y + mid, num, -1);
    draw_button(w, P, L.win_plus_x, L.win_h_y, 24, 24, "+", 0);
    draw_button(w, P, L.reset_x, L.reset_y, L.reset_w, L.reset_h, TR("Återställ standard"), 0);

    draw_button(w, P, L.cancel_x, L.cancel_y, L.cancel_w, L.cancel_h, TR("Avbryt"), 0);
    draw_button(w, P, L.ok_x, L.ok_y, L.ok_w, L.ok_h, TR("Spara"), 1);
    {
        int fx = 0, fy = 0, fw = 0, fh = 0, have = 1;
        int f = w->prefs_focus;
        if (f == 0) { fx = L.theme_x; fy = L.theme_y; fw = L.theme_w; fh = L.theme_h; }
        else if (f == 1) { fx = L.shell_x; fy = L.shell_y; fw = L.shell_w; fh = L.shell_h; }
        else if (f == 2) { fx = L.ed_x; fy = L.ed_y; fw = L.ed_w; fh = L.ed_h; }
        else if (f == 3) { fx = L.filter_x; fy = L.filter_y; fw = L.filter_w; fh = L.filter_h; }
        else if (f == 4) { fx = L.font_x; fy = L.font_y; fw = L.font_w; fh = L.font_h; }
        else if (f == 5) { fx = L.cur_x; fy = L.cur_y; fw = L.cur_w; fh = L.cur_h; }
        else if (f == 6) { fx = L.lang_x; fy = L.lang_y; fw = L.lang_w; fh = L.lang_h; }
        else if (f == 7) { fx = L.sb_minus_x; fy = L.sb_y; fw = L.sb_plus_x + L.sb_btn - L.sb_minus_x; fh = 24; }
        else if (f >= 8 && f <= 18) { int i = f - 8; fx = L.sw_x - 3; fy = L.sw_y[i] - 3; fw = L.sw_w + 6; fh = 18; }
        else if (f == 19) { fx = L.osc_minus_x; fy = L.osc_y; fw = L.osc_plus_x + 24 - L.osc_minus_x; fh = 24; }
        else if (f == 20) { fx = L.win_minus_x; fy = L.win_w_y; fw = L.win_plus_x + 24 - L.win_minus_x; fh = 24; }
        else if (f == 21) { fx = L.win_minus_x; fy = L.win_h_y; fw = L.win_plus_x + 24 - L.win_minus_x; fh = 24; }
        else if (f == 22) { fx = L.reset_x; fy = L.reset_y; fw = L.reset_w; fh = L.reset_h; }
        else if (f == 23) { fx = L.ok_x; fy = L.ok_y; fw = L.ok_w; fh = L.ok_h; }
        else if (f == 24) { fx = L.cancel_x; fy = L.cancel_y; fw = L.cancel_w; fh = L.cancel_h; }
        else have = 0;
        if (have) {
            wl_fill(w, fx - 1, fy - 1, fw + 2, 2, P->accent);
            wl_fill(w, fx - 1, fy + fh - 1, fw + 2, 2, P->accent);
            wl_fill(w, fx - 1, fy - 1, 2, fh + 2, P->accent);
            wl_fill(w, fx + fw - 1, fy - 1, 2, fh + 2, P->accent);
        }
    }

    render_dropdown(w, P);
}

static int
button_pos_y(int py, int ph, int height)
{
    int by = py + ph - 40;
    if (by + 26 > height - 4)
        by = height - 30;
    if (by < py + 4)
        by = py + 4;
    return by;
}

static const char *const shortcut_rows[][2] = {
    {"Ny flik", "Ctrl+Skift+T"},
    {"Nytt fönster", "Ctrl+Skift+N"},
    {"Stäng panel", "Ctrl+Skift+W"},
    {"Stäng flik", "Ctrl+Skift+X"},
    {"Stäng fönster", "Ctrl+Skift+Q"},
    {"Byt flik", "Ctrl+Page Up / Ctrl+Page Down"},
    {"Välj flik 1–9", "Alt+1 … Alt+9"},
    {"Dela höger (sida vid sida)", "Ctrl+Skift+R"},
    {"Dela nedåt (ovanför/under)", "Ctrl+Skift+D"},
    {"Byt panel", "Ctrl+Skift+← / → / ↑ / ↓"},
    {"Kopiera", "Ctrl+Skift+C"},
    {"Klistra in", "Ctrl+Skift+V"},
    {"Markera allt", "Ctrl+Skift+A"},
    {"Sök", "Ctrl+Skift+F"},
    {"Nästa / föregående träff", "F3 / Skift+F3"},
    {"Öppna länk (snabblänkar)", "Ctrl+Skift+U"},
    {"Kopiera kommandots utdata", "Ctrl+Skift+O"},
    {"Synkronisera skrivning i fliken", "Ctrl+Skift+M"},
    {"Föregående / nästa kommandoprompt", "Alt+Page Up / Alt+Page Down"},
    {"Visa hjälp för Wayland-versionen", LIGHTTERM_CMD "-wayland --help"},
    {"Rensa scrollback", "Ctrl+Skift+K"},
    {"Zooma in / ut", "Ctrl++ / Ctrl+-"},
    {"Återställ zoom", "Ctrl+0"},
    {"Helskärm", "F11"},
    {"Inställningar", "Ctrl+,"},
    {"Tangentkommandon", "F1"},
};
#define N_SHORTCUTS ((int)(sizeof(shortcut_rows) / sizeof(shortcut_rows[0])))

static void
render_shortcuts(WlWin *w, const Pal *P)
{
    int pw = 560, ph = 54 + N_SHORTCUTS * 19 + 44;
    int px = (w->width - pw) / 2;
    if (px < 0)
        px = 0;
    int py = (w->height - ph) / 2;
    if (py < 4)
        py = 4;
    wl_fill(w, px + 4, py + 4, pw, ph, wl_rgb_mix(P->bg, 0x000000, 0.35));
    wl_fill(w, px, py, pw, ph, P->panel);
    wl_fill(w, px, py, pw, 1, P->border);
    wl_fill(w, px, py + ph - 1, pw, 1, P->border);
    wl_fill(w, px, py, 1, ph, P->border);
    wl_fill(w, px + pw - 1, py, 1, ph, P->border);
    wl_draw_text(w, &w->uifont, 1, 0, P->fg, px + 20, py + 28, TR("Tangentkommandon"), -1);
    for (int i = 0; i < N_SHORTCUTS; i++) {
        int by = py + 54 + i * 19;
        wl_draw_text(w, &w->uifont, 0, 0, P->fg, px + 20, by, TR(shortcut_rows[i][0]), -1);
        wl_draw_text(w, &w->uifont, 0, 0, P->dim, px + 300, by, TR(shortcut_rows[i][1]), -1);
    }
    int by = button_pos_y(py, ph, w->height);
    draw_button(w, P, px + pw - 20 - 80, by, 80, 26, TR("Stäng"), 1);
}

static void
render_about(WlWin *w, const Pal *P)
{
    int pw = 460, ph = 220;
    int px = (w->width - pw) / 2;
    if (px < 0)
        px = 0;
    int py = (w->height - ph) / 2;
    if (py < 4)
        py = 4;
    wl_fill(w, px + 4, py + 4, pw, ph, wl_rgb_mix(P->bg, 0x000000, 0.35));
    wl_fill(w, px, py, pw, ph, P->panel);
    wl_fill(w, px, py, pw, 1, P->border);
    wl_fill(w, px, py + ph - 1, pw, 1, P->border);
    wl_fill(w, px, py, 1, ph, P->border);
    wl_fill(w, px + pw - 1, py, 1, ph, P->border);
    int ua = w->uifont.asc;
    wl_draw_text(w, &w->uifont, 1, 0, P->fg, px + 20, py + 20 + ua, "LightTerm", -1);
    wl_draw_text(w, &w->uifont, 0, 0, P->dim, px + 20, py + 40 + ua,
                 "Version " LIGHTTERM_VERSION " · Wayland", -1);
    wl_draw_text(w, &w->uifont, 0, 0, P->fg, px + 20, py + 72 + ua,
                 TR("En lättviktig terminal för Linux med flikar, paneler,"), -1);
    wl_draw_text(w, &w->uifont, 0, 0, P->fg, px + 20, py + 92 + ua,
                 TR("sökning och teman."), -1);
    wl_draw_text(w, &w->uifont, 0, 0, P->dim, px + 20, py + 124 + ua,
                 TR("Copyright © 2026 LightTerm-bidragsgivare"), -1);
    wl_draw_text(w, &w->uifont, 0, 0, P->dim, px + 20, py + 144 + ua, TR("Licens: MIT"), -1);
    draw_button(w, P, px + pw - 20 - 80, button_pos_y(py, ph, w->height), 80, 26, TR("Stäng"),
                1);
}

static void
render_paste(WlWin *w, const Pal *P)
{
    WlPasteLayout L;
    wl_paste_layout(w, &L);
    wl_fill(w, L.px + 4, L.py + 4, L.pw, L.ph, wl_rgb_mix(P->bg, 0x000000, 0.35));
    wl_fill(w, L.px, L.py, L.pw, L.ph, P->panel);
    wl_fill(w, L.px, L.py, L.pw, 1, P->border);
    wl_fill(w, L.px, L.py + L.ph - 1, L.pw, 1, P->border);
    wl_fill(w, L.px, L.py, 1, L.ph, P->border);
    wl_fill(w, L.px + L.pw - 1, L.py, 1, L.ph, P->border);
    int ua = w->uifont.asc;
    wl_draw_text(w, &w->uifont, 1, 0, P->fg, L.px + 20, L.py + 22 + ua,
                 TR("Klistra in flera rader?"), -1);
    char txt[160];
    if (i18n_is_sv()) {
        snprintf(txt, sizeof(txt), "%d rader och %d tecken. Klistra in ändå?",
                 w->paste_lines + 1, w->paste_len);
    } else {
        snprintf(txt, sizeof(txt), "%d lines and %d characters. Paste anyway?",
                 w->paste_lines + 1, w->paste_len);
    }
    wl_draw_text(w, &w->uifont, 0, 0, P->fg, L.px + 20, L.py + 58 + ua, txt, -1);
    wl_draw_text(w, &w->uifont, 0, 0, P->dim, L.px + 20, L.py + 84 + ua,
                 TR("Retur = klistra in, Esc = avbryt"), -1);
    draw_button(w, P, L.cancel_x, L.cancel_y, L.bw, L.bh, TR("Avbryt"), 0);
    draw_button(w, P, L.ok_x, L.ok_y, L.bw, L.bh, TR("Klistra in"), 1);
    int bx = w->paste_focus ? L.ok_x : L.cancel_x;
    wl_fill(w, bx - 2, L.ok_y - 2, L.bw + 4, 2, P->accent);
    wl_fill(w, bx - 2, L.ok_y + L.bh, L.bw + 4, 2, P->accent);
    wl_fill(w, bx - 2, L.ok_y - 2, 2, L.bh + 4, P->accent);
    wl_fill(w, bx + L.bw, L.ok_y - 2, 2, L.bh + 4, P->accent);
}

/* ------------------------------------------------------------------------- */
/* Inklistring, markörval och fönstrets livscykel                            */
/* ------------------------------------------------------------------------- */

void
wl_win_paste_text(WlWin *w, const char *txt, size_t len)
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
        w->paste_focus = 1;
        w->dirty = 1;
        return;
    }
    term_paste(&w->active->term, txt, len);
    term_flush(&w->active->term);
    w->dirty = 1;
}


static void
render_rename(WlWin *w, const Pal *P)
{
    int bw = 440, bh = 132;
    if (bw > w->width - 20)
        bw = w->width - 20;
    int px = (w->width - bw) / 2, py = (w->height - bh) / 2;
    wl_fill(w, px + 4, py + 4, bw, bh, wl_rgb_mix(P->bg, 0x000000, 0.35));
    wl_fill(w, px, py, bw, bh, P->panel);
    wl_fill(w, px, py, bw, 1, P->border);
    wl_fill(w, px, py + bh - 1, bw, 1, P->border);
    wl_fill(w, px, py, 1, bh, P->border);
    wl_fill(w, px + bw - 1, py, 1, bh, P->border);
    int ua = w->uifont.asc;
    wl_draw_text(w, &w->uifont, 1, 0, P->fg, px + 18, py + 24 + ua, TR("Byt namn"), -1);
    wl_fill(w, px + 16, py + 42, bw - 32, 28, P->btn);
    wl_fill(w, px + 16, py + 69, bw - 32, 1, P->accent);
    wl_draw_text(w, &w->uifont, 0, 0, P->fg, px + 22, py + 50 + ua, w->rename_text, -1);
    int tw = wl_text_w(w, &w->uifont, 0, w->rename_text, -1);
    if (tw > bw - 60)
        tw = bw - 60;
    wl_fill(w, px + 23 + tw, py + 46, 1, 20, P->fg);
    wl_draw_text(w, &w->uifont, 0, 0, P->dim, px + 18, py + 96 + ua, TR("Retur = byt namn, Esc = avbryt"), -1);
}

static void
render_close(WlWin *w, const Pal *P)
{
    int bw = 420, bh = 128;
    if (bw > w->width - 20)
        bw = w->width - 20;
    int px = (w->width - bw) / 2, py = (w->height - bh) / 2;
    wl_fill(w, px + 4, py + 4, bw, bh, wl_rgb_mix(P->bg, 0x000000, 0.35));
    wl_fill(w, px, py, bw, bh, P->panel);
    wl_fill(w, px, py, bw, 1, P->border);
    wl_fill(w, px, py + bh - 1, bw, 1, P->border);
    wl_fill(w, px, py, 1, bh, P->border);
    wl_fill(w, px + bw - 1, py, 1, bh, P->border);
    int ua = w->uifont.asc;
    wl_draw_text(w, &w->uifont, 1, 0, P->fg, px + 18, py + 26 + ua, TR("Stäng?"), -1);
    wl_draw_text(w, &w->uifont, 0, 0, P->fg, px + 18, py + 58 + ua, TR("Barnprocessen körs fortfarande."), -1);
    wl_draw_text(w, &w->uifont, 0, 0, P->dim, px + 18, py + 92 + ua, TR("Retur = stäng, Esc = avbryt"), -1);
}

void
wl_win_paste_confirm(WlWin *w, int accept)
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

void
wl_sel_commit(WlWin *w, WlTerm *term, int force_clipboard)
{
    if (w == NULL || term == NULL || term->term.closing)
        return;
    char *txt = NULL;
    int len = term_sel_text(&term->term, &txt);
    if (len > 0 && txt != NULL) {
        wl_primary_selection_set(w->app, txt, len);
        if (force_clipboard || w->app->config.copy_on_select)
            wl_clipboard_set(w->app, txt, len);
    }
    free(txt);
}

void
wl_app_apply_settings(WlApp *app)
{
    app->theme = theme_get(app->config.theme);
    for (WlWin *w = app->windows; w != NULL; w = w->next) {
        w->zoom = app->config.font_size;
        wl_load_fonts(w, 0);
        for (WlTab *tb = w->tabs; tb != NULL; tb = tb->next) {
            WlPane *ps[64];
            int pn = 0;
            collect_panes(tb->root, ps, &pn, 64);
            for (int i = 0; i < pn; i++) {
                if (ps[i]->term != NULL) {
                    term_set_theme(&ps[i]->term->term, app->theme);
                    term_set_scrollback(&ps[i]->term->term, app->config.scrollback);
                    term_set_osc52_max(&ps[i]->term->term, (size_t)app->config.osc52_max);
                }
            }
        }
        if (!w->fullscreen && !w->maxed)
            wl_win_resize(w, app->config.window_width, app->config.window_height);
        wl_layout(w);
        if (w->search_visible)
            wl_search_changed(w);
        w->dirty = 1;
    }
}

/* ------------------------------------------------------------------------- */
/* Beständiga sessionsfönster: bygg fönstret från serverns layout            */
/* ------------------------------------------------------------------------- */

static const char *
lay_next_line(const char **pp, char *buf, size_t sz)
{
    const char *p = *pp;
    if (p == NULL || *p == '\0')
        return NULL;
    size_t n = 0;
    while (*p != '\0' && *p != '\n') {
        if (n + 1 < sz)
            buf[n++] = *p;
        p++;
    }
    if (*p == '\n')
        p++;
    *pp = p;
    while (n > 0 && buf[n - 1] == '\r')
        n--;
    buf[n] = '\0';
    return buf;
}

static int
sess_name_alive(char members[][SESS_NAME_MAX], int nmembers, const char *name)
{
    for (int i = 0; i < nmembers; i++)
        if (strcmp(members[i], name) == 0)
            return 1;
    return 0;
}

typedef struct {
    WlWin *w;
    WlTab *tab;
    char (*members)[SESS_NAME_MAX];
    int nmembers;
    int leaf_idx;
    int want_active;
    WlTerm *active_found;
} SessParse;

static WlPane *
sess_read_pane_lay(SessParse *sp, const char **pp, int depth)
{
    if (depth >= 64)
        return NULL;
    char line[PATH_MAX + SESS_NAME_MAX + 64];
    if (lay_next_line(pp, line, sizeof(line)) == NULL)
        return NULL;
    if (line[0] == 'L' && (line[1] == ' ' || line[1] == '\0')) {
        int idx = sp->leaf_idx++;
        const char *name = line[1] == ' ' ? line + 2 : "";
        WlPane *p = calloc(1, sizeof(*p));
        if (p == NULL)
            abort();
        p->ratio = 0.5;
        WlTerm *t = NULL;
        if (strcmp(name, "-") == 0) {
            const char *h = getenv("HOME");
            const char *dir = h != NULL ? h : "/";
            t = term_ui_new(sp->w, sp->tab, p, dir, NULL);
        } else if (name[0] != '\0' && session_name_valid(name) &&
                   sess_name_alive(sp->members, sp->nmembers, name)) {
            t = term_ui_new_bridge(sp->w, sp->tab, p, name, NULL);
        } else {
            free(p);
            return NULL;
        }
        p->term = t;
        if (idx == sp->want_active)
            sp->active_found = t;
        return p;
    }
    if (line[0] == 'S' && line[1] == ' ') {
        int dir = 0;
        double ratio = 0.5;
        if (sscanf(line + 2, "%d %lf", &dir, &ratio) != 2 || (dir != 0 && dir != 1))
            return NULL;
        if (!(ratio >= 0.05))
            ratio = 0.05;
        if (ratio > 0.95)
            ratio = 0.95;
        WlPane *spn = calloc(1, sizeof(*spn));
        if (spn == NULL)
            abort();
        spn->split = 1;
        spn->dir = dir;
        spn->ratio = ratio;
        WlPane *a = sess_read_pane_lay(sp, pp, depth + 1);
        WlPane *b = sess_read_pane_lay(sp, pp, depth + 1);
        if (a == NULL && b == NULL) {
            free(spn);
            return NULL;
        }
        if (a == NULL) {
            free(spn);
            return b;
        }
        if (b == NULL) {
            free(spn);
            return a;
        }
        spn->a = a;
        spn->b = b;
        a->parent = spn;
        b->parent = spn;
        return spn;
    }
    return NULL;
}

static int
session_bridge_cmd(char **cmd, const char **name_out, char ***extra_out)
{
    if (cmd == NULL || cmd[0] == NULL || cmd[1] == NULL || cmd[2] == NULL)
        return 0;
    if (strcmp(cmd[1], "--session-bridge") != 0)
        return 0;
    if (!session_name_valid(cmd[2]))
        return 0;
    *name_out = cmd[2];
    *extra_out = &cmd[3];
    return 1;
}

static WlWin *wl_window_new_session(WlApp *app, const char *cwd, const char *base,
                                    char **extra_cmd, int ww, int wh);

WlWin *
wl_window_new(WlApp *app, const char *cwd, char **cmd, int ww, int wh, int skip_tab)
{
    const char *sbase = NULL;
    char **extra = NULL;
    if (!skip_tab && session_bridge_cmd(cmd, &sbase, &extra))
        return wl_window_new_session(app, cwd, sbase, extra, ww, wh);
    WlWin *w = calloc(1, sizeof(*w));
    if (w == NULL)
        abort();
    w->app = app;
    w->zoom = app->config.font_size;
    w->prefs_dd = -1;
    w->drag = DRAG_NONE;
    w->blink_on = 1;
    w->focused = 0;
    w->width = ww > 0 ? ww : app->config.window_width;
    w->height = wh > 0 ? wh : app->config.window_height;
    if (w->width < 420)
        w->width = 420;
    if (w->height < 280)
        w->height = 280;

    wl_load_fonts(w, 0);
    w->next = app->windows;
    app->windows = w;
    wl_win_create_objects(w);
    wl_update_title(w);

    const char *home = getenv("HOME");
    const char *start = (cwd != NULL && wl_is_directory(cwd)) ? cwd : (home != NULL ? home : "/");
    if (!skip_tab)
        wl_add_tab(w, start, cmd);
    w->dirty = 1;
    return w;
}

static WlWin *
wl_window_new_session(WlApp *app, const char *cwd, const char *base, char **extra_cmd,
                       int ww, int wh)
{
    char members[SESS_MAX_MEMBERS][SESS_NAME_MAX];
    int nmembers = 0;
    char *lay = session_layout_get(base, members, SESS_MAX_MEMBERS, &nmembers);
    WlWin *w = wl_window_new(app, cwd, NULL, ww, wh, 1);
    snprintf(w->session, sizeof(w->session), "%s", base);
    int have_tab = 0;
    if (lay != NULL && lay[0] != '\0') {
        const char *p = lay;
        char line[320];
        int active = 0;
        const char *savep = p;
        if (lay_next_line(&p, line, sizeof(line)) != NULL && line[0] == 'A' && line[1] == ' ')
            active = atoi(line + 2);
        else
            p = savep;
        int tab_idx = 0;
        for (;;) {
            if (lay_next_line(&p, line, sizeof(line)) == NULL)
                break;
            if (strcmp(line, "E") == 0)
                break;
            if (line[0] != 'T' || line[1] != ' ')
                break;
            int aleaf = 0;
            char ename[256];
            ename[0] = '\0';
            sscanf(line + 2, "%d %255s", &aleaf, ename);
            WlTab *tab = calloc(1, sizeof(*tab));
            if (tab == NULL)
                abort();
            tab->win = w;
            if (ename[0] != '\0')
                lt_pct_decode(ename, tab->custom, sizeof(tab->custom));
            SessParse sp;
            memset(&sp, 0, sizeof(sp));
            sp.w = w;
            sp.tab = tab;
            sp.members = members;
            sp.nmembers = nmembers;
            sp.want_active = aleaf;
            sp.active_found = NULL;
            WlPane *root = sess_read_pane_lay(&sp, &p, 0);
            WlPane *ps[64];
            int pn = 0;
            if (root != NULL)
                collect_panes(root, ps, &pn, 64);
            if (root == NULL || pn == 0) {
                if (root != NULL)
                    pane_destroy(root);
                free(tab);
                continue;
            }
            root->parent = NULL;
            tab->root = root;
            tab->active = sp.active_found != NULL ? sp.active_found : ps[0]->term;
            tab->prev = w->last_tab;
            tab->next = NULL;
            if (w->last_tab != NULL)
                w->last_tab->next = tab;
            else
                w->tabs = tab;
            w->last_tab = tab;
            if (tab_idx == active)
                w->active_tab = tab;
            tab_idx++;
            have_tab = 1;
        }
    }
    free(lay);
    if (!have_tab) {
        WlTab *tab = calloc(1, sizeof(*tab));
        if (tab == NULL)
            abort();
        tab->win = w;
        WlPane *root = calloc(1, sizeof(*root));
        if (root == NULL)
            abort();
        root->ratio = 0.5;
        tab->root = root;
        root->term = term_ui_new_bridge(w, tab, root, base, extra_cmd);
        tab->active = root->term;
        tab->prev = NULL;
        tab->next = NULL;
        w->tabs = tab;
        w->last_tab = tab;
        w->active_tab = tab;
    } else if (w->active_tab == NULL) {
        w->active_tab = w->tabs;
    }
    wl_layout(w);
    if (w->active_tab != NULL && w->active_tab->active != NULL)
        wl_make_active(w, w->active_tab->active);
    wl_session_sync(w);
    w->dirty = 1;
    return w;
}

void
wl_win_resize(WlWin *w, int nw, int nh)
{
    if (w == NULL)
        return;
    if (nw < 100)
        nw = 100;
    if (nh < 80)
        nh = 80;
    if (nw == w->width && nh == w->height)
        return;
    w->width = nw;
    w->height = nh;
    wl_layout(w);
    w->dirty = 1;
}

void
wl_win_focus(WlWin *w, int focused)
{
    if (w == NULL)
        return;
    w->focused = focused ? 1 : 0;
    if (focused) {
        w->blink_on = 1;
        w->app->ti_win = w;
        wl_text_input_sync(w);
    } else {
        if (w->app->ti_win == w) {
            w->app->ti_win = NULL;
            wl_text_input_off(w->app);
        }
    }
    if (w->active != NULL && w->active->term.focus_report) {
        term_queue(&w->active->term, focused ? "\x1b[I" : "\x1b[O", 3);
        term_flush(&w->active->term);
    }
    w->dirty = 1;
}

/* Markerar ett rektangelområde (logiska koordinater) för omritning. */
void
wl_damage(WlWin *w, int x, int y, int ww, int hh)
{
    if (w == NULL || w->dirty || ww <= 0 || hh <= 0)
        return;
    if (x < 0) {
        ww += x;
        x = 0;
    }
    if (y < 0) {
        hh += y;
        y = 0;
    }
    if (x + ww > w->width)
        ww = w->width - x;
    if (y + hh > w->height)
        hh = w->height - y;
    if (ww <= 0 || hh <= 0)
        return;
    if (w->dmg_w <= 0) {
        w->dmg_x = x;
        w->dmg_y = y;
        w->dmg_w = ww;
        w->dmg_h = hh;
        return;
    }
    int x0 = w->dmg_x < x ? w->dmg_x : x;
    int y0 = w->dmg_y < y ? w->dmg_y : y;
    int x1 = w->dmg_x + w->dmg_w > x + ww ? w->dmg_x + w->dmg_w : x + ww;
    int y1 = w->dmg_y + w->dmg_h > y + hh ? w->dmg_y + w->dmg_h : y + hh;
    w->dmg_x = x0;
    w->dmg_y = y0;
    w->dmg_w = x1 - x0;
    w->dmg_h = y1 - y0;
    if ((long)w->dmg_w * w->dmg_h * 2 > (long)w->width * w->height) {
        w->dmg_x = 0;
        w->dmg_y = 0;
        w->dmg_w = w->width;
        w->dmg_h = w->height;
    }
}

void
wl_win_tick(WlWin *w, int blink_on)
{
    if (w == NULL)
        return;
    int b = blink_on ? 1 : 0;
    if (w->blink_on != b) {
        w->blink_on = b;
        if (w->overlay == OV_NONE && !w->popup && w->active != NULL &&
            w->active_tab != NULL && w->active->pane != NULL) {
            Term *T = &w->active->term;
            if (T->cursor_visible && T->view_off == 0 && w->cw > 0 && w->ch > 0) {
                WlPane *p = w->active->pane;
                int cx = p->gx + T->cx * w->cw;
                int cy = p->gy + T->cy * w->ch;
                wl_damage(w, cx - 2, cy - 1, w->cw + 4, w->ch + 2);
            }
        } else {
            w->dirty = 1;
        }
    }
}

static void
win_back_free(WlWin *w)
{
    if (w->back_cr != NULL) {
        cairo_destroy(w->back_cr);
        w->back_cr = NULL;
    }
    if (w->back != NULL) {
        cairo_surface_destroy(w->back);
        w->back = NULL;
    }
    free(w->back_data);
    w->back_data = NULL;
    w->back_w = w->back_h = 0;
}

void
wl_win_paint(WlWin *w, WlShmBuf *b)
{
    WlApp *app = w->app;
    Pal P;
    pal_make(app->theme, &P);
    int full = w->dirty || w->dmg_w <= 0;
    int lx = full ? 0 : w->dmg_x;
    int ly = full ? 0 : w->dmg_y;
    int lw = full ? w->width : w->dmg_w;
    int lh = full ? w->height : w->dmg_h;
    int px = (int)((long)lx * b->w / w->width);
    int py = (int)((long)ly * b->h / w->height);
    int px1 = (int)(((long)(lx + lw) * b->w + w->width - 1) / w->width);
    int py1 = (int)(((long)(ly + lh) * b->h + w->height - 1) / w->height);
    if (px1 > b->w)
        px1 = b->w;
    if (py1 > b->h)
        py1 = b->h;
    int pw = px1 - px, ph = py1 - py;
    if (pw < 1 || ph < 1)
        return;
    if (w->back == NULL || w->back_w != b->w || w->back_h != b->h) {
        win_back_free(w);
        w->back_data = calloc((size_t)b->w * (size_t)b->h, 4);
        if (w->back_data != NULL) {
            w->back = cairo_image_surface_create_for_data(w->back_data, CAIRO_FORMAT_ARGB32,
                                                          b->w, b->h, b->w * 4);
            if (cairo_surface_status(w->back) == CAIRO_STATUS_SUCCESS) {
                w->back_cr = cairo_create(w->back);
                w->back_w = b->w;
                w->back_h = b->h;
            } else {
                win_back_free(w);
            }
        }
        if (w->back_cr == NULL) {
            /* Ingen reservyta: rita hela fönstret direkt i bufferten. */
            lx = 0;
            ly = 0;
            lw = w->width;
            lh = w->height;
            px = 0;
            py = 0;
            pw = b->w;
            ph = b->h;
        }
    }
    int use_back = w->back_cr != NULL;
    cairo_t *cr = use_back ? w->back_cr : b->cr;
    w->cr = cr;
    cairo_save(cr);
    cairo_rectangle(cr, px, py, pw, ph);
    cairo_clip(cr);
    cairo_scale(cr, (double)b->w / (double)w->width, (double)b->h / (double)w->height);
    cairo_set_operator(cr, CAIRO_OPERATOR_SOURCE);
    if (app->config.opacity < 0.999)
        wl_fill_alpha(w, 0, 0, w->width, w->height, P.bg, 0.0);
    else
        wl_fill(w, 0, 0, w->width, w->height, P.bg);
    cairo_set_operator(cr, CAIRO_OPERATOR_OVER);
    render_header(w, &P);
    if (w->search_visible)
        render_search(w, &P);
    if (w->active_tab != NULL)
        render_pane(w, w->active_tab->max_pane != NULL ? w->active_tab->max_pane : w->active_tab->root, &P);
    if (w->popup)
        render_menu(w, &P);
    if (w->overlay == OV_PREFS)
        render_prefs(w, &P);
    else if (w->overlay == OV_SHORTCUTS)
        render_shortcuts(w, &P);
    else if (w->overlay == OV_ABOUT)
        render_about(w, &P);
    else if (w->overlay == OV_PASTE_CONFIRM)
        render_paste(w, &P);
    else if (w->overlay == OV_RENAME)
        render_rename(w, &P);
    else if (w->overlay == OV_CLOSE_CONFIRM)
        render_close(w, &P);
    if (w->bell_until > lt_now_ms())
        wl_fill(w, 0, 0, w->width, W_HDR_H, P.accent);
    cairo_restore(cr);
    if (use_back) {
        cairo_surface_flush(w->back);
        for (int row = 0; row < ph; row++) {
            memcpy(b->pix + (size_t)(py + row) * (size_t)b->stride + (size_t)px * 4,
                   w->back_data + (size_t)(py + row) * (size_t)w->back_w * 4 + (size_t)px * 4,
                   (size_t)pw * 4);
        }
    }
    cairo_surface_flush(b->surf);
    w->cr = NULL;
    w->last_px = px;
    w->last_py = py;
    w->last_pw = pw;
    w->last_ph = ph;
    w->last_lx = lx;
    w->last_ly = ly;
    w->last_lw = lw;
    w->last_lh = lh;
    w->dmg_w = 0;
    w->dirty = 0;
}

void
wl_win_back_release(WlWin *w)
{
    if (w != NULL)
        win_back_free(w);
}
