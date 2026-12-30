/* LightTerm – gemensamt för C- och Blood-kärnorna: PTY, markering,
 * sökning, bildavkodning och gränssnittets hjälpfunktioner.
 * SPDX-License-Identifier: MIT
 */
#include "term_internal.h"

#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <termios.h>
#include <unistd.h>

/* ------------------------------------------------------------------------- */
/* UTF-8 och teckenbredd                                                     */
/* ------------------------------------------------------------------------- */

int
lt_utf8_encode(uint32_t cp, char *out)
{
    if (cp < 0x80) {
        out[0] = (char)cp;
        return 1;
    }
    if (cp < 0x800) {
        out[0] = (char)(0xC0 | (cp >> 6));
        out[1] = (char)(0x80 | (cp & 0x3F));
        return 2;
    }
    if (cp < 0x10000) {
        out[0] = (char)(0xE0 | (cp >> 12));
        out[1] = (char)(0x80 | ((cp >> 6) & 0x3F));
        out[2] = (char)(0x80 | (cp & 0x3F));
        return 3;
    }
    if (cp <= 0x10FFFF) {
        out[0] = (char)(0xF0 | (cp >> 18));
        out[1] = (char)(0x80 | ((cp >> 12) & 0x3F));
        out[2] = (char)(0x80 | ((cp >> 6) & 0x3F));
        out[3] = (char)(0x80 | (cp & 0x3F));
        return 4;
    }
    out[0] = '?';
    return 1;
}

void
lt_utf8_decode(const char *s, uint32_t *cp, int *bytes)
{
    const unsigned char *p = (const unsigned char *)s;
    if (p[0] < 0x80) {
        *cp = p[0];
        *bytes = 1;
    } else if ((p[0] & 0xE0) == 0xC0 && (p[1] & 0xC0) == 0x80) {
        *cp = ((uint32_t)(p[0] & 0x1F) << 6) | (uint32_t)(p[1] & 0x3F);
        *bytes = 2;
    } else if ((p[0] & 0xF0) == 0xE0 && (p[1] & 0xC0) == 0x80 && (p[2] & 0xC0) == 0x80) {
        *cp = ((uint32_t)(p[0] & 0x0F) << 12) | ((uint32_t)(p[1] & 0x3F) << 6) |
              (uint32_t)(p[2] & 0x3F);
        *bytes = 3;
    } else if ((p[0] & 0xF8) == 0xF0 && (p[1] & 0xC0) == 0x80 && (p[2] & 0xC0) == 0x80 &&
               (p[3] & 0xC0) == 0x80) {
        *cp = ((uint32_t)(p[0] & 0x07) << 18) | ((uint32_t)(p[1] & 0x3F) << 12) |
              ((uint32_t)(p[2] & 0x3F) << 6) | (uint32_t)(p[3] & 0x3F);
        *bytes = 4;
    } else {
        *cp = 0xFFFD;
        *bytes = 1;
    }
}

/* Teckenbredd i terminalceller: 0 för kombinerande, 2 för breda tecken. */
int
lt_char_width(uint32_t cp)
{
    if (cp < 0x300)
        return 1;
    /* Kombinerande tecken och nollbreda tecken */
    if ((cp >= 0x0300 && cp <= 0x036F) || (cp >= 0x0483 && cp <= 0x0489) ||
        (cp >= 0x0591 && cp <= 0x05BD) || (cp >= 0x0610 && cp <= 0x061A) ||
        (cp >= 0x064B && cp <= 0x065F) || (cp >= 0x0E31 && cp <= 0x0E3A) ||
        (cp >= 0x1AB0 && cp <= 0x1AFF) || (cp >= 0x1DC0 && cp <= 0x1DFF) ||
        (cp >= 0x200B && cp <= 0x200F) || (cp >= 0x2028 && cp <= 0x202E) ||
        (cp >= 0x2060 && cp <= 0x2064) || (cp >= 0x20D0 && cp <= 0x20FF) ||
        (cp >= 0xFE00 && cp <= 0xFE0F) || (cp >= 0xFE20 && cp <= 0xFE2F) ||
        cp == 0xFEFF || (cp >= 0xE0100 && cp <= 0xE01EF))
        return 0;
    /* Breda tecken (östasiatiska och de vanligaste emoji) */
    if ((cp >= 0x1100 && cp <= 0x115F) || cp == 0x2329 || cp == 0x232A ||
        (cp >= 0x2E80 && cp <= 0x303E && cp != 0x303F) ||
        (cp >= 0x3041 && cp <= 0x33FF) || (cp >= 0x3400 && cp <= 0x4DBF) ||
        (cp >= 0x4E00 && cp <= 0x9FFF) || (cp >= 0xA000 && cp <= 0xA4CF) ||
        (cp >= 0xA960 && cp <= 0xA97F) || (cp >= 0xAC00 && cp <= 0xD7A3) ||
        (cp >= 0xF900 && cp <= 0xFAFF) || (cp >= 0xFE10 && cp <= 0xFE19) ||
        (cp >= 0xFE30 && cp <= 0xFE6F) || (cp >= 0xFF00 && cp <= 0xFF60) ||
        (cp >= 0xFFE0 && cp <= 0xFFE6) || (cp >= 0x1F000 && cp <= 0x1F2FF) ||
        (cp >= 0x1F300 && cp <= 0x1F64F) || (cp >= 0x1F650 && cp <= 0x1F6FF) ||
        (cp >= 0x1F700 && cp <= 0x1F8FF) || (cp >= 0x1F900 && cp <= 0x1F9FF) ||
        (cp >= 0x1FA70 && cp <= 0x1FAFF) || (cp >= 0x20000 && cp <= 0x3FFFD))
        return 2;
    /* Enskilda symboler som räknas som breda (emoji och symboler). */
    if ((cp >= 0x231A && cp <= 0x231B) || (cp >= 0x23E9 && cp <= 0x23EC) ||
        cp == 0x23F0 || cp == 0x23F3 || (cp >= 0x25FD && cp <= 0x25FE) ||
        (cp >= 0x2614 && cp <= 0x2615) || (cp >= 0x2648 && cp <= 0x2653) ||
        cp == 0x267F || cp == 0x2693 || cp == 0x26A1 || (cp >= 0x26AA && cp <= 0x26AB) ||
        (cp >= 0x26BD && cp <= 0x26BE) || (cp >= 0x26C4 && cp <= 0x26C5) ||
        cp == 0x26CE || cp == 0x26D4 || cp == 0x26EA || (cp >= 0x26F2 && cp <= 0x26F3) ||
        cp == 0x26F5 || cp == 0x26FA || cp == 0x26FD || cp == 0x2705 ||
        (cp >= 0x270A && cp <= 0x270B) || cp == 0x2728 || cp == 0x274C || cp == 0x274E ||
        (cp >= 0x2753 && cp <= 0x2755) || cp == 0x2757 || (cp >= 0x2795 && cp <= 0x2797) ||
        cp == 0x27B0 || cp == 0x27BF || (cp >= 0x2B1B && cp <= 0x2B1C) ||
        cp == 0x2B50 || cp == 0x2B55)
        return 2;
    return 1;
}

