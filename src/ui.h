/* LightTerm – interna deklarationer för gränssnittet (X11 + Xft).
 * SPDX-License-Identifier: MIT
 */
#ifndef LIGHTTERM_UI_H
#define LIGHTTERM_UI_H

#include "lightterm.h"

#include <limits.h>
#include <regex.h>
#include <X11/keysym.h>

#define HDR_H 36
#define SEARCH_H 30
#define SB_W 6
#define DIV_W 4
#define PAD_X 8
#define PAD_TOP 8
#define PAD_BOTTOM 4

typedef struct Terminal Terminal;
typedef struct Pane Pane;
typedef struct Tab Tab;

struct Terminal {
    Win *win;
    Tab *tab;
    Pane *pane;
    Term term;
    char cwd[PATH_MAX];
};

struct Pane {
    int split;
    int dir;        /* 0 = vänster/höger, 1 = över/under */
    double ratio;   /* andel för a */
    Pane *a, *b, *parent;
    Terminal *term;
    int x, y, w, h; /* yttre rektangel */
    int gx, gy;     /* cellområdets övre vänstra hörn */
    int gw, gh;     /* cellområdets storlek i pixlar */
    int cols, rows;
};

struct Tab {
    Win *win;
    Pane *root;
    Terminal *active;
    int activity;   /* 1 = ny utdata, 2 = klocka i en flik som inte syns */
    char custom[128]; /* eget fliknamn, tomt = automatiskt */
    Pane *max_pane;   /* maximerad panel, NULL = normal */
    Tab *prev, *next;
};

/* En länk på skärmen (för snabblänkar och Ctrl+klick). */
typedef struct {
    long line;
    int col0, col1;
    int kind;       /* 0 URL, 1 filväg, 2 OSC 8 */
    char *uri;
    char label[4];
} LinkHint;

typedef struct LFont {
    XftFont *reg, *bold, *ital;
    int cw, asc, ch;
    int size;
    char family[128];
} LFont;

enum {
    A_NONE = 0, A_NEW_TAB, A_NEW_WINDOW, A_PREFS, A_COPY, A_PASTE, A_SELECT_ALL,
    A_FIND, A_CLEAR, A_SPLIT_R, A_SPLIT_D, A_CLOSE_PANE, A_CLOSE_TAB, A_CLOSE_WIN,
    A_ZOOM_IN, A_ZOOM_OUT, A_ZOOM_RESET, A_FULLSCREEN, A_TAB_NEXT, A_TAB_PREV,
    A_FOCUS_L, A_FOCUS_R, A_FOCUS_U, A_FOCUS_D, A_SHORTCUTS, A_ABOUT,
    A_HINT, A_COPY_OUTPUT, A_PROMPT_PREV, A_PROMPT_NEXT, A_SYNC_INPUT,
    A_RENAME_TAB, A_PANE_MAX, A_PANE_EQUAL, A_PANE_WIDER, A_PANE_NARROWER,
    A_PANE_TALLER, A_PANE_SHORTER,
};

typedef struct {
    const char *label;
    int action;
    int sep;
} MenuItem;

enum { OV_NONE = 0, OV_PREFS, OV_SHORTCUTS, OV_ABOUT, OV_PASTE_CONFIRM, OV_RENAME, OV_CLOSE_CONFIRM };
enum { DRAG_NONE = 0, DRAG_SELECT, DRAG_DIVIDER, DRAG_SCROLL, DRAG_TAB };

typedef struct {
    uint32_t bg, fg, cursor, sel_bg, sel_fg;
    uint32_t hdr, hdr_active, panel, btn, btn_hover, entry, border, dim;
    uint32_t accent, accent_fg, err, hl_bg, hl_fg;
    uint32_t pal[16];
    int dark;
} Pal;

struct Win {
    App *app;
    Window xwin;
    Pixmap back;
    GC gc;
    XftDraw *draw;
    XIC ic;
    int width, height, x, y;
    int fullscreen, focused;
    int maxed;            /* maximerat med den gröna knappen */
    int pre_x, pre_y, pre_w, pre_h;
    int hidden;           /* fönstret är dolt med --toggle */
    int sync_input;       /* skriv till alla paneler i fliken samtidigt */
    int dirty;
    long long bell_until;   /* visuell klocka aktiv till denna tid (ms) */
    double zoom;
    LFont font, uifont;
    int cw, ch, asc;      /* cellmått för terminalteckensnittet */
    Tab *tabs, *active_tab, *last_tab;
    Terminal *active;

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
    Tab *rename_tab;
    int close_action;            /* åtgärd som väntar på stängningsbekräftelse */
    int close_ok;                /* stängning bekräftad */
    Tab *last_tab_click;
    Time last_tab_time;
    long match_line;
    int match_col, match_len, match_valid;

    /* Snabblänkar (Ctrl+Skift+U) */
    int hint_mode;
    LinkHint *hints;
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
    int prefs_dd;       /* -1 stängd, 0 tema, 1 teckensnitt, 2 markörform, 3 språk */
    int prefs_focus;    /* 0 inget, 1 skal-fältet */
    char shell_edit[512];
    int shell_len;

    /* Bekräftelse av inklistring med flera rader */
    char *paste_buf;
    int paste_len, paste_lines;

