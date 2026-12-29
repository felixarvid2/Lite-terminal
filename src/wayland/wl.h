/* LightTerm – intern deklaration för Wayland-versionen.
 * SPDX-License-Identifier: MIT
 */
#ifndef LIGHTTERM_WL_H
#define LIGHTTERM_WL_H

#include "lightterm.h"

#include <X11/keysym.h>
#include <cairo/cairo.h>
#include <limits.h>
#include <pango/pangocairo.h>
#include <regex.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <wayland-client.h>

#ifndef TR
#define TR(s) tr(s)
#endif

struct xdg_surface;
struct xdg_toplevel;
struct xdg_wm_base;
struct zxdg_toplevel_decoration_v1;
struct zxdg_decoration_manager_v1;
struct wp_viewport;
struct wp_viewporter;
struct wp_fractional_scale_v1;
struct wp_fractional_scale_manager_v1;
struct zwp_text_input_v3;
struct zwp_text_input_manager_v3;
struct zwp_primary_selection_device_v1;
struct zwp_primary_selection_device_manager_v1;
struct zwp_primary_selection_source_v1;
struct zwp_primary_selection_offer_v1;

#define W_HDR_H 36
#define W_SEARCH_H 30
#define W_SB_W 6
#define W_DIV_W 4
#define W_PAD_X 8
#define W_PAD_TOP 8
#define W_PAD_BOTTOM 4

typedef struct WlApp WlApp;
typedef struct WlWin WlWin;
typedef struct WlTab WlTab;
typedef struct WlPane WlPane;
typedef struct WlTerm WlTerm;
typedef struct WlShmBuf WlShmBuf;
typedef struct WlOffer WlOffer;
typedef struct WlPrimOffer WlPrimOffer;

typedef struct WlFont {
    char family[128];
    int size;
    /* 0 = normal, 1 = fet, 2 = kursiv, 3 = fet kursiv */
    PangoFontDescription *d[4];
    int cw, asc, ch;
} WlFont;

typedef struct WlLinkHint {
    long line;
    int col0, col1;
    int kind;
    char *uri;
    char label[4];
} WlLinkHint;

enum { OV_NONE = 0, OV_PREFS, OV_SHORTCUTS, OV_ABOUT, OV_PASTE_CONFIRM, OV_RENAME, OV_CLOSE_CONFIRM };
enum { DRAG_NONE = 0, DRAG_SELECT, DRAG_DIVIDER, DRAG_SCROLL, DRAG_TAB };

typedef struct MenuItem {
    const char *label;
    int action;
    int sep;
} MenuItem;

typedef struct Pal {
    uint32_t bg, fg, cursor, sel_bg, sel_fg;
    uint32_t hdr, hdr_active, panel, btn, btn_hover, entry, border, dim;
    uint32_t accent, accent_fg, err, hl_bg, hl_fg;
    uint32_t pal[16];
    int dark;
} Pal;

typedef struct WlPrefsLayout {
    int px, py, pw, ph;
    int theme_x, theme_y, theme_w, theme_h;
    int font_x, font_y, font_w, font_h;
    int size_minus_x, size_plus_x, size_y, size_val_x, size_val_w, size_btn;
    int cur_x, cur_y, cur_w, cur_h;
    int lang_x, lang_y, lang_w, lang_h;
    int sw_x, sw_y[11], sw_w, sw_h;
    int sb_minus_x, sb_plus_x, sb_val_x, sb_val_w, sb_y, sb_btn;
    int shell_x, shell_y, shell_w, shell_h;
    int ok_x, ok_y, ok_w, ok_h;
    int cancel_x, cancel_y, cancel_w, cancel_h;
    int ed_x, ed_y, ed_w, ed_h;
    int osc_minus_x, osc_val_x, osc_val_w, osc_plus_x, osc_y;
    int win_minus_x, win_plus_x, win_val_x, win_val_w, win_w_y, win_h_y;
    int reset_x, reset_y, reset_w, reset_h;
    int filter_x, filter_y, filter_w, filter_h;
    int preview_x, preview_y, preview_w, preview_h;
} WlPrefsLayout;

typedef struct WlPasteLayout {
    int px, py, pw, ph;
    int cancel_x, cancel_y, ok_x, ok_y, bw, bh;
} WlPasteLayout;

typedef struct WlSearchLayout {
    int ex, ey, ew, eh;
    int bx_case, bx_regex, bx_prev, bx_next, bx_close, by, bs;
    int sx, sw;
} WlSearchLayout;

