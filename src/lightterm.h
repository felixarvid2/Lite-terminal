/* LightTerm – en lättviktig terminal för Linux.
 * SPDX-License-Identifier: MIT
 *
 * X11 och Wayland delar gränssnittet till terminalkärnan. Välj mellan
 * term.c och Blood med adaptern term_blood.c vid kompilering.
 */
#ifndef LIGHTTERM_H
#define LIGHTTERM_H

#include <X11/Xlib.h>
#include <X11/Xft/Xft.h>
#include <regex.h>
#include <stddef.h>
#include <stdint.h>
#include <sys/types.h>
#include <time.h>

#include "edition.h"

/* En färgpalett för terminalen. Alla färger är strängar i formatet #rrggbb. */
typedef struct {
    const char *id;
    const char *label;
    const char *fg;
    const char *bg;
    const char *cursor;
    const char *selection_bg;
    const char *selection_fg;
    const char *palette[16];
    int dark;
} Theme;

/* Åtgärder som kan styras med tangentbordet. */
enum {
    A_NONE = 0, A_NEW_TAB, A_NEW_WINDOW, A_PREFS, A_COPY, A_PASTE, A_SELECT_ALL,
    A_FIND, A_CLEAR, A_SPLIT_R, A_SPLIT_D, A_CLOSE_PANE, A_CLOSE_TAB, A_CLOSE_WIN,
    A_ZOOM_IN, A_ZOOM_OUT, A_ZOOM_RESET, A_FULLSCREEN, A_TAB_NEXT, A_TAB_PREV,
    A_FOCUS_L, A_FOCUS_R, A_FOCUS_U, A_FOCUS_D, A_SHORTCUTS, A_ABOUT,
    A_HINT, A_COPY_OUTPUT, A_PROMPT_PREV, A_PROMPT_NEXT, A_SYNC_INPUT,
    A_RENAME_TAB, A_PANE_MAX, A_PANE_EQUAL, A_PANE_WIDER, A_PANE_NARROWER,
    A_PANE_TALLER, A_PANE_SHORTER,
    A_COUNT
};

#define LT_MAX_KEYBINDS 64
#define LT_KEY_SPEC_MAX 48
enum {
    LT_MOD_CTRL = 1,
    LT_MOD_SHIFT = 2,
    LT_MOD_ALT = 4,
    LT_MOD_SUPER = 8,
};

typedef struct {
    int action;
    unsigned mods;
    uint32_t keysym;
    char spec[LT_KEY_SPEC_MAX];
} LtKeyBind;

/* Alla inställningar. Strukturen innehåller inga pekare och kan kopieras rakt. */
typedef struct {
    char theme[32];
    char font_family[128];
    int font_size;
    int scrollback;
    int copy_on_select;
    int audible_bell;
    int cursor_blink;
    char cursor_shape[16]; /* block, ibeam eller underline */
    int bold_is_bright;
    int hyperlinks;
    int scroll_on_output;
    int scroll_on_keystroke;
    char shell[512];
    char editor[256];   /* redigerare för länkar med radnummer */
    int window_width;
    int window_height;
    int allow_osc52;      /* tillåt program att sätta urklipp via OSC 52 */
    int osc52_max;        /* största urklipp via OSC 52 i byte */
    int restore_session;  /* återställ flikar och paneler vid start */
    int notifications;    /* skicka OSC 9/777 till skrivbordet när fönstret inte har fokus */
    int visual_bell;      /* visuell klocka i stället för ljud */
    char language[8];     /* auto, en eller sv */
    double opacity;       /* 0.3–1.0, 1.0 = ogenomskinlig */
    double ui_scale;      /* 0.5–3.0, skalar gränssnittet, standard 1.0 */
    int padding;          /* inre marginal i pixlar, standard 8 */
    char term_name[64];   /* TERM till barnskal, standard xterm-256color */
    int persistent_sessions; /* 1 = starta beständiga sessioner automatiskt */
    int detach_on_close;     /* 1 = stäng fönstret utan att avsluta sessionen */
    char profile[64];     /* aktiv profil, tom = standard */
    LtKeyBind keys[LT_MAX_KEYBINDS]; /* egna tangentbindningar */
    int nkeys;
} Config;

/* i18n.c */
void i18n_init(const char *setting);
const char *tr(const char *sv);
int i18n_is_sv(void);