    /* Reservteckensnitt för tecken som basteckensnittet saknar */
    XftFont *fb[32];
    uint32_t fb_cp[32];
    int nfb, fb_next;

    /* Drag och klick */
    int drag;
    Pane *drag_pane;
    int drag_off;
    Terminal *drag_term;
    Tab *drag_tab;
    int drag_tab_x;
    int click_count;
    Time click_time;
    int click_x, click_y;
    int mouse_term_btn;
    int blink_on;
    Win *next;
};

typedef struct {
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
} PrefsLayout;

typedef struct {
    int px, py, pw, ph;
    int cancel_x, cancel_y, ok_x, ok_y, bw, bh;
} PasteLayout;

typedef struct {
    int ex, ey, ew, eh;
    int bx_case, bx_regex, bx_prev, bx_next, bx_close, by, bs;
    int sx, sw;
} SearchLayout;

/* --- ui.c --- */
void ui_collect_terms(App *app, Terminal **arr, int *n, int max);
Win *ui_find_win(App *app, Window xwin);
void win_layout(Win *w);
void win_paint(Win *w);
void win_update_title(Win *w);
void win_load_fonts(Win *w, int terminal_only);
void win_resize_back(Win *w, int nw, int nh);
void win_pal(const App *app, Pal *P);
Pal pal_make(const Theme *th);
void win_make_active(Win *w, Terminal *t);
Tab *win_add_tab(Win *w, const char *cwd, char **cmd);
void win_close(Win *w);
void win_close_tab(Win *w, Tab *tab);
void win_split(Win *w, int dir);
void win_zoom_step(Win *w, int delta);
void win_zoom_reset(Win *w);
void win_cycle_tab(Win *w, int dir);
void win_select_tab(Win *w, int index);
void win_focus_dir(Win *w, int dir);
void win_apply_settings(App *app);
void win_set_fullscreen(Win *w, int on);
void win_toggle_maximize(Win *w);
void win_copy(Win *w);
void win_select_all(Win *w);
void win_clear(Win *w);
void win_hint_stop(Win *w);
void terminal_close(Terminal *t);
void term_get_cwd(Terminal *t, char *buf, size_t sz);
void win_scroll_geom(Pane *p, Term *T, int *th, int *maxpos, int *ty);
int is_directory(const char *path);
void win_paste_text(Win *w, const char *txt, size_t len);
void win_paste_confirm(Win *w, int accept);
XftFont *font_fallback(Win *w, uint32_t cp, int bold, int italic, int size);

/* ritning */
void win_render_prefs(Win *w, const Pal *P);
void win_render_shortcuts(Win *w, const Pal *P);
void win_render_about(Win *w, const Pal *P);
void win_render_paste(Win *w, const Pal *P);
void paste_layout(Win *w, PasteLayout *L);
void win_render_menu(Win *w, const Pal *P);
void win_render_dropdown(Win *w, const Pal *P);
void prefs_layout(Win *w, PrefsLayout *L);
void search_layout(Win *w, SearchLayout *r);
void hdr_find_rect(Win *w, int *x, int *y, int *ww, int *hh);
void hdr_menu_rect(Win *w, int *x, int *y, int *ww, int *hh);
void hdr_winbtn_rect(Win *w, int which, int *x, int *y, int *ww, int *hh);
int header_tabs_layout(Win *w, Tab **tabs, int *xs, int *ws, int *cxs, int *plus_x);
void fill_rect(Win *w, int x, int y, int ww, int hh, uint32_t rgb);
void draw_text(Win *w, const LFont *f, int bold, int italic, uint32_t rgb, int x, int baseline, const char *s, int len);
int text_w(Win *w, const LFont *f, int bold, const char *s, int len);
int ellipsize(Win *w, const LFont *f, const char *s, int maxw, char *out, int outsz);
int dropdown_geom(Win *w, const char **items, int *n, int *x, int *y, int *wide);
uint32_t rgb_mix(uint32_t a, uint32_t b, double t);
int font_text_w(Display *dpy, XftFont *xf, const char *s, int len);
const char *theme_label_at(int idx);
const char *font_family_at(int idx);
int font_family_count(void);
int cursor_shape_index(const char *shape);
const char *cursor_shape_label(int idx);
int language_index(const char *id);
const char *language_id(int idx);
const char *language_label(int idx);
void draw_button(Win *w, const Pal *P, int x, int y, int ww, int hh, const char *label, int primary);
void draw_combo(Win *w, const Pal *P, int x, int y, int ww, int hh, const char *text);
XftColor *xcolor(App *app, uint32_t rgb);

/* --- input.c --- */
void win_search_show(Win *w);
void win_search_hide(Win *w);
void win_search_changed(Win *w);
void win_search_step(Win *w, int backward);
void win_menu_open(Win *w, int x, int y, int context);
void win_menu_close(Win *w);
void win_prefs_open(Win *w);
void win_overlay_close(Win *w);
void win_do_action(Win *w, int action);
void win_handle_key(Win *w, XKeyEvent *ev);
void win_handle_button_press(Win *w, XButtonEvent *ev);
void win_handle_button_release(Win *w, XButtonEvent *ev);
void win_handle_motion(Win *w, XMotionEvent *ev);

#endif /* LIGHTTERM_UI_H */
