/* LightTerm – inläsning och sparande av inställningar samt färgteman.
 * SPDX-License-Identifier: MIT
 */
#include "lightterm.h"

#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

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
    cfg->window_width = 980;
    cfg->window_height = 620;
    cfg->allow_osc52 = 0;
    cfg->restore_session = 1;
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
    if (strcmp(cfg->language, "auto") != 0 && strcmp(cfg->language, "en") != 0 &&
        strcmp(cfg->language, "sv") != 0) {
        copy_string(cfg->language, sizeof(cfg->language), "auto");
    }
    cfg->window_width = clamp_int(cfg->window_width, 420, 10000);
    cfg->window_height = clamp_int(cfg->window_height, 280, 10000);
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

void
config_load(Config *cfg)
{
    config_set_defaults(cfg);

    char path[700];
    config_path(path, sizeof(path), 0);
    FILE *fp = fopen(path, "r");
    if (fp == NULL) {
        config_sanitize(cfg);
        return;
    }

    char group[64] = "";
    char line[1024];
    while (fgets(line, sizeof(line), fp) != NULL) {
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

        int iv = 0;
        if (strcmp(group, "appearance") == 0) {
            if (strcmp(key, "theme") == 0)
                copy_string(cfg->theme, sizeof(cfg->theme), val);
            else if (strcmp(key, "font") == 0)
                copy_string(cfg->font_family, sizeof(cfg->font_family), val);
            else if (strcmp(key, "font_size") == 0 && sscanf(val, "%d", &iv) == 1)
                cfg->font_size = iv;
            else if (strcmp(key, "cursor_shape") == 0)
                copy_string(cfg->cursor_shape, sizeof(cfg->cursor_shape), val);
            else if (strcmp(key, "cursor_blink") == 0)
                parse_bool(val, &cfg->cursor_blink);
            else if (strcmp(key, "bold_is_bright") == 0)
                parse_bool(val, &cfg->bold_is_bright);
        } else if (strcmp(group, "behavior") == 0) {
            if (strcmp(key, "scrollback") == 0 && sscanf(val, "%d", &iv) == 1)
                cfg->scrollback = iv;
            else if (strcmp(key, "copy_on_select") == 0)
                parse_bool(val, &cfg->copy_on_select);
            else if (strcmp(key, "audible_bell") == 0)
                parse_bool(val, &cfg->audible_bell);
            else if (strcmp(key, "hyperlinks") == 0)
                parse_bool(val, &cfg->hyperlinks);
            else if (strcmp(key, "scroll_on_output") == 0)
                parse_bool(val, &cfg->scroll_on_output);
            else if (strcmp(key, "scroll_on_keystroke") == 0)
                parse_bool(val, &cfg->scroll_on_keystroke);
            else if (strcmp(key, "shell") == 0)
                copy_string(cfg->shell, sizeof(cfg->shell), val);
            else if (strcmp(key, "allow_osc52") == 0)
                parse_bool(val, &cfg->allow_osc52);
            else if (strcmp(key, "restore_session") == 0)
                parse_bool(val, &cfg->restore_session);
            else if (strcmp(key, "language") == 0)
                copy_string(cfg->language, sizeof(cfg->language), val);
        } else if (strcmp(group, "window") == 0) {
            if (strcmp(key, "width") == 0 && sscanf(val, "%d", &iv) == 1)
                cfg->window_width = iv;
            else if (strcmp(key, "height") == 0 && sscanf(val, "%d", &iv) == 1)
                cfg->window_height = iv;
        }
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
            "%s\n%s\n%s\n"
            "\n"
            "[appearance]\n"
            "theme=%s\n"
            "font=%s\n"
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
            "allow_osc52=%s\n"
            "restore_session=%s\n"
            "language=%s\n"
            "\n"
            "[window]\n"
            "width=%d\n"
            "height=%d\n",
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
            clean.allow_osc52 ? "true" : "false",
            clean.restore_session ? "true" : "false",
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