/* Base64-avkodning för OSC 52. Returnerar en nollterminerad buffer. */
unsigned char *
lt_b64_decode(const char *in, size_t len, int *out_len)
{
    static const signed char tbl[256] = {
        ['A'] = 0, ['B'] = 1, ['C'] = 2, ['D'] = 3, ['E'] = 4, ['F'] = 5, ['G'] = 6,
        ['H'] = 7, ['I'] = 8, ['J'] = 9, ['K'] = 10, ['L'] = 11, ['M'] = 12, ['N'] = 13,
        ['O'] = 14, ['P'] = 15, ['Q'] = 16, ['R'] = 17, ['S'] = 18, ['T'] = 19,
        ['U'] = 20, ['V'] = 21, ['W'] = 22, ['X'] = 23, ['Y'] = 24, ['Z'] = 25,
        ['a'] = 26, ['b'] = 27, ['c'] = 28, ['d'] = 29, ['e'] = 30, ['f'] = 31,
        ['g'] = 32, ['h'] = 33, ['i'] = 34, ['j'] = 35, ['k'] = 36, ['l'] = 37,
        ['m'] = 38, ['n'] = 39, ['o'] = 40, ['p'] = 41, ['q'] = 42, ['r'] = 43,
        ['s'] = 44, ['t'] = 45, ['u'] = 46, ['v'] = 47, ['w'] = 48, ['x'] = 49,
        ['y'] = 50, ['z'] = 51, ['0'] = 52, ['1'] = 53, ['2'] = 54, ['3'] = 55,
        ['4'] = 56, ['5'] = 57, ['6'] = 58, ['7'] = 59, ['8'] = 60, ['9'] = 61,
        ['+'] = 62, ['-'] = 62, ['/'] = 63, ['_'] = 63,
    };
    unsigned char *out = malloc(len / 4 * 3 + 4);
    if (out == NULL)
        return NULL;
    int n = 0, bits = 0;
    unsigned int acc = 0;
    for (size_t i = 0; i < len; i++) {
        unsigned char c = (unsigned char)in[i];
        if (c == '=')
            break;
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n')
            continue;
        int valid = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
                    (c >= '0' && c <= '9') || c == '+' || c == '/' || c == '-' || c == '_';
        signed char v = tbl[c];
        if (!valid || v < 0) {
            free(out);
            return NULL;
        }
        acc = (acc << 6) | (unsigned int)v;
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            out[n++] = (unsigned char)((acc >> bits) & 0xFF);
            acc &= (1u << bits) - 1u;
        }
    }
    out[n] = '\0';
    if (out_len != NULL)
        *out_len = n;
    return out;
}

int
lt_count_lines(const char *s, size_t len)
{
    int n = 0;
    for (size_t i = 0; i < len; i++) {
        if (s[i] == '\n' || s[i] == '\r') {
            if (s[i] == '\r' && i + 1 < len && s[i + 1] == '\n')
                i++;
            n++;
        }
    }
    return n;
}

int
lt_text_has_newline(const char *s, size_t len)
{
    for (size_t i = 0; i < len; i++) {
        if (s[i] == '\n' || s[i] == '\r')
            return 1;
    }
    return 0;
}

/* Citerar en filsökväg för ett skal. Enkla ord lämnas orörda. */
char *
lt_shell_quote(const char *s)
{
    if (s == NULL)
        s = "";
    int safe = s[0] != '\0';
    for (const char *p = s; *p != '\0' && safe; p++) {
        unsigned char c = (unsigned char)*p;
        if (!(isalnum(c) || strchr("_./:@%+=-,", (char)c) != NULL))
            safe = 0;
    }
    if (safe) {
        size_t n = strlen(s);
        char *r = malloc(n + 1);
        if (r != NULL)
            memcpy(r, s, n + 1);
        return r;
    }
    size_t n = strlen(s);
    char *out = malloc(n * 4 + 3);
    if (out == NULL)
        return NULL;
    size_t o = 0;
    out[o++] = '\'';
    for (size_t i = 0; i < n; i++) {
        if (s[i] == '\'') {
            memcpy(out + o, "'\\''", 4);
            o += 4;
        } else {
            out[o++] = s[i];
        }
    }
    out[o++] = '\'';
    out[o] = '\0';
    return out;
}

static int
uri_hex(int c)
{
    if (c >= '0' && c <= '9')
        return c - '0';
    if (c >= 'a' && c <= 'f')
        return c - 'a' + 10;
    if (c >= 'A' && c <= 'F')
        return c - 'A' + 10;
    return -1;
}

/* Gör en text/uri-list till skal-citerade sökvägar, en per rad. */
char *
lt_uris_to_paste(const char *list, size_t len, int *lines)
{
    char *out = NULL;
    size_t out_len = 0, out_cap = 0;
    int nlines = 0;
    size_t i = 0;
    while (i < len) {
        size_t start = i;
        while (i < len && list[i] != '\n' && list[i] != '\r')
            i++;
        size_t end = i;
        while (i < len && (list[i] == '\n' || list[i] == '\r'))
            i++;
        if (end <= start || list[start] == '#')
            continue;
        size_t ulen = end - start;
        const char *uri = list + start;
        int is_file = ulen >= 7 && strncmp(uri, "file://", 7) == 0;
        char *path = NULL;
        if (is_file) {
            size_t p = start + 7;
            while (p < end && list[p] != '/')
                p++;
            /* file:///sökväg eller file://localhost/sökväg */
            char *dec = malloc(end - p + 1);
            if (dec == NULL)
                continue;
            size_t d = 0;
            for (; p < end; p++) {
                if (list[p] == '%' && p + 2 < end && uri_hex(list[p + 1]) >= 0 &&
                    uri_hex(list[p + 2]) >= 0) {
                    dec[d++] = (char)(uri_hex(list[p + 1]) * 16 + uri_hex(list[p + 2]));
                    p += 2;
                } else {
                    dec[d++] = list[p];
                }
            }
            dec[d] = '\0';
            path = dec;
        } else {
            path = malloc(ulen + 1);
            if (path == NULL)
                continue;
            memcpy(path, uri, ulen);
            path[ulen] = '\0';
        }
        char *q = is_file ? lt_shell_quote(path) : NULL;
        if (!is_file && q == NULL) {
            size_t qn = strlen(path);
            q = malloc(qn + 1);
            if (q != NULL)
                memcpy(q, path, qn + 1);
        }
        free(path);
        if (q == NULL)
            continue;
        size_t ql = strlen(q);
        if (out_len + ql + 2 > out_cap) {
            size_t ncap = out_cap == 0 ? 256 : out_cap * 2;
            while (ncap < out_len + ql + 2)
                ncap *= 2;
            char *nb = realloc(out, ncap);
            if (nb == NULL) {
                free(q);
                break;
            }
            out = nb;
            out_cap = ncap;
        }
        if (nlines > 0)
            out[out_len++] = '\n';
        memcpy(out + out_len, q, ql);
        out_len += ql;
        nlines++;
        free(q);
    }
    if (out != NULL)
        out[out_len] = '\0';
    else
        out = calloc(1, 1);
    if (lines != NULL)
        *lines = nlines;
    return out;
}

/* ------------------------------------------------------------------------- */
/* Färger                                                                    */
/* ------------------------------------------------------------------------- */

