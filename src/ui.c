/* LightTerm – gränssnitt: fönster, flikar, paneler, teckensnitt, färger och
 * all ritning på X11 med Xlib och Xft.
 * SPDX-License-Identifier: MIT
 */
#include "ui.h"

#include <X11/Xatom.h>
#include <errno.h>
#include <fontconfig/fontconfig.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static XftFont *font_italic(App *app, LFont *f);
static XftFont *font_bold(App *app, LFont *f);
static void font_fallbacks_free(Win *w);

#define TR(s) tr(s)

/* ------------------------------------------------------------------------- */
/* Små hjälpare                                                              */
/* ------------------------------------------------------------------------- */

uint32_t
rgb_mix(uint32_t a, uint32_t b, double t)
{
    int ar = (int)((a >> 16) & 255), ag = (int)((a >> 8) & 255), ab = (int)(a & 255);
    int br = (int)((b >> 16) & 255), bg = (int)((b >> 8) & 255), bb = (int)(b & 255);
    int r = (int)(ar + (br - ar) * t + 0.5);
    int g = (int)(ag + (bg - ag) * t + 0.5);
    int bl = (int)(ab + (bb - ab) * t + 0.5);
    return ((uint32_t)r << 16) | ((uint32_t)g << 8) | (uint32_t)bl;
}

XftColor *
xcolor(App *app, uint32_t rgb)
{
    for (int i = 0; i < app->ncol; i++) {
        if (app->ccol[i].rgb == rgb)
            return &app->ccol[i].c;
    }
    if (app->ncol >= (int)(sizeof(app->ccol) / sizeof(app->ccol[0])))
        return &app->ccol[0].c;
    XRenderColor rc;
    rc.red = (unsigned short)(((rgb >> 16) & 255) * 0x101);
    rc.green = (unsigned short)(((rgb >> 8) & 255) * 0x101);
    rc.blue = (unsigned short)((rgb & 255) * 0x101);
    rc.alpha = 0xFFFF;
    int idx = app->ncol;
    XftColorAllocValue(app->dpy, app->visual, app->cmap, &rc, &app->ccol[idx].c);
    app->ccol[idx].rgb = rgb;
    app->ncol++;
    return &app->ccol[idx].c;
}

void
fill_rect(Win *w, int x, int y, int ww, int hh, uint32_t rgb)
{
    if (ww <= 0 || hh <= 0)
        return;
    XftDrawRect(w->draw, xcolor(w->app, rgb), x, y, (unsigned)ww, (unsigned)hh);
}

int
font_text_w(Display *dpy, XftFont *xf, const char *s, int len)
{
    if (dpy == NULL || xf == NULL || s == NULL || len == 0)
        return 0;
    XGlyphInfo gi;
    XftTextExtentsUtf8(dpy, xf, (const FcChar8 *)s, (unsigned)(len < 0 ? (int)strlen(s) : len), &gi);
    return gi.xOff;
}

int
text_w(Win *w, const LFont *f, int bold, const char *s, int len)
{
    if (s == NULL)
        return 0;
    if (len < 0)
        len = (int)strlen(s);
    if (len == 0)
        return 0;
    XGlyphInfo gi;
    XftFont *xf = bold ? font_bold(w->app, (LFont *)f) : f->reg;
    XftTextExtentsUtf8(w->app->dpy, xf, (const FcChar8 *)s, (unsigned)len, &gi);
    return gi.xOff;
}

void
draw_text(Win *w, const LFont *f, int bold, int italic, uint32_t rgb, int x, int baseline,
          const char *s, int len)
{
    if (s == NULL || s[0] == '\0')
        return;
    if (len < 0)
        len = (int)strlen(s);
    if (len <= 0)
        return;
    XftFont *xf = f->reg;
    if (bold)
        xf = font_bold(w->app, (LFont *)f);
    else if (italic)
        xf = font_italic(w->app, (LFont *)f);
    XftDrawStringUtf8(w->draw, xcolor(w->app, rgb), xf, x, baseline, (const FcChar8 *)s, len);
}

int
ellipsize(Win *w, const LFont *f, const char *s, int maxw, char *out, int outsz)
{
    if (outsz < 2)
        return 0;
    int len = (int)strlen(s);
    if (len > outsz - 1)
        len = outsz - 1;
    memcpy(out, s, (size_t)len);
    out[len] = '\0';
    if (text_w(w, f, 0, out, len) <= maxw)
        return len;
    static const char ell[] = "\xE2\x80\xA6";
    int ellw = font_text_w(w->app->dpy, f->reg, ell, 3);
    int n = len;
    while (n > 0) {
        n--;
        while (n > 0 && ((unsigned char)out[n] & 0xC0) == 0x80)
            n--;
        out[n] = '\0';
        if (n + 3 < outsz && text_w(w, f, 0, out, n) + ellw <= maxw) {
            memcpy(out + n, ell, 4);
            return n + 3;
        }
    }
    if (ellw <= maxw) {
        memcpy(out, ell, 4);
        return 3;
    }
    out[0] = '\0';
    return 0;
}

/* ------------------------------------------------------------------------- */
/* Teckensnitt                                                               */
/* ------------------------------------------------------------------------- */

static void
font_load(App *app, LFont *f, const char *family, int size)
{
    memset(f, 0, sizeof(*f));
    if (size < 4)
        size = 4;
    if (family == NULL || family[0] == '\0')
        family = "DejaVu Sans Mono";
    char pat[256];
    snprintf(pat, sizeof(pat), "%s:size=%d", family, size);
    f->reg = XftFontOpenName(app->dpy, app->screen, pat);
    if (f->reg == NULL) {
        snprintf(pat, sizeof(pat), "monospace:size=%d", size);
        f->reg = XftFontOpenName(app->dpy, app->screen, pat);
    }
    if (f->reg == NULL) {
        fprintf(stderr, "%s: %s\n", LIGHTTERM_NAME, TR("Kunde inte öppna något teckensnitt."));
        exit(1);
    }
    /* Fet och kursiv laddas först när de behövs, så att en vanlig terminal
     * inte drar in fler teckensnittsfiler i minnet än nödvändigt. */
    f->bold = NULL;
    f->ital = NULL;
    f->size = size;
    snprintf(f->family, sizeof(f->family), "%s", family);
    f->asc = f->reg->ascent;
    f->ch = f->reg->ascent + f->reg->descent;
    if (f->ch < 4)
        f->ch = 4;
    f->cw = f->reg->max_advance_width;
    if (f->cw < 2)
        f->cw = 8;
}

static XftFont *
font_bold(App *app, LFont *f)
{
    if (f->bold == NULL) {
        char pat[256];
        snprintf(pat, sizeof(pat), "%s:size=%d:weight=bold", f->family, f->size);
        f->bold = XftFontOpenName(app->dpy, app->screen, pat);
        if (f->bold == NULL)
            f->bold = f->reg;
    }
    return f->bold;
}

static XftFont *
font_italic(App *app, LFont *f)
{
    if (f->ital == NULL) {
        char pat[256];
        snprintf(pat, sizeof(pat), "%s:size=%d:slant=italic", f->family, f->size);
        f->ital = XftFontOpenName(app->dpy, app->screen, pat);
        if (f->ital == NULL)
            f->ital = f->reg;
    }
    return f->ital;
}

/* Hittar ett reservteckensnitt (t.ex. emoji eller symboler) för en kodpunkt. */
XftFont *
font_fallback(Win *w, uint32_t cp, int bold, int italic, int size)
{
    App *app = w->app;
    if (cp < 0x80 || app->dpy == NULL)
        return NULL;
    uint32_t key = cp ^ (bold ? 0x80000000u : 0) ^ (italic ? 0x40000000u : 0);
    for (int i = 0; i < w->nfb; i++) {
        if (w->fb_cp[i] == key)
            return w->fb[i];
    }
    FcPattern *pat = FcPatternCreate();
    if (pat == NULL)
        return NULL;
    FcCharSet *cs = FcCharSetCreate();
    if (cs == NULL) {
        FcPatternDestroy(pat);
        return NULL;
    }
    FcCharSetAddChar(cs, cp);
    FcPatternAddCharSet(pat, FC_CHARSET, cs);
    FcPatternAddInteger(pat, FC_WEIGHT, bold ? FC_WEIGHT_BOLD : FC_WEIGHT_REGULAR);
    FcPatternAddInteger(pat, FC_SLANT, italic ? FC_SLANT_ITALIC : FC_SLANT_ROMAN);
    FcPatternAddBool(pat, FC_SCALABLE, FcTrue);
    FcConfigSubstitute(NULL, pat, FcMatchPattern);
    FcDefaultSubstitute(pat);
    FcResult res;
    FcPattern *m = FcFontMatch(NULL, pat, &res);
    XftFont *out = NULL;
    if (m != NULL) {
        FcCharSet *got = NULL;
        FcChar8 *fam = NULL;
        if (FcPatternGetCharSet(m, FC_CHARSET, 0, &got) == FcResultMatch && got != NULL &&
            FcCharSetHasChar(got, cp) &&
            FcPatternGetString(m, FC_FAMILY, 0, &fam) == FcResultMatch && fam != NULL) {
            char name[320];
            snprintf(name, sizeof(name), "%s:size=%d:weight=%s:slant=%s", (const char *)fam, size,
                     bold ? "bold" : "regular", italic ? "italic" : "roman");
            out = XftFontOpenName(app->dpy, app->screen, name);
            if (out != NULL && !XftCharExists(app->dpy, out, cp)) {
                XftFontClose(app->dpy, out);
                out = NULL;
            }
        }
        FcPatternDestroy(m);
    }
    FcCharSetDestroy(cs);
    FcPatternDestroy(pat);
    if (out != NULL) {
        int slot;
        if (w->nfb < 32) {
            slot = w->nfb++;
        } else {
            slot = w->fb_next++ % 32;
            if (w->fb[slot] != NULL)
                XftFontClose(app->dpy, w->fb[slot]);
        }
        w->fb[slot] = out;
        w->fb_cp[slot] = key;
    }
    return out;
}

static void
font_fallbacks_free(Win *w)
{
    for (int i = 0; i < w->nfb; i++) {
        if (w->fb[i] != NULL)
            XftFontClose(w->app->dpy, w->fb[i]);
        w->fb[i] = NULL;
        w->fb_cp[i] = 0;
    }
    w->nfb = 0;
    w->fb_next = 0;
}

static void
font_free(App *app, LFont *f)
{
    if (f->ital != NULL && f->ital != f->reg)
        XftFontClose(app->dpy, f->ital);
    if (f->bold != NULL && f->bold != f->reg)
        XftFontClose(app->dpy, f->bold);
    if (f->reg != NULL)
        XftFontClose(app->dpy, f->reg);
    memset(f, 0, sizeof(*f));
}

void
win_load_fonts(Win *w, int terminal_only)
{
    App *app = w->app;
    Config *cfg = &app->config;
    const char *fam = cfg->font_family[0] != '\0' ? cfg->font_family : "DejaVu Sans Mono";
    font_fallbacks_free(w);
    if (!terminal_only) {
        font_free(app, &w->font);
        font_free(app, &w->uifont);
        font_load(app, &w->font, fam, (int)(w->zoom + 0.5));
        double us = cfg->ui_scale > 0 ? cfg->ui_scale : 1.0;
        int ufs = (int)(cfg->font_size * us + 0.5);
        if (ufs < 6) ufs = 6;
        if (ufs > 96) ufs = 96;
        font_load(app, &w->uifont, fam, ufs);
    } else {
        font_free(app, &w->font);
        font_load(app, &w->font, fam, (int)(w->zoom + 0.5));
    }
    w->cw = w->font.cw;
    w->ch = w->font.ch;
    w->asc = w->font.asc;
}

