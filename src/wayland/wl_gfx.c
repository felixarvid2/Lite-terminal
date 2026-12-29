/* LightTerm – Cairo/Pango-grafik för Wayland-versionen.
 * SPDX-License-Identifier: MIT
 */
#include "wl.h"

uint32_t
wl_rgb_mix(uint32_t a, uint32_t b, double t)
{
    int ar = (int)((a >> 16) & 255), ag = (int)((a >> 8) & 255), ab = (int)(a & 255);
    int br = (int)((b >> 16) & 255), bg = (int)((b >> 8) & 255), bb = (int)(b & 255);
    int r = (int)(ar + (br - ar) * t + 0.5);
    int g = (int)(ag + (bg - ag) * t + 0.5);
    int bl = (int)(ab + (bb - ab) * t + 0.5);
    return ((uint32_t)r << 16) | ((uint32_t)g << 8) | (uint32_t)bl;
}

static void
set_rgb(cairo_t *cr, uint32_t rgb)
{
    cairo_set_source_rgb(cr, ((rgb >> 16) & 255) / 255.0, ((rgb >> 8) & 255) / 255.0,
                         (rgb & 255) / 255.0);
}

void
wl_gfx_init(WlApp *app)
{
    app->pctx = pango_font_map_create_context(pango_cairo_font_map_get_default());
    app->layout = pango_layout_new(app->pctx);
    if (app->layout != NULL) {
        pango_layout_set_wrap(app->layout, PANGO_WRAP_CHAR);
    }
}

void
wl_gfx_free(WlApp *app)
{
    if (app->layout != NULL) {
        g_object_unref(app->layout);
        app->layout = NULL;
    }
    if (app->pctx != NULL) {
        g_object_unref(app->pctx);
        app->pctx = NULL;
    }
}

int
wl_font_load(WlApp *app, WlFont *f, const char *family, int px)
{
    memset(f, 0, sizeof(*f));
    if (px < 4)
        px = 4;
    snprintf(f->family, sizeof(f->family), "%s",
             (family != NULL && family[0] != '\0') ? family : "DejaVu Sans Mono");
    f->size = px;
    for (int s = 0; s < 4; s++) {
        PangoFontDescription *d = pango_font_description_new();
        pango_font_description_set_family(d, f->family);
        pango_font_description_set_absolute_size(d, (double)px * PANGO_SCALE);
        if (s & 1)
            pango_font_description_set_weight(d, PANGO_WEIGHT_BOLD);
        if (s & 2)
            pango_font_description_set_style(d, PANGO_STYLE_ITALIC);
        f->d[s] = d;
    }
    PangoLayout *L = app->layout;
    if (L == NULL)
        return -1;
    pango_layout_set_font_description(L, f->d[0]);
    pango_layout_set_text(L, "Mg", -1);
    int pw = 0, ph = 0;
    pango_layout_get_pixel_size(L, &pw, &ph);
    int base = pango_layout_get_baseline(L) / PANGO_SCALE;
    if (base < 1)
        base = px;
    if (ph < base + 2)
        ph = base + 2;
    f->asc = base;
    f->ch = ph;
    pango_layout_set_text(L, "MMMMMMMMMM", -1);
    int mw = 0, mh = 0;
    pango_layout_get_pixel_size(L, &mw, &mh);
    f->cw = (mw + 9) / 10;
    if (f->cw < 3)
        f->cw = px / 2 + 1;
    return 0;
}

void
wl_font_free(WlFont *f)
{
    for (int s = 0; s < 4; s++) {
        if (f->d[s] != NULL) {
            pango_font_description_free(f->d[s]);
            f->d[s] = NULL;
        }
    }
}

void
wl_fill(WlWin *w, int x, int y, int ww, int hh, uint32_t rgb)
{
    if (w == NULL || w->cr == NULL || ww <= 0 || hh <= 0)
        return;
    set_rgb(w->cr, rgb);
    cairo_rectangle(w->cr, x, y, ww, hh);
    cairo_fill(w->cr);
}