struct WlShmBuf {
    WlWin *win;
    struct wl_buffer *buffer;
    void *data;
    size_t size;
    uint8_t *pix;
    cairo_surface_t *surf;
    cairo_t *cr;
    int w, h, stride;
    int busy;
};

typedef struct WlOffer {
    WlApp *app;
    struct wl_data_offer *offer;
    struct wl_data_offer_listener listener;
    int utf8;
    int uris;
} WlOffer;

typedef struct WlPrimOffer {
    WlApp *app;
    struct zwp_primary_selection_offer_v1 *offer;
    int utf8;
} WlPrimOffer;

struct WlTerm {
    WlWin *win;
    WlTab *tab;
    WlPane *pane;
    Term term;
    char cwd[PATH_MAX];
    char sess[SESS_NAME_MAX]; /* sessionspanelens namn, tom för lokal panel */
};

struct WlPane {
    int split;
    int dir;
    double ratio;
    WlPane *a, *b, *parent;
    WlTerm *term;
    int x, y, w, h;
    int gx, gy, gw, gh;
    int cols, rows;
};

struct WlTab {
    WlWin *win;
    WlPane *root;
    WlTerm *active;
    int activity;
    char custom[128]; /* eget fliknamn, tomt = automatiskt */
    WlPane *max_pane; /* maximerad panel, NULL = normal */
    WlTab *prev, *next;
};

struct WlWin {
    WlApp *app;
    struct wl_surface *surface;
    struct xdg_surface *xdg_surface;
    struct xdg_toplevel *toplevel;
    struct zxdg_toplevel_decoration_v1 *decoration;
    struct wp_viewport *viewport;
    struct wp_fractional_scale_v1 *fscale;
    double scale;
    WlShmBuf *bufs[4];
    int width, height;
    int pending_w, pending_h;

    /* Skadeområde och beständig ritbuffert för partiell omritning */
    int dmg_x, dmg_y, dmg_w, dmg_h;
    cairo_surface_t *back;
    cairo_t *back_cr;
    unsigned char *back_data;
    int back_w, back_h;
    int last_px, last_py, last_pw, last_ph;
    int last_lx, last_ly, last_lw, last_lh;
    int configured, closed;
    int fullscreen, maxed, focused;
    int sync_input;
    int dirty, blink_on;
    long long bell_until;
    int shot_taken;
    double zoom;
    WlFont font, uifont;
    int cw, ch, asc;
    WlTab *tabs, *active_tab, *last_tab;
    WlTerm *active;
    char session[SESS_NAME_MAX]; /* beständig session, tom för vanligt fönster */

    /* Sökfält */
    int search_visible, search_focus;
    char search_text[256];
    int search_len, search_cur;
    int search_selall, search_case, search_regex;
    char search_status[64];
    int search_err;
    int search_view;             /* view_off innan sökningen öppnades */
    int tab_scroll;              /* första synliga fliken vid fliköverflöd */
    int tab_scroll_manual;       /* användaren har rullat flikraden */
    char editor_edit[256];
    int editor_len;
    char rename_text[128];
    int rename_len, rename_cur;
    WlTab *rename_tab;
    int close_action;            /* åtgärd som väntar på stängningsbekräftelse */
    int close_ok;                /* stängning bekräftad */
    WlTab *last_tab_click;
    uint32_t last_tab_time;
    long match_line;
    int match_col, match_len, match_valid;

    /* Snabblänkar */
    int hint_mode;
    WlLinkHint *hints;
    int nhints;
    char hint_buf[4];
    int hint_len;

    /* Meny */
    int popup;
    MenuItem menu[40];
    int nmenu;
    int menu_hover;
    int menu_x, menu_y, menu_w, menu_h;

    /* Dialoger */
    int overlay;
    Config draft;
    int prefs_dd;
    int prefs_dd_sel;
    int prefs_focus;
    int paste_focus;
    char shell_edit[512];
    int shell_len;
    char theme_filter[64];
    int theme_filter_len;

    /* Inklistring av flera rader */
    char *paste_buf;
    int paste_len, paste_lines;

    /* Drag och klick */
    int drag;
    WlPane *drag_pane;
    int drag_off;
    WlTerm *drag_term;
    WlTab *drag_tab;
    int drag_tab_x;
    int click_count;
    uint32_t click_time;
    int click_x, click_y;
    int mouse_term_btn;

    WlWin *next;