/* ------------------------------------------------------------------------- */
/* Palett                                                                    */
/* ------------------------------------------------------------------------- */

Pal
pal_make(const Theme *th)
{
    Pal P;
    memset(&P, 0, sizeof(P));
    for (int i = 0; i < 16; i++)
        P.pal[i] = color_parse_hex(th->palette[i], 0xCCCCCC);
    P.dark = th->dark;
    P.bg = color_parse_hex(th->bg, 0x000000);
    P.fg = color_parse_hex(th->fg, 0xFFFFFF);
    P.cursor = color_parse_hex(th->cursor, 0xFFFFFF);
    P.sel_bg = color_parse_hex(th->selection_bg, 0x444444);
    P.sel_fg = color_parse_hex(th->selection_fg, 0xFFFFFF);
    P.hdr = P.bg; /* sidhuvudet smälter in i terminalbakgrunden */
    P.hdr_active = rgb_mix(P.bg, P.fg, 0.12);
    P.panel = rgb_mix(P.bg, P.fg, 0.09);
    P.btn = rgb_mix(P.bg, P.fg, 0.13);
    P.btn_hover = rgb_mix(P.bg, P.fg, 0.22);
    P.entry = rgb_mix(P.bg, P.fg, 0.16);
    P.border = rgb_mix(P.bg, P.fg, 0.28);
    P.dim = rgb_mix(P.bg, P.fg, 0.55);
    P.accent = P.pal[4];
    {
        /* Läsbar text på accentfärgen: mörk text på ljusa accenter, annars vit. */
        int lum = (((P.accent >> 16) & 255) * 299 + ((P.accent >> 8) & 255) * 587 +
                   (P.accent & 255) * 114) / 1000;
        P.accent_fg = lum > 150 ? (P.dark ? P.bg : 0x101418) : 0xFFFFFF;
    }
    P.err = P.pal[1];
    P.hl_bg = P.pal[3];
    P.hl_fg = P.bg;
    return P;
}

void
win_pal(const App *app, Pal *P)
{
    *P = pal_make(app->theme);
}

/* ------------------------------------------------------------------------- */
/* Listor för inställningsdialogen                                           */
/* ------------------------------------------------------------------------- */

static const char *const font_families[] = {
    "DejaVu Sans Mono", "Liberation Mono", "Noto Sans Mono", "Ubuntu Mono",
    "Fira Code", "JetBrains Mono", "Source Code Pro", "Hack", "FreeMono",
    "Courier New",
};

int
font_family_count(void)
{
    return (int)(sizeof(font_families) / sizeof(font_families[0]));
}

const char *
font_family_at(int idx)
{
    if (idx < 0 || idx >= font_family_count())
        return "";
    return font_families[idx];
}

const char *
theme_label_at(int idx)
{
    const Theme *t = theme_at(idx);
    return t != NULL ? TR(t->label) : "";
}

static const char *const cursor_ids[3] = {"block", "ibeam", "underline"};
static const char *const cursor_labels[3] = {"Block", "I-balk", "Understrykning"};

int
cursor_shape_index(const char *shape)
{
    for (int i = 0; i < 3; i++) {
        if (shape != NULL && strcmp(shape, cursor_ids[i]) == 0)
            return i;
    }
    return 0;
}

const char *
cursor_shape_label(int idx)
{
    if (idx < 0 || idx >= 3)
        idx = 0;
    return TR(cursor_labels[idx]);
}

static const char *const language_ids[3] = {"auto", "en", "sv"};
static const char *const language_labels[3] = {"Automatisk", "English", "Svenska"};

int
language_index(const char *id)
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
language_id(int idx)
{
    if (idx < 0 || idx >= 3)
        return "auto";
    return language_ids[idx];
}

const char *
language_label(int idx)
{
    if (idx < 0 || idx >= 3)
        idx = 0;
    return TR(language_labels[idx]);
}