void
lt_load_palette(Term *t, const Theme *th)
{
    for (int i = 0; i < 16; i++) {
        t->colors[i] = color_parse_hex(th->palette[i], 0xCCCCCC);
        t->default_colors[i] = t->colors[i];
    }
    t->colors[COLOR_DEF_FG] = color_parse_hex(th->fg, 0xFFFFFF);
    t->colors[COLOR_DEF_BG] = color_parse_hex(th->bg, 0x000000);
    if (t->ncolors < COLOR_CUSTOM)
        t->ncolors = COLOR_CUSTOM;
    t->dirty = 1;
}

void
lt_clear_hyperlinks(Term *t)
{
    for (int i = 1; i < 256; i++) {
        free(t->uris[i]);
        t->uris[i] = NULL;
    }
    t->cur_link = 0;
}

void
term_image_clear(Term *t)
{
    TermImage *im = t->images;
    while (im != NULL) {
        TermImage *n = im->next;
        free(im->rgba);
        free(im);
        im = n;
    }
    t->images = NULL;
    t->image_bytes = 0;
    t->image_count = 0;
}

TermImage *
term_image_list(const Term *t)
{
    return t == NULL ? NULL : t->images;
}

int
term_image_count(const Term *t)
{
    int n = 0;
    for (const TermImage *im = t != NULL ? t->images : NULL; im != NULL; im = im->next)
        n++;
    return n;
}

size_t
term_image_bytes(const Term *t)
{
    return t == NULL ? 0 : t->image_bytes;
}

/* Tar bort bilden som *pp pekar på. */
static void
image_unlink(Term *t, TermImage **pp)
{
    TermImage *im = *pp;
    *pp = im->next;
    t->image_bytes -= im->bytes;
    t->image_count--;
    free(im->rgba);
    free(im);
}

static void
image_drop_tail(Term *t)
{
    TermImage **pp = &t->images;
    while (*pp != NULL && (*pp)->next != NULL)
        pp = &(*pp)->next;
    if (*pp != NULL)
        image_unlink(t, pp);
}

void
lt_image_shift(Term *t, long delta)
{
    TermImage **pp = &t->images;
    while (*pp != NULL) {
        (*pp)->line += delta;
        if ((*pp)->line < 0)
            image_unlink(t, pp);
        else
            pp = &(*pp)->next;
    }
}

/* Skärmen har raderats: ta bort bilderna som börjar på rad first eller senare. */
void
lt_image_erase(Term *t, long first)
{
    TermImage **pp = &t->images;
    while (*pp != NULL) {
        if ((*pp)->line >= first)
            image_unlink(t, pp);
        else
            pp = &(*pp)->next;
    }
}

#define LT_IMAGE_MAX_ONE (16u * 1024u * 1024u)
#define LT_IMAGE_MAX_TOTAL (64u * 1024u * 1024u)
/* Listan gås igenom vid rullning, så även små bilder måste vara begränsade. */
#define LT_IMAGE_MAX_COUNT 1024

static void
image_add(Term *t, long line, int col, int w, int h, unsigned char *rgba)
{
    if (t == NULL || rgba == NULL || w <= 0 || h <= 0 || w > 4096 || h > 4096 ||
        (size_t)w > (4u * 1024u * 1024u) / (size_t)h) {
        free(rgba);
        return;
    }
    size_t bytes = (size_t)w * (size_t)h * 4u;
    if (bytes > LT_IMAGE_MAX_ONE) {
        free(rgba);
        return;
    }
    TermImage *im = calloc(1, sizeof(*im));
    if (im == NULL) {
        free(rgba);
        return;
    }
    im->id = t->next_image_id++;
    im->w = w;
    im->h = h;
    im->rgba = rgba;
    im->bytes = bytes;
    im->col = col;
    im->line = line;
    if (im->line < 0)
        im->line = 0;
    im->next = t->images;
    t->images = im;
    t->image_bytes += bytes;
    t->image_count++;
    while ((t->image_bytes > LT_IMAGE_MAX_TOTAL || t->image_count > LT_IMAGE_MAX_COUNT) &&
           t->images != NULL)
        image_drop_tail(t);
    t->dirty = 1;
}

void
lt_free_host(Term *t)
{
    term_close_pty(t);
    term_image_clear(t);
    free(t->str);
    t->str = NULL;
    t->str_len = t->str_cap = 0;
    free(t->kit_raw);
    t->kit_raw = NULL;
    t->kit_len = t->kit_cap = 0;
    free(t->out);
    t->out = NULL;
    t->out_len = t->out_cap = 0;
    free(t->scratch);
    t->scratch = NULL;
    t->scratch_cols = 0;
    free(t->clip_req);
    t->clip_req = NULL;
    t->clip_req_len = 0;
    free(t->osc);
    t->osc = NULL;
    t->osc_cap = 0;
    lt_clear_hyperlinks(t);
}

void
term_set_osc52_max(Term *t, size_t max)
{
    if (max < 1024)
        max = 1024;
    if (max > 16u * 1024u * 1024u)
        max = 16u * 1024u * 1024u;
    t->osc52_max = max;
}

void
term_close_pty(Term *t)
{
    if (t->fd >= 0) {
        close(t->fd);
        t->fd = -1;
    }
    if (t->pid > 0) {
        kill(t->pid, SIGHUP);
        t->pid = 0;
    }
}

/* ------------------------------------------------------------------------- */
/* Utdata till skalet                                                        */
/* ------------------------------------------------------------------------- */

#define LT_REPLY_MAX (1024 * 1024)

void
term_queue(Term *t, const char *data, size_t len)
{
    if (len == 0)
        return;
    /* Svar på frågor från programmet: läser det dem inte får kön inte växa. */
    if (t->feeding && t->out_len >= LT_REPLY_MAX)
        return;
    if (t->out_len + (int)len + 1 > t->out_cap) {
        int nc = (t->out_len + (int)len) * 2 + 256;
        char *n = realloc(t->out, (size_t)nc);
        if (n == NULL)
            return;
        t->out = n;
        t->out_cap = nc;
    }
    memcpy(t->out + t->out_len, data, len);
    t->out_len += (int)len;
}

void
term_write_str(Term *t, const char *s)
{
    term_queue(t, s, strlen(s));
}

int
term_flush(Term *t)
{
    while (t->out_len > 0 && t->fd >= 0) {
        ssize_t n = write(t->fd, t->out, (size_t)t->out_len);
        if (n > 0) {
            t->out_len -= (int)n;
            if (t->out_len > 0)
                memmove(t->out, t->out + n, (size_t)t->out_len);
        } else if (n < 0 && errno == EINTR) {
            continue;
        } else {
            break;
        }
    }
    if (t->out_len == 0 && t->out_cap > 65536) {
        free(t->out);
        t->out = NULL;
        t->out_cap = 0;
    }
    return t->out_len;
}

int
term_has_output(const Term *t)
{
    return t->out_len > 0;
}

/* Sant medan programmet håller synkroniserad utdata (DEC 2026) på. En
 * säkerhetsgräns på två sekunder hindrar att fönstret fryser för alltid om
 * programmet glömmer att stänga läget. */