/* session.c */
#define SESS_NAME_MAX 64
#define SESS_MAX_MEMBERS 32
#define SESS_LAYOUT_MAX (64u * 1024u)
int session_ensure_server(void);
int lt_peer_is_self(int fd);
char *lt_ipc_read(int fd, size_t *len);
char **lt_ipc_args(char *msg, size_t len);
char **session_bridge_argv(const char *self, const char *name, char *const cmd[]);
void session_server_run(void);
int session_bridge(const char *name);
int session_bridge_args(const char *name, char *const args[]);
int session_list_cmd(void);
int session_kill_cmd(const char *name);
int session_detach_cmd(const char *name);
int session_name_valid(const char *name);
int session_layout_set(const char *base, const char *data, size_t len);
char *session_layout_get(const char *base, char members[][SESS_NAME_MAX], int max_members,
                         int *nmembers);
int session_new_pane_name(const char *base, char *out, size_t outsz);
int session_kill_pane(const char *name);

/* config.c */
void config_set_defaults(Config *cfg);
#define LT_PREFS_FOCUS_LAST 24
int lt_prefs_key(Config *d, int *focus, int *dd, int *dd_sel, int ks, int shift);
int lt_prefs_key_count(void);
const char *lt_prefs_key_at(int i);
long long lt_now_ms(void);
int lt_bell_tick(long long *until, long long now);
int config_migrate_dry_run(char *out, size_t outsz);
void lt_notify(const char *title, const char *body);
int config_deprecation_count(void);
int lt_config_migrate_text(const char *v1, char *out, size_t outsz, char *report, size_t reportsz);
void config_load(Config *cfg);
void config_load_profile(Config *cfg, const char *profile);
int config_save(const Config *cfg);
int config_profile_valid(const char *name);
const char *config_active_profile(void);
const char *config_active_path(void);
long long config_file_mtime_ns(void);
const Theme *theme_get(const char *id);
int theme_count(void);
const Theme *theme_at(int index);
int theme_is_dark(const Theme *theme);
int theme_reload_custom(void);
int theme_filter_count(const char *query);
int theme_filter_at(const char *query, int index);
uint32_t color_parse_hex(const char *hex, uint32_t fallback);
const char *action_name(int action);
int action_from_name(const char *name);
int keybind_parse(const char *spec, unsigned *mods, uint32_t *keysym, char *norm, size_t n);
int keybind_action(const Config *cfg, int shift, int ctrl, int alt, int super, uint32_t keysym);
int keybind_conflicts(const Config *cfg);
void config_reset_keybinds(Config *cfg);

/* ------------------------------------------------------------------------- */
/* Terminalkärna (term.c)                                                    */
/* ------------------------------------------------------------------------- */

#ifdef LT_BLOOD
#include "lightterm-blood.h"
typedef lightterm_Cell Cell;
#else
/* En teckencell. 12 byte per cell håller scrollback minnesbillig. */
typedef struct {
    uint32_t ch;    /* Unicode-kodpunkt, 0 = tom */
    uint8_t fg;     /* index i Term.colors */
    uint8_t bg;     /* index i Term.colors */
    uint16_t flags; /* F_* */
    uint8_t link;   /* hyperlänk (OSC 8): index i Term.uris, 0 = ingen */
    uint8_t ulstyle;/* 0 rakt, 1 dubbelt, 2 vågigt, 3 streckat, 4 streck */
    uint8_t ulcolor;/* index i Term.colors när F_ULCOLOR är satt */
} Cell;
#endif

enum {
    F_BOLD = 1,
    F_DIM = 2,
    F_ITALIC = 4,
    F_UNDER = 8,
    F_REVERSE = 16,
    F_STRIKE = 32,
    F_WIDE = 64,     /* första cellen i ett brett tecken */
    F_CONT = 128,    /* andra cellen i ett brett tecken */
    F_ULCOLOR = 256, /* understrykningsfärg i Cell.ulcolor */
};

enum {
    COLOR_DEF_FG = 16,  /* standardförgrund */
    COLOR_DEF_BG = 17,  /* standardbakgrund */
    COLOR_CUSTOM = 18,  /* första egna färgen (256-färg eller truecolor) */
    COLOR_TABLE = 256,
};