int
dropdown_geom(Win *w, const char **items, int *n, int *x, int *y, int *wide)
{
    if (w->prefs_dd < 0)
        return 0;
    PrefsLayout L;
    prefs_layout(w, &L);
    int cx, cy, cw, ch;
    if (w->prefs_dd == 0) {
        cx = L.theme_x; cy = L.theme_y; cw = L.theme_w; ch = L.theme_h;
        *n = theme_filter_count(w->theme_filter);
        for (int i = 0; i < *n && i < 32; i++) {
            int ti = theme_filter_at(w->theme_filter, i);
            items[i] = ti >= 0 ? theme_label_at(ti) : "";
        }
    } else if (w->prefs_dd == 1) {
        cx = L.font_x; cy = L.font_y; cw = L.font_w; ch = L.font_h;
        *n = font_family_count();
        for (int i = 0; i < *n && i < 16; i++)
            items[i] = font_family_at(i);
    } else if (w->prefs_dd == 2) {
        cx = L.cur_x; cy = L.cur_y; cw = L.cur_w; ch = L.cur_h;
        *n = 3;
        for (int i = 0; i < 3; i++)
            items[i] = cursor_shape_label(i);
    } else {
        cx = L.lang_x; cy = L.lang_y; cw = L.lang_w; ch = L.lang_h;
        *n = 3;
        for (int i = 0; i < 3; i++)
            items[i] = language_label(i);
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

/* ------------------------------------------------------------------------- */
/* Knappar och kombinationsrutor                                             */
/* ------------------------------------------------------------------------- */

void
draw_button(Win *w, const Pal *P, int x, int y, int ww, int hh, const char *label, int primary)
{
    fill_rect(w, x, y, ww, hh, primary ? P->accent : P->btn);
    int tw = text_w(w, &w->uifont, 0, label, -1);
    int base = y + (hh - w->uifont.ch) / 2 + w->uifont.asc;
    draw_text(w, &w->uifont, 0, 0, primary ? P->accent_fg : P->fg, x + (ww - tw) / 2, base, label, -1);
}

void
draw_combo(Win *w, const Pal *P, int x, int y, int ww, int hh, const char *text)
{
    fill_rect(w, x, y, ww, hh, P->entry);
    fill_rect(w, x, y + hh - 1, ww, 1, P->border);
    char tmp[160];
    ellipsize(w, &w->uifont, text, ww - 28, tmp, sizeof(tmp));
    int base = y + (hh - w->uifont.ch) / 2 + w->uifont.asc;
    draw_text(w, &w->uifont, 0, 0, P->fg, x + 8, base, tmp, -1);
    /* liten nedåtpil */
    int cx = x + ww - 14, cy = y + hh / 2 - 2;
    fill_rect(w, cx, cy, 7, 1, P->dim);
    fill_rect(w, cx + 1, cy + 1, 5, 1, P->dim);
    fill_rect(w, cx + 2, cy + 2, 3, 1, P->dim);
    fill_rect(w, cx + 3, cy + 3, 1, 1, P->dim);
}

/* ------------------------------------------------------------------------- */
/* Fönster och flikar: layout                                                */
/* ------------------------------------------------------------------------- */

int
is_directory(const char *path)
{
    if (path == NULL || path[0] == '\0')
        return 0;
    struct stat st;
    return stat(path, &st) == 0 && S_ISDIR(st.st_mode);
}

Win *
ui_find_win(App *app, Window xwin)
{
    for (Win *w = app->windows; w != NULL; w = w->next) {
        if (w->xwin == xwin)
            return w;
    }
    return NULL;
}

static void
collect_panes(Pane *p, Pane **arr, int *n, int max)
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

void
ui_collect_terms(App *app, Terminal **arr, int *n, int max)
{
    *n = 0;
    for (Win *w = app->windows; w != NULL; w = w->next) {
        for (Tab *tb = w->tabs; tb != NULL; tb = tb->next) {
            Pane *ps[64];
            int pn = 0;
            collect_panes(tb->root, ps, &pn, 64);
            for (int i = 0; i < pn && *n < max; i++) {
                if (ps[i]->term != NULL)
                    arr[(*n)++] = ps[i]->term;
            }
        }
    }
}

static void
layout_pane(Win *w, Pane *p, int x, int y, int ww, int hh)
{
    p->x = x;
    p->y = y;
    p->w = ww;
    p->h = hh;
    if (p->split) {
        if (p->dir == 0) {
            int avail = ww - DIV_W;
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
            layout_pane(w, p->b, x + a + DIV_W, y, avail - a, hh);
        } else {
            int avail = hh - DIV_W;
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
            layout_pane(w, p->b, x, y + a + DIV_W, ww, avail - a);
        }
        return;
    }
    Terminal *t = p->term;
    if (t == NULL)
        return;
    int padx = w->app->config.padding;
    int pada = w->app->config.padding / 2;
    int gw = ww - SB_W - padx;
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
win_layout(Win *w)
{
    if (w->cw < 1 || w->ch < 1)
        return;
    int top = HDR_H + (w->search_visible ? SEARCH_H : 0);
    int h = w->height - top;
    if (h < 1)
        h = 1;
    for (Tab *tb = w->tabs; tb != NULL; tb = tb->next) {
        layout_pane(w, tb->root, 0, top, w->width, h);
        if (tb == w->active_tab && tb->max_pane != NULL) {
            Pane *ps[64];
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

/* ------------------------------------------------------------------------- */
/* Skapa och stäng terminaler, flikar och fönster                            */
/* ------------------------------------------------------------------------- */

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
term_get_cwd(Terminal *t, char *buf, size_t sz)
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
                if (is_directory(buf))
                    return;
            }
        }
    }
    if (t->term.osc_cwd[0] != '\0' && is_directory(t->term.osc_cwd)) {
        snprintf(buf, sz, "%s", t->term.osc_cwd);
        return;
    }
    if (t->cwd[0] != '\0' && is_directory(t->cwd)) {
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
static Terminal *
term_ui_new_bridge(Win *w, Tab *tab, Pane *pane, const char *pane_name, char *const extra_cmd[])
{
    App *app = w->app;
    Terminal *t = calloc(1, sizeof(*t));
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
    argv[an++] = app->self_path[0] != '\0' ? app->self_path : (char *)LIGHTTERM_CMD;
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

static Terminal *
term_ui_new(Win *w, Tab *tab, Pane *pane, const char *cwd, char **cmd)
{
    App *app = w->app;
    if (cmd == NULL && w->session[0] != '\0') {
        char pname[SESS_NAME_MAX];
        if (session_new_pane_name(w->session, pname, sizeof(pname)) == 0)
            return term_ui_new_bridge(w, tab, pane, pname, NULL);
    }
    Terminal *t = calloc(1, sizeof(*t));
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
pane_destroy(Pane *p)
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
session_pane_write(Pane *p, char **buf, size_t *len, size_t *cap)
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
win_session_layout(Win *w)
{
    if (w == NULL || w->session[0] == '\0' || w->tabs == NULL)
        return NULL;
    char *buf = NULL;
    size_t len = 0, cap = 0;
    int active = 0, idx = 0;
    for (Tab *t = w->tabs; t != NULL; t = t->next, idx++)
        if (t == w->active_tab)
            active = idx;
    char line[320];
    snprintf(line, sizeof(line), "A %d\n", active);
    layout_buf_add(&buf, &len, &cap, line);
    for (Tab *t = w->tabs; t != NULL; t = t->next) {
        Pane *ps[64];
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
win_session_sync(Win *w)
{
    if (w == NULL || w->session[0] == '\0' || w->tabs == NULL)
        return;
    char *lay = win_session_layout(w);
    if (lay == NULL)
        return;
    (void)session_layout_set(w->session, lay, strlen(lay));
    free(lay);
}

static void
win_session_kill_panes(Win *w)
{
    for (Tab *t = w->tabs; t != NULL; t = t->next) {
        Pane *ps[64];
        int pn = 0;
        collect_panes(t->root, ps, &pn, 64);
        for (int i = 0; i < pn; i++) {
            if (ps[i]->term != NULL && ps[i]->term->sess[0] != '\0')
                (void)session_kill_pane(ps[i]->term->sess);
        }
    }
}

static void
tab_title_of(Tab *tab, char *out, size_t outsz)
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
        /* Håll plats för förloppet så att tabbens bredd räcker. */
        maxn = outsz - 1 - strlen(extra);
        if (maxn > 9)
            maxn = 9;
    }
    if (n > maxn) {
        n = maxn;
        /* dela inte ett UTF-8-tecken */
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
win_update_title(Win *w)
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
    XStoreName(w->app->dpy, w->xwin, buf);
    XChangeProperty(w->app->dpy, w->xwin, w->app->net_wm_name, w->app->utf8_string, 8,
                    PropModeReplace, (const unsigned char *)buf, (int)strlen(buf));
    w->dirty = 1;
}

void
win_make_active(Win *w, Terminal *t)
{
    if (w == NULL || t == NULL || t->term.closing)
        return;
    w->tab_scroll_manual = 0;
    if (t->tab != NULL)
        t->tab->activity = 0;
    if (w->active != t) {
        win_hint_stop(w);
        if (w->active != NULL)
            term_hl_clear(&w->active->term);
        w->active = t;
        t->tab->active = t;
        w->active_tab = t->tab;
        if (w->search_visible && w->search_len > 0 && !w->search_err && w->match_valid) {
            w->match_valid = 0;
            win_search_step(w, 0);
        }
    }
    win_update_title(w);
    if (w->app != NULL && !w->app->session_loading)
        w->app->session_dirty = 1;
    w->dirty = 1;
}

Tab *
win_add_tab(Win *w, const char *cwd_in, char **cmd)
{
    char cwd[PATH_MAX];
    if (cwd_in != NULL && is_directory(cwd_in))
        snprintf(cwd, sizeof(cwd), "%s", cwd_in);
    else if (w->active != NULL)
        term_get_cwd(w->active, cwd, sizeof(cwd));
    else {
        const char *h = getenv("HOME");
        snprintf(cwd, sizeof(cwd), "%s", h != NULL ? h : "/");
    }
    Tab *tab = calloc(1, sizeof(*tab));
    if (tab == NULL)
        abort();
    tab->win = w;
    Pane *root = calloc(1, sizeof(*root));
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

    win_layout(w);
    win_make_active(w, tab->active);
    win_session_sync(w);
    return tab;
}

void
win_close(Win *w)
{
    App *app = w->app;
    int was_session = w->session[0] != '\0';
    if (was_session && w->tabs != NULL) {
        if (getenv("LIGHTTERM_SESSION_KILL_ON_CLOSE") != NULL)
            win_session_kill_panes(w);
        else
            win_session_sync(w);
    }
    if (!w->fullscreen) {
        if (w->width >= 420 && w->height >= 280) {
            app->config.window_width = w->width;
            app->config.window_height = w->height;
        }
    }
    config_save(&app->config);

    Tab *tb = w->tabs;
    while (tb != NULL) {
        Tab *n = tb->next;
        pane_destroy(tb->root);
        free(tb);
        tb = n;
    }
    w->tabs = w->last_tab = w->active_tab = NULL;
    w->active = NULL;
    win_hint_stop(w);

    Win **pp = &app->windows;
    while (*pp != NULL && *pp != w)
        pp = &(*pp)->next;
    if (*pp == w)
        *pp = w->next;

    if (w->ic != NULL)
        XDestroyIC(w->ic);
    if (w->draw != NULL)
        XftDrawDestroy(w->draw);
    font_fallbacks_free(w);
    font_free(app, &w->font);
    font_free(app, &w->uifont);
    free(w->paste_buf);
    w->paste_buf = NULL;
    if (w->gc != 0)
        XFreeGC(app->dpy, w->gc);
    if (w->back != 0)
        XFreePixmap(app->dpy, w->back);
    XDestroyWindow(app->dpy, w->xwin);
    XSync(app->dpy, False);
    free(w);
    if (app->windows == NULL) {
        app->running = 0;
        if (!app->session_loading && !was_session)
            session_clear();
    } else if (!app->session_loading) {
        app->session_dirty = 1;
    }
}

void
win_close_tab(Win *w, Tab *tab)
{
    if (w == NULL || tab == NULL)
        return;
    Tab *nxt = tab->next != NULL ? tab->next : tab->prev;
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
        Pane *ps[64];
        int pn = 0;
        collect_panes(tab->root, ps, &pn, 64);
        for (int i = 0; i < pn; i++)
            if (ps[i]->term != NULL && ps[i]->term->sess[0] != '\0')
                (void)session_kill_pane(ps[i]->term->sess);
    }
    pane_destroy(tab->root);
    free(tab);
    if (w->tabs == NULL) {
        win_close(w);
        return;
    }
    if (w->active_tab == NULL && nxt != NULL)
        win_make_active(w, nxt->active);
    win_layout(w);
    win_session_sync(w);
    w->dirty = 1;
}

void
terminal_close(Terminal *t)
{
    if (t == NULL || t->term.closing)
        return;
    Win *w = t->win;
    Tab *tab = t->tab;
    Pane *leaf = t->pane;
    win_hint_stop(w);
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
        win_close_tab(w, tab);
        return;
    }
    Pane *parent = leaf->parent;
    Pane *sib = (parent->a == leaf) ? parent->b : parent->a;
    Pane *gp = parent->parent;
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

    Terminal *next = tab->active;
    if (next == NULL || next->term.closing) {
        Pane *ps[64];
        int pn = 0;
        collect_panes(tab->root, ps, &pn, 64);
        next = pn > 0 ? ps[0]->term : NULL;
    }
    tab->active = next;
    if (w->active_tab == tab)
        win_make_active(w, next);
    win_layout(w);
    win_session_sync(w);
    w->dirty = 1;
}

void
win_split(Win *w, int dir)
{
    Terminal *cur = w->active;
    if (cur == NULL || cur->term.closing)
        return;
    Tab *tab = cur->tab;
    Pane *leaf = cur->pane;
    char cwd[PATH_MAX];
    term_get_cwd(cur, cwd, sizeof(cwd));

    Pane *old_parent = leaf->parent;
    int was_first = (old_parent != NULL && old_parent->a == leaf);

    Pane *sp = calloc(1, sizeof(*sp));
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

    Pane *nl = calloc(1, sizeof(*nl));
    if (nl == NULL)
        abort();
    nl->parent = sp;
    nl->ratio = 0.5;
    sp->a = leaf;
    sp->b = nl;
    leaf->parent = sp;

    nl->term = term_ui_new(w, tab, nl, cwd, NULL);
    win_layout(w);
    win_make_active(w, nl->term);
    win_session_sync(w);
    w->dirty = 1;
}

void
win_zoom_step(Win *w, int delta)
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
    win_load_fonts(w, 1);
    win_layout(w);
    w->dirty = 1;
}

void
win_zoom_reset(Win *w)
{
    if (w == NULL)
        return;
    w->zoom = w->app->config.font_size;
    win_load_fonts(w, 1);
    win_layout(w);
    w->dirty = 1;
}

void
win_cycle_tab(Win *w, int dir)
{
    if (w == NULL || w->active_tab == NULL)
        return;
    Tab *cur = w->active_tab;
    Tab *next = dir > 0 ? cur->next : cur->prev;
    if (next == NULL)
        next = dir > 0 ? w->tabs : w->last_tab;
    if (next == cur || next == NULL)
        return;
    win_make_active(w, next->active);
}

void
win_select_tab(Win *w, int index)
{
    int i = 0;
    for (Tab *tb = w->tabs; tb != NULL; tb = tb->next, i++) {
        if (i == index) {
            win_make_active(w, tb->active);
            return;
        }
    }
}

void
win_focus_dir(Win *w, int dir)
{
    Tab *tab = w->active_tab;
    if (tab == NULL || w->active == NULL || tab->max_pane != NULL)
        return;
    Pane *from = w->active->pane;
    Pane *arr[64];
    int n = 0;
    collect_panes(tab->root, arr, &n, 64);
    double fx = from->x + from->w / 2.0;
    double fy = from->y + from->h / 2.0;
    Pane *best = NULL;
    double bestscore = 0;
    for (int i = 0; i < n; i++) {
        Pane *p = arr[i];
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
        win_make_active(w, best->term);
}

static void
apply_settings_panes(Terminal *t, App *app)
{
    term_set_theme(&t->term, app->theme);
    term_set_scrollback(&t->term, app->config.scrollback);
    term_set_osc52_max(&t->term, (size_t)app->config.osc52_max);
}

static void
apply_settings_tree(Pane *p, App *app)
{
    if (p == NULL)
        return;
    if (p->split) {
        apply_settings_tree(p->a, app);
        apply_settings_tree(p->b, app);
    } else if (p->term != NULL) {
        apply_settings_panes(p->term, app);
    }
}

static void
win_apply_opacity(Win *w)
{
    Display *dpy = w->app->dpy;
    if (dpy == NULL || w->xwin == 0)
        return;
    Atom op = XInternAtom(dpy, "_NET_WM_WINDOW_OPACITY", False);
    Atom cm = XInternAtom(dpy, "_NET_WM_CM_S0", False);
    int composited = XGetSelectionOwner(dpy, cm) != None;
    if (!composited || w->app->config.opacity >= 0.999) {
        XDeleteProperty(dpy, w->xwin, op);
        return;
    }
    unsigned long val = (unsigned long)(w->app->config.opacity * 4294967295.0);
    XChangeProperty(dpy, w->xwin, op, XA_CARDINAL, 32, PropModeReplace,
                    (unsigned char *)&val, 1);
}

void
win_apply_settings(App *app)
{
    app->theme = theme_get(app->config.theme);
    for (Win *w = app->windows; w != NULL; w = w->next) {
        win_apply_opacity(w);
        w->zoom = app->config.font_size;
        win_load_fonts(w, 0);
        for (Tab *tb = w->tabs; tb != NULL; tb = tb->next)
            apply_settings_tree(tb->root, app);
        if (!w->fullscreen && !w->maxed)
            XMoveResizeWindow(app->dpy, w->xwin, w->x, w->y,
                              (unsigned)app->config.window_width,
                              (unsigned)app->config.window_height);
        win_layout(w);
        if (w->search_visible)
            win_search_changed(w);
        w->dirty = 1;
    }
}

static int
has_wm(App *app)
{
    Atom a = XInternAtom(app->dpy, "_NET_SUPPORTING_WM_CHECK", True);
    if (a == None)
        return 0;
    Atom type;
    int format;
    unsigned long nitems, after;
    unsigned char *data = NULL;
    int found = 0;
    if (XGetWindowProperty(app->dpy, app->root, a, 0, 1, False, XA_WINDOW, &type, &format,
                           &nitems, &after, &data) == Success &&
        data != NULL) {
        if (nitems == 1 && type == XA_WINDOW && format == 32)
            found = 1;
        XFree(data);
    }
    return found;
}

void
win_toggle_maximize(Win *w)
{
    App *app = w->app;
    int on = !w->maxed;
    w->maxed = on;
    if (has_wm(app)) {
        Atom vert = XInternAtom(app->dpy, "_NET_WM_STATE_MAXIMIZED_VERT", False);
        Atom horz = XInternAtom(app->dpy, "_NET_WM_STATE_MAXIMIZED_HORZ", False);
        XEvent ev;
        memset(&ev, 0, sizeof(ev));
        ev.xclient.type = ClientMessage;
        ev.xclient.window = w->xwin;
        ev.xclient.message_type = app->net_wm_state;
        ev.xclient.format = 32;
        ev.xclient.data.l[0] = on ? 1 : 0;
        ev.xclient.data.l[1] = (long)vert;
        ev.xclient.data.l[2] = (long)horz;
        ev.xclient.data.l[3] = 1;
        XSendEvent(app->dpy, app->root, False, SubstructureRedirectMask | SubstructureNotifyMask,
                   &ev);
    } else if (on) {
        w->pre_x = w->x;
        w->pre_y = w->y;
        w->pre_w = w->width;
        w->pre_h = w->height;
        XMoveResizeWindow(app->dpy, w->xwin, 0, 0,
                          (unsigned)DisplayWidth(app->dpy, app->screen),
                          (unsigned)DisplayHeight(app->dpy, app->screen));
    } else {
        int pw = w->pre_w > 420 ? w->pre_w : 420;
        int ph = w->pre_h > 280 ? w->pre_h : 280;
        w->x = w->pre_x;
        w->y = w->pre_y;
        XMoveResizeWindow(app->dpy, w->xwin, w->x, w->y, (unsigned)pw, (unsigned)ph);
    }
    w->dirty = 1;
}

void
win_set_fullscreen(Win *w, int on)
{
    App *app = w->app;
    w->fullscreen = on ? 1 : 0;
    if (has_wm(app)) {
        XEvent ev;
        memset(&ev, 0, sizeof(ev));
        ev.xclient.type = ClientMessage;
        ev.xclient.window = w->xwin;
        ev.xclient.message_type = app->net_wm_state;
        ev.xclient.format = 32;
        ev.xclient.data.l[0] = on ? 1 : 0;
        ev.xclient.data.l[1] = (long)app->net_wm_state_fs;
        ev.xclient.data.l[2] = 0;
        ev.xclient.data.l[3] = 1;
        XSendEvent(app->dpy, app->root, False, SubstructureRedirectMask | SubstructureNotifyMask,
                   &ev);
    } else {
        if (on) {
            XMoveResizeWindow(app->dpy, w->xwin, 0, 0,
                              (unsigned)DisplayWidth(app->dpy, app->screen),
                              (unsigned)DisplayHeight(app->dpy, app->screen));
        } else {
            XMoveResizeWindow(app->dpy, w->xwin, w->x, w->y, (unsigned)app->config.window_width,
                              (unsigned)app->config.window_height);
        }
    }
    w->dirty = 1;
}

void
win_resize_back(Win *w, int nw, int nh)
{
    if (nw < 1)
        nw = 1;
    if (nh < 1)
        nh = 1;
    if (w->back != 0)
        XFreePixmap(w->app->dpy, w->back);
    w->back = XCreatePixmap(w->app->dpy, w->xwin, (unsigned)nw, (unsigned)nh,
                            (unsigned)w->app->depth);
    if (w->draw != NULL)
        XftDrawChange(w->draw, w->back);
    w->width = nw;
    w->height = nh;
}

static Win *
window_new_internal(App *app, const char *cwd, char **cmd, int skip_tab, int ww, int wh)
{
    Win *w = calloc(1, sizeof(*w));
    if (w == NULL)
        abort();
    w->app = app;
    w->zoom = app->config.font_size;
    w->prefs_dd = -1;
    w->drag = DRAG_NONE;
    w->blink_on = 1;
    w->focused = 1;

    int count = 0;
    for (Win *o = app->windows; o != NULL; o = o->next)
        count++;
    w->width = ww > 0 ? ww : app->config.window_width;
    w->height = wh > 0 ? wh : app->config.window_height;
    w->x = 60 + 28 * (count % 8);
    w->y = 50 + 28 * (count % 8);

    XSetWindowAttributes attrs;
    memset(&attrs, 0, sizeof(attrs));
    attrs.background_pixel = BlackPixel(app->dpy, app->screen);
    attrs.event_mask = ExposureMask | KeyPressMask | KeyReleaseMask | ButtonPressMask |
                       ButtonReleaseMask | PointerMotionMask | StructureNotifyMask |
                       FocusChangeMask | EnterWindowMask | LeaveWindowMask | PropertyChangeMask;
    w->xwin = XCreateWindow(app->dpy, app->root, w->x, w->y, (unsigned)w->width,
                            (unsigned)w->height, 0, app->depth, InputOutput, app->visual,
                            CWBackPixel | CWEventMask, &attrs);

    XSetWMProtocols(app->dpy, w->xwin, &app->wm_delete, 1);
    /* Xdnd: ta emot släppta filer (version 5). */
    {
        long xver = 5;
        XChangeProperty(app->dpy, w->xwin, app->xdnd_aware, XA_ATOM, 32, PropModeReplace,
                        (unsigned char *)&xver, 1);
    }
    XClassHint ch;
    ch.res_name = (char *)LIGHTTERM_CMD;
    ch.res_class = (char *)LIGHTTERM_CLASS;
    XSetClassHint(app->dpy, w->xwin, &ch);
    long pid = (long)getpid();
    XChangeProperty(app->dpy, w->xwin, app->net_wm_pid, XA_CARDINAL, 32, PropModeReplace,
                    (unsigned char *)&pid, 1);
    XSizeHints sh;
    memset(&sh, 0, sizeof(sh));
    sh.flags = PMinSize;
    sh.min_width = 420;
    sh.min_height = 280;
    XSetWMNormalHints(app->dpy, w->xwin, &sh);
    XStoreName(app->dpy, w->xwin, LIGHTTERM_NAME);

    w->gc = XCreateGC(app->dpy, w->xwin, 0, NULL);
    w->back = XCreatePixmap(app->dpy, w->xwin, (unsigned)w->width, (unsigned)w->height,
                            (unsigned)app->depth);
    w->draw = XftDrawCreate(app->dpy, w->back, app->visual, app->cmap);
    if (app->im != NULL) {
        w->ic = XCreateIC(app->im, XNInputStyle, XIMPreeditNothing | XIMStatusNothing,
                          XNClientWindow, w->xwin, XNFocusWindow, w->xwin, NULL);
    }

    win_load_fonts(w, 0);

    w->next = app->windows;
    app->windows = w;

    win_apply_opacity(w);
    XMapWindow(app->dpy, w->xwin);

    const char *home = getenv("HOME");
    const char *start = (cwd != NULL && is_directory(cwd)) ? cwd : (home != NULL ? home : "/");
    if (!skip_tab)
        win_add_tab(w, start, cmd);
    win_update_title(w);
    w->dirty = 1;
    return w;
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
    Win *w;
    Tab *tab;
    char (*members)[SESS_NAME_MAX];
    int nmembers;
    int leaf_idx;
    int want_active;
    Terminal *active_found;
} SessParse;

static Pane *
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
        Pane *p = calloc(1, sizeof(*p));
        if (p == NULL)
            abort();
        p->ratio = 0.5;
        Terminal *t = NULL;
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
        Pane *spn = calloc(1, sizeof(*spn));
        if (spn == NULL)
            abort();
        spn->split = 1;
        spn->dir = dir;
        spn->ratio = ratio;
        Pane *a = sess_read_pane_lay(sp, pp, depth + 1);
        Pane *b = sess_read_pane_lay(sp, pp, depth + 1);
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

static Win *
ui_window_new_session(App *app, const char *cwd, const char *base, char **extra_cmd)
{
    char members[SESS_MAX_MEMBERS][SESS_NAME_MAX];
    int nmembers = 0;
    char *lay = session_layout_get(base, members, SESS_MAX_MEMBERS, &nmembers);
    Win *w = window_new_internal(app, cwd, NULL, 1, 0, 0);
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
            Tab *tab = calloc(1, sizeof(*tab));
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
            Pane *root = sess_read_pane_lay(&sp, &p, 0);
            Pane *ps[64];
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
        Tab *tab = calloc(1, sizeof(*tab));
        if (tab == NULL)
            abort();
        tab->win = w;
        Pane *root = calloc(1, sizeof(*root));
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
    win_layout(w);
    if (w->active_tab != NULL && w->active_tab->active != NULL)
        win_make_active(w, w->active_tab->active);
    win_session_sync(w);
    return w;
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

Win *
ui_window_new(App *app, const char *cwd, char **cmd)
{
    const char *base = NULL;
    char **extra = NULL;
    if (session_bridge_cmd(cmd, &base, &extra))
        return ui_window_new_session(app, cwd, base, extra);
    return window_new_internal(app, cwd, cmd, 0, 0, 0);
}

/* ------------------------------------------------------------------------- */
/* Session: spara och återställ fönster, flikar och paneler                  */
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
session_clear(void)
{
    char path[700];
    session_path(path, sizeof(path));
    unlink(path);
}

static void
session_write_pane(FILE *fp, Pane *p)
{
    if (p == NULL)
        return;
    if (p->split) {
        fprintf(fp, "S %d %.4f\n", p->dir, p->ratio);
        session_write_pane(fp, p->a);
        session_write_pane(fp, p->b);
    } else if (p->term != NULL) {
        char cwd[PATH_MAX];
        term_get_cwd(p->term, cwd, sizeof(cwd));
        for (char *q = cwd; *q != '\0'; q++) {
            if (*q == '\n' || *q == '\r')
                *q = ' ';
        }
        fprintf(fp, "L %s\n", cwd);
    }
}

void
session_save(App *app)
{
    if (app == NULL || app->session_loading)
        return;
    app->session_dirty = 0;
    int local = 0;
    for (Win *w = app->windows; w != NULL; w = w->next) {
        if (w->hidden || w->tabs == NULL)
            continue;
        if (w->session[0] != '\0')
            win_session_sync(w);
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
    fprintf(fp, "lightterm-session 2\n");
    for (Win *w = app->windows; w != NULL; w = w->next) {
        if (w->hidden || w->tabs == NULL || w->session[0] != '\0')
            continue;
        int active = 0, idx = 0;
        for (Tab *t = w->tabs; t != NULL; t = t->next, idx++) {
            if (t == w->active_tab)
                active = idx;
        }
        fprintf(fp, "W %d %d %d\n", w->width, w->height, active);
        for (Tab *t = w->tabs; t != NULL; t = t->next) {
            Pane *ps[64];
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

static Pane *
session_read_pane(FILE *fp, Win *w, Tab *tab, Terminal **leaves, int *n, int depth)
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
        Pane *p = calloc(1, sizeof(*p));
        if (p == NULL)
            abort();
        p->ratio = 0.5;
        char dir[PATH_MAX];
        if (is_directory(line + 2)) {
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
        Pane *sp = calloc(1, sizeof(*sp));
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
session_restore(App *app)
{
    char path[700];
    session_path(path, sizeof(path));
    FILE *fp = fopen(path, "r");
    if (fp == NULL)
        return 0;
    char line[PATH_MAX + 64];
    int old_version = 0;
    if (fgets(line, sizeof(line), fp) == NULL ||
        (strncmp(line, "lightterm-session 1", 19) != 0 &&
         strncmp(line, "lightterm-session 2", 19) != 0)) {
        fclose(fp);
        return 0;
    }
    if (strncmp(line, "lightterm-session 1", 19) == 0)
        old_version = 1;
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
        Win *w = window_new_internal(app, NULL, NULL, 1, ww, wh);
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
            Tab *tab = calloc(1, sizeof(*tab));
            if (tab == NULL)
                abort();
            tab->win = w;
            if (ename[0] != '\0')
                lt_pct_decode(ename, tab->custom, sizeof(tab->custom));
            Terminal *leaves[64];
            int nleaves = 0;
            Pane *root = session_read_pane(fp, w, tab, leaves, &nleaves, 0);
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
            win_add_tab(w, NULL, NULL);
        } else {
            if (w->active_tab == NULL)
                w->active_tab = w->tabs;
            win_layout(w);
            win_make_active(w, w->active_tab->active);
        }
        wins++;
    }
    fclose(fp);
    app->session_loading = 0;
    app->session_dirty = 0;
    if (wins == 0)
        session_clear();
    else if (old_version == 1)
        app->session_dirty = 1; /* migrera till format 2 vid nästa sparning */
    return wins;
}

/* ------------------------------------------------------------------------- */
/* Layout för sidhuvud, sökfält och inställningar                            */
/* ------------------------------------------------------------------------- */

void
hdr_find_rect(Win *w, int *x, int *y, int *ww, int *hh)
{
    *ww = 24;
    *hh = 24;
    *x = w->width - 146;
    *y = (HDR_H - 24) / 2;
}

void
hdr_menu_rect(Win *w, int *x, int *y, int *ww, int *hh)
{
    *ww = 24;
    *hh = 24;
    *x = w->width - 118;
    *y = (HDR_H - 24) / 2;
}

void
hdr_winbtn_rect(Win *w, int which, int *x, int *y, int *ww, int *hh)
{
    int cx = w->width - 78 + which * 28;
    int cy = HDR_H / 2;
    *x = cx - 10;
    *y = cy - 10;
    *ww = 20;
    *hh = 20;
}

int
header_tabs_layout(Win *w, Tab **tabs, int *xs, int *ws, int *cxs, int *plus_x)
{
    int fx, fy, fw, fh;
    hdr_find_rect(w, &fx, &fy, &fw, &fh);
    int x0 = 56;
    int avail = fx - 8 - x0;
    if (avail < 60)
        avail = 60;
    Tab *all[32];
    int n = 0;
    for (Tab *t = w->tabs; t != NULL && n < 32; t = t->next)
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
        tab_title_of(all[i], title, sizeof(title));
        int tw = text_w(w, &w->uifont, 0, title, -1);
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
search_layout(Win *w, SearchLayout *r)
{
    int y = HDR_H;
    int right = w->width - 6;
    r->bs = 22;
    r->by = y + (SEARCH_H - 22) / 2;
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
        sw = text_w(w, &w->uifont, 0, w->search_status, -1) + 8;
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
prefs_layout(Win *w, PrefsLayout *L)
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

/* ------------------------------------------------------------------------- */
/* Ritning: sidhuvud, sökfält, terminaler                                    */
/* ------------------------------------------------------------------------- */

static void
hdr_disc(Win *w, int cx, int cy, int r, uint32_t rgb)
{
    for (int dy = -r; dy <= r; dy++) {
        int dx = 0;
        while (dx < r && (dx + 1) * (dx + 1) + dy * dy <= r * r)
            dx++;
        while (dx > 0 && dx * dx + dy * dy > r * r)
            dx--;
        fill_rect(w, cx - dx, cy + dy, 2 * dx + 1, 1, rgb);
    }
}

static void
render_header(Win *w, const Pal *P)
{
    fill_rect(w, 0, 0, w->width, HDR_H, P->hdr);
    int cy = HDR_H / 2;
    int base = (HDR_H - w->uifont.ch) / 2 + w->uifont.asc;
    uint32_t ico = rgb_mix(P->bg, P->fg, 0.80);

    /* Ny flik: sida med plus */
    int ix = 14, iy = cy - 8;
    fill_rect(w, ix + 2, iy, 12, 1, ico);
    fill_rect(w, ix + 2, iy + 15, 12, 1, ico);
    fill_rect(w, ix, iy + 2, 1, 12, ico);
    fill_rect(w, ix + 15, iy + 2, 1, 12, ico);
    fill_rect(w, ix + 1, iy + 1, 1, 1, ico);
    fill_rect(w, ix + 1, iy + 14, 1, 1, ico);
    fill_rect(w, ix + 14, iy + 1, 1, 1, ico);
    fill_rect(w, ix + 14, iy + 14, 1, 1, ico);
    fill_rect(w, ix + 4, iy + 8, 8, 1, ico);
    fill_rect(w, ix + 8, iy + 4, 1, 8, ico);
    /* liten nedåtpil bredvid */
    fill_rect(w, 41, cy - 2, 7, 1, ico);
    fill_rect(w, 42, cy - 1, 5, 1, ico);
    fill_rect(w, 43, cy, 3, 1, ico);
    fill_rect(w, 44, cy + 1, 1, 1, ico);

    /* Sökikon */
    int sx = w->width - 134;
    hdr_disc(w, sx, cy - 1, 5, ico);
    hdr_disc(w, sx, cy - 1, 4, P->hdr);
    for (int k = 0; k < 4; k++)
        fill_rect(w, sx + 4 + k, cy + 2 + k, 1, 2, ico);

    /* Meny: tre prickar */
    int dx = w->width - 106;
    for (int k = -1; k <= 1; k++)
        hdr_disc(w, dx, cy + k * 6, 2, ico);

    /* Fönsterknappar: gul, grön, rosa */
    static const uint32_t wb_col[3] = {0xf9e2af, 0xa6e3a1, 0xf38ba8};
    for (int i = 0; i < 3; i++)
        hdr_disc(w, w->width - 78 + i * 28, cy, 7, wb_col[i]);

    Tab *tabs[32];
    int xs[32], ws[32], cxs[32], plus_x;
    int n = header_tabs_layout(w, tabs, xs, ws, cxs, &plus_x);
    if (n == 1 && tabs[0] != NULL) {
        char raw[160], title[160];
        tab_title_of(tabs[0], raw, sizeof(raw));
        int left = 56;
        int availw = (w->width - 146 - 6) - left;
        if (availw > 0) {
            ellipsize(w, &w->uifont, raw, availw, title, sizeof(title));
            int tw = text_w(w, &w->uifont, 1, title, -1);
            int tx = left + (availw - tw) / 2;
            draw_text(w, &w->uifont, 1, 0, P->fg, tx, base, title, -1);
            if (tabs[0]->activity)
                fill_rect(w, tx + tw + 8, cy - 3, 6, 6,
                          tabs[0]->activity == 2 ? P->err : P->accent);
        }
        return;
    }
    for (int i = 0; i < n; i++) {
        int active = tabs[i] == w->active_tab;
        if (active)
            fill_rect(w, xs[i], 5, ws[i], HDR_H - 11, P->hdr_active);
        char raw[160], title[160];
        tab_title_of(tabs[i], raw, sizeof(raw));
        ellipsize(w, &w->uifont, raw, ws[i] - 32, title, sizeof(title));
        draw_text(w, &w->uifont, 0, 0, active ? P->fg : P->dim, xs[i] + 8, base, title, -1);
        if (tabs[i]->activity)
            fill_rect(w, cxs[i] - 11, cy - 3, 6, 6, tabs[i]->activity == 2 ? P->err : P->accent);
        draw_text(w, &w->uifont, 0, 0, active ? P->fg : P->dim, cxs[i] + 3, base, "×", -1);
    }
}

static void
render_search(Win *w, const Pal *P)
{
    int y = HDR_H;
    fill_rect(w, 0, y, w->width, SEARCH_H, P->hdr);
    fill_rect(w, 0, y + SEARCH_H - 1, w->width, 1, P->border);

    SearchLayout r;
    search_layout(w, &r);
    fill_rect(w, r.ex, r.ey, r.ew, r.eh, P->entry);
    fill_rect(w, r.ex, r.ey + r.eh - 1, r.ew, 1, w->search_focus ? P->accent : P->border);
    int base = r.ey + (r.eh - w->uifont.ch) / 2 + w->uifont.asc;
    if (w->search_len == 0) {
        draw_text(w, &w->uifont, 0, 0, P->dim, r.ex + 8, base, TR("Sök i terminalen"), -1);
    } else {
        XRectangle clip;
        clip.x = (short)r.ex;
        clip.y = (short)r.ey;
        clip.width = (unsigned short)r.ew;
        clip.height = (unsigned short)r.eh;
        XftDrawSetClipRectangles(w->draw, 0, 0, &clip, 1);
        draw_text(w, &w->uifont, 0, 0, P->fg, r.ex + 8, base, w->search_text, w->search_len);
        XftDrawSetClip(w->draw, None);
        if (w->search_focus) {
            char pre[256];
            int n = w->search_cur;
            if (n > w->search_len)
                n = w->search_len;
            if (n > 255)
                n = 255;
            memcpy(pre, w->search_text, (size_t)n);
            pre[n] = '\0';
            int cx = r.ex + 8 + text_w(w, &w->uifont, 0, pre, n);
            fill_rect(w, cx, r.ey + 3, 1, r.eh - 6, P->fg);
        }
    }
    if (w->search_status[0] != '\0') {
        char st[80];
        ellipsize(w, &w->uifont, w->search_status, r.sw - 4, st, sizeof(st));
        draw_text(w, &w->uifont, 0, 0, w->search_err ? P->err : P->dim, r.sx + 4, base, st, -1);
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
        fill_rect(w, btns[i].x, r.by, btns[i].ww, 22, btns[i].on ? P->accent : P->btn);
        int tw = text_w(w, &w->uifont, 0, btns[i].label, -1);
        draw_text(w, &w->uifont, 0, 0, btns[i].on ? P->accent_fg : P->fg,
                  btns[i].x + (btns[i].ww - tw) / 2, r.by + (22 - w->uifont.ch) / 2 + w->uifont.asc,
                  btns[i].label, -1);
    }
}

typedef struct {
    uint32_t fg, bg, ul;
    int bold, italic, under, strike, ulstyle;
} Style;

static Style
style_for(Win *w, const Pal *P, Term *T, const Cell *c, int selected, int hl)
{
    uint32_t fg = T->colors[c->fg];
    uint32_t bg = T->colors[c->bg];
    int flags = c->flags;
    if ((flags & F_BOLD) && w->app->config.bold_is_bright && c->fg < 8)
        fg = T->colors[c->fg + 8];
    if (flags & F_DIM)
        fg = rgb_mix(fg, bg, 0.5);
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

/* Bildbaserad emoji-reserv: ritar en inbyggd 16x16-bild i cellen. */
static int
draw_emoji_sprite(Win *w, uint32_t cp, int x, int y, int ww, int hh)
{
    const char *const *rows = NULL;
    if (ww <= 0 || hh <= 0 || !lt_emoji_art(cp, &rows))
        return 0;
    for (int ry = 0; ry < 16; ry++) {
        int y0 = y + ry * hh / 16;
        int y1 = y + (ry + 1) * hh / 16;
        const char *r = rows[ry];
        int rx = 0;
        while (rx < 16) {
            uint32_t col = lt_emoji_pixel(r[rx]);
            int rx1 = rx + 1;
            while (rx1 < 16 && lt_emoji_pixel(r[rx1]) == col)
                rx1++;
            if (col != 0) {
                int x0 = x + rx * ww / 16;
                int x1 = x + rx1 * ww / 16;
                fill_rect(w, x0, y0, x1 - x0, y1 - y0, col);
            }
            rx = rx1;
        }
    }
    return 1;
}

static unsigned long
pack_pixel(Visual *vis, unsigned r, unsigned g, unsigned b)
{
    int rs = 0, gs = 0, bs = 0;
    unsigned long m = vis->red_mask;
    while (m != 0 && (m & 1ul) == 0) { m >>= 1; rs++; }
    m = vis->green_mask;
    while (m != 0 && (m & 1ul) == 0) { m >>= 1; gs++; }
    m = vis->blue_mask;
    while (m != 0 && (m & 1ul) == 0) { m >>= 1; bs++; }
    return (((unsigned long)r << rs) & vis->red_mask) |
           (((unsigned long)g << gs) & vis->green_mask) |
           (((unsigned long)b << bs) & vis->blue_mask);
}

static void
draw_images_x11(Win *w, Term *T, Pane *p, long top)
{
    if (T->in_alt || T->images == NULL || w->cw < 1 || w->ch < 1 || w->back == 0)
        return;
    Display *dpy = w->app->dpy;
    GC gc = XCreateGC(dpy, w->back, 0, NULL);
    if (gc == NULL)
        return;
    uint32_t bg = T->colors[COLOR_DEF_BG];
    unsigned br = (bg >> 16) & 255, bgc = (bg >> 8) & 255, bb = bg & 255;
    int px0 = p->gx, py0 = p->gy, px1 = p->gx + p->gw, py1 = p->gy + p->gh;
    for (TermImage *im = T->images; im != NULL; im = im->next) {
        int iw = im->w, ih = im->h;
        if (iw <= 0 || ih <= 0 || im->rgba == NULL)
            continue;
        int ix = p->gx + im->col * w->cw;
        int iy = p->gy + (int)(im->line - top) * w->ch;
        int dx0 = ix > px0 ? ix : px0;
        int dy0 = iy > py0 ? iy : py0;
        int dx1 = ix + iw < px1 ? ix + iw : px1;
        int dy1 = iy + ih < py1 ? iy + ih : py1;
        if (dx0 >= dx1 || dy0 >= dy1)
            continue;
        uint32_t *pix = malloc((size_t)iw * (size_t)ih * sizeof(uint32_t));
        if (pix == NULL)
            continue;
        for (int y = 0; y < ih; y++) {
            for (int x = 0; x < iw; x++) {
                const unsigned char *s = &im->rgba[((size_t)y * (size_t)iw + (size_t)x) * 4];
                unsigned a = s[3];
                unsigned r = (s[0] * a + br * (255 - a)) / 255;
                unsigned g = (s[1] * a + bgc * (255 - a)) / 255;
                unsigned b = (s[2] * a + bb * (255 - a)) / 255;
                pix[(size_t)y * (size_t)iw + (size_t)x] =
                    (uint32_t)pack_pixel(w->app->visual, r, g, b);
            }
        }
        XImage *xi = XCreateImage(dpy, w->app->visual, (unsigned)w->app->depth,
                                  ZPixmap, 0, (char *)pix, (unsigned)iw, (unsigned)ih,
                                  32, iw * 4);
        if (xi != NULL) {
            XPutImage(dpy, w->back, gc, xi, dx0 - ix, dy0 - iy,
                      dx0, dy0, (unsigned)(dx1 - dx0), (unsigned)(dy1 - dy0));
            XDestroyImage(xi);
        } else {
            free(pix);
        }
    }
    XFreeGC(dpy, gc);
}

static void
render_term(Win *w, Terminal *t, const Pal *P)
{
    Term *T = &t->term;
    Pane *p = t->pane;
    uint32_t defbg = T->colors[COLOR_DEF_BG];
    fill_rect(w, p->x, p->y, p->w, p->h, defbg);
    int cw = w->cw, ch = w->ch, asc = w->asc;
    if (cw < 1 || ch < 1)
        return;
    long top = term_top_line(T);
    draw_images_x11(w, T, p, top);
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
                fill_rect(w, rx, py, rw, ch, s.bg);

            XftFont *basef = s.bold ? font_bold(w->app, &w->font) :
                             s.italic ? font_italic(w->app, &w->font) : w->font.reg;
            if (wide) {
                if (c->ch != 0 && c->ch != ' ') {
                    char tmp[4];
                    int n = lt_utf8_encode(c->ch, tmp);
                    if (XftCharExists(w->app->dpy, basef, c->ch)) {
                        draw_text(w, &w->font, s.bold, s.italic, s.fg, rx, base, tmp, n);
                    } else {
                        XftFont *fb = font_fallback(w, c->ch, s.bold, s.italic,
                                                    (int)(w->zoom + 0.5));
                        if (fb != NULL) {
                            XGlyphInfo gi;
                            XftTextExtentsUtf8(w->app->dpy, fb, (const FcChar8 *)tmp, (unsigned)n,
                                               &gi);
                            int fx = rx + (rw - gi.xOff) / 2;
                            if (fx < rx)
                                fx = rx;
                            XftDrawStringUtf8(w->draw, xcolor(w->app, s.fg), fb, fx, base,
                                              (const FcChar8 *)tmp, n);
                        } else if (!draw_emoji_sprite(w, c->ch, rx, py, rw, ch)) {
                            draw_text(w, &w->font, s.bold, s.italic, s.fg, rx, base, tmp, n);
                        }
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
                    if (cp != ' ' && !XftCharExists(w->app->dpy, basef, cp)) {
                        if (ink) {
                            run[blen] = '\0';
                            draw_text(w, &w->font, s.bold, s.italic, s.fg,
                                      p->gx + run_start * cw, base, run, blen);
                        }
                        ink = 0;
                        blen = 0;
                        run_start = k + 1;
                        XftFont *fb = font_fallback(w, cp, s.bold, s.italic,
                                                    (int)(w->zoom + 0.5));
                        if (fb != NULL) {
                            XGlyphInfo gi;
                            XftTextExtentsUtf8(w->app->dpy, fb, (const FcChar8 *)tmp, (unsigned)n,
                                               &gi);
                            int cellx = p->gx + k * cw;
                            int fx = cellx + (cw - gi.xOff) / 2;
                            if (fx < cellx)
                                fx = cellx;
                            XftDrawStringUtf8(w->draw, xcolor(w->app, s.fg), fb, fx, base,
                                              (const FcChar8 *)tmp, n);
                        } else if (!draw_emoji_sprite(w, cp, p->gx + k * cw, py, cw, ch)) {
                            XftDrawStringUtf8(w->draw, xcolor(w->app, s.fg), basef,
                                              p->gx + k * cw, base, (const FcChar8 *)tmp, n);
                        }
                        continue;
                    }
                    if (cp != ' ')
                        ink = 1;
                    if (blen + n > (int)sizeof(run) - 8) {
                        run[blen] = '\0';
                        if (ink) {
                            draw_text(w, &w->font, s.bold, s.italic, s.fg,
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
                    draw_text(w, &w->font, s.bold, s.italic, s.fg, p->gx + run_start * cw, base,
                              run, blen);
                }
                if (rw > 0 && s.under) {
                    if (s.ulstyle == 1) {
                        fill_rect(w, rx, py + ch - 4, rw, 1, s.ul);
                        fill_rect(w, rx, py + ch - 1, rw, 1, s.ul);
                    } else if (s.ulstyle == 2) {
                        for (int xx = 0; xx < rw; xx += 4) {
                            fill_rect(w, rx + xx, py + ch - 3, 2, 1, s.ul);
                            fill_rect(w, rx + xx + 2, py + ch - 2, 2, 1, s.ul);
                        }
                    } else if (s.ulstyle == 3) {
                        for (int xx = 0; xx < rw; xx += 2)
                            fill_rect(w, rx + xx, py + ch - 2, 1, 1, s.ul);
                    } else if (s.ulstyle == 4) {
                        for (int xx = 0; xx < rw; xx += 6)
                            fill_rect(w, rx + xx, py + ch - 2, 3, 1, s.ul);
                    } else {
                        fill_rect(w, rx, py + ch - 2, rw, 1, s.ul);
                    }
                }
                if (rw > 0 && s.strike)
                    fill_rect(w, rx, py + asc + 1, rw, 1, s.fg);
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
            fill_rect(w, px + 1, py, 2, ch, P->cursor);
        } else if (strcmp(shape, "underline") == 0) {
            fill_rect(w, px, py + ch - 2, cw, 2, P->cursor);
        } else {
            fill_rect(w, px, py, cw, ch, P->cursor);
            Cell *l = term_line(T, top + T->cy);
            if (l != NULL && T->cx < T->cols && l[T->cx].ch != 0 && l[T->cx].ch != ' ') {
                char tmp[4];
                int n = lt_utf8_encode(l[T->cx].ch, tmp);
                draw_text(w, &w->font, 0, 0, T->colors[COLOR_DEF_BG], px, py + asc, tmp, n);
            }
        }
    }

    /* Rullningslist */
    int hist = term_hist_lines(T);
    if (hist > 0) {
        int th, maxpos, ty;
        win_scroll_geom(p, T, &th, &maxpos, &ty);
        int sx = p->x + p->w - SB_W + 1;
        int sw = SB_W - 2;
        if (sw < 2)
            sw = 2;
        fill_rect(w, sx, ty, sw, th, rgb_mix(P->bg, P->fg, 0.32));
    }

    /* Etiketter för snabblänkar */
    if (w->hint_mode && w->active == t && w->hints != NULL) {
        for (int i = 0; i < w->nhints; i++) {
            LinkHint *h = &w->hints[i];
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
            int lw = text_w(w, &w->uifont, 0, h->label, -1) + 6;
            int lh = w->uifont.ch + 2;
            if (ry + lh > p->gy + p->gh)
                ry = p->gy + p->gh - lh;
            fill_rect(w, rx, ry, lw, lh, P->accent);
            draw_text(w, &w->uifont, 0, 0, P->accent_fg, rx + 3, ry + 1 + w->uifont.asc,
                      h->label, -1);
        }
    }
}

void
win_scroll_geom(Pane *p, Term *T, int *th, int *maxpos, int *ty)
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

static void
render_pane(Win *w, Pane *p, const Pal *P)
{
    if (p == NULL)
        return;
    if (p->split) {
        render_pane(w, p->a, P);
        render_pane(w, p->b, P);
        if (p->dir == 0)
            fill_rect(w, p->a->x + p->a->w, p->y, DIV_W, p->h, P->border);
        else
            fill_rect(w, p->x, p->a->y + p->a->h, p->w, DIV_W, P->border);
        return;
    }
    if (p->term != NULL)
        render_term(w, p->term, P);
}

/* ------------------------------------------------------------------------- */
/* Ritning: meny, dialoger och rullgardinslistor                             */
/* ------------------------------------------------------------------------- */

void
win_render_menu(Win *w, const Pal *P)
{
    fill_rect(w, w->menu_x, w->menu_y, w->menu_w, w->menu_h, P->panel);
    fill_rect(w, w->menu_x, w->menu_y, w->menu_w, 1, P->border);
    fill_rect(w, w->menu_x, w->menu_y + w->menu_h - 1, w->menu_w, 1, P->border);
    fill_rect(w, w->menu_x, w->menu_y, 1, w->menu_h, P->border);
    fill_rect(w, w->menu_x + w->menu_w - 1, w->menu_y, 1, w->menu_h, P->border);
    int y = w->menu_y + 3;
    for (int i = 0; i < w->nmenu; i++) {
        MenuItem *m = &w->menu[i];
        if (m->sep) {
            fill_rect(w, w->menu_x + 8, y + 3, w->menu_w - 16, 1, P->border);
            y += 7;
            continue;
        }
        if (i == w->menu_hover)
            fill_rect(w, w->menu_x + 2, y, w->menu_w - 4, 22, P->btn_hover);
        int base = y + (22 - w->uifont.ch) / 2 + w->uifont.asc;
        draw_text(w, &w->uifont, 0, 0, P->fg, w->menu_x + 14, base, m->label, -1);
        y += 22;
    }
}

void
win_render_dropdown(Win *w, const Pal *P)
{
    const char *items[32];
    int n = 0, x = 0, y = 0, wide = 0;
    if (!dropdown_geom(w, items, &n, &x, &y, &wide))
        return;
    int h = n * 22;
    fill_rect(w, x, y, wide, h, P->panel);
    fill_rect(w, x, y, wide, 1, P->border);
    fill_rect(w, x, y + h - 1, wide, 1, P->border);
    fill_rect(w, x, y, 1, h, P->border);
    fill_rect(w, x + wide - 1, y, 1, h, P->border);
    const char *current = "";
    if (w->prefs_dd == 0)
        current = theme_get(w->draft.theme)->id;
    for (int i = 0; i < n; i++) {
        int selected = 0;
        if (w->prefs_dd == 0) {
            int ti = theme_filter_at(w->theme_filter, i);
            selected = ti >= 0 && strcmp(theme_at(ti)->id, current) == 0;
        } else if (w->prefs_dd == 1) {
            selected = strcmp(items[i], w->draft.font_family) == 0;
        } else if (w->prefs_dd == 2) {
            selected = cursor_shape_index(w->draft.cursor_shape) == i;
        } else {
            selected = language_index(w->draft.language) == i;
        }
        int iy = y + i * 22;
        if (i == w->prefs_dd_sel)
            fill_rect(w, x + 2, iy, wide - 4, 22, P->btn_hover);
        if (selected)
            fill_rect(w, x + 2, iy, wide - 4, 2, P->accent);
        int base = iy + (22 - w->uifont.ch) / 2 + w->uifont.asc;
        draw_text(w, &w->uifont, 0, 0, selected ? P->accent_fg : P->fg, x + 8, base, items[i], -1);
    }
}

static void
draw_switch(Win *w, const Pal *P, int x, int y, int on)
{
    int ww = 34, hh = 16;
    fill_rect(w, x, y, ww, hh, on ? P->accent : rgb_mix(P->bg, P->fg, 0.28));
    int kx = on ? x + ww - 14 : x + 2;
    fill_rect(w, kx, y + 2, 12, hh - 4, on ? P->accent_fg : P->fg);
}

void
win_render_prefs(Win *w, const Pal *P)
{
    PrefsLayout L;
    prefs_layout(w, &L);
    fill_rect(w, L.px + 4, L.py + 4, L.pw, L.ph, rgb_mix(P->bg, 0x000000, 0.35));
    fill_rect(w, L.px, L.py, L.pw, L.ph, P->panel);
    fill_rect(w, L.px, L.py, L.pw, 1, P->border);
    fill_rect(w, L.px, L.py + L.ph - 1, L.pw, 1, P->border);
    fill_rect(w, L.px, L.py, 1, L.ph, P->border);
    fill_rect(w, L.px + L.pw - 1, L.py, 1, L.ph, P->border);

    int lx = L.px + 20;
    int ua = w->uifont.asc;
    int uh = w->uifont.ch;
    int mid = (24 - uh) / 2 + ua;
    draw_text(w, &w->uifont, 1, 0, P->fg, lx, L.py + 30, TR("Inställningar"), -1);
    draw_text(w, &w->uifont, 1, 0, P->accent, lx, L.py + 52, TR("Utseende"), -1);
    draw_text(w, &w->uifont, 1, 0, P->accent, lx, L.py + 237, TR("Beteende"), -1);
    draw_text(w, &w->uifont, 1, 0, P->accent, lx, L.py + 462, TR("Start"), -1);

    /* Temafilter och förhandsvisning */
    fill_rect(w, L.filter_x, L.filter_y, L.filter_w, L.filter_h, P->entry);
    fill_rect(w, L.filter_x, L.filter_y + L.filter_h - 1, L.filter_w, 1,
              w->prefs_focus == 3 ? P->accent : P->border);
    if (w->theme_filter_len == 0 && w->prefs_focus != 3) {
        draw_text(w, &w->uifont, 0, 0, P->dim, L.filter_x + 8, L.filter_y + mid,
                  TR("Filtrera teman…"), -1);
    } else {
        draw_text(w, &w->uifont, 0, 0, P->fg, L.filter_x + 8, L.filter_y + mid,
                  w->theme_filter, w->theme_filter_len);
        if (w->prefs_focus == 3) {
            int cxp = L.filter_x + 8 + text_w(w, &w->uifont, 0, w->theme_filter, w->theme_filter_len);
            fill_rect(w, cxp, L.filter_y + 3, 1, L.filter_h - 6, P->fg);
        }
    }
    {
        const Theme *pv = theme_get(w->draft.theme);
        int vx = L.preview_x, vy = L.preview_y, vw = L.preview_w;
        uint32_t pbg = color_parse_hex(pv->bg, 0x000000);
        uint32_t pfg = color_parse_hex(pv->fg, 0xFFFFFF);
        uint32_t pcur = color_parse_hex(pv->cursor, 0xFFFFFF);
        fill_rect(w, vx, vy, vw, 36, pbg);
        fill_rect(w, vx + 6, vy + 9, 54, 4, pfg);
        fill_rect(w, vx + 6, vy + 19, 34, 3, pfg);
        fill_rect(w, vx + 68, vy + 8, 8, 13, pcur);
        for (int i = 0; i < 16; i++) {
            int col = i % 8, row = i / 8;
            fill_rect(w, vx + 6 + col * 25, vy + 44 + row * 20, 21, 14,
                      color_parse_hex(pv->palette[i], 0xCCCCCC));
        }
        fill_rect(w, vx, vy, vw, 1, P->border);
        fill_rect(w, vx, vy + 35, vw, 1, P->border);
        fill_rect(w, vx, vy, 1, 36, P->border);
        fill_rect(w, vx + vw - 1, vy, 1, 36, P->border);
    }

    /* Tema */
    draw_text(w, &w->uifont, 0, 0, P->fg, lx, L.theme_y + mid, TR("Tema"), -1);
    draw_combo(w, P, L.theme_x, L.theme_y, L.theme_w, L.theme_h, theme_get(w->draft.theme)->label);
    /* Teckensnitt */
    draw_text(w, &w->uifont, 0, 0, P->fg, lx, L.font_y + mid, TR("Teckensnitt"), -1);
    draw_combo(w, P, L.font_x, L.font_y, L.font_w, L.font_h, w->draft.font_family);
    int sy = L.size_y;
    draw_button(w, P, L.size_minus_x, sy, L.size_btn, 24, "−", 0);
    char num[16];
    snprintf(num, sizeof(num), "%d", w->draft.font_size);
    int tw = text_w(w, &w->uifont, 0, num, -1);
    draw_text(w, &w->uifont, 0, 0, P->fg, L.size_val_x + (L.size_val_w - tw) / 2, sy + mid, num, -1);
    draw_button(w, P, L.size_plus_x, sy, L.size_btn, 24, "+", 0);
    /* Markörform */
    draw_text(w, &w->uifont, 0, 0, P->fg, lx, L.cur_y + mid, TR("Markörform"), -1);
    draw_combo(w, P, L.cur_x, L.cur_y, L.cur_w, L.cur_h,
               cursor_shape_label(cursor_shape_index(w->draft.cursor_shape)));
    draw_text(w, &w->uifont, 0, 0, P->fg, lx, L.lang_y + mid, TR("Språk"), -1);
    draw_combo(w, P, L.lang_x, L.lang_y, L.lang_w, L.lang_h,
               language_label(language_index(w->draft.language)));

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
        draw_text(w, &w->uifont, 0, 0, P->fg, lx, sby, TR(sw_labels[i]), -1);
        draw_switch(w, P, L.sw_x, L.sw_y[i], on[i]);
    }

    /* Scrollback */
    draw_text(w, &w->uifont, 0, 0, P->fg, lx, L.sb_y + mid, TR("Scrollback (rader)"), -1);
    draw_button(w, P, L.sb_minus_x, L.sb_y, L.sb_btn, 24, "−", 0);
    snprintf(num, sizeof(num), "%d", w->draft.scrollback);
    tw = text_w(w, &w->uifont, 0, num, -1);
    draw_text(w, &w->uifont, 0, 0, P->fg, L.sb_val_x + (L.sb_val_w - tw) / 2, L.sb_y + mid, num, -1);
    draw_button(w, P, L.sb_plus_x, L.sb_y, L.sb_btn, 24, "+", 0);

    /* Skal */
    draw_text(w, &w->uifont, 0, 0, P->fg, lx, L.shell_y + mid, TR("Skal"), -1);
    fill_rect(w, L.shell_x, L.shell_y, L.shell_w, L.shell_h, P->entry);
    fill_rect(w, L.shell_x, L.shell_y + L.shell_h - 1, L.shell_w, 1,
              w->prefs_focus == 1 ? P->accent : P->border);
    if (w->shell_len == 0 && w->prefs_focus != 1) {
        draw_text(w, &w->uifont, 0, 0, P->dim, L.shell_x + 8, L.shell_y + mid,
                  TR("standard: $SHELL"), -1);
    } else {
        XRectangle clip;
        clip.x = (short)L.shell_x;
        clip.y = (short)L.shell_y;
        clip.width = (unsigned short)L.shell_w;
        clip.height = (unsigned short)L.shell_h;
        XftDrawSetClipRectangles(w->draw, 0, 0, &clip, 1);
        draw_text(w, &w->uifont, 0, 0, P->fg, L.shell_x + 8, L.shell_y + mid, w->shell_edit,
                  w->shell_len);
        if (w->prefs_focus == 1) {
            int cxp = L.shell_x + 8 + text_w(w, &w->uifont, 0, w->shell_edit, w->shell_len);
            fill_rect(w, cxp, L.shell_y + 3, 1, L.shell_h - 6, P->fg);
        }
        XftDrawSetClip(w->draw, None);
    }


    /* Redigerare */
    draw_text(w, &w->uifont, 0, 0, P->fg, lx, L.ed_y + mid, TR("Redigerare"), -1);
    fill_rect(w, L.ed_x, L.ed_y, L.ed_w, L.ed_h, P->entry);
    fill_rect(w, L.ed_x, L.ed_y + L.ed_h - 1, L.ed_w, 1,
              w->prefs_focus == 2 ? P->accent : P->border);
    if (w->editor_len == 0 && w->prefs_focus != 2) {
        draw_text(w, &w->uifont, 0, 0, P->dim, L.ed_x + 8, L.ed_y + mid,
                  TR("standard: $VISUAL / $EDITOR"), -1);
    } else {
        XRectangle clip;
        clip.x = (short)L.ed_x;
        clip.y = (short)L.ed_y;
        clip.width = (unsigned short)L.ed_w;
        clip.height = (unsigned short)L.ed_h;
        XftDrawSetClipRectangles(w->draw, 0, 0, &clip, 1);
        draw_text(w, &w->uifont, 0, 0, P->fg, L.ed_x + 8, L.ed_y + mid, w->editor_edit,
                  w->editor_len);
        if (w->prefs_focus == 2) {
            int cxp = L.ed_x + 8 + text_w(w, &w->uifont, 0, w->editor_edit, w->editor_len);
            fill_rect(w, cxp, L.ed_y + 3, 1, L.ed_h - 6, P->fg);
        }
        XftDrawSetClip(w->draw, None);
    }
    draw_text(w, &w->uifont, 0, 0, P->fg, lx, L.osc_y + mid, TR("OSC 52-gräns (byte)"), -1);
    draw_button(w, P, L.osc_minus_x, L.osc_y, 24, 24, "−", 0);
    snprintf(num, sizeof(num), "%d", w->draft.osc52_max);
    tw = text_w(w, &w->uifont, 0, num, -1);
    draw_text(w, &w->uifont, 0, 0, P->fg, L.osc_val_x + (L.osc_val_w - tw) / 2, L.osc_y + mid, num, -1);
    draw_button(w, P, L.osc_plus_x, L.osc_y, 24, 24, "+", 0);
    draw_text(w, &w->uifont, 0, 0, P->fg, lx, L.win_w_y + mid, TR("Fönsterbredd"), -1);
    draw_button(w, P, L.win_minus_x, L.win_w_y, 24, 24, "−", 0);
    snprintf(num, sizeof(num), "%d", w->draft.window_width);
    tw = text_w(w, &w->uifont, 0, num, -1);
    draw_text(w, &w->uifont, 0, 0, P->fg, L.win_val_x + (L.win_val_w - tw) / 2, L.win_w_y + mid, num, -1);
    draw_button(w, P, L.win_plus_x, L.win_w_y, 24, 24, "+", 0);
    draw_text(w, &w->uifont, 0, 0, P->fg, lx, L.win_h_y + mid, TR("Fönsterhöjd"), -1);
    draw_button(w, P, L.win_minus_x, L.win_h_y, 24, 24, "−", 0);
    snprintf(num, sizeof(num), "%d", w->draft.window_height);
    tw = text_w(w, &w->uifont, 0, num, -1);
    draw_text(w, &w->uifont, 0, 0, P->fg, L.win_val_x + (L.win_val_w - tw) / 2, L.win_h_y + mid, num, -1);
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
            fill_rect(w, fx - 1, fy - 1, fw + 2, 2, P->accent);
            fill_rect(w, fx - 1, fy + fh - 1, fw + 2, 2, P->accent);
            fill_rect(w, fx - 1, fy - 1, 2, fh + 2, P->accent);
            fill_rect(w, fx + fw - 1, fy - 1, 2, fh + 2, P->accent);
        }
    }

    win_render_dropdown(w, P);
}

static int
win_button_pos_y(int py, int ph, int height)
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
    {"Visa eller dölj fönstret", "lightterm --toggle"},
    {"Rensa scrollback", "Ctrl+Skift+K"},
    {"Zooma in / ut", "Ctrl++ / Ctrl+-"},
    {"Återställ zoom", "Ctrl+0"},
    {"Helskärm", "F11"},
    {"Inställningar", "Ctrl+,"},
    {"Tangentkommandon", "F1"},
};
#define N_SHORTCUTS ((int)(sizeof(shortcut_rows) / sizeof(shortcut_rows[0])))

void
win_render_shortcuts(Win *w, const Pal *P)
{
    int pw = 560, ph = 54 + N_SHORTCUTS * 19 + 44;
    int px = (w->width - pw) / 2;
    if (px < 0)
        px = 0;
    int py = (w->height - ph) / 2;
    if (py < 4)
        py = 4;
    fill_rect(w, px + 4, py + 4, pw, ph, rgb_mix(P->bg, 0x000000, 0.35));
    fill_rect(w, px, py, pw, ph, P->panel);
    fill_rect(w, px, py, pw, 1, P->border);
    fill_rect(w, px, py + ph - 1, pw, 1, P->border);
    fill_rect(w, px, py, 1, ph, P->border);
    fill_rect(w, px + pw - 1, py, 1, ph, P->border);
    draw_text(w, &w->uifont, 1, 0, P->fg, px + 20, py + 28, TR("Tangentkommandon"), -1);
    for (int i = 0; i < N_SHORTCUTS; i++) {
        int by = py + 54 + i * 19;
        draw_text(w, &w->uifont, 0, 0, P->fg, px + 20, by, TR(shortcut_rows[i][0]), -1);
        draw_text(w, &w->uifont, 0, 0, P->dim, px + 300, by, TR(shortcut_rows[i][1]), -1);
    }
    int by = win_button_pos_y(py, ph, w->height);
    draw_button(w, P, px + pw - 20 - 80, by, 80, 26, TR("Stäng"), 1);
}

void
win_render_about(Win *w, const Pal *P)
{
    int pw = 460, ph = 220;
    int px = (w->width - pw) / 2;
    if (px < 0)
        px = 0;
    int py = (w->height - ph) / 2;
    if (py < 4)
        py = 4;
    fill_rect(w, px + 4, py + 4, pw, ph, rgb_mix(P->bg, 0x000000, 0.35));
    fill_rect(w, px, py, pw, ph, P->panel);
    fill_rect(w, px, py, pw, 1, P->border);
    fill_rect(w, px, py + ph - 1, pw, 1, P->border);
    fill_rect(w, px, py, 1, ph, P->border);
    fill_rect(w, px + pw - 1, py, 1, ph, P->border);
    int ua = w->uifont.asc;
    draw_text(w, &w->uifont, 1, 0, P->fg, px + 20, py + 20 + ua, "LightTerm", -1);
    draw_text(w, &w->uifont, 0, 0, P->dim, px + 20, py + 40 + ua, "Version " LIGHTTERM_VERSION, -1);
    draw_text(w, &w->uifont, 0, 0, P->fg, px + 20, py + 72 + ua,
              TR("En lättviktig terminal för Linux med flikar, paneler,"), -1);
    draw_text(w, &w->uifont, 0, 0, P->fg, px + 20, py + 92 + ua, TR("sökning och teman."), -1);
    draw_text(w, &w->uifont, 0, 0, P->dim, px + 20, py + 124 + ua,
              TR("Copyright © 2026 LightTerm-bidragsgivare"), -1);
    draw_text(w, &w->uifont, 0, 0, P->dim, px + 20, py + 144 + ua, TR("Licens: MIT"), -1);
    draw_button(w, P, px + pw - 20 - 80, win_button_pos_y(py, ph, w->height), 80, 26, TR("Stäng"), 1);
}

void
paste_layout(Win *w, PasteLayout *L)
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

void
win_render_paste(Win *w, const Pal *P)
{
    PasteLayout L;
    paste_layout(w, &L);
    fill_rect(w, L.px + 4, L.py + 4, L.pw, L.ph, rgb_mix(P->bg, 0x000000, 0.35));
    fill_rect(w, L.px, L.py, L.pw, L.ph, P->panel);
    fill_rect(w, L.px, L.py, L.pw, 1, P->border);
    fill_rect(w, L.px, L.py + L.ph - 1, L.pw, 1, P->border);
    fill_rect(w, L.px, L.py, 1, L.ph, P->border);
    fill_rect(w, L.px + L.pw - 1, L.py, 1, L.ph, P->border);
    int ua = w->uifont.asc;
    draw_text(w, &w->uifont, 1, 0, P->fg, L.px + 20, L.py + 22 + ua,
              TR("Klistra in flera rader?"), -1);
    char txt[160];
    if (i18n_is_sv()) {
        snprintf(txt, sizeof(txt), "%d rader och %d tecken. Klistra in ändå?",
                 w->paste_lines + 1, w->paste_len);
    } else {
        snprintf(txt, sizeof(txt), "%d lines and %d characters. Paste anyway?",
                 w->paste_lines + 1, w->paste_len);
    }
    draw_text(w, &w->uifont, 0, 0, P->fg, L.px + 20, L.py + 58 + ua, txt, -1);
    draw_text(w, &w->uifont, 0, 0, P->dim, L.px + 20, L.py + 84 + ua,
              TR("Retur = klistra in, Esc = avbryt"), -1);
    draw_button(w, P, L.cancel_x, L.cancel_y, L.bw, L.bh, TR("Avbryt"), 0);
    draw_button(w, P, L.ok_x, L.ok_y, L.bw, L.bh, TR("Klistra in"), 1);
    int bx = w->paste_focus ? L.ok_x : L.cancel_x;
    fill_rect(w, bx - 2, L.ok_y - 2, L.bw + 4, 2, P->accent);
    fill_rect(w, bx - 2, L.ok_y + L.bh, L.bw + 4, 2, P->accent);
    fill_rect(w, bx - 2, L.ok_y - 2, 2, L.bh + 4, P->accent);
    fill_rect(w, bx + L.bw, L.ok_y - 2, 2, L.bh + 4, P->accent);
}

/* ------------------------------------------------------------------------- */
/* Hela fönstret                                                             */
/* ------------------------------------------------------------------------- */


static void
win_render_rename(Win *w, const Pal *P)
{
    int bw = 440, bh = 132;
    if (bw > w->width - 20)
        bw = w->width - 20;
    int px = (w->width - bw) / 2, py = (w->height - bh) / 2;
    fill_rect(w, px + 4, py + 4, bw, bh, rgb_mix(P->bg, 0x000000, 0.35));
    fill_rect(w, px, py, bw, bh, P->panel);
    fill_rect(w, px, py, bw, 1, P->border);
    fill_rect(w, px, py + bh - 1, bw, 1, P->border);
    fill_rect(w, px, py, 1, bh, P->border);
    fill_rect(w, px + bw - 1, py, 1, bh, P->border);
    int ua = w->uifont.asc;
    draw_text(w, &w->uifont, 1, 0, P->fg, px + 18, py + 24 + ua, TR("Byt namn"), -1);
    fill_rect(w, px + 16, py + 42, bw - 32, 28, P->btn);
    fill_rect(w, px + 16, py + 69, bw - 32, 1, P->accent);
    draw_text(w, &w->uifont, 0, 0, P->fg, px + 22, py + 50 + ua, w->rename_text, -1);
    int tw = text_w(w, &w->uifont, 0, w->rename_text, -1);
    if (tw > bw - 60)
        tw = bw - 60;
    fill_rect(w, px + 23 + tw, py + 46, 1, 20, P->fg);
    draw_text(w, &w->uifont, 0, 0, P->dim, px + 18, py + 96 + ua, TR("Retur = byt namn, Esc = avbryt"), -1);
}

static void
win_render_close(Win *w, const Pal *P)
{
    int bw = 420, bh = 128;
    if (bw > w->width - 20)
        bw = w->width - 20;
    int px = (w->width - bw) / 2, py = (w->height - bh) / 2;
    fill_rect(w, px + 4, py + 4, bw, bh, rgb_mix(P->bg, 0x000000, 0.35));
    fill_rect(w, px, py, bw, bh, P->panel);
    fill_rect(w, px, py, bw, 1, P->border);
    fill_rect(w, px, py + bh - 1, bw, 1, P->border);
    fill_rect(w, px, py, 1, bh, P->border);
    fill_rect(w, px + bw - 1, py, 1, bh, P->border);
    int ua = w->uifont.asc;
    draw_text(w, &w->uifont, 1, 0, P->fg, px + 18, py + 26 + ua, TR("Stäng?"), -1);
    draw_text(w, &w->uifont, 0, 0, P->fg, px + 18, py + 58 + ua, TR("Barnprocessen körs fortfarande."), -1);
    draw_text(w, &w->uifont, 0, 0, P->dim, px + 18, py + 92 + ua, TR("Retur = stäng, Esc = avbryt"), -1);
}

void
win_paint(Win *w)
{
    App *app = w->app;
    Pal P;
    win_pal(app, &P);
    if (w->back == 0)
        return;
    fill_rect(w, 0, 0, w->width, w->height, P.bg);
    render_header(w, &P);
    if (w->search_visible)
        render_search(w, &P);
    if (w->active_tab != NULL)
        render_pane(w, w->active_tab->max_pane != NULL ? w->active_tab->max_pane : w->active_tab->root, &P);
    if (w->popup)
        win_render_menu(w, &P);
    if (w->overlay == OV_PREFS)
        win_render_prefs(w, &P);
    else if (w->overlay == OV_SHORTCUTS)
        win_render_shortcuts(w, &P);
    else if (w->overlay == OV_ABOUT)
        win_render_about(w, &P);
    else if (w->overlay == OV_PASTE_CONFIRM)
        win_render_paste(w, &P);
    else if (w->overlay == OV_RENAME)
        win_render_rename(w, &P);
    else if (w->overlay == OV_CLOSE_CONFIRM)
        win_render_close(w, &P);
    if (w->bell_until > lt_now_ms())
        fill_rect(w, 0, 0, w->width, HDR_H, P.accent);
    XCopyArea(app->dpy, w->back, w->xwin, w->gc, 0, 0, (unsigned)w->width, (unsigned)w->height,
              0, 0);
    XFlush(app->dpy);
    w->dirty = 0;
}