int
term_sync_blocked(const Term *t)
{
    if (!t->sync_output)
        return 0;
    return time(NULL) - t->sync_since < 2;
}

int
term_compact_wants(const Term *t)
{
    return t->compact_cursor >= 0 && t->main_buf.count > t->main_buf.rows;
}

long
term_line_count(const Term *t)
{
    return t->buf->count;
}

long
term_top_line(const Term *t)
{
    return (long)t->buf->count - t->rows - t->view_off;
}

int
term_hist_lines(const Term *t)
{
    return t->buf->count - t->rows;
}

void
lt_clamp_view(Term *t)
{
    int hist = t->buf->count - t->rows;
    if (t->view_off > hist)
        t->view_off = hist;
    if (t->view_off < 0)
        t->view_off = 0;
}

void
term_scroll_view(Term *t, int delta)
{
    t->view_off += delta;
    lt_clamp_view(t);
    t->dirty = 1;
}

void
term_scroll_to(Term *t, int view_off)
{
    t->view_off = view_off;
    lt_clamp_view(t);
    t->dirty = 1;
}

void
term_ensure_visible(Term *t, long line)
{
    int hist = t->buf->count - t->rows;
    long top = hist - t->view_off;
    if (line < top)
        t->view_off = hist - (int)line;
    else if (line > top + t->rows - 1)
        t->view_off = hist - (int)(line - t->rows + 1);
    lt_clamp_view(t);
    t->dirty = 1;
}

/* ------------------------------------------------------------------------- */
/* Markering                                                                 */
/* ------------------------------------------------------------------------- */

static int
is_word_cell(const Cell *c)
{
    return c->ch != 0 && c->ch != ' ' && !(c->flags & F_CONT);
}

long
term_word_start(Cell *cells, int cols, int col)
{
    if (cells == NULL || cols <= 0)
        return 0;
    if (col >= cols)
        col = cols - 1;
    if (col < 0)
        col = 0;
    if (!is_word_cell(&cells[col]))
        return col;
    int x = col;
    while (x > 0 && is_word_cell(&cells[x - 1]))
        x--;
    return x;
}

long
term_word_end(Cell *cells, int cols, int col)
{
    if (cells == NULL || cols <= 0)
        return 0;
    if (col >= cols)
        col = cols - 1;
    if (col < 0)
        col = 0;
    if (!is_word_cell(&cells[col]))
        return col + 1;
    int x = col;
    while (x < cols && is_word_cell(&cells[x]))
        x++;
    return x;
}

void
term_sel_clear(Term *t)
{
    t->sel_active = 0;
    t->sel_block = 0;
    t->dirty = 1;
}

static long
clamp_sel_line(Term *t, long line)
{
    long n = t->buf->count;
    if (line < 0)
        return 0;
    if (line >= n)
        return n - 1;
    return line;
}

static int
clamp_col(Term *t, int col)
{
    if (col < 0)
        return 0;
    if (col >= t->cols)
        return t->cols - 1;
    return col;
}

void
term_sel_start(Term *t, long line, int col, int mode)
{
    line = clamp_sel_line(t, line);
    col = clamp_col(t, col);
    t->sel_mode = mode;
    t->sel_block = (mode == 3);
    t->sel_aline = line;
    t->sel_acol = col;
    t->sel_active = 1;
    if (mode == 3) {
        t->sel_line0 = line;
        t->sel_col0 = col;
        t->sel_line1 = line + 1;
        t->sel_col1 = col + 1;
    } else if (mode == 1) {
        Cell *l = term_line(t, line);
        long w0 = term_word_start(l, t->cols, col);
        long w1 = term_word_end(l, t->cols, col);
        t->sel_anchor_w0 = w0;
        t->sel_anchor_w1 = w1;
        t->sel_line0 = line;
        t->sel_col0 = (int)w0;
        t->sel_line1 = line;
        t->sel_col1 = (int)w1;
    } else if (mode == 2) {
        t->sel_line0 = line;
        t->sel_col0 = 0;
        t->sel_line1 = line + 1;
        t->sel_col1 = 0;
    } else {
        t->sel_line0 = line;
        t->sel_col0 = col;
        t->sel_line1 = line;
        t->sel_col1 = col + 1;
    }
    t->dirty = 1;
}

void
term_sel_update(Term *t, long line, int col)
{
    if (!t->sel_active)
        return;
    line = clamp_sel_line(t, line);
    col = clamp_col(t, col);
    if (t->sel_mode == 3) {
        long a = t->sel_aline;
        int ca = t->sel_acol;
        if (line < a) {
            t->sel_line0 = line;
            t->sel_line1 = a + 1;
        } else {
            t->sel_line0 = a;
            t->sel_line1 = line + 1;
        }
        if (col < ca) {
            t->sel_col0 = col;
            t->sel_col1 = ca + 1;
        } else {
            t->sel_col0 = ca;
            t->sel_col1 = col + 1;
        }
        if (t->sel_col1 > t->cols)
            t->sel_col1 = t->cols;
    } else if (t->sel_mode == 2) {
        if (line < t->sel_aline) {
            t->sel_line0 = line;
            t->sel_col0 = 0;
            t->sel_line1 = t->sel_aline + 1;
            t->sel_col1 = 0;
        } else {
            t->sel_line0 = t->sel_aline;
            t->sel_col0 = 0;
            t->sel_line1 = line + 1;
            t->sel_col1 = 0;
        }
    } else if (t->sel_mode == 1) {
        Cell *l = term_line(t, line);
        long w0 = term_word_start(l, t->cols, col);
        long w1 = term_word_end(l, t->cols, col);
        if (line < t->sel_aline || (line == t->sel_aline && w0 < t->sel_anchor_w0)) {
            t->sel_line0 = line;
            t->sel_col0 = (int)w0;
            t->sel_line1 = t->sel_aline;
            t->sel_col1 = (int)t->sel_anchor_w1;
        } else {
            t->sel_line0 = t->sel_aline;
            t->sel_col0 = (int)t->sel_anchor_w0;
            t->sel_line1 = line;
            t->sel_col1 = (int)w1;
        }
    } else {
        if (line < t->sel_aline || (line == t->sel_aline && col < t->sel_acol)) {
            t->sel_line0 = line;
            t->sel_col0 = col;
            t->sel_line1 = t->sel_aline;
            t->sel_col1 = t->sel_acol + 1;
        } else {
            t->sel_line0 = t->sel_aline;
            t->sel_col0 = t->sel_acol;
            t->sel_line1 = line;
            t->sel_col1 = col + 1;
        }
    }
    t->dirty = 1;
}

void
term_sel_all(Term *t)
{
    long n = t->buf->count;
    /* Hoppa över tomma rader i slutet så att kopierad text inte får extra radbrytningar. */
    long last = n - 1;
    while (last > 0) {
        Cell *l = term_line(t, last);
        int used = 0;
        if (l != NULL) {
            for (int x = 0; x < t->cols; x++) {
                if (l[x].ch != 0 && l[x].ch != ' ') {
                    used = 1;
                    break;
                }
            }
        }
        if (used)
            break;
        last--;
    }
    t->sel_mode = 0;
    t->sel_block = 0;
    t->sel_active = 1;
    t->sel_line0 = 0;
    t->sel_col0 = 0;
    t->sel_line1 = last;
    t->sel_col1 = t->cols;
    t->sel_aline = 0;
    t->sel_acol = 0;
    t->dirty = 1;
}