typedef struct {
    int cols, rows;
    Cell **ring;      /* ringbuffert med rader */
    int cap;          /* antal platser i ringen */
    int start;        /* fysiskt index för logisk rad 0 */
    int count;        /* antal rader (historik + skärm) */
} Buf;

/* En bild placerad på en logisk rad och kolumn i huvudbufferten. */
typedef struct TermImage {
    int id;
    int w, h;        /* bildens pixelstorlek */
    int col;         /* ankarkolumn i terminalceller */
    long line;       /* ankrad logisk rad i huvudbufferten */
    size_t bytes;
    unsigned char *rgba;
    struct TermImage *next;
} TermImage;

/* Tangent- och musmodifierare till term_key/term_mouse. */
enum { TM_SHIFT = 1, TM_CTRL = 2, TM_ALT = 4 };

typedef struct Term {
#ifdef LT_BLOOD
    uint64_t engine; /* ägt handtag, en terminal per panel */
#endif
    /* Storlek */
    int cols, rows;

    /* Buffertar: huvudskärm med scrollback och alternativ skärm */
    Buf main_buf, alt_buf, *buf;
    int in_alt;

    /* Markör */
    int cx, cy;
    int wrap_pending;
    int top, bottom;             /* rullningsområde, 0-baserat och inklusive */

    /* Aktuella attribut */
    uint8_t fg, bg;
    uint16_t flags;
    uint8_t ulstyle, ulcolor;

    /* Lägen */
    int autowrap, origin, insert_mode, lnm;
    int cursor_visible, app_cursor, app_keypad;
    int mouse_mode;              /* 0, 1000, 1002 eller 1003 */
    int mouse_sgr, bracketed_paste, focus_report;
    int sync_output;             /* DEC 2026: skjut upp ritning tills läget stängs */
    time_t sync_since;           /* när synkroniserad utdata slogs på */
    int kitty_flags;             /* tangentbordsprotokoll (kitty), 0 = av */
    int kitty_stack[8];
    int kitty_depth;
    int modify_other_keys;       /* xterm modifyOtherKeys, 0 = av */

    /* Teckentabeller (DEC specialgrafik) och senaste tecknet (REP) */
    int g0_gfx, g1_gfx, gl;
    uint32_t last_cp;
    int cursor_style;            /* 0 standard, 1 block, 2 understrykning, 3 balk */

    /* Sparad markör (DECSC) */
    int s_cx, s_cy;
    uint8_t s_fg, s_bg;
    uint16_t s_flags;
    uint8_t s_ulstyle, s_ulcolor;
    int s_origin, s_autowrap, s_valid;

    /* Färger: 0-15 palett, 16 standard-fg, 17 standard-bg, 18- egna */
    uint32_t colors[COLOR_TABLE];
    uint32_t default_colors[16]; /* temats palett för OSC 104 */
    int ncolors;

    /* Tolkare */
    int pstate;
    int p_private;
    int p_inter;
    int nparams;
    int params[24];
    int p_sub[24];
    int cur_val, cur_digits;
    char *osc;
    int osc_len;
    int osc_cap;
    size_t osc52_max;            /* största OSC 52-urklipp i byte */
    uint32_t utf8_cp;
    int utf8_need;

    /* Utdata till skalet */
    char *out;
    int out_len, out_cap;

    /* Scrollback och vy */
    int scrollback;              /* högsta antal historikrader */
    int view_off;                /* antal rader upp från botten */

    /* Markering: [start, slut) i logiska radnummer */
    int sel_active;
    int sel_mode;                /* 0 tecken, 1 ord, 2 rad, 3 block */
    int sel_block;               /* rektangulär blockmarkering */
    long sel_aline; int sel_acol; /* ankare */
    long sel_line0, sel_line1;
    int sel_col0, sel_col1;
    long sel_anchor_w0, sel_anchor_w1; /* ordgränser vid ankaret */

    /* Sökträff att lyfta fram */
    long hl_line;
    int hl_col0, hl_col1;

    /* Status */
    int dirty;
    int title_dirty;
    int bell;
    int notify_pending;
    int prompt_state;   /* OSC 133: 0 okänd, 1 vid prompt, 2 kommando körs */
    int last_exit;      /* status från OSC 133;D */
    int cmd_done_pending; /* visa bakgrundsnotis när kommandot klart */
    char notify_title[128];
    char notify_body[256];
    int exited;
    int closing;
    int fd;
    pid_t pid;
    char title[256];
    char term_name[64]; /* TERM-värde till barnskal, standard xterm-256color */

    /* Scrollback: trimmade rader, komprimering när fönstret är stilla */
    Cell *scratch;      /* tillfällig rad när en trimmad/komprimerad rad läses */
    int scratch_cols;
    int compact_cursor; /* nästa historikrad att komprimera, -1 = klar */

    /* Hyperlänkar (OSC 8): celler pekar på en URI i tabellen med sin link */
    char *uris[256];
    int cur_link;

    /* Skalintegration (OSC 7 och 133) och förlopp (OSC 9;4) */
    char osc_cwd[512];
    int progress;       /* 0-100 */
    int progress_state; /* 0 ingen, 1/3 pågår, 2 fel */

    /* Urklippsförfrågan från OSC 52, töms av gränssnittet */
    char *clip_req;
    int clip_req_len;
    int clip_req_sel;   /* 0 = CLIPBOARD, 1 = PRIMARY */

    /* Inline-bilder (Sixel och Kitty) */
    TermImage *images;
    size_t image_bytes;
    int image_count;
    int feeding; /* i term_feed: utdata till programmet är svar, inte tangenter */
    int next_image_id;

    /* Strängbuffert för DCS/APC (Sixel, Kitty, DECRQSS m.m.) */
    char *str;
    int str_len, str_cap;
    unsigned char str_kind;
    int str_drop;

    /* Kitty-bilder som skickas i delar */
    unsigned char *kit_raw;
    size_t kit_len, kit_cap;
    int kit_fmt, kit_w, kit_h, kit_more;
} Term;

