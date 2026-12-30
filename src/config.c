/* LightTerm – inläsning och sparande av inställningar samt färgteman.
 * SPDX-License-Identifier: MIT
 */
#include "lightterm.h"

#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include <X11/keysym.h>

/* Färgpaletterna är valda för att ge god kontrast och tydliga ANSI-färger. */
static const Theme themes[] = {
    {
        .id = "dark",
        .label = "Catppuccin Mocha",
        .fg = "#cdd6f4",
        .bg = "#1e1e2e",
        .cursor = "#f5e0dc",
        .selection_bg = "#585b70",
        .selection_fg = "#cdd6f4",
        .palette = {
            "#45475a", "#f38ba8", "#a6e3a1", "#f9e2af",
            "#89b4fa", "#f5c2e7", "#94e2d5", "#bac2de",
            "#585b70", "#f38ba8", "#a6e3a1", "#f9e2af",
            "#89b4fa", "#f5c2e7", "#94e2d5", "#a6adc8",
        },
        .dark = 1,
    },
    {
        .id = "light",
        .label = "Catppuccin Latte",
        .fg = "#4c4f69",
        .bg = "#eff1f5",
        .cursor = "#dc8a78",
        .selection_bg = "#acb0be",
        .selection_fg = "#4c4f69",
        .palette = {
            "#5c5f77", "#d20f39", "#40a02b", "#df8e1d",
            "#1e66f5", "#ea76cb", "#179299", "#acb0be",
            "#6c6f85", "#d20f39", "#40a02b", "#df8e1d",
            "#1e66f5", "#ea76cb", "#179299", "#bcc0cc",
        },
        .dark = 0,
    },
    {
        .id = "nord",
        .label = "Nord",
        .fg = "#d8dee9",
        .bg = "#2e3440",
        .cursor = "#d8dee9",
        .selection_bg = "#4c566a",
        .selection_fg = "#eceff4",
        .palette = {
            "#3b4252", "#bf616a", "#a3be8c", "#ebcb8b",
            "#81a1c1", "#b48ead", "#88c0d0", "#e5e9f0",
            "#4c566a", "#bf616a", "#a3be8c", "#ebcb8b",
            "#81a1c1", "#b48ead", "#8fbcbb", "#eceff4",
        },
        .dark = 1,
    },
    {
        .id = "dracula",
        .label = "Dracula",
        .fg = "#f8f8f2",
        .bg = "#282a36",
        .cursor = "#f8f8f2",
        .selection_bg = "#44475a",
        .selection_fg = "#f8f8f2",
        .palette = {
            "#21222c", "#ff5555", "#50fa7b", "#f1fa8c",
            "#bd93f9", "#ff79c6", "#8be9fd", "#f8f8f2",
            "#6272a4", "#ff6e6e", "#69ff94", "#ffffa5",
            "#d6acff", "#ff92df", "#a4ffff", "#ffffff",
        },
        .dark = 1,
    },
    {
        .id = "solarized-dark",
        .label = "Solarized mörk",
        .fg = "#839496",
        .bg = "#002b36",
        .cursor = "#93a1a1",
        .selection_bg = "#073642",
        .selection_fg = "#93a1a1",
        .palette = {
            "#073642", "#dc322f", "#859900", "#b58900",
            "#268bd2", "#d33682", "#2aa198", "#eee8d5",
            "#002b36", "#cb4b16", "#586e75", "#657b83",
            "#839496", "#6c71c4", "#93a1a1", "#fdf6e3",
        },
        .dark = 1,
    },
    {
        .id = "solarized-light",
        .label = "Solarized ljus",
        .fg = "#657b83",
        .bg = "#fdf6e3",
        .cursor = "#586e75",
        .selection_bg = "#eee8d5",
        .selection_fg = "#586e75",
        .palette = {
            "#073642", "#dc322f", "#859900", "#b58900",
            "#268bd2", "#d33682", "#2aa198", "#eee8d5",
            "#002b36", "#cb4b16", "#586e75", "#657b83",
            "#839496", "#6c71c4", "#93a1a1", "#f6f0df",
        },
        .dark = 0,
    },
    {
        .id = "gruvbox-dark",
        .label = "Gruvbox mörk",
        .fg = "#ebdbb2",
        .bg = "#282828",
        .cursor = "#ebdbb2",
        .selection_bg = "#504945",
        .selection_fg = "#ebdbb2",
        .palette = {
            "#282828", "#cc241d", "#98971a", "#d79921",
            "#458588", "#b16286", "#689d6a", "#a89984",
            "#928374", "#fb4934", "#b8bb26", "#fabd2f",
            "#83a598", "#d3869b", "#8ec07c", "#ebdbb2",
        },
        .dark = 1,
    },
    {
        .id = "tokyo-night",
        .label = "Tokyo Night",
        .fg = "#c0caf5",
        .bg = "#1a1b26",
        .cursor = "#c0caf5",
        .selection_bg = "#33467c",
        .selection_fg = "#c0caf5",
        .palette = {
            "#15161e", "#f7768e", "#9ece6a", "#e0af68",
            "#7aa2f7", "#bb9af7", "#7dcfff", "#a9b1d6",
            "#414868", "#f7768e", "#9ece6a", "#e0af68",
            "#7aa2f7", "#bb9af7", "#7dcfff", "#c0caf5",
        },
        .dark = 1,
    },
    {
        .id = "one-dark",
        .label = "One Dark",
        .fg = "#abb2bf",
        .bg = "#282c34",
        .cursor = "#528bff",
        .selection_bg = "#3e4451",
        .selection_fg = "#abb2bf",
        .palette = {
            "#1e2127", "#e06c75", "#98c379", "#d19a66",
            "#61afef", "#c678dd", "#56b6c2", "#abb2bf",
            "#5c6370", "#e06c75", "#98c379", "#d19a66",
            "#61afef", "#c678dd", "#56b6c2", "#ffffff",
        },
        .dark = 1,
    },
    {
        .id = "rose-pine",
        .label = "Rosé Pine",
        .fg = "#e0def4",
        .bg = "#191724",
        .cursor = "#ebbcba",
        .selection_bg = "#403d52",
        .selection_fg = "#e0def4",
        .palette = {
            "#26233a", "#eb6f92", "#31748f", "#f6c177",
            "#9ccfd8", "#c4a7e7", "#ebbcba", "#e0def4",
            "#6e6a86", "#eb6f92", "#31748f", "#f6c177",
            "#9ccfd8", "#c4a7e7", "#ebbcba", "#e0def4",
        },
        .dark = 1,
    },
    {
        .id = "kanagawa",
        .label = "Kanagawa",
        .fg = "#dcd7ba",
        .bg = "#1f1f28",
        .cursor = "#c8c093",
        .selection_bg = "#2d4f67",
        .selection_fg = "#c8c093",
        .palette = {
            "#1f1f28", "#c34043", "#76946a", "#c0a36e",
            "#7e9cd8", "#957fb8", "#6a9589", "#c8c093",
            "#727169", "#e82424", "#98bb6c", "#e6c384",
            "#7fb4ca", "#938aa9", "#7aa89f", "#dcd7ba",
        },
        .dark = 1,
    },
    {
        .id = "monokai",
        .label = "Monokai",
        .fg = "#f8f8f2",
        .bg = "#272822",
        .cursor = "#f8f8f0",
        .selection_bg = "#49483e",
        .selection_fg = "#f8f8f2",
        .palette = {
            "#272822", "#f92672", "#a6e22e", "#f4bf75",
            "#66d9ef", "#ae81ff", "#a1efe4", "#f8f8f2",
            "#75715e", "#f92672", "#a6e22e", "#f4bf75",
            "#66d9ef", "#ae81ff", "#a1efe4", "#f9f8f5",
        },
        .dark = 1,
    },
    {
        .id = "everforest-dark",
        .label = "Everforest Dark",
        .fg = "#d3c6aa",
        .bg = "#2d353b",
        .cursor = "#e69875",
        .selection_bg = "#475258",
        .selection_fg = "#d3c6aa",
        .palette = {
            "#343f44", "#e67e80", "#a7c080", "#dbbc7f",
            "#7fbbb3", "#d699b6", "#83c092", "#d3c6aa",
            "#7a8478", "#e67e80", "#a7c080", "#dbbc7f",
            "#7fbbb3", "#d699b6", "#83c092", "#f2efdf",
        },
        .dark = 1,
    },
    {
        .id = "ayu-mirage",
        .label = "Ayu Mirage",
        .fg = "#cccac2",
        .bg = "#1f2430",
        .cursor = "#ffcc66",
        .selection_bg = "#33415e",
        .selection_fg = "#cccac2",
        .palette = {
            "#1f2430", "#f28779", "#bae67e", "#ffd580",
            "#73d0ff", "#d4bfff", "#95e6cb", "#c7c7c7",
            "#323e4f", "#f28779", "#bae67e", "#ffd580",
            "#73d0ff", "#d4bfff", "#95e6cb", "#ffffff",
        },
        .dark = 1,
    },
    {
        .id = "palenight",
        .label = "Palenight",
        .fg = "#eeffff",
        .bg = "#292d3e",
        .cursor = "#ffcc00",
        .selection_bg = "#444267",
        .selection_fg = "#eeffff",
        .palette = {
            "#292d3e", "#f07178", "#c3e88d", "#ffcb6b",
            "#82aaff", "#c792ea", "#89ddff", "#eeffff",
            "#676e95", "#ff5370", "#c3e88d", "#ffcb6b",
            "#82aaff", "#c792ea", "#89ddff", "#ffffff",
        },
        .dark = 1,
    },
    {
        .id = "cobalt2",
        .label = "Cobalt2",
        .fg = "#ffffff",
        .bg = "#193549",
        .cursor = "#ffc600",
        .selection_bg = "#0050a4",
        .selection_fg = "#ffffff",
        .palette = {
            "#000000", "#ff0000", "#38de21", "#ffe50a",
            "#1460d2", "#ff005d", "#00bbbb", "#bbbbbb",
            "#555555", "#f40e17", "#3bd01d", "#edc809",
            "#5555ff", "#ff55ff", "#6ae3fa", "#ffffff",
        },
        .dark = 1,
    },
    {
        .id = "zenburn",
        .label = "Zenburn",
        .fg = "#dcdccc",
        .bg = "#3f3f3f",
        .cursor = "#dcdccc",
        .selection_bg = "#545454",
        .selection_fg = "#dcdccc",
        .palette = {
            "#4d4d4d", "#705050", "#60b48a", "#f0dfaf",
            "#506070", "#dc8cc3", "#8cd0d3", "#dcdccc",
            "#709080", "#dca3a3", "#c3bf9f", "#e0cf9f",
            "#94bff3", "#ec93d3", "#93e0e3", "#ffffff",
        },
        .dark = 1,
    },
    {
        .id = "nightfox",
        .label = "Nightfox",
        .fg = "#cdcecf",
        .bg = "#192330",
        .cursor = "#cdcecf",
        .selection_bg = "#2b3b51",
        .selection_fg = "#cdcecf",
        .palette = {
            "#393b44", "#c94f6d", "#81f499", "#dbc074",
            "#719cd6", "#9d79d6", "#63cdcf", "#d6d6d7",
            "#575860", "#d16983", "#8ebaa4", "#e0c989",
            "#86aeff", "#ae86c9", "#7ad5d6", "#e4e4e5",
        },
        .dark = 1,
    },
    {
        .id = "github-dark",
        .label = "GitHub Dark",
        .fg = "#e6edf3",
        .bg = "#0d1117",
        .cursor = "#58a6ff",
        .selection_bg = "#264f78",
        .selection_fg = "#ffffff",
        .palette = {
            "#484f58", "#ff7b72", "#3fb950", "#d29922",
            "#58a6ff", "#bc8cff", "#39c5cf", "#b1bac4",
            "#6e7681", "#ffa198", "#56d364", "#e3b341",
            "#79c0ff", "#d2a8ff", "#56d4dd", "#ffffff",
        },
        .dark = 1,
    },
};

