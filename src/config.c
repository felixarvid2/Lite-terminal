/* LightTerm – inläsning och sparande av inställningar samt färgteman.
 * SPDX-License-Identifier: MIT
 */
#include "lightterm.h"

#include <ctype.h>
#include <errno.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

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
    return N_THEMES;
}

const Theme *
theme_at(int index)
{
    if (index < 0 || index >= N_THEMES)
        return NULL;
    return &themes[index];
}

const Theme *
theme_get(const char *id)
{
    if (id != NULL) {
        for (int i = 0; i < N_THEMES; i++) {
            if (strcmp(themes[i].id, id) == 0)
                return &themes[i];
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
    cfg->window_width = 980;
    cfg->window_height = 620;
    cfg->allow_osc52 = 0;
    cfg->osc52_max = 65536;
    cfg->restore_session = 1;
    cfg->notifications = 0;
    cfg->visual_bell = 0;
    copy_string(cfg->language, sizeof(cfg->language), "auto");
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
    if (strcmp(cfg->language, "auto") != 0 && strcmp(cfg->language, "en") != 0 &&
        strcmp(cfg->language, "sv") != 0) {
        copy_string(cfg->language, sizeof(cfg->language), "auto");
    }
    cfg->window_width = clamp_int(cfg->window_width, 420, 10000);
    cfg->window_height = clamp_int(cfg->window_height, 280, 10000);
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
    fprintf(stderr, "%s: lightterm.ini:%d: %s=%s: %s\n", LIGHTTERM_NAME, lineno, key, val, msg);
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

static void
config_path(char *buf, size_t size, int make_dirs)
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
    snprintf(buf, size, "%s/lightterm/lightterm.ini", base);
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

void
config_load(Config *cfg)
{
    config_set_defaults(cfg);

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

    FILE *fp = fopen(path, "r");
    if (fp == NULL) {
        config_sanitize(cfg);
        return;
    }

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
        } else {
            handled = 0;
        }
        if (!handled)
            config_line_warn(lineno, key, val, "unknown key, skipped");
    }
    fclose(fp);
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
            "# egna tangentbindningar (reserverat för 2.2)\n"
            "\n"
            "[themes]\n"
            "# egna teman (reserverat för 2.2)\n",
            tr("# LightTerm – inställningar"),
            tr("# Filen skrivs av programmet. Du kan även redigera den för hand."),
            tr("# Minnesvänligt: håll scrollback måttligt, till exempel 5000 rader."),
            clean.theme, clean.font_family, clean.font_size, clean.cursor_shape,
            clean.cursor_blink ? "true" : "false",
            clean.bold_is_bright ? "true" : "false",
            clean.scrollback,
            clean.copy_on_select ? "true" : "false",
            clean.audible_bell ? "true" : "false",
            clean.hyperlinks ? "true" : "false",
            clean.scroll_on_output ? "true" : "false",
            clean.scroll_on_keystroke ? "true" : "false",
            clean.shell,
            clean.editor,
            clean.allow_osc52 ? "true" : "false",
            clean.osc52_max,
            clean.restore_session ? "true" : "false",
            clean.notifications ? "true" : "false",
            clean.visual_bell ? "true" : "false",
            clean.language,
            clean.window_width, clean.window_height);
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
    "hyperlinks",
    "scroll_on_output",
    "scroll_on_keystroke",
    "shell",
    "editor",
    "window_width",
    "window_height",
    "allow_osc52",
    "osc52_max",
    "restore_session",
    "notifications",
    "visual_bell",
    "language",
};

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