/* Livscykel */
void term_init(Term *t, int cols, int rows, int scrollback);
void term_free(Term *t);
void term_set_osc52_max(Term *t, size_t max);
void term_set_theme(Term *t, const Theme *th);
void term_set_size(Term *t, int cols, int rows);
void term_set_scrollback(Term *t, int lines);
void term_clear_scrollback(Term *t);
void term_reset(Term *t);
int term_spawn(Term *t, char *const argv[], const char *cwd, const char *term_name);
void term_close_pty(Term *t);

/* Data */
void term_feed(Term *t, const char *data, size_t len);
void term_queue(Term *t, const char *data, size_t len);
int term_flush(Term *t);
void term_write_str(Term *t, const char *s);
int term_has_output(const Term *t);
int term_sync_blocked(const Term *t);

/* Tangentbord och mus */
void term_key(Term *t, KeySym ks, const char *utf8, int ulen, unsigned mods);
void term_paste(Term *t, const char *text, size_t len);
int term_mouse_active(const Term *t);
void term_mouse(Term *t, int button, int press, int col, int row, unsigned mods);
void term_mouse_motion(Term *t, int button_down, int col, int row, unsigned mods);

/* Vy och rader */
long term_line_count(const Term *t);
long term_top_line(const Term *t);
Cell *term_line(Term *t, long logical);
void term_scroll_view(Term *t, int delta);
void term_scroll_to(Term *t, int view_off);
int term_hist_lines(const Term *t);
int term_compact(Term *t, int max_rows);
int term_compact_wants(const Term *t);

/* Text och markering */
int term_line_text(Term *t, long line, char *out, int outsz, int *colmap, int mapsz);
int term_sel_text(Term *t, char **out);
void term_sel_start(Term *t, long line, int col, int mode);
void term_sel_update(Term *t, long line, int col);
void term_sel_clear(Term *t);
void term_sel_all(Term *t);
long term_word_start(Cell *cells, int cols, int col);
long term_word_end(Cell *cells, int cols, int col);
void term_hl_clear(Term *t);
void term_hl_set(Term *t, long line, int col0, int col1);
void term_ensure_visible(Term *t, long line);

/* Skalintegration: hoppa mellan kommandoprompt och hämta senaste utdata */
long term_prompt_jump(Term *t, long current_top, int dir);
int term_cmd_output(Term *t, char **out);