int
lt_pat_prepare(LtPat *pt, const char *needle, int case_sens, int regex)
{
    memset(pt, 0, sizeof(*pt));
    pt->needle = needle;
    pt->nlen = (int)strlen(needle);
    pt->regex = regex;
    pt->case_sens = case_sens;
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

void
lt_pat_free(LtPat *pt)
{
    if (pt->re != NULL) {
        regfree(pt->re);
        free(pt->re);
    }
    free(pt->nlow);
}

/* Hittar nästa (dir > 0) eller föregående (dir < 0) träff. */
int
lt_search_find(Term *T, const LtPat *pt, long start_line, int start_col, int dir, long *ol, int *oc,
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
                    if (pt->case_sens) {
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


/* Räknar alla träffar och numret på träffen vid (hl_line, hl_col). */
int
term_search_count(Term *T, const char *needle, int case_sens, int regex, long hl_line, int hl_col,
                  int *index)
{
    if (index != NULL)
        *index = 0;
    if (T == NULL || needle == NULL || needle[0] == '\0')
        return 0;
    LtPat pt;
    if (lt_pat_prepare(&pt, needle, case_sens, regex) != 0)
        return -1;
    int total = 0, cur = 0;
    long fl0 = -1;
    int fc0 = -1;
    long sl = 0;
    int sc = 0;
    long nlines = term_line_count(T);
    while (total < 100000 && nlines > 0) {
        long fl = 0;
        int fc = 0, fw = 0;
        if (!lt_search_find(T, &pt, sl, sc, 1, &fl, &fc, &fw))
            break;
        if (fl == fl0 && fc == fc0)
            break;
        if (fl0 < 0) {
            fl0 = fl;
            fc0 = fc;
        }
        total++;
        if (fl == hl_line && fc == hl_col)
            cur = total;
        sl = fl;
        sc = fc + (fw > 0 ? fw : 1);
        if (sc >= T->cols) {
            sl = fl + 1;
            sc = 0;
            if (sl >= nlines)
                sl = 0;
        }
    }
    lt_pat_free(&pt);
    if (index != NULL)
        *index = cur;
    return total;
}

/* Lägger till texten i markeringen i en dynamisk sträng. */
int
term_sel_text(Term *t, char **out)
{
    *out = NULL;
    if (!t->sel_active)
        return 0;
    int block = t->sel_block;
    long last = block ? t->sel_line1 - 1
                      : ((t->sel_col1 == 0) ? t->sel_line1 - 1 : t->sel_line1);
    if (last < t->sel_line0)
        return 0;
    size_t cap = 256;
    size_t len = 0;
    char *buf = malloc(cap);
    if (buf == NULL)
        return 0;

    for (long L = t->sel_line0; L <= last; L++) {
        Cell *l = term_line(t, L);
        if (l == NULL && !block)
            continue;
        if (block) {
            int bx0 = t->sel_col0 < 0 ? 0 : t->sel_col0;
            int bx1 = t->sel_col1 > t->cols ? t->cols : t->sel_col1;
            for (int x = bx0; x < bx1; x++) {
                uint32_t ch = ' ';
                int skip = 0;
                if (l != NULL && x < t->cols) {
                    if (l[x].flags & F_CONT) {
                        if (x != bx0)
                            skip = 1;
                    } else {
                        ch = l[x].ch != 0 ? l[x].ch : ' ';
                    }
                }
                if (skip)
                    continue;
                char tmp[4];
                int k = lt_utf8_encode(ch, tmp);
                if (len + (size_t)k + 2 > cap) {
                    cap = cap * 2 + (size_t)k;
                    char *n = realloc(buf, cap);
                    if (n == NULL) {
                        free(buf);
                        return 0;
                    }
                    buf = n;
                }
                memcpy(buf + len, tmp, (size_t)k);
                len += (size_t)k;
            }
            if (L < last) {
                if (len + 2 > cap) {
                    cap = cap * 2 + 2;
                    char *n = realloc(buf, cap);
                    if (n == NULL) {
                        free(buf);
                        return 0;
                    }
                    buf = n;
                }
                buf[len++] = '\n';
            }
            continue;
        }
        int x0 = (L == t->sel_line0) ? t->sel_col0 : 0;
        int x1 = (L == last) ? (t->sel_col1 == 0 ? 0 : t->sel_col1) : t->cols;
        if (x1 > t->cols)
            x1 = t->cols;
        if (x0 < 0)
            x0 = 0;
        int endx = x0;
        for (int x = x0; x < x1; x++) {
            if (l[x].flags & F_CONT)
                continue;
            if (l[x].ch != 0 && l[x].ch != ' ')
                endx = x + 1;
        }
        for (int x = x0; x < endx; x++) {
            if (l[x].flags & F_CONT)
                continue;
            char tmp[4];
            int k = lt_utf8_encode(l[x].ch != 0 ? l[x].ch : ' ', tmp);
            if (len + (size_t)k + 2 > cap) {
                cap = cap * 2 + (size_t)k;
                char *n = realloc(buf, cap);
                if (n == NULL) {
                    free(buf);
                    return 0;
                }
                buf = n;
            }
            memcpy(buf + len, tmp, (size_t)k);
            len += (size_t)k;
        }
        if (L < last) {
            if (len + 2 > cap) {
                cap = cap * 2 + 2;
                char *n = realloc(buf, cap);
                if (n == NULL) {
                    free(buf);
                    return 0;
                }
                buf = n;
            }
            buf[len++] = '\n';
        }
    }
    buf[len] = '\0';
    *out = buf;
    return (int)len;
}

void
term_hl_clear(Term *t)
{
    if (t->hl_line >= 0) {
        t->hl_line = -1;
        t->dirty = 1;
    }
}

void
term_hl_set(Term *t, long line, int col0, int col1)
{
    t->hl_line = line;
    t->hl_col0 = col0;
    t->hl_col1 = col1;
    t->dirty = 1;
}

/* Text av en rad, med trimning av avslutande blanksteg. colmap[b] ger
 * cellkolumnen för byte b (och slutkolumnen för längden). */
int
term_line_text(Term *t, long line, char *out, int outsz, int *colmap, int mapsz)
{
    if (outsz < 1)
        return 0;
    Cell *l = term_line(t, line);
    if (l == NULL) {
        out[0] = '\0';
        if (colmap != NULL && mapsz > 0)
            colmap[0] = 0;
        return 0;
    }
    int last = -1;
    for (int x = 0; x < t->cols; x++) {
        if (l[x].flags & F_CONT)
            continue;
        if (l[x].ch != 0 && l[x].ch != ' ')
            last = x;
    }
    int n = 0;
    int endcol = 0;
    for (int x = 0; x <= last; x++) {
        if (l[x].flags & F_CONT)
            continue;
        char tmp[4];
        int k = lt_utf8_encode(l[x].ch != 0 ? l[x].ch : ' ', tmp);
        if (n + k >= outsz)
            break;
        for (int j = 0; j < k; j++) {
            out[n] = tmp[j];
            if (colmap != NULL && n < mapsz)
                colmap[n] = x;
            n++;
        }
        endcol = x + ((l[x].flags & F_WIDE) ? 2 : 1);
    }
    out[n] = '\0';
    if (colmap != NULL && n < mapsz)
        colmap[n] = last >= 0 ? endcol : 0;
    return n;
}

/* Sätter ihop raderna l0..l1 till text utan avslutande blanksteg och tomma rader. */
int
lt_lines_join(Term *t, Buf *b, long l0, long l1, char **out)
{
    *out = NULL;
    if (l0 < 0)
        l0 = 0;
    if (l1 >= b->count)
        l1 = b->count - 1;
    if (l0 > l1)
        return 0;
    size_t cap = 256, len = 0;
    char *buf = malloc(cap);
    if (buf == NULL)
        return 0;
    for (long L = l0; L <= l1; L++) {
        Cell *l = lt_buf_line(t, b, L);
        if (l == NULL)
            continue;
        int endx = 0;
        for (int x = 0; x < t->cols; x++) {
            if (l[x].flags & F_CONT)
                continue;
            if (l[x].ch != 0 && l[x].ch != ' ')
                endx = x + 1;
        }
        for (int x = 0; x < endx; x++) {
            if (l[x].flags & F_CONT)
                continue;
            char tmp[4];
            int k = lt_utf8_encode(l[x].ch != 0 ? l[x].ch : ' ', tmp);
            if (len + (size_t)k + 2 > cap) {
                cap = cap * 2 + (size_t)k + 2;
                char *nb = realloc(buf, cap);
                if (nb == NULL) {
                    free(buf);
                    return 0;
                }
                buf = nb;
            }
            memcpy(buf + len, tmp, (size_t)k);
            len += (size_t)k;
        }
        if (L < l1) {
            if (len + 2 > cap) {
                cap = cap * 2 + 2;
                char *nb = realloc(buf, cap);
                if (nb == NULL) {
                    free(buf);
                    return 0;
                }
                buf = nb;
            }
            buf[len++] = '\n';
        }
    }
    while (len > 0 && (buf[len - 1] == '\n' || buf[len - 1] == ' '))
        len--;
    buf[len] = '\0';
    *out = buf;
    return (int)len;
}

long long
lt_now_ms(void)
{
    struct timespec ts;
    if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0)
        return 0;
    return (long long)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

/* Visuell klocka: 1 = aktiv, 0 = ingen, 2 = just avslutad (rita om). */
int
lt_bell_tick(long long *until, long long now)
{
    if (until == NULL || *until <= 0)
        return 0;
    if (now < *until)
        return 1;
    *until = 0;
    return 2;
}

/* Citerar en sträng som GVariant-text för gdbus. Enkla citattecken och
 * omvänt snedstreck escapas; styrtecken tas bort. */
static void
gv_quote(const char *s, char *out, size_t outsz)
{
    size_t o = 0;
    if (outsz < 3) {
        if (outsz > 0)
            out[0] = '\0';
        return;
    }
    out[o++] = '\'';
    for (const unsigned char *p = (const unsigned char *)s;
         p != NULL && *p != '\0' && o + 8 < outsz; p++) {
        if (*p == '\'' || *p == '\\') {
            out[o++] = '\\';
            out[o++] = (char)*p;
        } else if (*p == '\n') {
            out[o++] = '\\';
            out[o++] = 'n';
        } else if (*p == '\r') {
            out[o++] = '\\';
            out[o++] = 'r';
        } else if (*p == '\t') {
            out[o++] = '\\';
            out[o++] = 't';
        } else if (*p >= 0x20 && *p != 0x7F) {
            out[o++] = (char)*p;
        }
    }
    out[o++] = '\'';
    out[o] = '\0';
}

/* Skickar en skrivbordsavisering utan att blockera. Saknas verktyget
 * (notify-send eller gdbus) avslutas barnet tyst och resten fortsätter.
 * gdbus skickar Notify med en tom a{sv}-tabell, som metoden kräver. */
void
lt_notify(const char *title, const char *body)
{
    /* Högst fem notiser i följd och sedan en varannan sekund: varje notis
     * startar en process, och program kan begära hur många som helst. */
    static long long tokens = 5, filled;
    long long now = lt_now_ms();
    if (now - filled >= 2000) {
        long long add = (now - filled) / 2000;
        tokens = tokens + add > 5 ? 5 : tokens + add;
        filled = now;
    }
    if (tokens < 1)
        return;
    tokens--;
    if (title == NULL)
        title = "LightTerm";
    if (body == NULL)
        body = "";
    pid_t p = fork();
    if (p != 0)
        return;
    pid_t g = fork();
    if (g != 0)
        _exit(0);
    setsid();
    int fd = open("/dev/null", O_RDWR);
    if (fd >= 0) {
        dup2(fd, 0);
        dup2(fd, 1);
        dup2(fd, 2);
        if (fd > 2)
            close(fd);
    }
    execlp("notify-send", "notify-send", "-a", "LightTerm", "--", title, body, (char *)NULL);
    char qtitle[1024], qbody[1024];
    gv_quote(title, qtitle, sizeof(qtitle));
    gv_quote(body, qbody, sizeof(qbody));
    execlp("gdbus", "gdbus", "call", "--session",
           "--dest", "org.freedesktop.Notifications",
           "--object-path", "/org/freedesktop/Notifications",
           "--method", "org.freedesktop.Notifications.Notify", "--",
           "'LightTerm'", "uint32 0", "''", qtitle, qbody,
           "@as []", "@a{sv} {}", "int32 -1", (char *)NULL);
    _exit(127);
}

#define LT_KITTY_RAW_MAX (24u * 1024u * 1024u)

void
lt_kitty_reset(Term *t)
{
    free(t->kit_raw);
    t->kit_raw = NULL;
    t->kit_len = t->kit_cap = 0;
    t->kit_more = 0;
    t->kit_fmt = 0;
    t->kit_w = t->kit_h = 0;
}

static int
kitty_control_int(const char *s, size_t len, char key, int def, int *found)
{
    int v = def;
    if (found != NULL)
        *found = 0;
    for (size_t i = 0; i < len;) {
        size_t j = i;
        while (j < len && s[j] != ',')
            j++;
        const char *item = s + i;
        size_t ilen = j - i;
        const char *eq = memchr(item, '=', ilen);
        if (eq != NULL && eq - item == 1 && item[0] == key) {
            const char *p = eq + 1;
            const char *end = item + ilen;
            int value = 0;
            while (p < end && *p >= '0' && *p <= '9') {
                int digit = *p++ - '0';
                if (value > (INT_MAX - digit) / 10)
                    return def;
                value = value * 10 + digit;
            }
            if (p == end && p > eq + 1) {
                v = value;
                if (found != NULL)
                    *found = 1;
            }
        }
        i = j + 1;
    }
    return v;
}

static void
kitty_handle(Term *t, long line, int col, const char *data, size_t len)
{
    if (data == NULL || len <= 1 || data[0] != 'G') {
        lt_kitty_reset(t);
        return;
    }
    const char *s = data + 1;
    size_t slen = len - 1;
    const char *semi = memchr(s, ';', slen);
    size_t clen = semi != NULL ? (size_t)(semi - s) : slen;
    const char *b64 = semi != NULL ? semi + 1 : s + slen;
    size_t b64len = semi != NULL ? slen - clen - 1 : 0;
    char action = 'T';
    if (clen > 2 && s[0] == 'a' && s[1] == '=')
        action = s[2];
    if (action == 'p' || action == 'd' || action == 'f' || action == 'a')
        return;
    int has_fmt = 0, has_w = 0, has_h = 0;
    int fmt = kitty_control_int(s, clen, 'f', 32, &has_fmt);
    int sw = kitty_control_int(s, clen, 's', 0, &has_w);
    int sh = kitty_control_int(s, clen, 'v', 0, &has_h);
    int more = kitty_control_int(s, clen, 'm', 0, NULL);
    if (!t->kit_more) {
        t->kit_fmt = fmt;
        t->kit_w = sw;
        t->kit_h = sh;
    } else {
        if (has_fmt && fmt != 0)
            t->kit_fmt = fmt;
        if (has_w && sw > 0)
            t->kit_w = sw;
        if (has_h && sh > 0)
            t->kit_h = sh;
    }
    int dlen = 0;
    unsigned char *dec = lt_b64_decode(b64, b64len, &dlen);
    if (dec == NULL) {
        lt_kitty_reset(t);
        return;
    }
    if (dlen > 0) {
        if ((size_t)t->kit_len + (size_t)dlen > LT_KITTY_RAW_MAX) {
            free(dec);
            lt_kitty_reset(t);
            return;
        }
        if ((size_t)t->kit_len + (size_t)dlen > t->kit_cap) {
            size_t nc = t->kit_cap == 0 ? 4096 : t->kit_cap;
            while (nc < (size_t)t->kit_len + (size_t)dlen)
                nc *= 2;
            if (nc > LT_KITTY_RAW_MAX)
                nc = LT_KITTY_RAW_MAX;
            unsigned char *nr = realloc(t->kit_raw, nc);
            if (nr == NULL) {
                free(dec);
                lt_kitty_reset(t);
                return;
            }
            t->kit_raw = nr;
            t->kit_cap = nc;
        }
        memcpy(t->kit_raw + t->kit_len, dec, (size_t)dlen);
        t->kit_len += (size_t)dlen;
    }
    free(dec);
    if (more == 1) {
        t->kit_more = 1;
        return;
    }
    if (t->kit_raw == NULL || t->kit_len == 0) {
        lt_kitty_reset(t);
        return;
    }
    int w = 0, h = 0;
    unsigned char *rgba = NULL;
    int ok = 0;
    if (t->kit_fmt == 100)
        ok = lt_image_decode_png(t->kit_raw, t->kit_len, &w, &h, &rgba,
                                 LT_IMAGE_MAX_ONE);
    else
        ok = lt_image_decode_kitty_raw(t->kit_fmt, t->kit_w, t->kit_h, t->kit_raw,
                                       t->kit_len, &w, &h, &rgba, LT_IMAGE_MAX_ONE);
    if (ok)
        image_add(t, line, col, w, h, rgba);
    else
        free(rgba);
    lt_kitty_reset(t);
}

void
lt_term_graphic(Term *t, int kitty, long line, int col, const char *data, size_t len)
{
    if (kitty) {
        kitty_handle(t, line, col, data, len);
        return;
    }
    int w = 0, h = 0;
    unsigned char *rgba = NULL;
    if (lt_image_decode_sixel(data, len, &w, &h, &rgba, LT_IMAGE_MAX_ONE))
        image_add(t, line, col, w, h, rgba);
    else
        free(rgba);
}

/* ------------------------------------------------------------------------- */
/* PTY                                                                       */
/* ------------------------------------------------------------------------- */

int
term_spawn(Term *t, char *const argv[], const char *cwd, const char *term_name)
{
    if (term_name != NULL && term_name[0] != '\0')
        snprintf(t->term_name, sizeof(t->term_name), "%.63s", term_name);
    int master = posix_openpt(O_RDWR | O_NOCTTY);
    if (master < 0)
        return -1;
    if (grantpt(master) != 0 || unlockpt(master) != 0) {
        close(master);
        return -1;
    }
    char *slave_name = ptsname(master);
    if (slave_name == NULL) {
        close(master);
        return -1;
    }
    struct winsize ws;
    memset(&ws, 0, sizeof(ws));
    ws.ws_row = (unsigned short)t->rows;
    ws.ws_col = (unsigned short)t->cols;
    ioctl(master, TIOCSWINSZ, &ws);

    pid_t pid = fork();
    if (pid < 0) {
        close(master);
        return -1;
    }
    if (pid == 0) {
        setsid();
        int slave = open(slave_name, O_RDWR);
        if (slave < 0)
            _exit(127);
        ioctl(slave, TIOCSCTTY, 0);
        dup2(slave, 0);
        dup2(slave, 1);
        dup2(slave, 2);
        if (slave > 2)
            close(slave);
        close(master);
        signal(SIGCHLD, SIG_DFL);
        signal(SIGPIPE, SIG_DFL);
        signal(SIGINT, SIG_DFL);
        signal(SIGTERM, SIG_DFL);
        signal(SIGHUP, SIG_DFL);
        if (cwd != NULL && cwd[0] != '\0')
            (void)!chdir(cwd);
        setenv("TERM", term_name != NULL ? term_name : "xterm-256color", 1);
        setenv("COLORTERM", "truecolor", 1);
        setenv("TERM_PROGRAM", LIGHTTERM_NAME, 1);
        setenv("TERM_PROGRAM_VERSION", LIGHTTERM_VERSION, 1);
        setenv("LIGHTTERM", "1", 1);
        execvp(argv[0], argv);
        fprintf(stderr, "%s: Kunde inte starta %s: %s\n", LIGHTTERM_NAME, argv[0],
                strerror(errno));
        _exit(127);
    }
    int flags = fcntl(master, F_GETFL, 0);
    if (flags >= 0)
        fcntl(master, F_SETFL, flags | O_NONBLOCK);
    fcntl(master, F_SETFD, FD_CLOEXEC);
    t->fd = master;
    t->pid = pid;
    return 0;
}

/* Delar upp en fillänk med :rad eller :rad:kolumn. Returnerar 1 om länken är
 * en befintlig fil med radnummer. */
int
lt_link_edit_target(const char *uri, char *path, size_t psz, int *line, int *col)
{
    if (line != NULL)
        *line = 0;
    if (col != NULL)
        *col = 0;
    if (uri == NULL || uri[0] == '\0' || path == NULL || psz == 0)
        return 0;
    const char *p = uri;
    if (strncmp(p, "file://", 7) == 0)
        p += 7;
    else if (strstr(p, "://") != NULL)
        return 0;
    size_t n = strlen(p);
    if (n == 0 || n >= 1000)
        return 0;
    char tmp[1024];
    memcpy(tmp, p, n + 1);
    char *colon = strrchr(tmp, ':');
    if (colon == NULL || colon[1] == '\0')
        return 0;
    for (const char *q = colon + 1; *q != '\0'; q++) {
        if (*q < '0' || *q > '9')
            return 0;
    }
    long v = strtol(colon + 1, NULL, 10);
    if (v <= 0 || v > 999999999L)
        return 0;
    *colon = '\0';
    int ln = (int)v;
    int cl = 0;
    char *colon2 = strrchr(tmp, ':');
    if (colon2 != NULL && colon2[1] != '\0') {
        int digits = 1;
        for (const char *q = colon2 + 1; *q != '\0'; q++) {
            if (*q < '0' || *q > '9') {
                digits = 0;
                break;
            }
        }
        if (digits) {
            long cv = strtol(colon2 + 1, NULL, 10);
            if (cv > 0 && cv <= 999999999L) {
                /* radnumret står före kolumnen */
                ln = (int)cv;
                cl = (int)v;
                *colon2 = '\0';
            }
        }
    }
    if (tmp[0] == '\0' || access(tmp, F_OK) != 0)
        return 0;
    /* Ett namn som +!kommando eller -x får inte bli ett editorargument. */
    if (snprintf(path, psz, "%s%s", tmp[0] == '/' ? "" : "./", tmp) >= (int)psz)
        return 0;
    if (line != NULL)
        *line = ln;
    if (col != NULL)
        *col = cl;
    return 1;
}

/* Väljer redigerare: $VISUAL, $EDITOR och sedan inställningen editor=. */
const char *
lt_editor_choice(const char *setting)
{
    const char *e = getenv("VISUAL");
    if (e != NULL && e[0] != '\0')
        return e;
    e = getenv("EDITOR");
    if (e != NULL && e[0] != '\0')
        return e;
    if (setting != NULL && setting[0] != '\0')
        return setting;
    return NULL;
}

/* Bygger argv för redigeraren utan skal: redigerare [+rad] [+kolumn] fil. */
int
lt_editor_args(char *editor, const char *path, int line, int col, char *plus1, size_t p1sz,
               char *plus2, size_t p2sz, char **argv, int max)
{
    if (editor == NULL || path == NULL || argv == NULL || max < 5)
        return -1;
    int argc = 0;
    char *p = editor;
    while (*p != '\0' && argc < max - 4) {
        while (*p == ' ' || *p == '\t')
            p++;
        if (*p == '\0')
            break;
        char *s = p;
        while (*p != '\0' && *p != ' ' && *p != '\t')
            p++;
        if (*p != '\0')
            *p++ = '\0';
        argv[argc++] = s;
    }
    if (argc == 0)
        return -1;
    if (line > 0) {
        snprintf(plus1, p1sz, "+%d", line);
        argv[argc++] = plus1;
        if (col > 0) {
            snprintf(plus2, p2sz, "+%d", col);
            argv[argc++] = plus2;
        }
    }
    argv[argc++] = (char *)path;
    argv[argc] = NULL;
    return argc;
}

/* Flikradens layout: krymper flikar till 46 px och rullar sedan fönstret så
 * att den aktiva fliken alltid syns. Returnerar antalet synliga flikar. */
int
lt_tab_layout(const int *want, int n, int avail, int active, int *first, int *widths)
{
    if (widths == NULL || n <= 0)
        return 0;
    if (n > 32)
        n = 32;
    if (avail < 60)
        avail = 60;
    int total = 0;
    for (int i = 0; i < n; i++) {
        int wi = want != NULL ? want[i] : 76;
        if (wi < 76)
            wi = 76;
        if (wi > 180)
            wi = 180;
        widths[i] = wi;
        total += wi + 2;
    }
    while (total > avail) {
        int widest = 0, idx = -1;
        for (int i = 0; i < n; i++) {
            if (widths[i] > widest) {
                widest = widths[i];
                idx = i;
            }
        }
        if (idx < 0 || widest <= 46)
            break;
        int d = 4;
        if (total - avail < d)
            d = total - avail;
        widths[idx] -= d;
        total -= d;
    }
    if (total <= avail) {
        if (first != NULL)
            *first = 0;
        return n;
    }
    for (int i = 0; i < n; i++)
        widths[i] = 46;
    int cnt = avail / 48;
    if (cnt < 1)
        cnt = 1;
    if (cnt > n)
        cnt = n;
    int f = first != NULL ? *first : 0;
    if (f > n - cnt)
        f = n - cnt;
    if (f < 0)
        f = 0;
    if (active >= 0 && active < n) {
        if (active < f)
            f = active;
        else if (active >= f + cnt)
            f = active - cnt + 1;
    }
    if (f > n - cnt)
        f = n - cnt;
    if (f < 0)
        f = 0;
    if (first != NULL)
        *first = f;
    return cnt;
}

/* Sant om ett barnprogram körs i förgrunden (skalet står inte vid prompten). */
int
lt_term_busy(Term *t)
{
    if (t == NULL || t->exited || t->fd < 0)
        return 0;
    pid_t fg = tcgetpgrp(t->fd);
    return fg > 0 && fg != t->pid;
}

/* Som lt_term_busy, men använder OSC 133-markeringar när skalet skickar dem. */
int
lt_term_working(Term *t)
{
    if (t == NULL || t->exited || t->fd < 0)
        return 0;
    if (t->prompt_state == 2)
        return 1;
    if (t->prompt_state == 1)
        return 0;
    return lt_term_busy(t);
}

/* Enkel procentkodning för fliknamn i sessionsfilen. */
void
lt_pct_encode(const char *s, char *out, size_t outsz)
{
    static const char hex[] = "0123456789ABCDEF";
    size_t o = 0;
    if (outsz == 0)
        return;
    for (; s != NULL && *s != '\0'; s++) {
        unsigned char c = (unsigned char)*s;
        int keep = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
                   (c >= '0' && c <= '9') || c == '_' || c == '-' || c == '.';
        if (keep) {
            if (o + 1 < outsz)
                out[o++] = (char)c;
        } else if (o + 3 < outsz) {
            out[o++] = '%';
            out[o++] = hex[c >> 4];
            out[o++] = hex[c & 15];
        }
    }
    out[o < outsz ? o : outsz - 1] = '\0';
}

void
lt_pct_decode(const char *s, char *out, size_t outsz)
{
    size_t o = 0;
    if (outsz == 0)
        return;
    for (; s != NULL && *s != '\0'; s++) {
        unsigned char c = (unsigned char)*s;
        if (c == '%' && s[1] != '\0' && s[2] != '\0') {
            int h1 = -1, h2 = -1;
            char a = s[1], b = s[2];
            if (a >= '0' && a <= '9') h1 = a - '0';
            else if (a >= 'A' && a <= 'F') h1 = a - 'A' + 10;
            else if (a >= 'a' && a <= 'f') h1 = a - 'a' + 10;
            if (b >= '0' && b <= '9') h2 = b - '0';
            else if (b >= 'A' && b <= 'F') h2 = b - 'A' + 10;
            else if (b >= 'a' && b <= 'f') h2 = b - 'a' + 10;
            if (h1 >= 0 && h2 >= 0) {
                c = (unsigned char)((h1 << 4) | h2);
                s += 2;
            }
        }
        if (o + 1 < outsz)
            out[o++] = (char)c;
    }
    out[o < outsz ? o : outsz - 1] = '\0';
}