    /* Aktuell rityta under wl_win_paint */
    cairo_t *cr;
};

struct WlApp {
    struct wl_display *dpy;
    struct wl_registry *registry;
    struct wl_compositor *compositor;
    struct wl_shm *shm;
    struct xdg_wm_base *wm_base;
    struct zxdg_decoration_manager_v1 *deco_mgr;
    struct wl_seat *seat;
    struct wl_keyboard *keyboard;
    struct wl_pointer *pointer;
    struct wl_data_device_manager *ddm;
    struct wl_data_device *data_device;
    uint32_t seat_caps;
    char seat_name[64];

    /* Urklipp */
    struct wl_data_source *data_source;
    WlOffer *offer;
    WlOffer *pending_offer;
    WlOffer *drag_offer;
    WlWin *drag_win;
    char *clip_text;
    int clip_len;
    int owns_clipboard;
    uint32_t input_serial;
    double axis_acc;

    /* Inmatningsmetod (text-input-v3) */
    struct zwp_text_input_manager_v3 *ti_mgr;
    struct zwp_text_input_v3 *text_input;
    WlWin *ti_win;

    /* Bråkdels-skalning */
    struct wp_viewporter *viewporter;
    struct wp_fractional_scale_manager_v1 *frac_mgr;

    /* Primärval */
    struct zwp_primary_selection_device_manager_v1 *prim_mgr;
    struct zwp_primary_selection_device_v1 *prim_device;
    struct zwp_primary_selection_source_v1 *prim_source;
    WlPrimOffer *prim_offer;
    char *prim_text;
    int prim_len;
    int owns_prim;

    Config config;
    const Theme *theme;
    PangoContext *pctx;
    PangoLayout *layout;

    WlWin *windows;
    int running;
    int session_loading, session_dirty;
    int sig_pipe[2];
    uint64_t sess_due_ms;
    int sess_pending;

    /* Tangentbord (xkbcommon) */
    struct xkb_context *xkb_ctx;
    struct xkb_keymap *xkb_keymap;
    struct xkb_state *xkb_state;
    int repeat_rate, repeat_delay;
    int repeat_active;
    uint32_t repeat_keycode;
    KeySym repeat_sym;
    char repeat_utf8[32];
    int repeat_len;
    unsigned repeat_mods;
    uint64_t repeat_next_ms;

    /* Pekare */
    WlWin *pointer_win;
    WlWin *focus_win;
    double px, py;

    int listen_fd;
    char sock_path[256];
    char self_path[PATH_MAX];

    /* Startargument från wl_main.c */
    const char *start_cwd;
    char **start_cmd;

    /* Live-omladdning av lightterm.ini */
    long long cfg_mtime;
    uint64_t cfg_check_ms;
};

/* wl_gfx.c */
void wl_gfx_init(WlApp *app);
void wl_gfx_free(WlApp *app);
int wl_font_load(WlApp *app, WlFont *f, const char *family, int px);
void wl_font_free(WlFont *f);
uint32_t wl_rgb_mix(uint32_t a, uint32_t b, double t);
void wl_fill(WlWin *w, int x, int y, int ww, int hh, uint32_t rgb);
void wl_fill_alpha(WlWin *w, int x, int y, int ww, int hh, uint32_t rgb, double alpha);
void wl_disc(WlWin *w, int cx, int cy, int r, uint32_t rgb);
int wl_text_w(WlWin *w, const WlFont *f, int bold, const char *s, int len);
void wl_draw_text(WlWin *w, const WlFont *f, int bold, int italic, uint32_t rgb, int x,
                  int baseline, const char *s, int len);
void wl_ellipsize(WlWin *w, const WlFont *f, const char *s, int maxw, char *out, int outsz);
void wl_clip_rect(WlWin *w, int x, int y, int ww, int hh);
void wl_clip_clear(WlWin *w);

/* wl_main.c – plattformsdel */
void wl_platform_init(void);
WlShmBuf *wl_platform_get_buffer(WlWin *w);
void wl_platform_window_destroy(WlWin *w);
void wl_platform_set_title(WlWin *w, const char *title);
void wl_platform_set_minimized(WlWin *w);
void wl_platform_set_maximized(WlWin *w, int on);
void wl_platform_set_fullscreen(WlWin *w, int on);
void wl_platform_open_uri(WlApp *app, const char *uri);
void wl_clipboard_set(WlApp *app, const char *txt, int len);
void wl_clipboard_paste(WlWin *w);
int wl_clipboard_has_text(WlApp *app);
void wl_primary_selection_set(WlApp *app, const char *txt, int len);
void wl_primary_selection_paste(WlWin *w);
void wl_text_input_sync(WlWin *w);
void wl_text_input_off(WlApp *app);
void wl_win_commit_text(WlWin *w, const char *text);
WlWin *wl_find_win(WlApp *app, struct wl_surface *surface);