void
wl_fill_alpha(WlWin *w, int x, int y, int ww, int hh, uint32_t rgb, double alpha)
{
    if (w == NULL || w->cr == NULL || ww <= 0 || hh <= 0)
        return;
    if (alpha < 0.0) alpha = 0.0;
    if (alpha > 1.0) alpha = 1.0;
    cairo_set_source_rgba(w->cr, ((rgb >> 16) & 255) / 255.0,
                          ((rgb >> 8) & 255) / 255.0, (rgb & 255) / 255.0, alpha);
    cairo_rectangle(w->cr, x, y, ww, hh);
    cairo_fill(w->cr);
}

void
wl_disc(WlWin *w, int cx, int cy, int r, uint32_t rgb)
{
    if (w == NULL || w->cr == NULL || r <= 0)
        return;
    cairo_new_sub_path(w->cr);
    cairo_arc(w->cr, cx, cy, r, 0, 6.283185307179586);
    cairo_close_path(w->cr);
    set_rgb(w->cr, rgb);
    cairo_fill(w->cr);
}

int
wl_text_w(WlWin *w, const WlFont *f, int bold, const char *s, int len)
{
    if (w == NULL || f == NULL || s == NULL || w->app->layout == NULL)
        return 0;
    PangoLayout *L = w->app->layout;
    pango_layout_set_font_description(L, f->d[bold ? 1 : 0]);
    pango_layout_set_text(L, s, len < 0 ? -1 : len);
    int pw = 0, ph = 0;
    pango_layout_get_pixel_size(L, &pw, &ph);
    return pw;
}

void
wl_draw_text(WlWin *w, const WlFont *f, int bold, int italic, uint32_t rgb, int x, int baseline,
             const char *s, int len)
{
    if (w == NULL || w->cr == NULL || f == NULL || s == NULL)
        return;
    if (len == 0)
        return;
    PangoLayout *L = w->app->layout;
    if (L == NULL)
        return;
    int idx = (bold ? 1 : 0) | (italic ? 2 : 0);
    pango_layout_set_font_description(L, f->d[idx]);
    pango_layout_set_text(L, s, len < 0 ? -1 : len);
    pango_cairo_update_layout(w->cr, L);
    int lb = pango_layout_get_baseline(L) / PANGO_SCALE;
    set_rgb(w->cr, rgb);
    cairo_move_to(w->cr, x, baseline - lb);
    pango_cairo_show_layout(w->cr, L);
}

void
wl_ellipsize(WlWin *w, const WlFont *f, const char *s, int maxw, char *out, int outsz)
{
    if (out == NULL || outsz <= 0)
        return;
    out[0] = '\0';
    if (s == NULL || f == NULL)
        return;
    int len = (int)strlen(s);
    if (maxw < 0)
        maxw = 0;
    if (wl_text_w(w, f, 0, s, len) <= maxw) {
        snprintf(out, (size_t)outsz, "%s", s);
        return;
    }
    /* "…" är tre byte. */
    int lo = 0, hi = len;
    while (lo < hi) {
        int mid = (lo + hi + 1) / 2;
        while (mid > 0 && mid < len && ((unsigned char)s[mid] & 0xC0) == 0x80)
            mid--;
        if (mid <= lo)
            break;
        if (wl_text_w(w, f, 0, s, mid) + wl_text_w(w, f, 0, "…", -1) <= maxw)
            lo = mid;
        else
            hi = mid - 1;
    }
    while (lo > 0 && ((unsigned char)s[lo] & 0xC0) == 0x80)
        lo--;
    if (lo <= 0) {
        snprintf(out, (size_t)outsz, "…");
        return;
    }
    char tmp[512];
    int n = lo < (int)sizeof(tmp) - 4 ? lo : (int)sizeof(tmp) - 4;
    if (n < 0)
        n = 0;
    memcpy(tmp, s, (size_t)n);
    snprintf(tmp + n, sizeof(tmp) - (size_t)n, "…");
    snprintf(out, (size_t)outsz, "%s", tmp);
}

void
wl_clip_rect(WlWin *w, int x, int y, int ww, int hh)
{
    if (w == NULL || w->cr == NULL)
        return;
    cairo_save(w->cr);
    cairo_rectangle(w->cr, x, y, ww, hh);
    cairo_clip(w->cr);
}

void
wl_clip_clear(WlWin *w)
{
    if (w == NULL || w->cr == NULL)
        return;
    cairo_restore(w->cr);
}