/* Hjälpfunktioner */
int lt_utf8_encode(uint32_t cp, char *out);
int lt_char_width(uint32_t cp);
void lt_utf8_decode(const char *s, uint32_t *cp, int *bytes);
unsigned char *lt_b64_decode(const char *in, size_t len, int *out_len);
int lt_text_has_newline(const char *s, size_t len);
int lt_count_lines(const char *s, size_t len);
char *lt_shell_quote(const char *s);
char *lt_uris_to_paste(const char *list, size_t len, int *lines);

/* Sökning och redigerarlänkar (term.c) */
typedef struct {
    const char *needle;
    int nlen;
    char *nlow;
    regex_t *re;
    int regex;
    int case_sens;
} LtPat;
int lt_pat_prepare(LtPat *pt, const char *needle, int case_sens, int regex);
void lt_pat_free(LtPat *pt);
int lt_search_find(Term *T, const LtPat *pt, long start_line, int start_col, int dir, long *ol,
                   int *oc, int *olen);
int term_search_count(Term *T, const char *needle, int case_sens, int regex, long hl_line,
                      int hl_col, int *index);
int lt_link_edit_target(const char *uri, char *path, size_t psz, int *line, int *col);
const char *lt_editor_choice(const char *setting);
int lt_editor_args(char *editor, const char *path, int line, int col, char *plus1, size_t p1sz,
                   char *plus2, size_t p2sz, char **argv, int max);
int lt_tab_layout(const int *want, int n, int avail, int active, int *first, int *widths);
int lt_term_busy(Term *t);
int lt_term_working(Term *t);
void lt_pct_encode(const char *s, char *out, size_t outsz);
void lt_pct_decode(const char *s, char *out, size_t outsz);

/* Inbyggda emoji-bilder (emoji.c) */
int lt_emoji_art(uint32_t cp, const char *const **rows);
uint32_t lt_emoji_pixel(char c);

/* Inline-bilder (image.c och term.c) */
int lt_image_decode_sixel(const char *data, size_t len, int *w, int *h,
                          unsigned char **rgba, size_t maxbytes);
int lt_image_decode_png(const unsigned char *data, size_t len, int *w, int *h,
                        unsigned char **rgba, size_t maxbytes);
int lt_image_decode_kitty_raw(int fmt, int w, int h, const unsigned char *data, size_t len,
                              int *ow, int *oh, unsigned char **rgba, size_t maxbytes);
TermImage *term_image_list(const Term *t);
int term_image_count(const Term *t);
size_t term_image_bytes(const Term *t);
void term_image_clear(Term *t);

/* ------------------------------------------------------------------------- */
/* Gränssnitt (ui.c) och programstart (main.c)                               */
/* ------------------------------------------------------------------------- */

typedef struct Win Win;

typedef struct App {
    Display *dpy;
    int screen;
    Window root;
    Visual *visual;
    int depth;
    Colormap cmap;
    Atom utf8_string, clipboard, targets, text_atom, wm_protocols, wm_delete;
    Atom net_wm_name, net_wm_pid, net_wm_state, net_wm_state_fs, paste_prop;
    Atom xdnd_aware, xdnd_enter, xdnd_position, xdnd_status, xdnd_drop, xdnd_finished, xdnd_leave;
    Atom xdnd_selection, uri_list, drop_prop, xdnd_copy;
    Window xdnd_src;
    Win *xdnd_win;
    int xdnd_fallback;
    XIM im;
    Config config;
    const Theme *theme;
    Win *windows;
    /* Färgcache för Xft */
    struct { uint32_t rgb; XftColor c; } ccol[256];
    int ncol;
    /* Urklipp */
    Window clip_owner, prim_owner;
    char *clip_text; int clip_len;
    char *prim_text; int prim_len;
    int listen_fd;
    char sock_path[256];
    int sig_pipe[2];
    struct { char *cwd; char **argv; } pending_init;
    char self_path[PATH_MAX];
    int session_loading, session_dirty;
    long long cfg_mtime;
    long long cfg_check_ms;
    int running;
} App;

#define LIGHTTERM_TOGGLE_MSG "\001toggle"

int ui_init(App *app);
Win *ui_window_new(App *app, const char *cwd, char **cmd);
void ui_run(App *app);
void ui_set_listen_fd(App *app, int fd, const char *path);
int session_restore(App *app);
void session_save(App *app);
void session_clear(void);

#endif /* LIGHTTERM_H */