/* wl_ui.c */
WlWin *wl_window_new(WlApp *app, const char *cwd, char **cmd, int ww, int wh, int skip_tab);
void wl_win_create_objects(WlWin *w);
void wl_win_paint(WlWin *w, WlShmBuf *b);
void wl_win_resize(WlWin *w, int nw, int nh);
void wl_win_key(WlWin *w, KeySym ks, const char *utf8, int ulen, int shift, int ctrl, int alt);
void wl_win_pointer_enter(WlWin *w, double x, double y);
void wl_win_pointer_motion(WlWin *w, double x, double y, unsigned mods);
void wl_win_pointer_button(WlWin *w, int button, int pressed, double x, double y, unsigned mods,
                           uint32_t time);
void wl_win_pointer_axis(WlWin *w, double x, double y, int dir);
void wl_win_focus(WlWin *w, int focused);
void wl_win_tick(WlWin *w, int blink_on);
void wl_damage(WlWin *w, int x, int y, int ww, int hh);
void wl_win_back_release(WlWin *w);
void wl_win_close(WlWin *w);
void wl_win_paste_text(WlWin *w, const char *txt, size_t len);
void wl_win_paste_confirm(WlWin *w, int accept);
void wl_app_apply_settings(WlApp *app);
int wl_session_restore(WlApp *app);
void wl_session_save(WlApp *app);
void wl_session_clear(void);

/* Delade funktioner mellan wl_ui.c och wl_input.c */
int wl_is_directory(const char *path);
void wl_term_get_cwd(WlTerm *t, char *buf, size_t sz);
void wl_tab_title_of(WlTab *tab, char *out, size_t outsz);
void wl_layout(WlWin *w);
void wl_update_title(WlWin *w);
void wl_make_active(WlWin *w, WlTerm *t);
WlTab *wl_add_tab(WlWin *w, const char *cwd_in, char **cmd);
void wl_close_tab(WlWin *w, WlTab *tab);
void wl_split(WlWin *w, int dir);
void wl_terminal_close(WlTerm *t);
void wl_zoom_step(WlWin *w, int delta);
void wl_zoom_reset(WlWin *w);
void wl_cycle_tab(WlWin *w, int dir);
void wl_select_tab(WlWin *w, int index);
void wl_focus_dir(WlWin *w, int dir);
void wl_hdr_find_rect(WlWin *w, int *x, int *y, int *ww, int *hh);
void wl_hdr_menu_rect(WlWin *w, int *x, int *y, int *ww, int *hh);
void wl_hdr_winbtn_rect(WlWin *w, int which, int *x, int *y, int *ww, int *hh);
int wl_header_tabs_layout(WlWin *w, WlTab **tabs, int *xs, int *ws, int *cxs, int *plus_x);
void wl_search_layout(WlWin *w, WlSearchLayout *r);
void wl_prefs_layout(WlWin *w, WlPrefsLayout *L);
void wl_paste_layout(WlWin *w, WlPasteLayout *L);
int wl_dropdown_geom(WlWin *w, const char **items, int *n, int *x, int *y, int *wide);
void wl_scroll_geom(WlPane *p, Term *T, int *th, int *maxpos, int *ty);
void wl_sel_commit(WlWin *w, WlTerm *term, int force_clipboard);
void wl_search_changed(WlWin *w);
void wl_search_step(WlWin *w, int backward);
void wl_search_show(WlWin *w);
void wl_search_hide(WlWin *w);
void wl_hint_stop(WlWin *w);
void wl_collect_terms(WlApp *app, WlTerm **arr, int *n, int max);
int wl_pty_read(WlApp *app, WlTerm *t);
void wl_take_clip(WlApp *app, WlTerm *t);

const char *wl_theme_label_at(int idx);
int wl_font_family_count(void);
const char *wl_font_family_at(int idx);
int wl_cursor_shape_index(const char *shape);
const char *wl_cursor_shape_label(int idx);
int wl_language_index(const char *id);
const char *wl_language_id(int idx);
const char *wl_language_label(int idx);

#endif /* LIGHTTERM_WL_H */