#define N_THEMES ((int)(sizeof(themes) / sizeof(themes[0])))
#define CUSTOM_THEMES_MAX 32

typedef struct {
    Theme t;
    char id[32], label[96];
    char fg[8], bg[8], cursor[8], selbg[8], selfg[8];
    char pal[16][8];
} CustomTheme;

static CustomTheme g_custom[CUSTOM_THEMES_MAX];
static int g_ncustom;
static char g_warn_name[160] = "lightterm.ini";

uint32_t
color_parse_hex(const char *hex, uint32_t fallback)
{
    if (hex == NULL)
        return fallback;
    if (hex[0] == '#')
        hex++;
    uint32_t v = 0;
    for (int i = 0; i < 6; i++) {
        int d;
        char c = hex[i];
        if (c >= '0' && c <= '9')
            d = c - '0';
        else if (c >= 'a' && c <= 'f')
            d = c - 'a' + 10;
        else if (c >= 'A' && c <= 'F')
            d = c - 'A' + 10;
        else
            return fallback;
        v = (v << 4) | (uint32_t)d;
    }
    return v;
}

int
theme_count(void)
{
    return N_THEMES + g_ncustom;
}

const Theme *
theme_at(int index)
{
    if (index >= 0 && index < N_THEMES)
        return &themes[index];
    if (index >= N_THEMES && index < N_THEMES + g_ncustom)
        return &g_custom[index - N_THEMES].t;
    return NULL;
}

const Theme *
theme_get(const char *id)
{
    if (id != NULL) {
        for (int i = 0; i < N_THEMES; i++) {
            if (strcmp(themes[i].id, id) == 0)
                return &themes[i];
        }
        for (int i = 0; i < g_ncustom; i++) {
            if (strcmp(g_custom[i].id, id) == 0)
                return &g_custom[i].t;
        }
    }
    return &themes[0];
}

int
theme_is_dark(const Theme *theme)
{
    return theme != NULL ? theme->dark : 1;
}

static void
copy_string(char *dest, size_t size, const char *src)
{
    if (size == 0)
        return;
    if (src == NULL)
        src = "";
    size_t n = strlen(src);
    if (n >= size)
        n = size - 1;
    memcpy(dest, src, n);
    dest[n] = '\0';
}

static int
clamp_int(int value, int lo, int hi)
{
    if (value < lo)
        return lo;
    if (value > hi)
        return hi;
    return value;
}

static void
trim(char *s)
{
    char *p = s;
    while (*p != '\0' && isspace((unsigned char)*p))
        p++;
    if (p != s)
        memmove(s, p, strlen(p) + 1);
    size_t n = strlen(s);
    while (n > 0 && isspace((unsigned char)s[n - 1]))
        s[--n] = '\0';
}

void
config_set_defaults(Config *cfg)
{
    memset(cfg, 0, sizeof(*cfg));
    copy_string(cfg->theme, sizeof(cfg->theme), themes[0].id);
    copy_string(cfg->font_family, sizeof(cfg->font_family), "DejaVu Sans Mono");
    cfg->font_size = 11;
    cfg->scrollback = 5000;
    cfg->copy_on_select = 1;
    cfg->audible_bell = 0;
    cfg->cursor_blink = 1;
    copy_string(cfg->cursor_shape, sizeof(cfg->cursor_shape), "block");
    cfg->bold_is_bright = 1;
    cfg->hyperlinks = 1;
    cfg->scroll_on_output = 0;
    cfg->scroll_on_keystroke = 1;
    cfg->shell[0] = '\0';
    cfg->editor[0] = '\0';
    copy_string(cfg->term_name, sizeof(cfg->term_name), "xterm-256color");
    cfg->window_width = 980;
    cfg->window_height = 620;
    cfg->allow_osc52 = 0;
    cfg->osc52_max = 65536;
    cfg->restore_session = 1;
    cfg->notifications = 0;
    cfg->visual_bell = 0;
    copy_string(cfg->language, sizeof(cfg->language), "auto");
    cfg->opacity = 1.0;
    cfg->ui_scale = 1.0;
    cfg->padding = 8;
    cfg->persistent_sessions = 1;
    cfg->detach_on_close = 1;
}

static void
config_sanitize(Config *cfg)
{
    if (strcmp(theme_get(cfg->theme)->id, cfg->theme) != 0)
        copy_string(cfg->theme, sizeof(cfg->theme), themes[0].id);

    if (cfg->font_family[0] == '\0')
        copy_string(cfg->font_family, sizeof(cfg->font_family), "DejaVu Sans Mono");
    cfg->font_size = clamp_int(cfg->font_size, 6, 48);
    cfg->scrollback = clamp_int(cfg->scrollback, 0, 200000);

    if (strcmp(cfg->cursor_shape, "block") != 0 &&
        strcmp(cfg->cursor_shape, "ibeam") != 0 &&
        strcmp(cfg->cursor_shape, "underline") != 0) {
        copy_string(cfg->cursor_shape, sizeof(cfg->cursor_shape), "block");
    }

    trim(cfg->shell);
    trim(cfg->editor);
    {
        int ok = cfg->term_name[0] != '\0';
        for (const char *p = cfg->term_name; *p != '\0' && ok; p++) {
            char c = *p;
            if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                  (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' || c == '+'))
                ok = 0;
        }
        if (!ok)
            copy_string(cfg->term_name, sizeof(cfg->term_name), "xterm-256color");
    }
    if (strcmp(cfg->language, "auto") != 0 && strcmp(cfg->language, "en") != 0 &&
        strcmp(cfg->language, "sv") != 0) {
        copy_string(cfg->language, sizeof(cfg->language), "auto");
    }
    cfg->window_width = clamp_int(cfg->window_width, 420, 10000);
    cfg->window_height = clamp_int(cfg->window_height, 280, 10000);
    if (!(cfg->opacity >= 0.3 && cfg->opacity <= 1.0))
        cfg->opacity = 1.0;
    if (!(cfg->ui_scale >= 0.5 && cfg->ui_scale <= 3.0))
        cfg->ui_scale = 1.0;
    cfg->padding = clamp_int(cfg->padding, 0, 40);
    cfg->osc52_max = clamp_int(cfg->osc52_max, 1024, 16 * 1024 * 1024);
}

static int
parse_bool(const char *v, int *out)
{
    if (strcmp(v, "true") == 0 || strcmp(v, "1") == 0) {
        *out = 1;
        return 1;
    }
    if (strcmp(v, "false") == 0 || strcmp(v, "0") == 0) {
        *out = 0;
        return 1;
    }
    return 0;
}

static int
parse_int(const char *v, int *out)
{
    char *end = NULL;
    errno = 0;
    long x = strtol(v, &end, 10);
    if (errno != 0 || end == v || *end != '\0' || x < -2147483647L || x > 2147483647L)
        return 0;
    *out = (int)x;
    return 1;
}

static void
config_line_warn(int lineno, const char *key, const char *val, const char *msg)
{
    fprintf(stderr, "%s: %s:%d: %s=%s: %s\n", LIGHTTERM_NAME, g_warn_name, lineno, key, val, msg);
}

static void
load_bool(int lineno, const char *key, const char *val, int *dst)
{
    if (!parse_bool(val, dst))
        config_line_warn(lineno, key, val, "invalid value, using default");
}

static void
load_int(int lineno, const char *key, const char *val, int lo, int hi, int *dst)
{
    int iv = 0;
    if (parse_int(val, &iv)) {
        int c = clamp_int(iv, lo, hi);
        if (c != iv)
            config_line_warn(lineno, key, val, "out of range, clamped");
        *dst = c;
    } else {
        config_line_warn(lineno, key, val, "invalid value, using default");
    }
}

static char g_active_profile[64];

static void
config_dir(char *buf, size_t size, int make_dirs)
{
    const char *base = getenv("XDG_CONFIG_HOME");
    char fallback[512];
    if (base == NULL || base[0] == '\0') {
        const char *home = getenv("HOME");
        snprintf(fallback, sizeof(fallback), "%s/.config", home != NULL ? home : ".");
        base = fallback;
    }
    if (make_dirs) {
        char dir[640];
        snprintf(dir, sizeof(dir), "%s/lightterm", base);
        mkdir(base, 0700);
        mkdir(dir, 0700);
    }
    snprintf(buf, size, "%s/lightterm", base);
}

static void
config_path(char *buf, size_t size, int make_dirs)
{
    char dir[640];
    config_dir(dir, sizeof(dir), make_dirs);
    if (g_active_profile[0] != '\0') {
        if (make_dirs) {
            char pdir[700];
            snprintf(pdir, sizeof(pdir), "%s/profiles", dir);
            mkdir(pdir, 0700);
        }
        snprintf(buf, size, "%.600s/profiles/%.63s.ini", dir, g_active_profile);
    } else {
        snprintf(buf, size, "%s/lightterm.ini", dir);
    }
}

int
config_profile_valid(const char *name)
{
    if (name == NULL || name[0] == '\0' || name[0] == '.' || strlen(name) > 63)
        return 0;
    for (const char *p = name; *p != '\0'; p++) {
        unsigned char c = (unsigned char)*p;
        if (!(isalnum(c) || c == '-' || c == '_' || c == '.'))
            return 0;
    }
    return 1;
}

const char *
config_active_profile(void)
{
    return g_active_profile;
}

const char *
config_active_path(void)
{
    static char path[700];
    config_path(path, sizeof(path), 0);
    return path;
}

long long
config_file_mtime_ns(void)
{
    char path[700];
    config_path(path, sizeof(path), 0);
    struct stat st;
    if (stat(path, &st) != 0)
        return 0;
    return (long long)st.st_mtim.tv_sec * 1000000000LL + (long long)st.st_mtim.tv_nsec;
}

static int g_deprecations;

/* Läser hela en fil. Returnerar 0 om filen saknas, är för stor eller inte kan läsas. */
static int
config_read_file(const char *path, char **out, size_t *len)
{
    *out = NULL;
    *len = 0;
    FILE *fp = fopen(path, "r");
    if (fp == NULL)
        return 0;
    int ok = 0;
    if (fseek(fp, 0, SEEK_END) == 0) {
        long sz = ftell(fp);
        if (sz >= 0 && sz < 4 * 1024 * 1024) {
            rewind(fp);
            char *buf = calloc(1, (size_t)sz + 1);
            if (buf != NULL && fread(buf, 1, (size_t)sz, fp) == (size_t)sz) {
                *out = buf;
                *len = (size_t)sz;
                ok = 1;
            } else {
                free(buf);
            }
        }
    }
    fclose(fp);
    return ok;
}

static int
theme_match_query(const char *hay, const char *q)
{
    if (hay == NULL)
        return 0;
    if (q == NULL || q[0] == '\0')
        return 1;
    size_t ql = strlen(q);
    for (const char *p = hay; *p != '\0'; p++) {
        size_t i = 0;
        while (i < ql && p[i] != '\0' &&
               tolower((unsigned char)p[i]) == tolower((unsigned char)q[i]))
            i++;
        if (i == ql)
            return 1;
    }
    return 0;
}

int
theme_filter_count(const char *query)
{
    if (query == NULL || query[0] == '\0')
        return theme_count();
    int c = 0;
    for (int i = 0; i < theme_count(); i++) {
        const Theme *t = theme_at(i);
        if (t != NULL && (theme_match_query(t->id, query) || theme_match_query(t->label, query)))
            c++;
    }
    return c;
}

int
theme_filter_at(const char *query, int index)
{
    if (index < 0)
        return -1;
    if (query == NULL || query[0] == '\0')
        return index < theme_count() ? index : -1;
    int n = 0;
    for (int i = 0; i < theme_count(); i++) {
        const Theme *t = theme_at(i);
        if (t != NULL && (theme_match_query(t->id, query) || theme_match_query(t->label, query))) {
            if (n == index)
                return i;
            n++;
        }
    }
    return -1;
}

static int
theme_color_ok(const char *s)
{
    if (s == NULL || s[0] != '#' || strlen(s) != 7)
        return 0;
    for (int i = 1; i < 7; i++) {
        if (!isxdigit((unsigned char)s[i]))
            return 0;
    }
    return 1;
}

static int
theme_load_file(const char *path, const char *id)
{
    CustomTheme *ct = &g_custom[g_ncustom];
    memset(ct, 0, sizeof(*ct));
    snprintf(ct->id, sizeof(ct->id), "%.31s", id);
    snprintf(ct->label, sizeof(ct->label), "%.95s", id);
    copy_string(ct->fg, sizeof(ct->fg), themes[0].fg);
    copy_string(ct->bg, sizeof(ct->bg), themes[0].bg);
    copy_string(ct->cursor, sizeof(ct->cursor), themes[0].cursor);
    copy_string(ct->selbg, sizeof(ct->selbg), themes[0].selection_bg);
    copy_string(ct->selfg, sizeof(ct->selfg), themes[0].selection_fg);
    for (int i = 0; i < 16; i++)
        copy_string(ct->pal[i], sizeof(ct->pal[i]), themes[0].palette[i]);
    int have_dark = -1;
    FILE *fp = fopen(path, "r");
    if (fp == NULL)
        return 0;
    char line[512];
    while (fgets(line, sizeof(line), fp) != NULL) {
        trim(line);
        if (line[0] == '\0' || line[0] == '#' || line[0] == ';' || line[0] == '[')
            continue;
        char *eq = strchr(line, '=');
        if (eq == NULL)
            continue;
        *eq = '\0';
        char *key = line, *val = eq + 1;
        trim(key);
        trim(val);
        if (strcmp(key, "label") == 0 || strcmp(key, "name") == 0) {
            snprintf(ct->label, sizeof(ct->label), "%.95s", val);
        } else if (strcmp(key, "fg") == 0) {
            if (theme_color_ok(val)) copy_string(ct->fg, sizeof(ct->fg), val);
        } else if (strcmp(key, "bg") == 0) {
            if (theme_color_ok(val)) copy_string(ct->bg, sizeof(ct->bg), val);
        } else if (strcmp(key, "cursor") == 0) {
            if (theme_color_ok(val)) copy_string(ct->cursor, sizeof(ct->cursor), val);
        } else if (strcmp(key, "selection_bg") == 0) {
            if (theme_color_ok(val)) copy_string(ct->selbg, sizeof(ct->selbg), val);
        } else if (strcmp(key, "selection_fg") == 0) {
            if (theme_color_ok(val)) copy_string(ct->selfg, sizeof(ct->selfg), val);
        } else if (strncmp(key, "color", 5) == 0 && isdigit((unsigned char)key[5])) {
            char *ne = NULL;
            long n = strtol(key + 5, &ne, 10);
            if (*ne == '\0' && n < 16 && theme_color_ok(val))
                copy_string(ct->pal[n], sizeof(ct->pal[n]), val);
        } else if (strcmp(key, "dark") == 0) {
            int b = 0;
            if (parse_bool(val, &b))
                have_dark = b;
        }
    }
    fclose(fp);
    if (ct->label[0] == '\0')
        snprintf(ct->label, sizeof(ct->label), "%.95s", id);
    uint32_t bg = color_parse_hex(ct->bg, 0x000000);
    unsigned r = (bg >> 16) & 255, g = (bg >> 8) & 255, b = bg & 255;
    int dark = ((r * 299 + g * 587 + b * 114) / 1000) < 128;
    if (have_dark >= 0)
        dark = have_dark;
    ct->t.id = ct->id;
    ct->t.label = ct->label;
    ct->t.fg = ct->fg;
    ct->t.bg = ct->bg;
    ct->t.cursor = ct->cursor;
    ct->t.selection_bg = ct->selbg;
    ct->t.selection_fg = ct->selfg;
    for (int i = 0; i < 16; i++)
        ct->t.palette[i] = ct->pal[i];
    ct->t.dark = dark;
    g_ncustom++;
    return 1;
}

static int
name_cmp(const void *a, const void *b)
{
    return strcmp((const char *)a, (const char *)b);
}

int
theme_reload_custom(void)
{
    g_ncustom = 0;
    char dir[640], tdir[700];
    config_dir(dir, sizeof(dir), 0);
    snprintf(tdir, sizeof(tdir), "%s/themes", dir);
    DIR *d = opendir(tdir);
    if (d == NULL)
        return 0;
    static char names[128][64];
    int n = 0;
    struct dirent *de;
    while ((de = readdir(d)) != NULL && n < 128) {
        if (de->d_name[0] == '.')
            continue;
        size_t l = strlen(de->d_name);
        if (l <= 4 || strcmp(de->d_name + l - 4, ".ini") != 0 || l >= 64)
            continue;
        snprintf(names[n], sizeof(names[n]), "%.63s", de->d_name);
        n++;
    }
    closedir(d);
    qsort(names, (size_t)n, sizeof(names[0]), name_cmp);
    for (int i = 0; i < n; i++) {
        if (g_ncustom >= CUSTOM_THEMES_MAX)
            break;
        char id[32], path[900];
        size_t l = strlen(names[i]) - 4;
        snprintf(id, sizeof(id), "%.*s", (int)l, names[i]);
        snprintf(path, sizeof(path), "%.600s/%.63s", tdir, names[i]);
        int clash = 0;
        for (int j = 0; j < N_THEMES; j++) {
            if (strcmp(themes[j].id, id) == 0)
                clash = 1;
        }
        for (int j = 0; j < g_ncustom; j++) {
            if (strcmp(g_custom[j].id, id) == 0)
                clash = 1;
        }
        if (clash) {
            fprintf(stderr, "%s: %s: duplicate theme id '%s', skipped\n", LIGHTTERM_NAME, path, id);
            continue;
        }
        theme_load_file(path, id);
    }
    return g_ncustom;
}

static const struct {
    const char *name;
    const char *spec;
} default_keys[] = {
    {"new_tab", "ctrl+shift+t"}, {"new_window", "ctrl+shift+n"},
    {"copy", "ctrl+shift+c"}, {"paste", "ctrl+shift+v"},
    {"select_all", "ctrl+shift+a"}, {"find", "ctrl+shift+f"},
    {"clear", "ctrl+shift+k"}, {"hint", "ctrl+shift+u"},
    {"copy_output", "ctrl+shift+o"}, {"sync_input", "ctrl+shift+m"},
    {"split_right", "ctrl+shift+r"}, {"split_down", "ctrl+shift+d"},
    {"close_pane", "ctrl+shift+w"}, {"close_tab", "ctrl+shift+x"},
    {"close_window", "ctrl+shift+q"},
    {"focus_left", "ctrl+shift+left"}, {"focus_right", "ctrl+shift+right"},
    {"focus_up", "ctrl+shift+up"}, {"focus_down", "ctrl+shift+down"},
    {"prefs", "ctrl+comma"}, {"zoom_in", "ctrl+plus"},
    {"zoom_in", "ctrl+equal"}, {"zoom_in", "ctrl+shift+plus"},
    {"zoom_out", "ctrl+minus"}, {"zoom_reset", "ctrl+0"},
    {"tab_next", "ctrl+page_down"}, {"tab_prev", "ctrl+page_up"},
    {"pane_narrower", "alt+shift+left"}, {"pane_wider", "alt+shift+right"},
    {"pane_shorter", "alt+shift+up"}, {"pane_taller", "alt+shift+down"},
    {"pane_max", "alt+shift+z"}, {"pane_equal", "alt+shift+e"},
    {"rename_tab", "alt+shift+n"},
    {"shortcuts", "f1"}, {"fullscreen", "f11"},
    {"prompt_prev", "alt+page_up"}, {"prompt_next", "alt+page_down"},
};

#define N_DEFAULT_KEYS ((int)(sizeof(default_keys) / sizeof(default_keys[0])))

static uint32_t
key_normalize(uint32_t ks)
{
    if (ks >= XK_A && ks <= XK_Z)
        return ks + (XK_a - XK_A);
    return ks;
}

const char *
action_name(int action)
{
    for (int i = 0; i < N_DEFAULT_KEYS; i++) {
        int a = action_from_name(default_keys[i].name);
        if (a == action)
            return default_keys[i].name;
    }
    return "none";
}

int
action_from_name(const char *name)
{
    static const char *const names[] = {
        "none", "new_tab", "new_window", "prefs", "copy", "paste", "select_all",
        "find", "clear", "split_right", "split_down", "close_pane", "close_tab",
        "close_window", "zoom_in", "zoom_out", "zoom_reset", "fullscreen",
        "tab_next", "tab_prev", "focus_left", "focus_right", "focus_up",
        "focus_down", "shortcuts", "about", "hint", "copy_output", "prompt_prev",
        "prompt_next", "sync_input", "rename_tab", "pane_max", "pane_equal",
        "pane_wider", "pane_narrower", "pane_taller", "pane_shorter",
    };
    if (name == NULL)
        return -1;
    for (int i = 1; i < (int)(sizeof(names) / sizeof(names[0])); i++) {
        if (strcmp(names[i], name) == 0)
            return i;
    }
    return -1;
}

int
keybind_parse(const char *spec, unsigned *mods, uint32_t *keysym, char *norm, size_t n)
{
    if (spec == NULL || mods == NULL || keysym == NULL)
        return 0;
    char buf[128];
    snprintf(buf, sizeof(buf), "%s", spec);
    trim(buf);
    if (buf[0] == '\0')
        return 0;
    unsigned m = 0;
    char key[48] = "";
    char *save = NULL;
    char *tok = strtok_r(buf, "+", &save);
    while (tok != NULL) {
        trim(tok);
        if (tok[0] == '\0') {
            tok = strtok_r(NULL, "+", &save);
            continue;
        }
        for (char *p = tok; *p != '\0'; p++)
            *p = (char)tolower((unsigned char)*p);
        if (strcmp(tok, "ctrl") == 0 || strcmp(tok, "control") == 0) {
            m |= LT_MOD_CTRL;
        } else if (strcmp(tok, "shift") == 0) {
            m |= LT_MOD_SHIFT;
        } else if (strcmp(tok, "alt") == 0 || strcmp(tok, "meta") == 0) {
            m |= LT_MOD_ALT;
        } else if (strcmp(tok, "super") == 0 || strcmp(tok, "win") == 0) {
            m |= LT_MOD_SUPER;
        } else {
            if (key[0] != '\0')
                return 0;
            snprintf(key, sizeof(key), "%s", tok);
        }
        tok = strtok_r(NULL, "+", &save);
    }
    if (key[0] == '\0')
        return 0;
    static const struct { const char *name; KeySym ks; } aliases[] = {
        {"space", XK_space}, {"tab", XK_Tab}, {"enter", XK_Return},
        {"return", XK_Return}, {"esc", XK_Escape}, {"escape", XK_Escape},
        {"backspace", XK_BackSpace}, {"delete", XK_Delete}, {"del", XK_Delete},
        {"insert", XK_Insert}, {"ins", XK_Insert}, {"home", XK_Home},
        {"end", XK_End}, {"pageup", XK_Page_Up}, {"page_up", XK_Page_Up},
        {"pagedown", XK_Page_Down}, {"page_down", XK_Page_Down},
        {"left", XK_Left}, {"right", XK_Right}, {"up", XK_Up}, {"down", XK_Down},
        {"plus", XK_plus}, {"minus", XK_minus}, {"equal", XK_equal},
        {"comma", XK_comma}, {"period", XK_period}, {"slash", XK_slash},
        {"semicolon", XK_semicolon}, {"apostrophe", XK_apostrophe},
        {"kp_add", XK_KP_Add}, {"kp_subtract", XK_KP_Subtract},
        {"f1", XK_F1}, {"f2", XK_F2}, {"f3", XK_F3}, {"f4", XK_F4},
        {"f5", XK_F5}, {"f6", XK_F6}, {"f7", XK_F7}, {"f8", XK_F8},
        {"f9", XK_F9}, {"f10", XK_F10}, {"f11", XK_F11}, {"f12", XK_F12},
    };
    KeySym ks = NoSymbol;
    const char *canon = key;
    for (int i = 0; i < (int)(sizeof(aliases) / sizeof(aliases[0])); i++) {
        if (strcmp(key, aliases[i].name) == 0) {
            ks = aliases[i].ks;
            canon = aliases[i].name;
            break;
        }
    }
    if (ks == NoSymbol) {
        if (strlen(key) != 1)
            return 0;
        ks = (KeySym)(unsigned char)key[0];
        canon = key;
        if (ks < 32 || ks > 126)
            return 0;
    }
    *mods = m;
    *keysym = key_normalize((uint32_t)ks);
    if (norm != NULL && n > 0) {
        char out[128];
        size_t o = 0;
        out[0] = '\0';
        if (m & LT_MOD_CTRL) o += (size_t)snprintf(out + o, sizeof(out) - o, "ctrl+");
        if (m & LT_MOD_SHIFT) o += (size_t)snprintf(out + o, sizeof(out) - o, "shift+");
        if (m & LT_MOD_ALT) o += (size_t)snprintf(out + o, sizeof(out) - o, "alt+");
        if (m & LT_MOD_SUPER) o += (size_t)snprintf(out + o, sizeof(out) - o, "super+");
        snprintf(out + o, sizeof(out) - o, "%s", canon);
        snprintf(norm, n, "%s", out);
    }
    return 1;
}

static int
keybind_action_overridden(const Config *cfg, int action)
{
    for (int i = 0; i < cfg->nkeys; i++) {
        if (cfg->keys[i].action == action)
            return 1;
    }
    return 0;
}

static int
key_matches(unsigned mods, uint32_t ks, unsigned bmods, uint32_t bks)
{
    return mods == bmods && key_normalize(ks) == key_normalize(bks);
}

int
keybind_action(const Config *cfg, int shift, int ctrl, int alt, int super, uint32_t keysym)
{
    if (cfg == NULL)
        return -1;
    unsigned mods = 0;
    if (ctrl) mods |= LT_MOD_CTRL;
    if (shift) mods |= LT_MOD_SHIFT;
    if (alt) mods |= LT_MOD_ALT;
    if (super) mods |= LT_MOD_SUPER;
    for (int i = 0; i < cfg->nkeys; i++) {
        if (key_matches(mods, keysym, cfg->keys[i].mods, cfg->keys[i].keysym))
            return cfg->keys[i].action;
    }
    for (int i = 0; i < N_DEFAULT_KEYS; i++) {
        int action = action_from_name(default_keys[i].name);
        if (action < 0 || keybind_action_overridden(cfg, action))
            continue;
        unsigned dm = 0;
        uint32_t dk = 0;
        if (!keybind_parse(default_keys[i].spec, &dm, &dk, NULL, 0))
            continue;
        if (key_matches(mods, keysym, dm, dk))
            return action;
    }
    return -1;
}

int
keybind_conflicts(const Config *cfg)
{
    if (cfg == NULL)
        return 0;
    int conflicts = 0;
    for (int i = 0; i < cfg->nkeys; i++) {
        for (int j = 0; j < i; j++) {
            if (cfg->keys[i].action != cfg->keys[j].action &&
                key_matches(cfg->keys[i].mods, cfg->keys[i].keysym,
                            cfg->keys[j].mods, cfg->keys[j].keysym))
                conflicts++;
        }
        for (int d = 0; d < N_DEFAULT_KEYS; d++) {
            int action = action_from_name(default_keys[d].name);
            if (action < 0 || action == cfg->keys[i].action ||
                keybind_action_overridden(cfg, action))
                continue;
            unsigned dm = 0;
            uint32_t dk = 0;
            if (keybind_parse(default_keys[d].spec, &dm, &dk, NULL, 0) &&
                key_matches(cfg->keys[i].mods, cfg->keys[i].keysym, dm, dk))
                conflicts++;
        }
    }
    return conflicts;
}

void
config_reset_keybinds(Config *cfg)
{
    if (cfg != NULL) {
        cfg->nkeys = 0;
        memset(cfg->keys, 0, sizeof(cfg->keys));
    }
}

static int
config_text_is_v2(const char *s)
{
    for (const char *p = s; *p != '\0';) {
        if (strncmp(p, "version=2", 9) == 0 &&
            (p[9] == '\0' || p[9] == '\n' || p[9] == '\r'))
            return 1;
        const char *nl = strchr(p, '\n');
        if (nl == NULL)
            break;
        p = nl + 1;
    }
    return 0;
}

/* Skriver via en temporär fil och byter namn, så att filen aldrig blir halv. */
static int
config_write_atomic(const char *path, const char *data, size_t len, mode_t mode)
{
    char tmp[780];
    if (snprintf(tmp, sizeof(tmp), "%s.tmp", path) >= (int)sizeof(tmp))
        return 0;
    FILE *fp = fopen(tmp, "w");
    if (fp == NULL)
        return 0;
    int ok = fwrite(data, 1, len, fp) == len;
    if (fclose(fp) != 0)
        ok = 0;
    if (!ok) {
        remove(tmp);
        return 0;
    }
    chmod(tmp, mode);
    if (rename(tmp, path) != 0) {
        remove(tmp);
        return 0;
    }
    return 1;
}

/* Torrkörning av konfigmigreringen: skriver rapport till out men rör
 * varken konfigurationsfilen eller säkerhetskopian. Returnerar 1 om filen
 * skulle migreras, 0 om den redan är v2 och -1 vid saknad/oläsbar fil. */
int
config_migrate_dry_run(char *out, size_t outsz)
{
    if (out == NULL || outsz == 0)
        return -1;
    out[0] = '\0';
    char path[700];
    config_path(path, sizeof(path), 0);
    char *orig = NULL;
    size_t sz = 0;
    if (!config_read_file(path, &orig, &sz)) {
        if (access(path, F_OK) != 0)
            snprintf(out, outsz, "Ingen konfigurationsfil hittades: %s\n", path);
        else
            snprintf(out, outsz, "Kunde inte läsa konfigurationsfilen: %s\n", path);
        return -1;
    }
    if (config_text_is_v2(orig)) {
        free(orig);
        snprintf(out, outsz, "%s är redan version 2. Inget ändras.\n", path);
        return 0;
    }
    char *nw = calloc(1, sz * 2 + 1024);
    char report[4096];
    report[0] = '\0';
    if (nw != NULL)
        lt_config_migrate_text(orig, nw, sz * 2 + 1024, report, sizeof(report));
    free(orig);
    free(nw);
    snprintf(out, outsz, "%sDry run: %s ändras inte.\n", report, path);
    return 1;
}

static int
binding_in_use(const Config *cfg, int action, unsigned mods, uint32_t ks)
{
    for (int i = 0; i < cfg->nkeys; i++) {
        if (cfg->keys[i].action != action &&
            key_matches(mods, ks, cfg->keys[i].mods, cfg->keys[i].keysym))
            return 1;
    }
    for (int d = 0; d < N_DEFAULT_KEYS; d++) {
        int da = action_from_name(default_keys[d].name);
        if (da < 0 || da == action || keybind_action_overridden(cfg, da))
            continue;
        unsigned dm = 0;
        uint32_t dk = 0;
        if (keybind_parse(default_keys[d].spec, &dm, &dk, NULL, 0) &&
            key_matches(mods, ks, dm, dk))
            return 1;
    }
    return 0;
}

static void
config_parse_file(Config *cfg, const char *path, const char *label)
{
    copy_string(g_warn_name, sizeof(g_warn_name), label);
    FILE *fp = fopen(path, "r");
    if (fp == NULL)
        return;

    char group[64] = "";
    char line[1024];
    int lineno = 0;
    while (fgets(line, sizeof(line), fp) != NULL) {
        lineno++;
        trim(line);
        if (line[0] == '\0' || line[0] == '#' || line[0] == ';')
            continue;
        if (line[0] == '[') {
            char *end = strchr(line, ']');
            if (end != NULL) {
                *end = '\0';
                copy_string(group, sizeof(group), line + 1);
                trim(group);
            }
            continue;
        }
        char *eq = strchr(line, '=');
        if (eq == NULL)
            continue;
        *eq = '\0';
        char *key = line;
        char *val = eq + 1;
        trim(key);
        trim(val);

        int handled = 1;
        if (strcmp(key, "version") == 0 && group[0] == '\0') {
            /* metadata */
        } else if (strcmp(group, "appearance") == 0) {
            if (strcmp(key, "theme") == 0) {
                const Theme *th = theme_get(val);
                if (strcmp(th->id, val) == 0)
                    copy_string(cfg->theme, sizeof(cfg->theme), val);
                else
                    config_line_warn(lineno, key, val, "unknown theme, using default");
            } else if (strcmp(key, "font_family") == 0) {
                copy_string(cfg->font_family, sizeof(cfg->font_family), val);
            } else if (strcmp(key, "font") == 0) {
                copy_string(cfg->font_family, sizeof(cfg->font_family), val);
                g_deprecations++;
                fprintf(stderr, "%s: warning: key 'font' is deprecated, use 'font_family'\n", LIGHTTERM_NAME);
            } else if (strcmp(key, "font_size") == 0) {
                load_int(lineno, key, val, 6, 48, &cfg->font_size);
            } else if (strcmp(key, "cursor_shape") == 0) {
                if (strcmp(val, "block") == 0 || strcmp(val, "ibeam") == 0 ||
                    strcmp(val, "underline") == 0)
                    copy_string(cfg->cursor_shape, sizeof(cfg->cursor_shape), val);
                else
                    config_line_warn(lineno, key, val, "invalid value, using default");
            } else if (strcmp(key, "cursor_blink") == 0) {
                load_bool(lineno, key, val, &cfg->cursor_blink);
            } else if (strcmp(key, "bold_is_bright") == 0) {
                load_bool(lineno, key, val, &cfg->bold_is_bright);
            } else if (strcmp(key, "opacity") == 0) {
                char *ep = NULL;
                double v = strtod(val, &ep);
                if (ep != val && ep != NULL && *ep == '\0' && v >= 0.0 && v <= 1.0) {
                    if (v < 0.3) {
                        v = 0.3;
                        config_line_warn(lineno, key, val, "out of range, clamped");
                    }
                    cfg->opacity = v;
                } else {
                    config_line_warn(lineno, key, val, "invalid value, using default");
                }
            } else if (strcmp(key, "ui_scale") == 0) {
                char *ep = NULL;
                double v = strtod(val, &ep);
                if (ep != val && ep != NULL && *ep == '\0' && v >= 0.5 && v <= 3.0) {
                    cfg->ui_scale = (float)v;
                } else {
                    config_line_warn(lineno, key, val, "invalid value, using default");
                }
            } else if (strcmp(key, "padding") == 0) {
                load_int(lineno, key, val, 0, 40, &cfg->padding);
            } else {
                handled = 0;
            }
        } else if (strcmp(group, "behavior") == 0) {
            if (strcmp(key, "scrollback") == 0) {
                load_int(lineno, key, val, 0, 200000, &cfg->scrollback);
            } else if (strcmp(key, "copy_on_select") == 0) {
                load_bool(lineno, key, val, &cfg->copy_on_select);
            } else if (strcmp(key, "audible_bell") == 0) {
                load_bool(lineno, key, val, &cfg->audible_bell);
            } else if (strcmp(key, "hyperlinks") == 0) {
                load_bool(lineno, key, val, &cfg->hyperlinks);
            } else if (strcmp(key, "scroll_on_output") == 0) {
                load_bool(lineno, key, val, &cfg->scroll_on_output);
            } else if (strcmp(key, "scroll_on_keystroke") == 0) {
                load_bool(lineno, key, val, &cfg->scroll_on_keystroke);
            } else if (strcmp(key, "persistent_sessions") == 0) {
                load_bool(lineno, key, val, &cfg->persistent_sessions);
            } else if (strcmp(key, "detach_on_close") == 0) {
                load_bool(lineno, key, val, &cfg->detach_on_close);
            } else if (strcmp(key, "term_name") == 0) {
                if (strlen(val) > 0 && strlen(val) < sizeof(cfg->term_name))
                    copy_string(cfg->term_name, sizeof(cfg->term_name), val);
                else
                    config_line_warn(lineno, key, val, "invalid value, using default");
            } else if (strcmp(key, "shell") == 0) {
                copy_string(cfg->shell, sizeof(cfg->shell), val);
            } else if (strcmp(key, "editor") == 0) {
                copy_string(cfg->editor, sizeof(cfg->editor), val);
            } else if (strcmp(key, "allow_osc52") == 0) {
                load_bool(lineno, key, val, &cfg->allow_osc52);
            } else if (strcmp(key, "osc52_max") == 0) {
                load_int(lineno, key, val, 1024, 16 * 1024 * 1024, &cfg->osc52_max);
            } else if (strcmp(key, "restore_session") == 0) {
                load_bool(lineno, key, val, &cfg->restore_session);
            } else if (strcmp(key, "notifications") == 0) {
                load_bool(lineno, key, val, &cfg->notifications);
            } else if (strcmp(key, "visual_bell") == 0) {
                load_bool(lineno, key, val, &cfg->visual_bell);
            } else if (strcmp(key, "language") == 0) {
                if (strcmp(val, "auto") == 0 || strcmp(val, "en") == 0 || strcmp(val, "sv") == 0)
                    copy_string(cfg->language, sizeof(cfg->language), val);
                else
                    config_line_warn(lineno, key, val, "invalid value, using default");
            } else {
                handled = 0;
            }
        } else if (strcmp(group, "window") == 0) {
            if (strcmp(key, "window_width") == 0) {
                load_int(lineno, key, val, 420, 10000, &cfg->window_width);
            } else if (strcmp(key, "window_height") == 0) {
                load_int(lineno, key, val, 280, 10000, &cfg->window_height);
            } else if (strcmp(key, "width") == 0) {
                g_deprecations++;
                fprintf(stderr, "%s: warning: key 'width' is deprecated, use 'window_width'\n", LIGHTTERM_NAME);
                load_int(lineno, key, val, 420, 10000, &cfg->window_width);
            } else if (strcmp(key, "height") == 0) {
                g_deprecations++;
                fprintf(stderr, "%s: warning: key 'height' is deprecated, use 'window_height'\n", LIGHTTERM_NAME);
                load_int(lineno, key, val, 280, 10000, &cfg->window_height);
            } else {
                handled = 0;
            }
        } else if (strcmp(group, "keys") == 0) {
            int action = action_from_name(key);
            if (action <= 0) {
                handled = 0;
            } else {
                unsigned mods = 0;
                uint32_t ks = 0;
                char norm[LT_KEY_SPEC_MAX];
                if (!keybind_parse(val, &mods, &ks, norm, sizeof(norm))) {
                    config_line_warn(lineno, key, val, "invalid key binding, skipped");
                } else if (binding_in_use(cfg, action, mods, ks)) {
                    config_line_warn(lineno, key, val, "key already bound, skipped");
                } else {
                    int found = -1;
                    for (int i = 0; i < cfg->nkeys; i++) {
                        if (cfg->keys[i].action == action) {
                            found = i;
                            break;
                        }
                    }
                    if (found < 0 && cfg->nkeys < LT_MAX_KEYBINDS)
                        found = cfg->nkeys++;
                    if (found >= 0) {
                        cfg->keys[found].action = action;
                        cfg->keys[found].mods = mods;
                        cfg->keys[found].keysym = ks;
                        copy_string(cfg->keys[found].spec, sizeof(cfg->keys[found].spec), norm);
                    } else {
                        config_line_warn(lineno, key, val, "too many key bindings, skipped");
                    }
                }
            }
        } else {
            handled = 0;
        }
        if (!handled)
            config_line_warn(lineno, key, val, "unknown key, skipped");
    }
    fclose(fp);
}

static void
config_load_base(Config *cfg)
{
    config_set_defaults(cfg);
    theme_reload_custom();

    char path[700];
    config_path(path, sizeof(path), 0);

    /* Config v1 saknar version=2: säkerhetskopiera och migrera automatiskt.
     * Migreringen avbryts om säkerhetskopian eller skrivningen misslyckas. */
    char *orig = NULL;
    size_t sz = 0;
    if (config_read_file(path, &orig, &sz) && !config_text_is_v2(orig)) {
        char *nw = calloc(1, sz * 2 + 1024);
        if (nw != NULL) {
            char report[4096];
            report[0] = '\0';
            lt_config_migrate_text(orig, nw, sz * 2 + 1024, report, sizeof(report));
            char bak[760];
            snprintf(bak, sizeof(bak), "%s.v1.bak", path);
            struct stat st;
            mode_t mode = stat(path, &st) == 0 ? (st.st_mode & 07777) : 0644;
            if (config_write_atomic(bak, orig, sz, mode) &&
                config_write_atomic(path, nw, strlen(nw), mode)) {
                if (report[0] != '\0')
                    fprintf(stderr, "%s: %s", LIGHTTERM_NAME, report);
            } else {
                fprintf(stderr, "%s: warning: could not migrate %s (backup or write failed), keeping the old file\n",
                        LIGHTTERM_NAME, path);
            }
            free(nw);
        }
    }
    free(orig);
    config_parse_file(cfg, path, "lightterm.ini");
}

void
config_load(Config *cfg)
{
    g_active_profile[0] = '\0';
    config_load_base(cfg);
    config_sanitize(cfg);
}

void
config_load_profile(Config *cfg, const char *profile)
{
    if (profile == NULL || profile[0] == '\0') {
        config_load(cfg);
        return;
    }
    if (!config_profile_valid(profile)) {
        fprintf(stderr, "%s: ogiltigt profilnamn '%s', använder standard\n",
                LIGHTTERM_NAME, profile);
        config_load(cfg);
        return;
    }
    copy_string(g_active_profile, sizeof(g_active_profile), profile);
    config_load_base(cfg);
    copy_string(cfg->profile, sizeof(cfg->profile), profile);
    char ppath[700];
    config_path(ppath, sizeof(ppath), 0);
    if (access(ppath, R_OK) != 0) {
        fprintf(stderr, "%s: profil '%s' saknas (%s), använder standard\n",
                LIGHTTERM_NAME, profile, ppath);
    } else {
        char label[160];
        snprintf(label, sizeof(label), "profiles/%s.ini", profile);
        config_parse_file(cfg, ppath, label);
    }
    config_sanitize(cfg);
}

int
config_save(const Config *cfg)
{
    Config clean = *cfg;
    config_sanitize(&clean);

    char path[700];
    config_path(path, sizeof(path), 1);

    /* Skriv till en temporär fil och byt namn så att filen aldrig blir halv. */
    char tmp[720];
    snprintf(tmp, sizeof(tmp), "%s.tmp", path);
    FILE *fp = fopen(tmp, "w");
    if (fp == NULL) {
        fprintf(stderr, "%s: %s %s: %s\n", LIGHTTERM_NAME,
                tr("Kunde inte spara inställningarna i"), path, strerror(errno));
        return 0;
    }
    fprintf(fp,
            "version=2\n"
            "%s\n%s\n%s\n"
            "\n"
            "[appearance]\n"
            "theme=%s\n"
            "font_family=%s\n"
            "font_size=%d\n"
            "cursor_shape=%s\n"
            "cursor_blink=%s\n"
            "bold_is_bright=%s\n"
            "opacity=%.2f\n"
            "ui_scale=%.2f\n"
            "padding=%d\n"
            "\n"
            "[behavior]\n"
            "scrollback=%d\n"
            "copy_on_select=%s\n"
            "audible_bell=%s\n"
            "hyperlinks=%s\n"
            "scroll_on_output=%s\n"
            "scroll_on_keystroke=%s\n"
            "shell=%s\n"
            "editor=%s\n"
            "term_name=%s\n"
            "persistent_sessions=%s\n"
            "detach_on_close=%s\n"
            "allow_osc52=%s\n"
            "osc52_max=%d\n"
            "restore_session=%s\n"
            "notifications=%s\n"
            "visual_bell=%s\n"
            "language=%s\n"
            "\n"
            "[window]\n"
            "window_width=%d\n"
            "window_height=%d\n"
            "\n"
            "[keys]\n"
            "# egna tangentbindningar, till exempel new_tab=ctrl+alt+t\n",
            tr("# LightTerm – inställningar"),
            tr("# Filen skrivs av programmet. Du kan även redigera den för hand."),
            tr("# Minnesvänligt: håll scrollback måttligt, till exempel 5000 rader."),
            clean.theme, clean.font_family, clean.font_size, clean.cursor_shape,
            clean.cursor_blink ? "true" : "false",
            clean.bold_is_bright ? "true" : "false",
            clean.opacity, clean.ui_scale, clean.padding,
            clean.scrollback,
            clean.copy_on_select ? "true" : "false",
            clean.audible_bell ? "true" : "false",
            clean.hyperlinks ? "true" : "false",
            clean.scroll_on_output ? "true" : "false",
            clean.scroll_on_keystroke ? "true" : "false",
            clean.shell,
            clean.editor,
            clean.term_name,
            clean.persistent_sessions ? "true" : "false",
            clean.detach_on_close ? "true" : "false",
            clean.allow_osc52 ? "true" : "false",
            clean.osc52_max,
            clean.restore_session ? "true" : "false",
            clean.notifications ? "true" : "false",
            clean.visual_bell ? "true" : "false",
            clean.language,
            clean.window_width, clean.window_height);
    for (int i = 0; i < clean.nkeys; i++) {
        if (clean.keys[i].spec[0] != '\0')
            fprintf(fp, "%s=%s\n", action_name(clean.keys[i].action), clean.keys[i].spec);
    }
    fprintf(fp, "\n[themes]\n# egna teman ligger som filer i themes/*.ini\n");
    if (fclose(fp) != 0 || rename(tmp, path) != 0) {
        fprintf(stderr, "%s: %s %s: %s\n", LIGHTTERM_NAME,
                tr("Kunde inte spara inställningarna i"), path, strerror(errno));
        remove(tmp);
        return 0;
    }
    return 1;
}

/* Varje nyckel i lightterm.ini har en rad i inställningsdialogen. */
static const char *const prefs_key_names[] = {
    "theme",
    "font_family",
    "font_size",
    "scrollback",
    "copy_on_select",
    "audible_bell",
    "cursor_blink",
    "cursor_shape",
    "bold_is_bright",
    "opacity",
    "ui_scale",
    "padding",
    "hyperlinks",
    "scroll_on_output",
    "scroll_on_keystroke",
    "shell",
    "editor",
    "term_name",
    "persistent_sessions",
    "detach_on_close",
    "window_width",
    "window_height",
    "allow_osc52",
    "osc52_max",
    "restore_session",
    "notifications",
    "visual_bell",
    "language",
};

/* Tangentbordsnavigering i inställningsdialogen.
 * 0 tema, 1 skal, 2 redigerare, 3 temafilter, 4 teckensnitt, 5 markörform,
 * 6 språk, 7 scrollback, 8-18 reglage, 19 OSC 52, 20-21 fönsterstorlek,
 * 22 återställ, 23 OK, 24 Avbryt.
 * Returvärde: 0 hanterat, -1 ignorera, 1 spara, 2 stäng, 3 återställ. */
int
lt_prefs_key(Config *d, int *focus, int *dd, int *dd_sel, int ks, int shift)
{
    (void)dd_sel;
    if (d == NULL || focus == NULL || dd == NULL)
        return -1;
    if (ks == XK_Tab || ks == XK_ISO_Left_Tab) {
        int dir = (shift || ks == XK_ISO_Left_Tab) ? -1 : 1;
        *focus += dir;
        if (*focus < 0) *focus = LT_PREFS_FOCUS_LAST;
        if (*focus > LT_PREFS_FOCUS_LAST) *focus = 0;
        *dd = -1;
        return 0;
    }
    int act = (ks == XK_Return || ks == XK_KP_Enter || ks == XK_space);
    int f = *focus;
    if (ks == XK_Escape) {
        if (*dd >= 0) {
            *dd = -1;
            return 0;
        }
        return 2;
    }
    if (f == 0 || f == 4 || f == 5 || f == 6) {
        if (act || ks == XK_Down || ks == XK_Up) {
            *dd = f == 0 ? 0 : f == 4 ? 1 : f == 5 ? 2 : 3;
            return 0;
        }
        return -1;
    }
    if (f >= 8 && f <= 18) {
        if (act || ks == XK_Left || ks == XK_Right) {
            int i = f - 8;
            int *flag = i == 0 ? &d->cursor_blink : i == 1 ? &d->bold_is_bright :
                        i == 2 ? &d->copy_on_select : i == 3 ? &d->audible_bell :
                        i == 4 ? &d->hyperlinks : i == 5 ? &d->scroll_on_output :
                        i == 6 ? &d->scroll_on_keystroke : i == 7 ? &d->allow_osc52 :
                        i == 8 ? &d->notifications : i == 9 ? &d->visual_bell :
                        &d->restore_session;
            if (act || ks == XK_Right)
                *flag = !*flag;
            else
                *flag = !*flag;
            return 0;
        }
        return -1;
    }
    if (ks == XK_Left || ks == XK_Right || act) {
        int dir = ks == XK_Left ? -1 : ks == XK_Right ? 1 : 0;
        if (f == 7) {
            if (dir == 0) dir = 1;
            d->scrollback += dir * 500;
            if (d->scrollback < 0) d->scrollback = 0;
            if (d->scrollback > 200000) d->scrollback = 200000;
            return 0;
        }
        if (f == 19) {
            if (dir == 0) dir = 1;
            d->osc52_max += dir * 65536;
            if (d->osc52_max < 1024) d->osc52_max = 1024;
            if (d->osc52_max > 16 * 1024 * 1024) d->osc52_max = 16 * 1024 * 1024;
            return 0;
        }
        if (f == 20) {
            if (dir == 0) dir = 1;
            d->window_width += dir * 40;
            if (d->window_width < 420) d->window_width = 420;
            if (d->window_width > 10000) d->window_width = 10000;
            return 0;
        }
        if (f == 21) {
            if (dir == 0) dir = 1;
            d->window_height += dir * 40;
            if (d->window_height < 280) d->window_height = 280;
            if (d->window_height > 10000) d->window_height = 10000;
            return 0;
        }
        if (f == 22 && act) {
            config_set_defaults(d);
            return 3;
        }
        if (f == 23 && act)
            return 1;
        if (f == 24 && act)
            return 2;
        if (f >= 8 && f <= 21)
            return 0;
    }
    return -1;
}

int
lt_prefs_key_count(void)
{
    return (int)(sizeof(prefs_key_names) / sizeof(prefs_key_names[0]));
}

const char *
lt_prefs_key_at(int i)
{
    if (i < 0 || i >= lt_prefs_key_count())
        return NULL;
    return prefs_key_names[i];
}

int
config_deprecation_count(void)
{
    return g_deprecations;
}

static int
mig_bool(const char *v, int *out)
{
    if (strcmp(v, "true") == 0 || strcmp(v, "1") == 0 || strcmp(v, "yes") == 0 || strcmp(v, "on") == 0) {
        *out = 1;
        return 1;
    }
    if (strcmp(v, "false") == 0 || strcmp(v, "0") == 0 || strcmp(v, "no") == 0 || strcmp(v, "off") == 0) {
        *out = 0;
        return 1;
    }
    return 0;
}

static int
mig_int(const char *v, int lo, int hi, int *out)
{
    int x = 0;
    if (!parse_int(v, &x))
        return 0;
    *out = clamp_int(x, lo, hi);
    return 1;
}

/* Tolkar och normaliserar ett nyckel/värde-par. Returnerar 0 för okänd nyckel. */
static int
mig_clean(const char *key, const char *val, const Config *d, char *clean, size_t n, int *warn)
{
    int b = 0, iv = 0;
    static const struct {
        const char *name;
        size_t off;
    } bools[] = {
        {"copy_on_select", offsetof(Config, copy_on_select)},
        {"audible_bell", offsetof(Config, audible_bell)},
        {"cursor_blink", offsetof(Config, cursor_blink)},
        {"bold_is_bright", offsetof(Config, bold_is_bright)},
        {"hyperlinks", offsetof(Config, hyperlinks)},
        {"scroll_on_output", offsetof(Config, scroll_on_output)},
        {"scroll_on_keystroke", offsetof(Config, scroll_on_keystroke)},
        {"allow_osc52", offsetof(Config, allow_osc52)},
        {"restore_session", offsetof(Config, restore_session)},
        {"persistent_sessions", offsetof(Config, persistent_sessions)},
        {"detach_on_close", offsetof(Config, detach_on_close)},
        {"notifications", offsetof(Config, notifications)},
        {"visual_bell", offsetof(Config, visual_bell)},
    };
    for (size_t i = 0; i < sizeof(bools) / sizeof(bools[0]); i++) {
        if (strcmp(key, bools[i].name) == 0) {
            if (mig_bool(val, &b)) {
                snprintf(clean, n, "%s", b ? "true" : "false");
            } else {
                int defv = *(const int *)((const char *)d + bools[i].off);
                *warn = 1;
                snprintf(clean, n, "%s", defv ? "true" : "false");
            }
            return 1;
        }
    }
    if (strcmp(key, "font_size") == 0) {
        if (mig_int(val, 1, 999, &iv)) {
            if (iv < 6) {
                iv = 6;
                *warn = 1;
            }
            if (iv > 48) {
                iv = 48;
                *warn = 1;
            }
            snprintf(clean, n, "%d", iv);
        } else {
            *warn = 1;
            snprintf(clean, n, "%d", d->font_size);
        }
        return 1;
    }
    if (strcmp(key, "scrollback") == 0) {
        if (mig_int(val, 0, 100000000, &iv)) {
            if (iv > 200000) {
                iv = 200000;
                *warn = 1;
            }
            snprintf(clean, n, "%d", iv);
        } else {
            *warn = 1;
            snprintf(clean, n, "%d", d->scrollback);
        }
        return 1;
    }
    if (strcmp(key, "ui_scale") == 0) {
        char *ep = NULL;
        double v = strtod(val, &ep);
        if (ep != val && ep != NULL && *ep == '\0' && v >= 0.5 && v <= 3.0)
            snprintf(clean, n, "%.2f", v);
        else {
            *warn = 1;
            snprintf(clean, n, "%.2f", d->ui_scale);
        }
        return 1;
    }
    if (strcmp(key, "padding") == 0) {
        if (mig_int(val, 0, 10000, &iv)) {
            if (iv > 40) {
                iv = 40;
                *warn = 1;
            }
            snprintf(clean, n, "%d", iv);
        } else {
            *warn = 1;
            snprintf(clean, n, "%d", d->padding);
        }
        return 1;
    }
    if (strcmp(key, "opacity") == 0) {
        char *ep = NULL;
        double v = strtod(val, &ep);
        if (ep != val && ep != NULL && *ep == '\0' && v >= 0.0 && v <= 1.0) {
            if (v < 0.3) {
                v = 0.3;
                *warn = 1;
            }
            snprintf(clean, n, "%.2f", v);
        } else {
            *warn = 1;
            snprintf(clean, n, "%.2f", d->opacity);
        }
        return 1;
    }
    if (strcmp(key, "osc52_max") == 0) {
        if (mig_int(val, 1, 100000000, &iv)) {
            if (iv < 1024) {
                iv = 1024;
                *warn = 1;
            }
            if (iv > 16 * 1024 * 1024) {
                iv = 16 * 1024 * 1024;
                *warn = 1;
            }
            snprintf(clean, n, "%d", iv);
        } else {
            *warn = 1;
            snprintf(clean, n, "%d", d->osc52_max);
        }
        return 1;
    }
    if (strcmp(key, "window_width") == 0 || strcmp(key, "window_height") == 0) {
        int lo = strcmp(key, "window_width") == 0 ? 420 : 280;
        int def = strcmp(key, "window_width") == 0 ? d->window_width : d->window_height;
        int raw = 0;
        if (parse_int(val, &raw)) {
            if (raw < lo || raw > 10000)
                *warn = 1;
            snprintf(clean, n, "%d", clamp_int(raw, lo, 10000));
        } else {
            *warn = 1;
            snprintf(clean, n, "%d", def);
        }
        return 1;
    }
    if (strcmp(key, "theme") == 0) {
        const Theme *th = theme_get(val);
        if (th != NULL && strcmp(th->id, val) == 0)
            snprintf(clean, n, "%s", val);
        else {
            *warn = 1;
            snprintf(clean, n, "%s", d->theme);
        }
        return 1;
    }
    if (strcmp(key, "language") == 0) {
        if (strcmp(val, "auto") == 0 || strcmp(val, "en") == 0 || strcmp(val, "sv") == 0)
            snprintf(clean, n, "%s", val);
        else {
            *warn = 1;
            snprintf(clean, n, "%s", d->language);
        }
        return 1;
    }
    if (strcmp(key, "cursor_shape") == 0) {
        if (strcmp(val, "block") == 0 || strcmp(val, "ibeam") == 0 || strcmp(val, "underline") == 0)
            snprintf(clean, n, "%s", val);
        else {
            *warn = 1;
            snprintf(clean, n, "%s", d->cursor_shape);
        }
        return 1;
    }
    if (strcmp(key, "term_name") == 0) {
        int ok = val[0] != '\0' && strlen(val) < 64;
        for (const char *p = val; *p != '\0' && ok; p++) {
            char c = *p;
            if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                  (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' || c == '+'))
                ok = 0;
        }
        if (ok) {
            snprintf(clean, n, "%s", val);
        } else {
            *warn = 1;
            snprintf(clean, n, "%s", d->term_name);
        }
        return 1;
    }
    if (strcmp(key, "font_family") == 0 || strcmp(key, "shell") == 0 || strcmp(key, "editor") == 0) {
        snprintf(clean, n, "%s", val);
        return 1;
    }
    return 0;
}

/* Migrerar en v1-konfiguration till v2-text. Rapporten får en rad per
 * ogiltigt värde med radnummer. Returnerar antalet varningar. */
int
lt_config_migrate_text(const char *v1, char *out, size_t outsz, char *report, size_t reportsz)
{
    Config def;
    config_set_defaults(&def);
    size_t o = 0, r = 0;
    int warns = 0, lineno = 0, have_keys = 0, have_themes = 0;
    if (outsz == 0)
        return 0;
    out[0] = '\0';
    if (report != NULL && reportsz > 0)
        report[0] = '\0';
    snprintf(out, outsz, "version=2\n");
    o = strlen(out);
    const char *p = v1 != NULL ? v1 : "";
    while (*p != '\0') {
        const char *nl = strchr(p, '\n');
        size_t len = nl != NULL ? (size_t)(nl - p) : strlen(p);
        lineno++;
        char line[1024];
        if (len >= sizeof(line))
            len = sizeof(line) - 1;
        memcpy(line, p, len);
        line[len] = '\0';
        if (line[len > 0 ? len - 1 : 0] == '\r' && len > 0)
            line[len - 1] = '\0';
        char trimmed[1024];
        snprintf(trimmed, sizeof(trimmed), "%s", line);
        trim(trimmed);
        if (trimmed[0] == '\0' || trimmed[0] == '#' || trimmed[0] == ';') {
            o += (size_t)snprintf(out + (o < outsz ? o : outsz - 1), o < outsz ? outsz - o : 0, "%s\n", line);
        } else if (trimmed[0] == '[') {
            char sec[64];
            snprintf(sec, sizeof(sec), "%.63s", trimmed);
            if (strstr(sec, "keys") != NULL)
                have_keys = 1;
            if (strstr(sec, "themes") != NULL)
                have_themes = 1;
            o += (size_t)snprintf(out + (o < outsz ? o : outsz - 1), o < outsz ? outsz - o : 0, "%s\n", line);
        } else {
            char *eq = strchr(trimmed, '=');
            if (eq != NULL) {
                *eq = '\0';
                char *key = trimmed;
                char *val = eq + 1;
                trim(key);
                trim(val);
                if (strcmp(key, "version") == 0) {
                    /* ersätts av version=2 överst */
                } else {
                    const char *canon = key;
                    if (strcmp(key, "font") == 0)
                        canon = "font_family";
                    else if (strcmp(key, "width") == 0)
                        canon = "window_width";
                    else if (strcmp(key, "height") == 0)
                        canon = "window_height";
                    char clean[512] = "";
                    int warn = 0;
                    if (mig_clean(canon, val, &def, clean, sizeof(clean), &warn)) {
                        o += (size_t)snprintf(out + (o < outsz ? o : outsz - 1), o < outsz ? outsz - o : 0,
                                              "%s=%s\n", canon, clean);
                        if (warn) {
                            warns++;
                            if (report != NULL && r < reportsz)
                                r += (size_t)snprintf(report + r, reportsz - r,
                                                      "lightterm.ini:%d: %s=%s: ogiltigt värde, använder %s\n",
                                                      lineno, canon, val, clean);
                        }
                    } else {
                        warns++;
                        if (report != NULL && r < reportsz)
                            r += (size_t)snprintf(report + r, reportsz - r,
                                                  "lightterm.ini:%d: %s: okänd nyckel, hoppas över\n",
                                                  lineno, key);
                    }
                }
            }
        }
        p = nl != NULL ? nl + 1 : p + len;
    }
    if (!have_keys) {
        o += (size_t)snprintf(out + (o < outsz ? o : outsz - 1), o < outsz ? outsz - o : 0,
                              "\n[keys]\n# egna tangentbindningar (reserverat för 2.2)\n");
    }
    if (!have_themes) {
        o += (size_t)snprintf(out + (o < outsz ? o : outsz - 1), o < outsz ? outsz - o : 0,
                              "\n[themes]\n# egna teman (reserverat för 2.2)\n");
    }
    return warns;
}
