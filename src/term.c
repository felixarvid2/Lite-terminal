/* LightTerm – terminalkärna: VT-tolk, skärmbuffert, scrollback, markering,
 * tangentbords- och muskodning samt PTY. Ingen grafik och inga extra
 * bibliotek; allt bygger på standardbiblioteket och POSIX.
 * SPDX-License-Identifier: MIT
 */
#include "lightterm.h"

#include <X11/keysym.h>
#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <termios.h>
#include <unistd.h>
#include <zlib.h>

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
/* Cellrader och ringbuffertar                                               */
/* ------------------------------------------------------------------------- */

static Cell
blank_cell(const Term *t)
{
    Cell c;
    c.ch = 0;
    c.fg = t->fg;
    c.bg = t->bg;
    c.flags = 0;
    c.link = 0;
    c.ulstyle = 0;
    c.ulcolor = 0;
    return c;
}

static Cell
default_cell(void)
{
    Cell c;
    c.ch = 0;
    c.fg = COLOR_DEF_FG;
    c.bg = COLOR_DEF_BG;
    c.flags = 0;
    c.link = 0;
    c.ulstyle = 0;
    c.ulcolor = 0;
    return c;
}

/* Varje rad har ett litet huvud före cellerna. Historikrader kan vara
 * trimmade (bara celler fram till sista synliga tecknet) eller komprimerade
 * med zlib; skärmrader är alltid hela och okomprimerade. */
typedef struct Slab {
    struct Slab *next;
    int live;     /* rader i blocket som lever */
    size_t used;  /* byte upptagna */
} Slab;

#define SLAB_SIZE (64 * 1024)
static Slab *slabs;
static Slab *slab_cur;

/* Korta (trimmade eller komprimerade) historikrader läggs i block som helt
 * lämnas tillbaka till systemet när alla rader i dem är borta. Då blir
 * minnet som de gamla hela raderna tog verkligen ledigt igen, i stället för
 * att bli kvar som hål i malloc-högen. */
static void *
slab_alloc(size_t need)
{
    void *p;

    need = (need + 7) & ~(size_t)7;
    if (slab_cur == NULL || slab_cur->used + need > SLAB_SIZE) {
        Slab *s = mmap(NULL, SLAB_SIZE, PROT_READ | PROT_WRITE,
                       MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
        if (s == MAP_FAILED)
            abort();
        s->next = slabs;
        s->live = 0;
        s->used = (sizeof(Slab) + 7) & ~(size_t)7;
        slabs = s;
        slab_cur = s;
    }
    p = (char *)slab_cur + slab_cur->used;
    slab_cur->used += need;
    slab_cur->live++;
    return p;
}

static void
slab_release(Slab *s)
{
    Slab **pp;
    for (pp = &slabs; *pp != NULL; pp = &(*pp)->next) {
        if (*pp == s) {
            *pp = s->next;
            break;
        }
    }
    if (slab_cur == s)
        slab_cur = NULL;
    munmap(s, SLAB_SIZE);
}

/* Radflaggor: skalintegrationens markeringar och mjuk radbrytning sparas
 * på raden. */
enum {
    ROW_MARK_PROMPT = 1,   /* OSC 133;A: kommandopromptens första rad */
    ROW_MARK_CMD = 2,      /* OSC 133;C: kommandots utdata börjar */
    ROW_MARK_CMD_END = 4,  /* OSC 133;D: kommandot är klart */
    ROW_WRAP = 8,          /* raden fortsätter på nästa rad (mjuk brytning) */
};

typedef struct {
    int len;   /* antal celler i raden (payload) */
    int clen;  /* > 0: payload är zlib-komprimerad, annars len Cell */
    Slab *slab; /* NULL: mallocerad hel rad */
    uint8_t flags; /* ROW_MARK_* och ROW_WRAP */
    uint16_t w;    /* kolumnantal när raden bröts mjukt */
} RowHdr;

#define ROWHDR(l) (((RowHdr *)(l)) - 1)

static Cell *
row_alloc_raw(int len)
{
    RowHdr *h = malloc(sizeof(RowHdr) + sizeof(Cell) * (size_t)len);
    Cell *l;
    if (h == NULL)
        abort();
    h->len = len;
    h->clen = 0;
    h->slab = NULL;
    h->flags = 0;
    h->w = 0;
    l = (Cell *)(h + 1);
    return l;
}

/* Liten rad i ett slabblock (payload=bytes). */
static Cell *
row_alloc_small(int len, int clen, size_t payload)
{
    RowHdr *h = slab_alloc(sizeof(RowHdr) + payload);
    h->len = len;
    h->clen = clen;
    h->slab = slab_cur;
    h->flags = 0;
    h->w = 0;
    return (Cell *)(h + 1);
}

static void
row_free(Cell *l)
{
    RowHdr *h;
    if (l == NULL)
        return;
    h = ROWHDR(l);
    if (h->slab != NULL) {
        if (--h->slab->live == 0)
            slab_release(h->slab);
    } else {
        free(h);
    }
}

static Cell *
line_alloc(int cols, Cell fill)
{
    Cell *l = row_alloc_raw(cols);
    for (int i = 0; i < cols; i++)
        l[i] = fill;
    return l;
}

/* Antal celler som behövs för raden: slutliga standard-blankceller tas bort. */
static int
row_used(const Cell *l, int cols)
{
    int x = cols;
    while (x > 0) {
        const Cell *c = &l[x - 1];
        if (c->flags != 0 || c->fg != COLOR_DEF_FG || c->bg != COLOR_DEF_BG)
            break;
        if (c->ch != 0 && c->ch != ' ')
            break;
        x--;
    }
    return x;
}

/* Trimmar en okomprimerad rad till len celler. */
static Cell *
row_trim(Cell *l, int len)
{
    RowHdr *h = ROWHDR(l);
    if (h->clen != 0 || h->len <= len)
        return l;
    uint8_t flags = h->flags;
    uint16_t width = h->w;
    Cell *nl = row_alloc_small(len, 0, sizeof(Cell) * (size_t)len);
    ROWHDR(nl)->flags = flags;
    ROWHDR(nl)->w = width;
    memcpy(nl, l, sizeof(Cell) * (size_t)len);
    free(h);
    return nl;
}

/* Gör en hel rad av en trimmad eller komprimerad rad i dst och returnerar
 * antingen l (om den redan är hel) eller dst. */
static Cell *
row_expand(Cell *l, Cell *dst, int cols)
{
    RowHdr *h = ROWHDR(l);
    if (h->clen == 0 && h->len >= cols)
        return l;
    if (h->clen > 0) {
        uLongf dl = (uLongf)h->len * sizeof(Cell);
        if (uncompress((Bytef *)dst, &dl, (const Bytef *)(h + 1), (uLong)h->clen) != Z_OK ||
            dl != (uLongf)h->len * sizeof(Cell)) {
            for (int x = 0; x < cols; x++)
                dst[x] = default_cell();
            return dst;
        }
        for (int x = h->len; x < cols; x++)
            dst[x] = default_cell();
    } else {
        memcpy(dst, l, sizeof(Cell) * (size_t)h->len);
        for (int x = h->len; x < cols; x++)
            dst[x] = default_cell();
    }
    return dst;
}

/* Gör en hel (mallocerad) rad av en trimmad eller komprimerad rad. */
static Cell *
row_make_full(Cell *l, int cols)
{
    RowHdr *h = ROWHDR(l);
    Cell *nl;
    if (h->clen == 0 && h->len >= cols)
        return l;
    uint8_t flags = h->flags;
    uint16_t width = h->w;
    nl = line_alloc(cols, default_cell());
    row_expand(l, nl, cols);
    ROWHDR(nl)->flags = flags;
    ROWHDR(nl)->w = width;
    row_free(l);
    return nl;
}

/* Komprimerar en historikrad om det lönar sig; returnerar den nya raden
 * eller NULL om raden lämnades som den var. */
static Cell *
row_compress(Cell *l)
{
    RowHdr *h = ROWHDR(l);
    uLong src, dst;
    unsigned char *tmp;

    if (h->clen != 0 || h->len < 16)
        return NULL;
    src = (uLong)h->len * sizeof(Cell);
    dst = compressBound(src);
    tmp = malloc((size_t)dst);
    if (tmp == NULL)
        return NULL;
    if (compress2(tmp, &dst, (const Bytef *)l, src, 1) != Z_OK || dst + 16 >= src) {
        free(tmp);
        return NULL;
    }
    Cell *nl = row_alloc_small(h->len, (int)dst, (size_t)dst);
    ROWHDR(nl)->flags = h->flags;
    ROWHDR(nl)->w = h->w;
    memcpy(nl, tmp, (size_t)dst);
    free(tmp);
    row_free(l);
    return nl;
}

/* Tillfällig hel rad för läsning av trimmade/komprimerade rader. */
static Cell *
term_scratch(Term *t)
{
    if (t->scratch_cols < t->cols || t->scratch == NULL) {
        Cell *n = realloc(t->scratch, sizeof(Cell) * (size_t)t->cols);
        if (n == NULL)
            abort();
        t->scratch = n;
        t->scratch_cols = t->cols;
    }
    return t->scratch;
}

static void
line_fill(Cell *l, int cols, Cell fill)
{
    for (int i = 0; i < cols; i++)
        l[i] = fill;
}

static Cell **
lptr(Buf *b, int logical)
{
    return &b->ring[(b->start + logical) % b->cap];
}

static void
buf_init(Buf *b, int cols, int rows, int cap, Cell fill)
{
    if (cap < rows)
        cap = rows;
    if (cap < 1)
        cap = 1;
    b->cols = cols;
    b->rows = rows;
    b->cap = cap;
    b->start = 0;
    b->count = rows;
    b->ring = calloc((size_t)cap, sizeof(Cell *));
    if (b->ring == NULL)
        abort();
    for (int i = 0; i < rows; i++)
        b->ring[i] = line_alloc(cols, fill);
}

static void
buf_free(Buf *b)
{
    if (b->ring == NULL)
        return;
    for (int i = 0; i < b->cap; i++) {
        if (b->ring[i] != NULL)
            row_free(b->ring[i]);
    }
    free(b->ring);
    b->ring = NULL;
    b->cap = b->count = b->start = 0;
}

/* ------------------------------------------------------------------------- */
/* Färger                                                                    */
/* ------------------------------------------------------------------------- */

void
term_set_theme(Term *t, const Theme *th)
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

static uint8_t
color_add(Term *t, uint32_t rgb)
{
    for (int i = COLOR_CUSTOM; i < t->ncolors; i++) {
        if (t->colors[i] == rgb)
            return (uint8_t)i;
    }
    if (t->ncolors < COLOR_TABLE) {
        t->colors[t->ncolors] = rgb;
        return (uint8_t)t->ncolors++;
    }
    /* Tabellen är full: använd närmaste palettfärg. */
    int best = 0;
    long bestd = LONG_MAX;
    int r = (int)((rgb >> 16) & 0xFF), g = (int)((rgb >> 8) & 0xFF), b = (int)(rgb & 0xFF);
    for (int i = 0; i < 16; i++) {
        int pr = (int)((t->colors[i] >> 16) & 0xFF);
        int pg = (int)((t->colors[i] >> 8) & 0xFF);
        int pb = (int)(t->colors[i] & 0xFF);
        long d = (long)(r - pr) * (r - pr) + (long)(g - pg) * (g - pg) + (long)(b - pb) * (b - pb);
        if (d < bestd) {
            bestd = d;
            best = i;
        }
    }
    return (uint8_t)best;
}

static uint32_t
color_256(const Term *t, int idx)
{
    if (idx < 0)
        idx = 0;
    if (idx > 255)
        idx = 255;
    if (idx < 16)
        return t->colors[idx];
    static const uint8_t lv[6] = {0, 95, 135, 175, 215, 255};
    if (idx < 232) {
        int n = idx - 16;
        return ((uint32_t)lv[n / 36] << 16) | ((uint32_t)lv[(n / 6) % 6] << 8) |
               (uint32_t)lv[n % 6];
    }
    int g = 8 + 10 * (idx - 232);
    return ((uint32_t)g << 16) | ((uint32_t)g << 8) | (uint32_t)g;
}

/* ------------------------------------------------------------------------- */
/* Livscykel                                                                 */
/* ------------------------------------------------------------------------- */

void
term_init(Term *t, int cols, int rows, int scrollback)
{
    memset(t, 0, sizeof(*t));
    if (cols < 1)
        cols = 1;
    if (rows < 1)
        rows = 1;
    if (scrollback < 0)
        scrollback = 0;
    t->cols = cols;
    t->rows = rows;
    t->scrollback = scrollback;
    t->fd = -1;
    t->hl_line = -1;
    t->compact_cursor = 0;
    t->osc_cap = 8192;
    t->osc = malloc((size_t)t->osc_cap);
    if (t->osc != NULL)
        t->osc[0] = '\0';
    else
        t->osc_cap = 0;
    t->osc52_max = 65536;
    {
        const Theme *dth = theme_get("dark");
        for (int i = 0; i < 16; i++)
            t->default_colors[i] = color_parse_hex(dth->palette[i], 0xCCCCCC);
    }
    snprintf(t->term_name, sizeof(t->term_name), "xterm-256color");
    t->next_image_id = 1;
    t->top = 0;
    t->bottom = rows - 1;
    t->fg = COLOR_DEF_FG;
    t->bg = COLOR_DEF_BG;
    t->flags = 0;
    t->ulstyle = 0;
    t->ulcolor = 0;
    t->autowrap = 1;
    t->cursor_visible = 1;
    t->ncolors = 0;
    term_set_theme(t, theme_get(NULL));
    Cell d = default_cell();
    /* Huvudringens platser växer fram när historiken fylls. */
    buf_init(&t->main_buf, cols, rows, rows, d);
    buf_init(&t->alt_buf, cols, rows, rows, d);
    t->buf = &t->main_buf;
}

static void
term_clear_hyperlinks(Term *t)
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

static void
image_drop_tail(Term *t)
{
    TermImage **pp = &t->images;
    while (*pp != NULL && (*pp)->next != NULL)
        pp = &(*pp)->next;
    TermImage *im = *pp;
    if (im == NULL)
        return;
    *pp = NULL;
    t->image_bytes -= im->bytes;
    free(im->rgba);
    free(im);
}

static void
image_shift(Term *t, long delta)
{
    TermImage **pp = &t->images;
    while (*pp != NULL) {
        TermImage *im = *pp;
        im->line += delta;
        if (im->line < 0) {
            *pp = im->next;
            t->image_bytes -= im->bytes;
            free(im->rgba);
            free(im);
        } else {
            pp = &im->next;
        }
    }
}

#define LT_IMAGE_MAX_ONE (16u * 1024u * 1024u)
#define LT_IMAGE_MAX_TOTAL (64u * 1024u * 1024u)

static void
image_add(Term *t, int w, int h, unsigned char *rgba)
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
    im->col = t->cx;
    im->line = (long)t->main_buf.count - t->rows + t->cy;
    if (im->line < 0)
        im->line = 0;
    im->next = t->images;
    t->images = im;
    t->image_bytes += bytes;
    while (t->image_bytes > LT_IMAGE_MAX_TOTAL && t->images != NULL)
        image_drop_tail(t);
    t->dirty = 1;
}

void
term_free(Term *t)
{
    term_close_pty(t);
    term_image_clear(t);
    free(t->str);
    t->str = NULL;
    t->str_len = t->str_cap = 0;
    free(t->kit_raw);
    t->kit_raw = NULL;
    t->kit_len = t->kit_cap = 0;
    buf_free(&t->main_buf);
    buf_free(&t->alt_buf);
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
    term_clear_hyperlinks(t);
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

void
term_reset(Term *t)
{
    int rows = t->rows;
    int cols = t->cols;
    term_image_clear(t);
    free(t->kit_raw);
    t->kit_raw = NULL;
    t->kit_len = t->kit_cap = 0;
    t->kit_more = 0;
    t->str_len = 0;
    t->str_kind = 0;
    t->str_drop = 0;
    buf_free(&t->main_buf);
    buf_free(&t->alt_buf);
    Cell d = default_cell();
    buf_init(&t->main_buf, cols, rows, t->scrollback + rows, d);
    buf_init(&t->alt_buf, cols, rows, rows, d);
    t->buf = &t->main_buf;
    t->in_alt = 0;
    t->cx = t->cy = 0;
    t->wrap_pending = 0;
    t->top = 0;
    t->bottom = rows - 1;
    t->fg = COLOR_DEF_FG;
    t->bg = COLOR_DEF_BG;
    t->flags = 0;
    t->ulstyle = 0;
    t->ulcolor = 0;
    t->autowrap = 1;
    t->origin = 0;
    t->insert_mode = 0;
    t->lnm = 0;
    t->cursor_visible = 1;
    t->app_cursor = 0;
    t->app_keypad = 0;
    t->mouse_mode = 0;
    t->mouse_sgr = 0;
    t->bracketed_paste = 0;
    t->s_valid = 0;
    t->pstate = 0;
    t->view_off = 0;
    t->sel_active = 0;
    t->hl_line = -1;
    t->dirty = 1;
    term_clear_hyperlinks(t);
    t->osc_cwd[0] = '\0';
    t->progress = 0;
    t->progress_state = 0;
    t->prompt_state = 0;
    t->last_exit = 0;
    t->cmd_done_pending = 0;
    t->compact_cursor = 0;
    t->focus_report = 0;
    t->sync_output = 0;
    t->sync_since = 0;
    t->g0_gfx = 0;
    t->g1_gfx = 0;
    t->gl = 0;
    t->last_cp = 0;
    t->cursor_style = 0;
    free(t->clip_req);
    t->clip_req = NULL;
    t->clip_req_len = 0;
    t->clip_req_sel = 0;
}

/* ------------------------------------------------------------------------- */
/* Utdata till skalet                                                        */
/* ------------------------------------------------------------------------- */

void
term_queue(Term *t, const char *data, size_t len)
{
    if (len == 0)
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

/* ------------------------------------------------------------------------- */
/* Rad- och markörhjälp                                                      */
/* ------------------------------------------------------------------------- */

/* En logisk rad i den aktiva bufferten. Trimmade och komprimerade rader
 * expanderas till t->scratch (giltig till nästa term_line-anrop). */
Cell *
term_line(Term *t, long logical)
{
    Buf *b = t->buf;
    if (logical < 0 || logical >= b->count)
        return NULL;
    Cell *l = *lptr(b, (int)logical);
    RowHdr *h = ROWHDR(l);
    if (h->clen == 0 && h->len >= t->cols)
        return l;
    return row_expand(l, term_scratch(t), t->cols);
}

/* Komprimerar upp till max_rows historikrader från compact_cursor.
 * Returnerar antalet rader som faktiskt komprimerades. */
int
term_compact(Term *t, int max_rows)
{
    Buf *b = &t->main_buf;
    int hist = b->count - b->rows;
    int done = 0;

    if (b->ring == NULL || hist <= 0) {
        t->compact_cursor = -1;
        return 0;
    }
    if (t->compact_cursor < 0 || t->compact_cursor >= hist)
        t->compact_cursor = 0;
    for (int n = 0; n < max_rows && t->compact_cursor < hist; n++) {
        int i = t->compact_cursor++;
        int slot = (b->start + i) % b->cap;
        Cell *nl = row_compress(b->ring[slot]);
        if (nl != NULL) {
            b->ring[slot] = nl;
            done++;
        }
    }
    if (t->compact_cursor >= hist)
        t->compact_cursor = -1;
    return done;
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

/* Skärmrad y (0 .. rows-1) i den aktiva bufferten. */
static Cell *
srow(Term *t, int y)
{
    return *lptr(t->buf, t->buf->count - t->rows + y);
}

static void
clamp_view(Term *t)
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
    clamp_view(t);
    t->dirty = 1;
}

void
term_scroll_to(Term *t, int view_off)
{
    t->view_off = view_off;
    clamp_view(t);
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
    clamp_view(t);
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
                    if (!pt->nlow[0] && pt->nlen == 0) {
                        /* tom sökning hanteras aldrig här */
                    }
                    int cs = (pt->nlow[0] == pt->needle[0]);
                    if (cs) {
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

/* Förskjuter markering och sökträff när äldsta raden släpps (delta = -1). */
static void
sel_shift(Term *t, long delta)
{
    if (t->hl_line >= 0) {
        t->hl_line += delta;
        if (t->hl_line < 0)
            t->hl_line = -1;
    }
    if (!t->sel_active)
        return;
    t->sel_line0 += delta;
    t->sel_line1 += delta;
    t->sel_aline += delta;
    long last = (t->sel_col1 == 0) ? t->sel_line1 - 1 : t->sel_line1;
    if (last < 0) {
        t->sel_active = 0;
        return;
    }
    if (t->sel_line0 < 0) {
        t->sel_line0 = 0;
        t->sel_col0 = 0;
    }
    if (t->sel_aline < 0)
        t->sel_aline = 0;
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

/* Rad i en given buffert (även huvudbufferten när alternativ skärm är aktiv). */
static Cell *
buf_line(Term *t, Buf *b, long logical)
{
    if (logical < 0 || logical >= b->count)
        return NULL;
    Cell *l = *lptr(b, (int)logical);
    RowHdr *h = ROWHDR(l);
    if (h->clen == 0 && h->len >= t->cols)
        return l;
    return row_expand(l, term_scratch(t), t->cols);
}

/* Sätter ihop raderna l0..l1 till text utan avslutande blanksteg och tomma rader. */
static int
lines_join(Term *t, Buf *b, long l0, long l1, char **out)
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
        Cell *l = buf_line(t, b, L);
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

/* Hoppar till föregående (dir < 0) eller nästa (dir > 0) kommandoprompt.
 * current_top är den översta synliga raden. Returnerar radnumret eller -1. */
long
term_prompt_jump(Term *t, long current_top, int dir)
{
    Buf *b = t->buf;
    if (b->ring == NULL)
        return -1;
    long target = -1;
    if (dir < 0) {
        for (long L = current_top - 1; L >= 0; L--) {
            Cell *l = *lptr(b, (int)L);
            if (ROWHDR(l)->flags & ROW_MARK_PROMPT) {
                target = L;
                break;
            }
        }
    } else {
        long start = current_top + 1;
        if (start < 0)
            start = 0;
        for (long L = start; L < b->count; L++) {
            Cell *l = *lptr(b, (int)L);
            if (ROWHDR(l)->flags & ROW_MARK_PROMPT) {
                target = L;
                break;
            }
        }
    }
    if (target < 0)
        return -1;
    int hist = b->count - t->rows;
    int want = (int)(hist - target);
    if (want < 0)
        want = 0;
    if (want > hist)
        want = hist;
    t->view_off = want;
    t->dirty = 1;
    return target;
}

/* Text från det senaste avslutade kommandots utdata (OSC 133 C..D). */
int
term_cmd_output(Term *t, char **out)
{
    *out = NULL;
    Buf *b = &t->main_buf;
    if (b->ring == NULL || b->count <= 0)
        return 0;
    long D = -1, C = -1;
    for (long L = b->count - 1; L >= 0; L--) {
        Cell *l = *lptr(b, (int)L);
        if (ROWHDR(l)->flags & ROW_MARK_CMD_END) {
            D = L;
            break;
        }
    }
    if (D < 0)
        return 0;
    for (long L = D; L >= 0; L--) {
        Cell *l = *lptr(b, (int)L);
        if (ROWHDR(l)->flags & ROW_MARK_CMD) {
            C = L;
            break;
        }
    }
    if (C < 0 || C > D)
        return 0;
    return lines_join(t, b, C, D, out);
}

/* ------------------------------------------------------------------------- */
/* Rullning                                                                  */
/* ------------------------------------------------------------------------- */

static int main_ring_set_cap(Term *t, int new_cap);
static void
scroll_full_up(Term *t)
{
    Buf *b = t->buf;
    Cell fill = blank_cell(t);
    int evicted = 0;
    if (b == &t->main_buf && b->count >= b->cap && t->scrollback > 0) {
        int maxcap = t->scrollback + t->rows;
        if (b->cap < maxcap) {
            int ncap = b->cap * 2;
            if (ncap > maxcap)
                ncap = maxcap;
            main_ring_set_cap(t, ncap);
        }
    }
    if (b->count < b->cap) {
        Cell *nl = line_alloc(t->cols, fill);
        b->ring[(b->start + b->count) % b->cap] = nl;
        b->count++;
        if (t->view_off > 0)
            t->view_off++;
    } else {
        if (b == &t->main_buf && !t->in_alt)
            image_shift(t, -1);
        Cell *old = b->ring[b->start];
        RowHdr *oh = ROWHDR(old);
        b->start = (b->start + 1) % b->cap;
        if (oh->clen != 0 || oh->len < t->cols) {
            /* historikraden som släpps var trimmad eller komprimerad */
            row_free(old);
            old = line_alloc(t->cols, fill);
        } else {
            line_fill(old, t->cols, fill);
            ROWHDR(old)->flags = 0;
        }
        b->ring[(b->start + b->count - 1) % b->cap] = old;
        evicted = 1;
        if (!t->in_alt)
            sel_shift(t, -1);
    }
    if (b == &t->main_buf && b->count > t->rows) {
        /* raden som nu blev historik: trimma den till det som syns */
        int slot = (b->start + b->count - t->rows - 1 + b->cap) % b->cap;
        Cell *l = b->ring[slot];
        int used = row_used(l, t->cols);
        b->ring[slot] = row_trim(l, used);
        if (evicted && t->compact_cursor > 0)
            t->compact_cursor--;
        if (t->compact_cursor < 0)
            t->compact_cursor = 0;
    }
}

/* Rullar raderna top..bottom uppåt utan att röra historiken. */
static void
region_up_raw(Term *t, int top, int bottom, int n)
{
    Buf *b = t->buf;
    int base = b->count - t->rows;
    Cell fill = blank_cell(t);
    int height = bottom - top + 1;
    if (n > height)
        n = height;
    for (int k = 0; k < n; k++) {
        Cell *p = *lptr(b, base + top);
        for (int y = top; y < bottom; y++)
            *lptr(b, base + y) = *lptr(b, base + y + 1);
        line_fill(p, t->cols, fill);
        ROWHDR(p)->flags = 0;
        *lptr(b, base + bottom) = p;
    }
}

static void
scroll_up_region(Term *t, int top, int bottom, int n)
{
    if (top == 0 && bottom == t->rows - 1) {
        for (int k = 0; k < n; k++)
            scroll_full_up(t);
    } else {
        region_up_raw(t, top, bottom, n);
    }
}

/* Rullar raderna top..bottom nedåt. */
static void
region_down_raw(Term *t, int top, int bottom, int n)
{
    Buf *b = t->buf;
    int base = b->count - t->rows;
    Cell fill = blank_cell(t);
    int height = bottom - top + 1;
    if (n > height)
        n = height;
    for (int k = 0; k < n; k++) {
        Cell *p = *lptr(b, base + bottom);
        for (int y = bottom; y > top; y--)
            *lptr(b, base + y) = *lptr(b, base + y - 1);
        line_fill(p, t->cols, fill);
        ROWHDR(p)->flags = 0;
        *lptr(b, base + top) = p;
    }
}

static void
do_lf(Term *t)
{
    t->wrap_pending = 0;
    if (t->cy == t->bottom)
        scroll_up_region(t, t->top, t->bottom, 1);
    else if (t->cy < t->rows - 1)
        t->cy++;
}

static void
do_ri(Term *t)
{
    t->wrap_pending = 0;
    if (t->cy == t->top)
        region_down_raw(t, t->top, t->bottom, 1);
    else if (t->cy > 0)
        t->cy--;
}

/* ------------------------------------------------------------------------- */
/* Radering, infogning och borttagning                                       */
/* ------------------------------------------------------------------------- */

static void
erase_cells(Term *t, int y, int x0, int x1)
{
    if (y < 0 || y >= t->rows)
        return;
    if (x0 < 0)
        x0 = 0;
    if (x1 >= t->cols)
        x1 = t->cols - 1;
    if (x0 > x1)
        return;
    Cell *l = srow(t, y);
    Cell fill = blank_cell(t);
    for (int x = x0; x <= x1; x++)
        l[x] = fill;
    /* Rensa trasiga breda tecken vid kanterna. */
    if (x0 > 0 && (l[x0 - 1].flags & F_WIDE)) {
        l[x0 - 1].flags &= (uint8_t)~F_WIDE;
    }
    if (x1 + 1 < t->cols && (l[x1 + 1].flags & F_CONT)) {
        l[x1 + 1].flags &= (uint8_t)~F_CONT;
        if (l[x1].flags & F_WIDE)
            l[x1].flags &= (uint8_t)~F_WIDE;
    }
}

static void
erase_display(Term *t, int mode)
{
    if (mode == 0) {
        erase_cells(t, t->cy, t->cx, t->cols - 1);
        for (int y = t->cy + 1; y < t->rows; y++)
            erase_cells(t, y, 0, t->cols - 1);
    } else if (mode == 1) {
        for (int y = 0; y < t->cy; y++)
            erase_cells(t, y, 0, t->cols - 1);
        erase_cells(t, t->cy, 0, t->cx);
    } else if (mode == 2) {
        for (int y = 0; y < t->rows; y++)
            erase_cells(t, y, 0, t->cols - 1);
    }
}

static void
erase_line(Term *t, int mode)
{
    if (mode == 0)
        erase_cells(t, t->cy, t->cx, t->cols - 1);
    else if (mode == 1)
        erase_cells(t, t->cy, 0, t->cx);
    else if (mode == 2)
        erase_cells(t, t->cy, 0, t->cols - 1);
}

static void
insert_chars(Term *t, int n)
{
    if (n < 1)
        n = 1;
    Cell *l = srow(t, t->cy);
    if (t->cx >= t->cols)
        return;
    if (n > t->cols - t->cx)
        n = t->cols - t->cx;
    memmove(&l[t->cx + n], &l[t->cx], sizeof(Cell) * (size_t)(t->cols - t->cx - n));
    Cell fill = blank_cell(t);
    for (int i = 0; i < n; i++)
        l[t->cx + i] = fill;
}

static void
delete_chars(Term *t, int n)
{
    if (n < 1)
        n = 1;
    Cell *l = srow(t, t->cy);
    if (t->cx >= t->cols)
        return;
    if (n > t->cols - t->cx)
        n = t->cols - t->cx;
    memmove(&l[t->cx], &l[t->cx + n], sizeof(Cell) * (size_t)(t->cols - t->cx - n));
    Cell fill = blank_cell(t);
    for (int i = t->cols - n; i < t->cols; i++)
        l[i] = fill;
}

static void
insert_lines(Term *t, int n)
{
    if (t->cy < t->top || t->cy > t->bottom)
        return;
    region_down_raw(t, t->cy, t->bottom, n);
}

static void
delete_lines(Term *t, int n)
{
    if (t->cy < t->top || t->cy > t->bottom)
        return;
    region_up_raw(t, t->cy, t->bottom, n);
}

/* ------------------------------------------------------------------------- */
/* Markör och teckeninsättning                                               */
/* ------------------------------------------------------------------------- */

static void
cup(Term *t, int row, int col)
{
    row--;
    col--;
    if (t->origin) {
        if (row < 0)
            row = 0;
        row += t->top;
        if (row > t->bottom)
            row = t->bottom;
    } else {
        if (row < 0)
            row = 0;
        if (row >= t->rows)
            row = t->rows - 1;
    }
    if (col < 0)
        col = 0;
    if (col >= t->cols)
        col = t->cols - 1;
    t->cy = row;
    t->cx = col;
    t->wrap_pending = 0;
}

static void
cursor_up(Term *t, int n)
{
    int lim = (t->cy >= t->top && t->cy <= t->bottom) ? t->top : 0;
    t->cy -= n;
    if (t->cy < lim)
        t->cy = lim;
    t->wrap_pending = 0;
}

static void
cursor_down(Term *t, int n)
{
    int lim = (t->cy >= t->top && t->cy <= t->bottom) ? t->bottom : t->rows - 1;
    t->cy += n;
    if (t->cy > lim)
        t->cy = lim;
    t->wrap_pending = 0;
}

static void
cursor_left(Term *t, int n)
{
    t->cx -= n;
    if (t->cx < 0)
        t->cx = 0;
    t->wrap_pending = 0;
}

static void
cursor_right(Term *t, int n)
{
    t->cx += n;
    if (t->cx >= t->cols)
        t->cx = t->cols - 1;
    t->wrap_pending = 0;
}

/* DEC Special Graphics: 0x60-0x7E blir linjer och symboler. */
static uint32_t
dec_gfx(uint32_t cp)
{
    static const uint32_t map[31] = {
        0x25C6, 0x2592, 0x2409, 0x240C, 0x240D, 0x240A, 0x00B0, 0x00B1, 0x2424,
        0x240B, 0x2518, 0x2510, 0x250C, 0x2514, 0x253C, 0x23BA, 0x23BB, 0x2500,
        0x23BC, 0x23BD, 0x251C, 0x2524, 0x2534, 0x252C, 0x2502, 0x2264, 0x2265,
        0x03C0, 0x2260, 0x00A3, 0x00B7,
    };
    if (cp >= 0x60 && cp <= 0x7E)
        return map[cp - 0x60];
    return cp;
}

/* Markerar skärmraden som mjukt bruten före en automatisk radväxling. */
static void
wrap_mark(Term *t)
{
    if (t->in_alt)
        return;
    if (t->cy < 0 || t->cy >= t->rows)
        return;
    Cell *l = srow(t, t->cy);
    ROWHDR(l)->flags |= ROW_WRAP;
    ROWHDR(l)->w = (uint16_t)(t->cols > 65535 ? 65535 : t->cols);
}

static void
term_putc(Term *t, uint32_t cp)
{
    if (cp >= 0x20) {
        if (t->gl ? t->g1_gfx : t->g0_gfx)
            cp = dec_gfx(cp);
        t->last_cp = cp;
    }
    int w = lt_char_width(cp);
    if (w == 0)
        return;
    if (w > t->cols)
        w = 1;
    if (t->wrap_pending) {
        t->wrap_pending = 0;
        if (t->autowrap) {
            wrap_mark(t);
            t->cx = 0;
            do_lf(t);
        }
    }
    if (w == 2 && t->cx == t->cols - 1) {
        if (t->autowrap) {
            erase_cells(t, t->cy, t->cx, t->cx);
            wrap_mark(t);
            t->cx = 0;
            do_lf(t);
        } else {
            w = 1;
        }
    }
    Cell *l = srow(t, t->cy);
    if (t->insert_mode) {
        if (t->cx + w < t->cols)
            memmove(&l[t->cx + w], &l[t->cx], sizeof(Cell) * (size_t)(t->cols - t->cx - w));
        Cell fill = blank_cell(t);
        for (int k = 0; k < w && t->cx + k < t->cols; k++)
            l[t->cx + k] = fill;
    }
    /* Städa halva breda tecken som skrivs över. */
    if (t->cx > 0 && (l[t->cx - 1].flags & F_WIDE))
        l[t->cx - 1].flags &= (uint8_t)~F_WIDE;
    if ((l[t->cx].flags & F_WIDE) && t->cx + 1 < t->cols)
        l[t->cx + 1].flags &= (uint8_t)~F_CONT;
    if (w == 1 && t->cx + 1 < t->cols && (l[t->cx + 1].flags & F_CONT))
        l[t->cx + 1].flags &= (uint8_t)~F_CONT;

    l[t->cx].ch = cp;
    l[t->cx].fg = t->fg;
    l[t->cx].bg = t->bg;
    l[t->cx].flags = (uint16_t)(t->flags | (w == 2 ? F_WIDE : 0));
    l[t->cx].link = (uint8_t)t->cur_link;
    l[t->cx].ulstyle = t->ulstyle;
    l[t->cx].ulcolor = t->ulcolor;
    if (w == 2 && t->cx + 1 < t->cols) {
        l[t->cx + 1].ch = 0;
        l[t->cx + 1].fg = t->fg;
        l[t->cx + 1].bg = t->bg;
        l[t->cx + 1].flags = F_CONT;
        l[t->cx + 1].link = (uint8_t)t->cur_link;
        l[t->cx + 1].ulstyle = t->ulstyle;
        l[t->cx + 1].ulcolor = t->ulcolor;
    }
    t->cx += w;
    if (t->cx >= t->cols) {
        if (t->autowrap) {
            t->cx = t->cols - 1;
            t->wrap_pending = 1;
        } else {
            t->cx = t->cols - 1;
        }
    }
}

/* ------------------------------------------------------------------------- */
/* Scrollback och alternativ skärm                                           */
/* ------------------------------------------------------------------------- */

void
term_clear_scrollback(Term *t)
{
    Buf *b = &t->main_buf;
    int hist = b->count - t->rows;
    for (int i = 0; i < hist; i++) {
        row_free(b->ring[b->start]);
        b->ring[b->start] = NULL;
        b->start = (b->start + 1) % b->cap;
        b->count--;
    }
    if (!t->in_alt) {
        t->sel_active = 0;
        t->hl_line = -1;
        t->view_off = 0;
        if (hist > 0)
            image_shift(t, -hist);
    }
    t->compact_cursor = 0;
    if (b->cap > t->rows)
        main_ring_set_cap(t, t->rows);
    t->dirty = 1;
}

static void
save_cursor(Term *t)
{
    t->s_cx = t->cx;
    t->s_cy = t->cy;
    t->s_fg = t->fg;
    t->s_bg = t->bg;
    t->s_flags = t->flags;
    t->s_ulstyle = t->ulstyle;
    t->s_ulcolor = t->ulcolor;
    t->s_origin = t->origin;
    t->s_autowrap = t->autowrap;
    t->s_valid = 1;
}

static void
restore_cursor(Term *t)
{
    if (!t->s_valid)
        return;
    t->cx = t->s_cx < t->cols ? t->s_cx : t->cols - 1;
    t->cy = t->s_cy < t->rows ? t->s_cy : t->rows - 1;
    t->fg = t->s_fg;
    t->bg = t->s_bg;
    t->flags = t->s_flags;
    t->ulstyle = t->s_ulstyle;
    t->ulcolor = t->s_ulcolor;
    t->origin = t->s_origin;
    t->autowrap = t->s_autowrap;
    t->wrap_pending = 0;
}

static void
alt_enter(Term *t, int clear, int save)
{
    if (save)
        save_cursor(t);
    if (clear) {
        Buf *b = &t->alt_buf;
        Cell fill = default_cell();
        for (int i = 0; i < b->count; i++) {
            line_fill(*lptr(b, i), t->cols, fill);
            ROWHDR(*lptr(b, i))->flags = 0;
        }
        b->start = 0;
    }
    t->in_alt = 1;
    t->buf = &t->alt_buf;
    t->top = 0;
    t->bottom = t->rows - 1;
    t->view_off = 0;
    t->sel_active = 0;
    t->hl_line = -1;
}

static void
alt_leave(Term *t, int restore)
{
    t->in_alt = 0;
    t->buf = &t->main_buf;
    t->top = 0;
    t->bottom = t->rows - 1;
    t->view_off = 0;
    t->sel_active = 0;
    t->hl_line = -1;
    if (restore)
        restore_cursor(t);
}

/* ------------------------------------------------------------------------- */
/* Ändra storlek                                                             */
/* ------------------------------------------------------------------------- */

static void
buf_resize_cols(Term *t, Buf *b, int newcols)
{
    if (newcols == b->cols)
        return;
    int oldcols = b->cols;
    Cell fill = default_cell();
    int hist = b->count - b->rows;
    for (int i = 0; i < b->count; i++) {
        Cell *l = *lptr(b, i);
        uint8_t marks = ROWHDR(l)->flags;
        Cell *src = row_expand(l, term_scratch(t), oldcols);
        Cell *nl = line_alloc(newcols, fill);
        int keep = oldcols < newcols ? oldcols : newcols;
        memcpy(nl, src, sizeof(Cell) * (size_t)keep);
        /* Rensa eventuellt halvt brett tecken vid snittet. */
        if (newcols < oldcols && keep > 0 && (nl[keep - 1].flags & F_WIDE) && keep == newcols)
            nl[keep - 1].flags &= (uint8_t)~F_WIDE;
        row_free(l);
        if (b == &t->main_buf && i < hist)
            nl = row_trim(nl, row_used(nl, newcols));
        ROWHDR(nl)->flags = marks;
        *lptr(b, i) = nl;
    }
    b->cols = newcols;
    if (b == &t->main_buf)
        t->compact_cursor = 0;
}

/* Sätter ny kapacitet på huvudbuffertens ring och behåller radordningen. */
static int
main_ring_set_cap(Term *t, int new_cap)
{
    Buf *b = &t->main_buf;
    if (new_cap < t->rows)
        new_cap = t->rows;
    if (new_cap == b->cap)
        return 0;
    Cell **nr = calloc((size_t)new_cap, sizeof(Cell *));
    if (nr == NULL)
        abort();
    int keep = b->count < new_cap ? b->count : new_cap;
    int dropped = b->count - keep;
    if (dropped > 0)
        image_shift(t, -dropped);
    for (int i = 0; i < dropped; i++)
        row_free(*lptr(b, i));
    for (int i = 0; i < keep; i++)
        nr[i] = *lptr(b, dropped + i);
    free(b->ring);
    b->ring = nr;
    b->start = 0;
    b->cap = new_cap;
    b->count = keep;
    if (dropped > 0 && t->compact_cursor > 0) {
        t->compact_cursor -= dropped;
        if (t->compact_cursor < 0)
            t->compact_cursor = 0;
    }
    return dropped;
}

void
term_set_scrollback(Term *t, int lines)
{
    if (lines < 0)
        lines = 0;
    if (lines > 200000)
        lines = 200000;
    t->scrollback = lines;
    int maxcap = lines + t->rows;
    int want = t->main_buf.cap > maxcap ? maxcap : t->main_buf.cap;
    int drop = main_ring_set_cap(t, want);
    if (drop > 0)
        sel_shift(t, -drop);
    clamp_view(t);
    t->dirty = 1;
}

/* ------------------------------------------------------------------------- */
/* Reflow: radbryter om texten när kolumnantalet ändras                     */
/* ------------------------------------------------------------------------- */

typedef struct {
    Cell **rows;
    int n, cap;
} ReflowVec;

static void
rv_push(ReflowVec *v, Cell *l)
{
    if (v->n == v->cap) {
        int nc = v->cap ? v->cap * 2 : 32;
        Cell **nr = realloc(v->rows, sizeof(Cell *) * (size_t)nc);
        if (nr == NULL)
            abort();
        v->rows = nr;
        v->cap = nc;
    }
    v->rows[v->n++] = l;
}

/* Översätter en gammal (rad, kolumn) till nya koordinater med hjälp av
 * mappningen som reflow_main byggde. */
static void
reflow_map(const long *ml, const int *mo, int n, int new_cols, long *line, int *col)
{
    long L = *line;
    if (L < 0)
        L = 0;
    if (L >= n)
        L = n - 1;
    long nl = ml[L];
    int c = mo[L] + *col;
    if (nl < 0) {
        nl = 0;
        c = 0;
    }
    nl += c / new_cols;
    c %= new_cols;
    *line = nl;
    *col = c;
}

/* Bygger om huvudbuffertens rader för ett nytt kolumnantal. Mjuka
 * radbrytningar (ROW_WRAP) löses upp och radbryts på nytt mot new_cols.
 * Markör, markering, sökträff och vy följer med. Returnerar markörens nya
 * rad relativt skärmens överkant och sätter *out_col till ny kolumn. */
static long
reflow_main(Term *t, int new_cols, long cur_line, int cur_col, int *out_col)
{
    Buf *b = &t->main_buf;
    int old_cols = t->cols;
    int n = b->count;
    int new_rows = t->rows;
    long old_top = (long)n - new_rows - t->view_off;
    int had_view = t->view_off > 0;
    long *map_line = n > 0 ? malloc(sizeof(long) * (size_t)n) : NULL;
    int *map_off = n > 0 ? malloc(sizeof(int) * (size_t)n) : NULL;
    if (n > 0 && (map_line == NULL || map_off == NULL))
        abort();

    /* Tomma rader längst ned är skärmutfyllnad, inte innehåll. De tas bort
     * före ombrytningen och fylls på igen efteråt. */
    int n_eff = n;
    while (n_eff > 0) {
        Cell *l = *lptr(b, n_eff - 1);
        RowHdr *h = ROWHDR(l);
        if ((h->flags & (ROW_WRAP | 7)) != 0)
            break;
        if (n_eff >= 2 && (ROWHDR(*lptr(b, n_eff - 2))->flags & ROW_WRAP))
            break;
        Cell *src = row_expand(l, term_scratch(t), old_cols);
        if (row_used(src, old_cols) != 0)
            break;
        n_eff--;
    }

    ReflowVec v = {0};
    int i = 0;
    while (i < n_eff) {
        int j = i;
        while (j + 1 < n_eff && (ROWHDR(*lptr(b, j))->flags & ROW_WRAP))
            j++;
        uint8_t marks = 0;
        for (int r = i; r <= j; r++)
            marks |= (uint8_t)(ROWHDR(*lptr(b, r))->flags & 7);
        int first_out = v.n;
        Cell *cur = NULL;
        int col = 0;
        for (int r = i; r <= j; r++) {
            Cell *src = row_expand(*lptr(b, r), term_scratch(t), old_cols);
            int lim = (r < j) ? old_cols : row_used(src, old_cols);
            if (cur == NULL)
                cur = line_alloc(new_cols, default_cell());
            map_line[r] = v.n;
            map_off[r] = col;
            for (int x = 0; x < lim; x++) {
                Cell *c = &src[x];
                if (c->flags & F_CONT)
                    continue;
                int w = (c->flags & F_WIDE) ? 2 : 1;
                if (col + w > new_cols) {
                    while (col < new_cols)
                        cur[col++] = default_cell();
                    ROWHDR(cur)->flags = (uint8_t)((v.n == first_out ? marks : 0) | ROW_WRAP);
                    ROWHDR(cur)->w = (uint16_t)(new_cols > 65535 ? 65535 : new_cols);
                    rv_push(&v, cur);
                    cur = line_alloc(new_cols, default_cell());
                    col = 0;
                }
                cur[col] = *c;
                cur[col].flags &= (uint8_t)~F_CONT;
                if (w == 2 && col + 1 < new_cols) {
                    cur[col + 1] = *c;
                    cur[col + 1].ch = 0;
                    cur[col + 1].flags = F_CONT;
                }
                col += w;
            }
        }
        if (cur != NULL) {
            ROWHDR(cur)->flags = (uint8_t)(v.n == first_out ? (marks & 7) : 0);
            ROWHDR(cur)->w = 0;
            rv_push(&v, cur);
        }
        i = j + 1;
    }
    /* Rader som var skärmutfyllnad mappas till nya tomma rader efter
     * innehållet, så att markören kan stå kvar på en tom rad. */
    int content_n = v.n;
    for (int r = n_eff; r < n; r++) {
        map_line[r] = content_n + (r - n_eff);
        map_off[r] = 0;
    }
    while (v.n < new_rows)
        rv_push(&v, line_alloc(new_cols, default_cell()));

    int maxcap = t->scrollback + new_rows;
    if (v.n > maxcap) {
        int dropped = v.n - maxcap;
        for (int k = 0; k < dropped; k++)
            row_free(v.rows[k]);
        memmove(v.rows, v.rows + dropped, sizeof(Cell *) * (size_t)maxcap);
        v.n = maxcap;
        for (int r = 0; r < n; r++)
            map_line[r] -= dropped;
    }

    long new_top = old_top;
    int new_tcol = 0;
    reflow_map(map_line, map_off, n, new_cols, &new_top, &new_tcol);
    if (!t->in_alt) {
        if (t->sel_active) {
            reflow_map(map_line, map_off, n, new_cols, &t->sel_line0, &t->sel_col0);
            reflow_map(map_line, map_off, n, new_cols, &t->sel_line1, &t->sel_col1);
            reflow_map(map_line, map_off, n, new_cols, &t->sel_aline, &t->sel_acol);
        }
        if (t->hl_line >= 0) {
            long hl = t->hl_line;
            int hc0 = t->hl_col0, hc1 = t->hl_col1;
            reflow_map(map_line, map_off, n, new_cols, &hl, &hc0);
            long hl1 = t->hl_line;
            reflow_map(map_line, map_off, n, new_cols, &hl1, &hc1);
            t->hl_line = hl;
            t->hl_col0 = hc0;
            t->hl_col1 = (hl1 == hl) ? hc1 : new_cols;
        }
    }

    for (int k = 0; k < n; k++)
        row_free(*lptr(b, k));
    free(b->ring);
    b->ring = v.rows;
    b->start = 0;
    b->cap = v.n;
    b->count = v.n;
    b->cols = new_cols;
    b->rows = new_rows;
    t->compact_cursor = 0;

    /* Historikrader kan trimmas igen. Mjukt brutna rader behåller full bredd
     * så att nästa reflow inte tappar blanka positioner i mitten. */
    int hist = b->count - b->rows;
    for (int k = 0; k < hist; k++) {
        Cell *l = *lptr(b, k);
        if (!(ROWHDR(l)->flags & ROW_WRAP)) {
            int used = row_used(l, new_cols);
            b->ring[(b->start + k) % b->cap] = row_trim(l, used);
        }
    }

    if (had_view && new_top >= 0 && new_top < b->count) {
        int nv = (int)((long)b->count - b->rows - new_top);
        t->view_off = nv < 0 ? 0 : nv;
    } else if (!had_view) {
        t->view_off = 0;
    }

    reflow_map(map_line, map_off, n, new_cols, &cur_line, &cur_col);
    long rel = cur_line - ((long)b->count - b->rows);
    if (rel < 0)
        rel = 0;
    if (rel >= b->rows)
        rel = b->rows - 1;
    if (out_col != NULL)
        *out_col = cur_col;

    if (!t->in_alt) {
        TermImage **pp = &t->images;
        while (*pp != NULL) {
            TermImage *im = *pp;
            if (im->line < 0 || im->line >= n) {
                *pp = im->next;
                t->image_bytes -= im->bytes;
                free(im->rgba);
                free(im);
                continue;
            }
            long nl = im->line;
            int nc = im->col;
            reflow_map(map_line, map_off, n, new_cols, &nl, &nc);
            if (nl < 0) {
                *pp = im->next;
                t->image_bytes -= im->bytes;
                free(im->rgba);
                free(im);
                continue;
            }
            im->line = nl;
            if (nc < 0)
                nc = 0;
            if (nc >= new_cols)
                nc = new_cols - 1;
            im->col = nc;
            pp = &im->next;
        }
    }

    free(map_line);
    free(map_off);
    return rel;
}

void
term_set_size(Term *t, int cols, int rows)
{
    if (cols < 1)
        cols = 1;
    if (rows < 1)
        rows = 1;
    if (cols == t->cols && rows == t->rows)
        return;

    int old_cols = t->cols;
    int old_rows = t->rows;
    Buf *mb = &t->main_buf;
    Buf *ab = &t->alt_buf;

    /* Markörens logiska rad i huvudbufferten respektive altbufferten. */
    long main_L = (long)mb->count - old_rows + t->cy;
    int old_cx = t->cx;
    int alt_cy = t->cy;

    /* 1. Ändra antalet rader med nuvarande kolumner. */
    if (rows != old_rows) {
        if (rows > old_rows) {
            int add = rows - old_rows;
            int maxcap = t->scrollback + rows;
            int want = mb->cap < maxcap ? mb->cap : maxcap;
            int need = mb->count + add;
            if (want < need)
                want = need < maxcap ? need : maxcap;
            int drop = main_ring_set_cap(t, want);
            main_L -= drop;
            long hist = mb->count > old_rows ? mb->count - old_rows : 0;
            int from_hist = add < hist ? add : (int)hist;
            int blanks = add - from_hist;
            Cell fill = default_cell();
            /* Historikrader som blir skärmrader måste vara hela och skrivbara. */
            for (int i = 0; i < from_hist; i++) {
                int idx = mb->count - old_rows - from_hist + i;
                int slot = (mb->start + idx) % mb->cap;
                mb->ring[slot] = row_make_full(mb->ring[slot], old_cols);
            }
            for (int i = 0; i < blanks; i++) {
                if (mb->count < mb->cap) {
                    mb->ring[(mb->start + mb->count) % mb->cap] = line_alloc(old_cols, fill);
                    mb->count++;
                }
            }
        } else {
            int maxcap = t->scrollback + rows;
            int want = mb->cap < maxcap ? mb->cap : maxcap;
            int drop = main_ring_set_cap(t, want);
            main_L -= drop;
        }

        Cell **nr = calloc((size_t)rows, sizeof(Cell *));
        if (nr == NULL)
            abort();
        Cell fill = default_cell();
        if (rows > old_rows) {
            for (int i = 0; i < old_rows; i++)
                nr[i] = *lptr(ab, i);
            for (int i = old_rows; i < rows; i++)
                nr[i] = line_alloc(old_cols, fill);
        } else {
            int cut = old_rows - rows;
            for (int i = 0; i < cut; i++)
                row_free(*lptr(ab, i));
            for (int i = 0; i < rows; i++)
                nr[i] = *lptr(ab, cut + i);
            alt_cy -= cut;
            if (alt_cy < 0)
                alt_cy = 0;
        }
        free(ab->ring);
        ab->ring = nr;
        ab->start = 0;
        ab->count = rows;
        ab->cap = rows;

        mb->rows = rows;
        ab->rows = rows;
        t->rows = rows;
        t->top = 0;
        t->bottom = rows - 1;
        t->wrap_pending = 0;
        if (t->in_alt) {
            if (alt_cy >= rows)
                alt_cy = rows - 1;
            t->cy = alt_cy;
        } else {
            long ncy = main_L - ((long)mb->count - rows);
            if (ncy < 0)
                ncy = 0;
            if (ncy >= rows)
                ncy = rows - 1;
            t->cy = (int)ncy;
        }
    }

    /* 2. Ändra kolumner: skriv om huvudbufferten och klipp altbufferten. */
    if (cols != old_cols) {
        long nL = main_L;
        int ncx = old_cx < old_cols ? old_cx : old_cols - 1;
        long rel = reflow_main(t, cols, nL, ncx, &ncx);
        buf_resize_cols(t, ab, cols);
        t->cols = cols;
        t->wrap_pending = 0;
        if (t->in_alt) {
            if (t->cx >= cols)
                t->cx = cols - 1;
        } else {
            t->cy = (int)rel;
            t->cx = ncx;
            if (t->cx >= cols)
                t->cx = cols - 1;
        }
    }
    clamp_view(t);

    if (t->fd >= 0) {
        struct winsize ws;
        memset(&ws, 0, sizeof(ws));
        ws.ws_row = (unsigned short)rows;
        ws.ws_col = (unsigned short)cols;
        ioctl(t->fd, TIOCSWINSZ, &ws);
    }
    t->dirty = 1;
}

/* ------------------------------------------------------------------------- */
/* Tolkare: hjälpfunktioner                                                  */
/* ------------------------------------------------------------------------- */

enum {
    PS_GROUND = 0,
    PS_ESC,
    PS_ESC_INT,
    PS_CSI_ENTRY,
    PS_CSI_PARAM,
    PS_CSI_INT,
    PS_OSC,
    PS_OSC_ESC,
    PS_STR,
    PS_STR_ESC,
    PS_UTF8,
};

static int
getp(Term *t, int i, int def)
{
    if (i < t->nparams) {
        int v = t->params[i];
        if (v >= 0)
            return v;
    }
    return def;
}

static void
push_param_sub(Term *t, int sub)
{
    if (t->nparams < 24) {
        t->params[t->nparams] = t->cur_digits ? t->cur_val : -1;
        t->p_sub[t->nparams] = sub;
        t->nparams++;
    }
    t->cur_val = 0;
    t->cur_digits = 0;
}

static void
push_param(Term *t)
{
    push_param_sub(t, 0);
}

static void
csi_reset(Term *t)
{
    t->p_private = 0;
    t->p_inter = 0;
    t->nparams = 0;
    t->cur_val = 0;
    t->cur_digits = 0;
}

static void
sgr(Term *t)
{
    if (t->nparams == 0) {
        t->fg = COLOR_DEF_FG;
        t->bg = COLOR_DEF_BG;
        t->flags = 0;
        t->ulstyle = 0;
        t->ulcolor = 0;
        return;
    }
    for (int i = 0; i < t->nparams; i++) {
        int p = t->params[i];
        if (p < 0)
            p = 0;
        switch (p) {
        case 0:
            t->fg = COLOR_DEF_FG;
            t->bg = COLOR_DEF_BG;
            t->flags = 0;
            t->ulstyle = 0;
            t->ulcolor = 0;
            break;
        case 1: t->flags |= F_BOLD; break;
        case 2: t->flags |= F_DIM; break;
        case 3: t->flags |= F_ITALIC; break;
        case 4: {
            int st = 1;
            if (i + 1 < t->nparams && t->p_sub[i]) {
                int sv = t->params[i + 1];
                i++;
                if (sv <= 0) {
                    t->flags &= (uint16_t)~F_UNDER;
                    t->ulstyle = 0;
                    break;
                }
                st = sv;
            }
            if (st == 0) {
                t->flags &= (uint16_t)~F_UNDER;
                t->ulstyle = 0;
            } else {
                static const int map[6] = {0, 0, 1, 2, 3, 4};
                t->flags |= F_UNDER;
                t->ulstyle = (uint8_t)(st >= 1 && st <= 5 ? map[st] : 0);
            }
            break;
        }
        case 7: t->flags |= F_REVERSE; break;
        case 8: break;
        case 9: t->flags |= F_STRIKE; break;
        case 21: t->flags |= F_UNDER; t->ulstyle = 1; break;
        case 22: t->flags &= (uint16_t)~(F_BOLD | F_DIM); break;
        case 23: t->flags &= (uint16_t)~F_ITALIC; break;
        case 24: t->flags &= (uint16_t)~F_UNDER; t->ulstyle = 0; break;
        case 27: t->flags &= (uint16_t)~F_REVERSE; break;
        case 29: t->flags &= (uint16_t)~F_STRIKE; break;
        case 58: {
            int j = i + 1;
            while (j < t->nparams && t->params[j] < 0)
                j++;
            if (j >= t->nparams)
                break;
            int mode = t->params[j];
            if (mode == 5) {
                int k = j + 1;
                while (k < t->nparams && t->params[k] < 0)
                    k++;
                if (k < t->nparams) {
                    int idx = t->params[k];
                    t->ulcolor = idx >= 0 && idx < 16 ? (uint8_t)idx : color_add(t, color_256(t, idx));
                    t->flags |= F_ULCOLOR;
                    i = k;
                }
            } else if (mode == 2) {
                int vals[3], got = 0, k = j + 1;
                while (k < t->nparams && got < 3) {
                    if (t->params[k] >= 0 && !t->p_sub[k])
                        vals[got++] = t->params[k];
                    else if (t->params[k] >= 0 && t->p_sub[k] && got > 0)
                        vals[got++] = t->params[k];
                    k++;
                }
                if (got < 3) {
                    /* colonform 58:2:r:g:b har alla delparametrar markerade */
                    got = 0;
                    k = j + 1;
                    while (k < t->nparams && got < 3) {
                        if (t->params[k] >= 0)
                            vals[got++] = t->params[k];
                        k++;
                    }
                }
                if (got == 3) {
                    uint32_t rgb = ((uint32_t)(vals[0] & 255) << 16) |
                                   ((uint32_t)(vals[1] & 255) << 8) |
                                   (uint32_t)(vals[2] & 255);
                    t->ulcolor = color_add(t, rgb);
                    t->flags |= F_ULCOLOR;
                    i = k - 1;
                }
            }
            break;
        }
        case 59: t->flags &= (uint16_t)~F_ULCOLOR; t->ulcolor = 0; break;
        case 30: case 31: case 32: case 33: case 34: case 35: case 36: case 37:
            t->fg = (uint8_t)(p - 30);
            break;
        case 39:
            t->fg = COLOR_DEF_FG;
            break;
        case 40: case 41: case 42: case 43: case 44: case 45: case 46: case 47:
            t->bg = (uint8_t)(p - 40);
            break;
        case 49:
            t->bg = COLOR_DEF_BG;
            break;
        case 90: case 91: case 92: case 93: case 94: case 95: case 96: case 97:
            t->fg = (uint8_t)(p - 90 + 8);
            break;
        case 100: case 101: case 102: case 103: case 104: case 105: case 106: case 107:
            t->bg = (uint8_t)(p - 100 + 8);
            break;
        case 38:
        case 48: {
            int j = i + 1;
            while (j < t->nparams && t->params[j] < 0)
                j++;
            if (j >= t->nparams)
                break;
            int mode = t->params[j];
            if (mode == 5) {
                int k = j + 1;
                while (k < t->nparams && t->params[k] < 0)
                    k++;
                if (k < t->nparams) {
                    int idx = t->params[k];
                    uint8_t ci;
                    if (idx >= 0 && idx < 16)
                        ci = (uint8_t)idx;
                    else
                        ci = color_add(t, color_256(t, idx));
                    if (p == 38)
                        t->fg = ci;
                    else
                        t->bg = ci;
                    i = k;
                } else {
                    i = j;
                }
            } else if (mode == 2) {
                int vals[3];
                int got = 0;
                int k = j + 1;
                while (k < t->nparams && got < 3) {
                    if (t->params[k] >= 0)
                        vals[got++] = t->params[k];
                    k++;
                }
                if (got == 3) {
                    uint32_t rgb = ((uint32_t)(vals[0] & 255) << 16) |
                                   ((uint32_t)(vals[1] & 255) << 8) |
                                   (uint32_t)(vals[2] & 255);
                    uint8_t ci = color_add(t, rgb);
                    if (p == 38)
                        t->fg = ci;
                    else
                        t->bg = ci;
                    i = k - 1;
                } else {
                    i = t->nparams;
                }
            } else {
                i = j;
            }
            break;
        }
        default:
            break;
        }
    }
}

static void
do_dsr(Term *t)
{
    char buf[64];
    int p = getp(t, 0, 0);
    if (t->p_private == '?') {
        if (p == 6) {
            int row = t->origin ? t->cy - t->top + 1 : t->cy + 1;
            snprintf(buf, sizeof(buf), "\x1b[?%d;%dR", row, t->cx + 1);
            term_write_str(t, buf);
        } else if (p == 5) {
            term_write_str(t, "\x1b[?0n");
        }
        return;
    }
    if (p == 5) {
        term_write_str(t, "\x1b[0n");
    } else if (p == 6) {
        int row = t->origin ? t->cy - t->top + 1 : t->cy + 1;
        snprintf(buf, sizeof(buf), "\x1b[%d;%dR", row, t->cx + 1);
        term_write_str(t, buf);
    }
}

static void
set_scroll_region(Term *t)
{
    int top = getp(t, 0, 1) - 1;
    int bottom = getp(t, 1, t->rows) - 1;
    if (top < 0)
        top = 0;
    if (bottom >= t->rows)
        bottom = t->rows - 1;
    if (top >= bottom) {
        top = 0;
        bottom = t->rows - 1;
    }
    t->top = top;
    t->bottom = bottom;
    t->cx = 0;
    t->cy = t->origin ? t->top : 0;
    t->wrap_pending = 0;
    t->view_off = 0;
    t->dirty = 1;
}

static void
dec_modes(Term *t, int on)
{
    for (int i = 0; i < t->nparams; i++) {
        int p = t->params[i];
        if (p < 0)
            continue;
        switch (p) {
        case 1: t->app_cursor = on; break;
        case 6:
            t->origin = on;
            t->cx = 0;
            t->cy = on ? t->top : 0;
            t->wrap_pending = 0;
            break;
        case 7: t->autowrap = on; break;
        case 25: t->cursor_visible = on; break;
        case 47:
            if (on)
                alt_enter(t, 0, 0);
            else
                alt_leave(t, 0);
            break;
        case 1047:
            if (on)
                alt_enter(t, 1, 0);
            else
                alt_leave(t, 0);
            break;
        case 1048:
            if (on)
                save_cursor(t);
            else
                restore_cursor(t);
            break;
        case 1049:
            if (on)
                alt_enter(t, 1, 1);
            else
                alt_leave(t, 1);
            break;
        case 1000:
        case 1002:
        case 1003:
            if (on)
                t->mouse_mode = p;
            else if (t->mouse_mode == p)
                t->mouse_mode = 0;
            break;
        case 1004: t->focus_report = on; break;
        case 1006: t->mouse_sgr = on; break;
        case 2004: t->bracketed_paste = on; break;
        case 2026:
            t->sync_output = on;
            if (on)
                t->sync_since = time(NULL);
            break;
        default:
            break;
        }
    }
    t->dirty = 1;
}

static void
ansi_modes(Term *t, int on)
{
    for (int i = 0; i < t->nparams; i++) {
        int p = t->params[i];
        if (p == 4)
            t->insert_mode = on;
        else if (p == 20)
            t->lnm = on;
    }
}

static void
decaln(Term *t)
{
    Cell c;
    c.ch = 'E';
    c.fg = COLOR_DEF_FG;
    c.bg = COLOR_DEF_BG;
    c.flags = 0;
    c.link = 0;
    c.ulstyle = 0;
    c.ulcolor = 0;
    for (int y = 0; y < t->rows; y++) {
        Cell *l = srow(t, y);
        for (int x = 0; x < t->cols; x++)
            l[x] = c;
    }
    t->cx = 0;
    t->cy = 0;
    t->wrap_pending = 0;
}

/* DECRQM: rapportera om ett läge är på, av eller okänt. */
static void
decrqm(Term *t, int private_mode)
{
    int p = getp(t, 0, 0);
    int v = -1;
    if (private_mode) {
        switch (p) {
        case 1: v = t->app_cursor; break;
        case 6: v = t->origin; break;
        case 7: v = t->autowrap; break;
        case 25: v = t->cursor_visible; break;
        case 47: case 1047: case 1049: v = t->in_alt; break;
        case 1000: v = t->mouse_mode == 1000; break;
        case 1002: v = t->mouse_mode == 1002; break;
        case 1003: v = t->mouse_mode == 1003; break;
        case 1004: v = t->focus_report; break;
        case 1006: v = t->mouse_sgr; break;
        case 2004: v = t->bracketed_paste; break;
        case 2026: v = t->sync_output; break;
        default: break;
        }
    } else {
        if (p == 4)
            v = t->insert_mode;
        else if (p == 20)
            v = t->lnm;
    }
    char buf[48];
    snprintf(buf, sizeof(buf), "\x1b[%s%d;%d$y", private_mode ? "?" : "", p, v < 0 ? 0 : (v ? 1 : 2));
    term_write_str(t, buf);
}

/* Tangentbordsprotokoll: kitty (CSI > u) och xterm modifyOtherKeys (CSI > 4 m). */
static void
kitty_push(Term *t, int flags)
{
    if (t->kitty_depth < 8) {
        t->kitty_stack[t->kitty_depth++] = t->kitty_flags;
    } else {
        memmove(t->kitty_stack, t->kitty_stack + 1, sizeof(int) * 7);
        t->kitty_stack[7] = t->kitty_flags;
    }
    t->kitty_flags = flags;
}

static void
kitty_pop(Term *t, int n)
{
    if (n < 1)
        n = 1;
    while (n-- > 0 && t->kitty_depth > 0)
        t->kitty_flags = t->kitty_stack[--t->kitty_depth];
}

static void
kitty_set(Term *t, int flags, int mode)
{
    if (mode == 2)
        t->kitty_flags |= flags;
    else if (mode == 3)
        t->kitty_flags &= ~flags;
    else
        t->kitty_flags = flags;
}

static void
csi_dispatch(Term *t, unsigned char final)
{
    if (t->p_private == '?') {
        switch (final) {
        case 'h': dec_modes(t, 1); break;
        case 'l': dec_modes(t, 0); break;
        case 'u':
            if (t->nparams == 0) {
                char buf[32];
                snprintf(buf, sizeof(buf), "\x1b[?%du", t->kitty_flags);
                term_write_str(t, buf);
            }
            break;
        case 'm':
            if (getp(t, 0, 0) == 4) {
                char buf[32];
                snprintf(buf, sizeof(buf), "\x1b[>4;%dm", t->modify_other_keys);
                term_write_str(t, buf);
            }
            break;
        case 'J':
            if (getp(t, 0, 0) == 3)
                term_clear_scrollback(t);
            break;
        case 'K':
            erase_line(t, getp(t, 0, 0));
            break;
        case 'n': do_dsr(t); break;
        case 'p':
            if (t->p_inter == '$')
                decrqm(t, 1);
            break;
        default: break;
        }
        return;
    }
    if (t->p_private == '>') {
        if (final == 'c') {
            term_write_str(t, "\x1b[>0;10;1c");
        } else if (final == 'u') {
            int flags = getp(t, 0, 0);
            if (t->nparams >= 2)
                kitty_set(t, flags, getp(t, 1, 1));
            else
                kitty_push(t, flags);
        } else if (final == 'm' && getp(t, 0, 0) == 4) {
            int m = getp(t, 1, 0);
            if (m < 0)
                m = 0;
            if (m <= 2)
                t->modify_other_keys = m;
        }
        return;
    }
    if (t->p_private == '=' && final == 'u') {
        kitty_set(t, getp(t, 0, 0), getp(t, 1, 1));
        return;
    }
    if (t->p_private == '<' && final == 'u') {
        kitty_pop(t, getp(t, 0, 1));
        return;
    }
    if (t->p_private == 0 && t->p_inter == ' ' && final == 'q') {
        /* DECSCUSR: markörens form. */
        int p = getp(t, 0, 0);
        if (p <= 2)
            t->cursor_style = 1;
        else if (p <= 4)
            t->cursor_style = 2;
        else
            t->cursor_style = 3;
        t->dirty = 1;
        return;
    }
    if (t->p_private == 0 && t->p_inter == '$' && final == 'p') {
        decrqm(t, 0);
        return;
    }
    if (t->p_private != 0 || t->p_inter != 0)
        return;

    switch (final) {
    case '@': insert_chars(t, getp(t, 0, 1) < 1 ? 1 : getp(t, 0, 1)); break;
    case 'A': cursor_up(t, getp(t, 0, 1) < 1 ? 1 : getp(t, 0, 1)); break;
    case 'B': case 'e': cursor_down(t, getp(t, 0, 1) < 1 ? 1 : getp(t, 0, 1)); break;
    case 'C': case 'a': cursor_right(t, getp(t, 0, 1) < 1 ? 1 : getp(t, 0, 1)); break;
    case 'D': cursor_left(t, getp(t, 0, 1) < 1 ? 1 : getp(t, 0, 1)); break;
    case 'E': cursor_down(t, getp(t, 0, 1) < 1 ? 1 : getp(t, 0, 1)); t->cx = 0; break;
    case 'F': cursor_up(t, getp(t, 0, 1) < 1 ? 1 : getp(t, 0, 1)); t->cx = 0; break;
    case 'G': case '`': {
        int c = getp(t, 0, 1) - 1;
        if (c < 0) c = 0;
        if (c >= t->cols) c = t->cols - 1;
        t->cx = c;
        t->wrap_pending = 0;
        break;
    }
    case 'H': case 'f': cup(t, getp(t, 0, 1), getp(t, 1, 1)); break;
    case 'I': {
        int n = getp(t, 0, 1);
        for (int i = 0; i < n && t->cx < t->cols - 1; i++) {
            int nx = (t->cx / 8 + 1) * 8;
            t->cx = nx < t->cols ? nx : t->cols - 1;
        }
        t->wrap_pending = 0;
        break;
    }
    case 'Z': {
        int n = getp(t, 0, 1);
        for (int i = 0; i < n && t->cx > 0; i++) {
            int nx = ((t->cx - 1) / 8) * 8;
            t->cx = nx;
        }
        t->wrap_pending = 0;
        break;
    }
    case 'J': erase_display(t, getp(t, 0, 0)); break;
    case 'K': erase_line(t, getp(t, 0, 0)); break;
    case 'L': insert_lines(t, getp(t, 0, 1) < 1 ? 1 : getp(t, 0, 1)); break;
    case 'M': delete_lines(t, getp(t, 0, 1) < 1 ? 1 : getp(t, 0, 1)); break;
    case 'P': delete_chars(t, getp(t, 0, 1) < 1 ? 1 : getp(t, 0, 1)); break;
    case 'S': scroll_up_region(t, t->top, t->bottom, getp(t, 0, 1) < 1 ? 1 : getp(t, 0, 1)); break;
    case 'T':
        if (t->nparams <= 1)
            region_down_raw(t, t->top, t->bottom, getp(t, 0, 1) < 1 ? 1 : getp(t, 0, 1));
        break;
    case 'X': erase_cells(t, t->cy, t->cx, t->cx + (getp(t, 0, 1) < 1 ? 1 : getp(t, 0, 1)) - 1); break;
    case 'd': cup(t, getp(t, 0, 1), t->cx + 1); break;
    case 'c':
        if (t->nparams == 0)
            term_write_str(t, "\x1b[?62;22c");
        break;
    case 'b': {
        /* REP: upprepa senaste tecknet. */
        int n = getp(t, 0, 1);
        if (n < 1)
            n = 1;
        if (n > t->cols * t->rows)
            n = t->cols * t->rows;
        uint32_t cp = t->last_cp;
        if (cp != 0) {
            for (int i = 0; i < n; i++)
                term_putc(t, cp);
        }
        break;
    }
    case 'g': break;
    case 'm': sgr(t); break;
    case 'n': do_dsr(t); break;
    case 'r': set_scroll_region(t); break;
    case 's': save_cursor(t); break;
    case 'u': restore_cursor(t); break;
    case 'h': ansi_modes(t, 1); break;
    case 'l': ansi_modes(t, 0); break;
    default: break;
    }
}

static void
csi_finish(Term *t, unsigned char final)
{
    if (t->cur_digits || t->nparams > 0)
        push_param(t);
    t->pstate = PS_GROUND;
    csi_dispatch(t, final);
    csi_reset(t);
}

static void
row_mark(Term *t, uint8_t flag)
{
    if (t->in_alt)
        return;
    Buf *b = &t->main_buf;
    long line = (long)b->count - t->rows + t->cy;
    if (line < 0 || line >= b->count)
        return;
    Cell *l = *lptr(b, (int)line);
    ROWHDR(l)->flags |= flag;
    t->dirty = 1;
}

/* Slutet på ett kommando. Om utdata slutade med radbrytning står markören på
 * en tom rad (där nästa prompt hamnar), så märk raden ovanför i stället. */
static void
row_mark_cmd_end(Term *t)
{
    if (t->in_alt)
        return;
    Buf *b = &t->main_buf;
    long line = (long)b->count - t->rows + t->cy;
    if (line < 0 || line >= b->count)
        return;
    Cell *l = *lptr(b, (int)line);
    if (!(ROWHDR(l)->flags & ROW_MARK_CMD) && t->cx == 0 && line > 0) {
        Cell *row = buf_line(t, b, line);
        int blank = 1;
        for (int x = 0; row != NULL && x < t->cols; x++) {
            if (row[x].ch != 0 && row[x].ch != ' ') {
                blank = 0;
                break;
            }
        }
        if (blank)
            l = *lptr(b, (int)(line - 1));
    }
    ROWHDR(l)->flags |= ROW_MARK_CMD_END;
    t->dirty = 1;
}

static int
hex_val(char c)
{
    if (c >= '0' && c <= '9')
        return c - '0';
    if (c >= 'a' && c <= 'f')
        return c - 'a' + 10;
    if (c >= 'A' && c <= 'F')
        return c - 'A' + 10;
    return -1;
}

static void
osc_set_link(Term *t, const char *uri)
{
    if (uri == NULL || uri[0] == '\0') {
        t->cur_link = 0;
        return;
    }
    int free_slot = -1;
    for (int i = 1; i < 256; i++) {
        if (t->uris[i] == NULL) {
            if (free_slot < 0)
                free_slot = i;
            continue;
        }
        if (strcmp(t->uris[i], uri) == 0) {
            t->cur_link = i;
            return;
        }
    }
    if (free_slot < 0) {
        t->cur_link = 0;
        return;
    }
    char *copy = strdup(uri);
    if (copy == NULL) {
        t->cur_link = 0;
        return;
    }
    t->uris[free_slot] = copy;
    t->cur_link = free_slot;
}

static void
osc_set_progress(Term *t, const char *spec)
{
    /* 9;4;state;progress */
    if (strncmp(spec, "4;", 2) != 0)
        return;
    int state = atoi(spec + 2);
    const char *semi = strchr(spec + 2, ';');
    int val = semi != NULL ? atoi(semi + 1) : 0;
    if (state == 0) {
        t->progress = 0;
        t->progress_state = 0;
    } else if (state == 1 || state == 2 || state == 3) {
        if (val < 0)
            val = 0;
        if (val > 100)
            val = 100;
        t->progress = val;
        t->progress_state = state;
    } else {
        return;
    }
    t->title_dirty = 1;
}

static void
osc_set_cwd(Term *t, const char *rest)
{
    if (strncmp(rest, "file://", 7) != 0)
        return;
    const char *p = rest + 7;
    const char *slash = strchr(p, '/');
    if (slash == NULL)
        return;
    char clean[512];
    int n = 0;
    for (const char *q = slash; *q != '\0' && n < (int)sizeof(clean) - 1; q++) {
        if (*q == '%' && hex_val(q[1]) >= 0 && hex_val(q[2]) >= 0) {
            unsigned char c = (unsigned char)(hex_val(q[1]) * 16 + hex_val(q[2]));
            if (c >= 0x20 && c != 0x7F)
                clean[n++] = (char)c;
            q += 2;
        } else if ((unsigned char)*q >= 0x20 && (unsigned char)*q != 0x7F) {
            clean[n++] = *q;
        }
    }
    clean[n] = '\0';
    if (n > 0 && clean[0] == '/' && strcmp(clean, t->osc_cwd) != 0) {
        snprintf(t->osc_cwd, sizeof(t->osc_cwd), "%s", clean);
        t->title_dirty = 1;
    }
}

/* OSC 52: urklippsförfrågan sparas och hanteras av gränssnittet. */
static void
osc_clip(Term *t, const char *rest)
{
    const char *semi = strchr(rest, ';');
    if (semi == NULL)
        return;
    int sel = 0;
    for (const char *p = rest; p < semi; p++) {
        if (*p == 'p' || *p == 'P')
            sel = 1;
        else if (*p == 'c' || *p == 'C')
            sel = 0;
    }
    const char *b64 = semi + 1;
    if (b64[0] == '?' || b64[0] == '\0')
        return;
    int len = 0;
    unsigned char *buf = lt_b64_decode(b64, strlen(b64), &len);
    if (buf == NULL)
        return;
    if ((size_t)len > t->osc52_max) {
        free(buf);
        return;
    }
    free(t->clip_req);
    t->clip_req = (char *)buf;
    t->clip_req_len = len;
    t->clip_req_sel = sel;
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

static int
osc_color_spec(const char *s, uint32_t *out)
{
    if (s == NULL || out == NULL)
        return 0;
    if (s[0] == '#') {
        if (strlen(s) != 7)
            return 0;
        uint32_t v = color_parse_hex(s, 0);
        *out = v;
        return 1;
    }
    if (strncmp(s, "rgb:", 4) != 0 && strncmp(s, "rgba:", 5) != 0)
        return 0;
    const char *p = strchr(s, ':') + 1;
    unsigned v[3] = {0, 0, 0};
    for (int i = 0; i < 3; i++) {
        int digits = 0;
        while (*p != '\0' && *p != '/') {
            int h = -1;
            if (*p >= '0' && *p <= '9') h = *p - '0';
            else if (*p >= 'a' && *p <= 'f') h = *p - 'a' + 10;
            else if (*p >= 'A' && *p <= 'F') h = *p - 'A' + 10;
            if (h < 0 || digits >= 4)
                return 0;
            v[i] = (v[i] << 4) | (unsigned)h;
            digits++;
            p++;
        }
        if (digits == 0)
            return 0;
        if (digits == 1) v[i] *= 0x11;
        else if (digits == 2) v[i] *= 0x101;
        else if (digits == 3) v[i] *= 0x1001;
        else v[i] &= 0xFF;
        if (i < 2) {
            if (*p != '/')
                return 0;
            p++;
        }
    }
    *out = ((v[0] & 0xFF) << 16) | ((v[1] & 0xFF) << 8) | (v[2] & 0xFF);
    return 1;
}

static void
osc_palette(Term *t, const char *rest)
{
    char buf[1024];
    snprintf(buf, sizeof(buf), "%s", rest);
    char *save = NULL;
    char *idx_s = strtok_r(buf, ";", &save);
    while (idx_s != NULL) {
        char *spec = strtok_r(NULL, ";", &save);
        if (spec == NULL)
            break;
        char *end = NULL;
        long idx = strtol(idx_s, &end, 10);
        if (end != idx_s && idx >= 0 && idx < 16) {
            if (strcmp(spec, "?") == 0) {
                uint32_t c = t->colors[idx];
                char out[96];
                snprintf(out, sizeof(out), "\x1b]4;%ld;rgb:%04x/%04x/%04x\x1b\\", idx,
                         (unsigned)((c >> 16) & 0xFF) * 0x101,
                         (unsigned)((c >> 8) & 0xFF) * 0x101,
                         (unsigned)(c & 0xFF) * 0x101);
                term_write_str(t, out);
            } else {
                uint32_t col = 0;
                if (osc_color_spec(spec, &col)) {
                    t->colors[idx] = col;
                    t->dirty = 1;
                }
            }
        }
        idx_s = strtok_r(NULL, ";", &save);
    }
}

static void
osc_palette_reset(Term *t, const char *rest)
{
    if (rest == NULL || rest[0] == '\0') {
        for (int i = 0; i < 16; i++)
            t->colors[i] = t->default_colors[i];
        t->dirty = 1;
        return;
    }
    char buf[256];
    snprintf(buf, sizeof(buf), "%s", rest);
    char *save = NULL;
    char *tok = strtok_r(buf, ";", &save);
    while (tok != NULL) {
        char *end = NULL;
        long idx = strtol(tok, &end, 10);
        if (end != tok && idx >= 0 && idx < 16) {
            t->colors[idx] = t->default_colors[idx];
            t->dirty = 1;
        }
        tok = strtok_r(NULL, ";", &save);
    }
}

static void
osc_dispatch(Term *t)
{
    if (t->osc == NULL)
        return;
    t->osc[t->osc_len] = '\0';
    char *semi = memchr(t->osc, ';', (size_t)t->osc_len);
    int code = 0;
    const char *rest = "";
    if (semi != NULL) {
        char num[8];
        size_t n = (size_t)(semi - t->osc);
        if (n >= sizeof(num))
            n = sizeof(num) - 1;
        memcpy(num, t->osc, n);
        num[n] = '\0';
        code = atoi(num);
        rest = semi + 1;
    } else if (t->osc_len > 0) {
        code = atoi(t->osc);
    }
    if (code == 0 || code == 2) {
        char clean[256];
        int n = 0;
        for (const char *p = rest; *p != '\0' && n < (int)sizeof(clean) - 1; p++) {
            unsigned char c = (unsigned char)*p;
            if (c < 0x20 || c == 0x7F)
                continue;
            clean[n++] = (char)c;
        }
        clean[n] = '\0';
        /* Trimma */
        while (n > 0 && (clean[n - 1] == ' ' || clean[n - 1] == '\t'))
            clean[--n] = '\0';
        char *p = clean;
        while (*p == ' ' || *p == '\t')
            p++;
        if (p[0] != '\0' && strcmp(p, t->title) != 0) {
            snprintf(t->title, sizeof(t->title), "%s", p);
            t->title_dirty = 1;
        }
    } else if (code == 7) {
        osc_set_cwd(t, rest);
    } else if (code == 8) {
        /* 8;params;URI */
        const char *sp = strchr(rest, ';');
        osc_set_link(t, sp != NULL ? sp + 1 : "");
    } else if (code == 9) {
        if (strncmp(rest, "4;", 2) == 0) {
            osc_set_progress(t, rest);
        } else if (rest[0] != '\0') {
            if (t->title[0] != '\0')
                snprintf(t->notify_title, sizeof(t->notify_title), "%.120s", t->title);
            else
                snprintf(t->notify_title, sizeof(t->notify_title), "LightTerm");
            snprintf(t->notify_body, sizeof(t->notify_body), "%.250s", rest);
            t->notify_pending = 1;
        }
    } else if (code == 777) {
        const char *p = rest;
        if (strncmp(p, "notify;", 7) == 0)
            p += 7;
        const char *sp = strchr(p, ';');
        if (sp != NULL) {
            size_t n = (size_t)(sp - p);
            if (n >= sizeof(t->notify_title))
                n = sizeof(t->notify_title) - 1;
            memcpy(t->notify_title, p, n);
            t->notify_title[n] = '\0';
            snprintf(t->notify_body, sizeof(t->notify_body), "%s", sp + 1);
            t->notify_pending = 1;
        }
    } else if (code == 52) {
        osc_clip(t, rest);
    } else if (code == 4) {
        osc_palette(t, rest);
    } else if (code == 104) {
        osc_palette_reset(t, rest);
    } else if ((code == 10 || code == 11) && strcmp(rest, "?") == 0) {
        uint32_t rgb = t->colors[code == 10 ? COLOR_DEF_FG : COLOR_DEF_BG];
        char buf[64];
        snprintf(buf, sizeof(buf), "\x1b]%d;rgb:%04x/%04x/%04x\x1b\\", code,
                 (unsigned)((rgb >> 16) & 0xFF) * 0x101, (unsigned)((rgb >> 8) & 0xFF) * 0x101,
                 (unsigned)(rgb & 0xFF) * 0x101);
        term_write_str(t, buf);
    } else if (code == 133) {
        if (rest[0] == 'A') {
            t->prompt_state = 1;
            row_mark(t, ROW_MARK_PROMPT);
        } else if (rest[0] == 'C') {
            t->prompt_state = 2;
            row_mark(t, ROW_MARK_CMD);
        } else if (rest[0] == 'D') {
            t->prompt_state = 1;
            int st = 0;
            if (rest[1] == ';' && rest[2] >= '0' && rest[2] <= '9')
                st = atoi(rest + 2);
            t->last_exit = st;
            t->cmd_done_pending = 1;
            row_mark_cmd_end(t);
        }
    }
}

static void
control(Term *t, unsigned char b)
{
    switch (b) {
    case 0x07: t->bell = 1; break;
    case 0x08:
        if (t->wrap_pending)
            t->wrap_pending = 0;
        else if (t->cx > 0)
            t->cx--;
        break;
    case 0x09: {
        int nx = (t->cx / 8 + 1) * 8;
        t->cx = nx < t->cols ? nx : t->cols - 1;
        t->wrap_pending = 0;
        break;
    }
    case 0x0A:
        do_lf(t);
        if (t->lnm)
            t->cx = 0;
        break;
    case 0x0E: t->gl = 1; break;
    case 0x0F: t->gl = 0; break;
    case 0x0B: case 0x0C: do_lf(t); break;
    case 0x0D: t->cx = 0; t->wrap_pending = 0; break;
    default: break;
    }
}

/* Lägger till en byte i OSC-bufferten. OSC 52 får växa upp till osc52_max. */
static void
osc_put_byte(Term *t, unsigned char b)
{
    if (t->osc == NULL)
        return;
    int is52 = t->osc_len >= 2 && t->osc[0] == '5' && t->osc[1] == '2';
    size_t lim = is52 ? t->osc52_max + t->osc52_max / 2 + 256 : 8191;
    if (lim > 16u * 1024u * 1024u)
        lim = 16u * 1024u * 1024u;
    if (t->osc_len >= t->osc_cap - 1) {
        if (!is52 || (size_t)t->osc_cap >= lim)
            return;
        int ncap = t->osc_cap * 2;
        if ((size_t)ncap > lim)
            ncap = (int)lim;
        char *nb = realloc(t->osc, (size_t)ncap);
        if (nb == NULL)
            return;
        t->osc = nb;
        t->osc_cap = ncap;
    }
    if ((size_t)t->osc_len < lim)
        t->osc[t->osc_len++] = (char)b;
}

/* ------------------------------------------------------------------------- */
/* DCS/APC: Sixel, Kitty-bilder och andra strängar                          */
/* ------------------------------------------------------------------------- */

#define LT_STR_MAX (8u * 1024u * 1024u)
#define LT_KITTY_RAW_MAX (24u * 1024u * 1024u)

static void
str_begin(Term *t, unsigned char kind)
{
    t->str_kind = kind;
    t->str_len = 0;
    t->str_drop = 0;
}

static void
str_put(Term *t, unsigned char b)
{
    if (t->str_kind == 0 || t->str_drop)
        return;
    if ((size_t)t->str_len >= LT_STR_MAX) {
        t->str_drop = 1;
        return;
    }
    if (t->str_len + 2 > t->str_cap) {
        int ncap = t->str_cap == 0 ? 1024 : t->str_cap * 2;
        if ((size_t)ncap > LT_STR_MAX)
            ncap = (int)LT_STR_MAX;
        char *ns = realloc(t->str, (size_t)ncap);
        if (ns == NULL) {
            t->str_drop = 1;
            return;
        }
        t->str = ns;
        t->str_cap = ncap;
    }
    t->str[t->str_len++] = (char)b;
}

static void
kitty_reset(Term *t)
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
            char *end = NULL;
            long nv = strtol(eq + 1, &end, 10);
            if (end != eq + 1) {
                v = (int)nv;
                if (found != NULL)
                    *found = 1;
            }
        }
        i = j + 1;
    }
    return v;
}

static void
kitty_handle(Term *t)
{
    if (t->str == NULL || t->str_len <= 1 || t->str[0] != 'G' || t->str_drop) {
        kitty_reset(t);
        return;
    }
    const char *s = t->str + 1;
    size_t slen = (size_t)t->str_len - 1;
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
        kitty_reset(t);
        return;
    }
    if (dlen > 0) {
        if ((size_t)t->kit_len + (size_t)dlen > LT_KITTY_RAW_MAX) {
            free(dec);
            kitty_reset(t);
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
                kitty_reset(t);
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
        kitty_reset(t);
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
        image_add(t, w, h, rgba);
    else
        free(rgba);
    kitty_reset(t);
}

static size_t
hex_encode(const unsigned char *in, size_t len, char *out, size_t outsz)
{
    static const char hx[] = "0123456789abcdef";
    size_t o = 0;
    for (size_t i = 0; i < len && o + 2 < outsz; i++) {
        out[o++] = hx[in[i] >> 4];
        out[o++] = hx[in[i] & 15];
    }
    if (outsz > 0)
        out[o < outsz ? o : outsz - 1] = '\0';
    return o;
}

static int
decrqss_handle(Term *t, const char *req, size_t len)
{
    char out[512];
    size_t o = 0;
    if (len == 1 && req[0] == 'm') {
        o += (size_t)snprintf(out + o, sizeof(out) - o, "\x1bP1$r0");
        if (t->flags & F_BOLD) o += (size_t)snprintf(out + o, sizeof(out) - o, ";1");
        if (t->flags & F_DIM) o += (size_t)snprintf(out + o, sizeof(out) - o, ";2");
        if (t->flags & F_ITALIC) o += (size_t)snprintf(out + o, sizeof(out) - o, ";3");
        if (t->flags & F_UNDER) {
            if (t->ulstyle > 0)
                o += (size_t)snprintf(out + o, sizeof(out) - o, ";4:%d", t->ulstyle + 1);
            else
                o += (size_t)snprintf(out + o, sizeof(out) - o, ";4");
        }
        if (t->flags & F_STRIKE) o += (size_t)snprintf(out + o, sizeof(out) - o, ";9");
        if (t->flags & F_REVERSE) o += (size_t)snprintf(out + o, sizeof(out) - o, ";7");
        if (t->flags & F_ULCOLOR)
            o += (size_t)snprintf(out + o, sizeof(out) - o, ";58:5:%d", t->ulcolor);
        if (t->fg < 8)
            o += (size_t)snprintf(out + o, sizeof(out) - o, ";3%d", t->fg);
        else if (t->fg < 16 && (t->fg & 8))
            o += (size_t)snprintf(out + o, sizeof(out) - o, ";9%d", t->fg - 8);
        if (t->bg < 8)
            o += (size_t)snprintf(out + o, sizeof(out) - o, ";4%d", t->bg);
        else if (t->bg < 16 && (t->bg & 8))
            o += (size_t)snprintf(out + o, sizeof(out) - o, ";10%d", t->bg - 8);
        o += (size_t)snprintf(out + o, sizeof(out) - o, "m\x1b\\");
        term_write_str(t, out);
        return 1;
    }
    if (len >= 1 && req[len - 1] == 'q' && len <= 3) {
        int p = t->cursor_style == 2 ? 4 : t->cursor_style == 3 ? 6 : 2;
        snprintf(out, sizeof(out), "\x1bP1$r%d q\x1b\\", p);
        term_write_str(t, out);
        return 1;
    }
    if (len == 1 && req[0] == 'r') {
        snprintf(out, sizeof(out), "\x1bP1$r%d;%dr\x1b\\", t->top + 1, t->bottom + 1);
        term_write_str(t, out);
        return 1;
    }
    term_write_str(t, "\x1bP0$r\x1b\\");
    return 0;
}

static void
xtgettcap_handle(Term *t, const char *payload, size_t len)
{
    size_t i = 0;
    while (i < len) {
        size_t j = i;
        while (j < len && payload[j] != ';')
            j++;
        size_t hl = j - i;
        char name[64];
        size_t nl = 0;
        int ok = 1;
        for (size_t k = i; k + 1 < j + 1 && k < j; k += 2) {
            int a = hex_val((unsigned char)payload[k]);
            int b = k + 1 < j ? hex_val((unsigned char)payload[k + 1]) : -1;
            if (a < 0 || b < 0 || nl + 1 >= sizeof(name)) {
                ok = 0;
                break;
            }
            name[nl++] = (char)((a << 4) | b);
        }
        name[nl] = '\0';
        if (ok && hl > 0 && (hl % 2) == 0) {
            const char *val = NULL;
            if (strcmp(name, "TN") == 0) val = t->term_name;
            else if (strcmp(name, "Co") == 0) val = "256";
            else if (strcmp(name, "RGB") == 0) val = "8/8/8";
            else if (strcmp(name, "Su") == 0) val = "1";
            else if (strcmp(name, "Ss") == 0) val = "1";
            else if (strcmp(name, "Smulx") == 0) val = "dump";
            else if (strcmp(name, "Setulc") == 0) val = "dump";
            char hname[160], hval[160], out[384];
            hex_encode((const unsigned char *)name, nl, hname, sizeof(hname));
            if (val != NULL) {
                hex_encode((const unsigned char *)val, strlen(val), hval, sizeof(hval));
                snprintf(out, sizeof(out), "\x1bP1+r%s=%s\x1b\\", hname, hval);
            } else {
                snprintf(out, sizeof(out), "\x1bP0+r%s\x1b\\", hname);
            }
            term_write_str(t, out);
        }
        i = j + 1;
    }
}

static void
str_dispatch(Term *t)
{
    if (t->str == NULL || t->str_kind == 0) {
        t->str_kind = 0;
        return;
    }
    if (!t->str_drop && t->str_len > 0) {
        if (t->str_kind == 'P') {
            if (t->str_len >= 2 && t->str[0] == '$' && t->str[1] == 'q') {
                decrqss_handle(t, t->str + 2, (size_t)(t->str_len - 2));
            } else if (t->str_len >= 2 && t->str[0] == '+' && t->str[1] == 'q') {
                xtgettcap_handle(t, t->str + 2, (size_t)(t->str_len - 2));
            } else {
                int qi = -1;
                for (int i = 0; i < t->str_len && i < 32; i++) {
                    char c = t->str[i];
                    if (c == 'q') {
                        qi = i;
                        break;
                    }
                    if (!(c >= '0' && c <= '9') && c != ';' && c != ':' && c != '?')
                        break;
                }
                if (qi >= 0) {
                    int w = 0, h = 0;
                    unsigned char *rgba = NULL;
                    if (lt_image_decode_sixel(t->str + qi + 1, (size_t)(t->str_len - qi - 1),
                                              &w, &h, &rgba, LT_IMAGE_MAX_ONE))
                        image_add(t, w, h, rgba);
                    else
                        free(rgba);
                }
            }
        } else if (t->str_kind == '_') {
            kitty_handle(t);
        }
    }
    t->str_kind = 0;
    t->str_len = 0;
    t->str_drop = 0;
}

static void
feed_byte(Term *t, unsigned char b)
{
    switch (t->pstate) {
    case PS_GROUND:
        if (b == 0x1B) {
            t->pstate = PS_ESC;
        } else if (b < 0x20) {
            control(t, b);
        } else if (b == 0x7F) {
            /* ignorera */
        } else if (b < 0x80) {
            term_putc(t, b);
        } else if ((b & 0xE0) == 0xC0) {
            t->utf8_cp = b & 0x1FU;
            t->utf8_need = 1;
            t->pstate = PS_UTF8;
        } else if ((b & 0xF0) == 0xE0) {
            t->utf8_cp = b & 0x0FU;
            t->utf8_need = 2;
            t->pstate = PS_UTF8;
        } else if ((b & 0xF8) == 0xF0) {
            t->utf8_cp = b & 0x07U;
            t->utf8_need = 3;
            t->pstate = PS_UTF8;
        } else {
            term_putc(t, 0xFFFD);
        }
        break;
    case PS_UTF8:
        if ((b & 0xC0) == 0x80) {
            t->utf8_cp = (t->utf8_cp << 6) | (uint32_t)(b & 0x3F);
            if (--t->utf8_need == 0) {
                t->pstate = PS_GROUND;
                uint32_t cp = t->utf8_cp;
                if (cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF))
                    cp = 0xFFFD;
                term_putc(t, cp);
            }
        } else if (b == 0x1B) {
            term_putc(t, 0xFFFD);
            t->pstate = PS_ESC;
        } else {
            term_putc(t, 0xFFFD);
            t->pstate = PS_GROUND;
            feed_byte(t, b);
        }
        break;
    case PS_ESC:
        if (b == '[') {
            csi_reset(t);
            t->pstate = PS_CSI_ENTRY;
        } else if (b == ']') {
            t->osc_len = 0;
            t->pstate = PS_OSC;
        } else if (b == 'P') {
            str_begin(t, 'P');
            t->pstate = PS_STR;
        } else if (b == '_') {
            str_begin(t, '_');
            t->pstate = PS_STR;
        } else if (b == 'X' || b == '^') {
            str_begin(t, 0);
            t->pstate = PS_STR;
        } else if (b == '(' || b == ')' || b == '*' || b == '+' || b == '#' || b == '%' || b == ' ') {
            t->p_inter = b;
            t->pstate = PS_ESC_INT;
        } else if (b == '7') {
            save_cursor(t);
            t->pstate = PS_GROUND;
        } else if (b == '8') {
            restore_cursor(t);
            t->pstate = PS_GROUND;
        } else if (b == 'D') {
            do_lf(t);
            t->pstate = PS_GROUND;
        } else if (b == 'M') {
            do_ri(t);
            t->pstate = PS_GROUND;
        } else if (b == 'E') {
            t->cx = 0;
            do_lf(t);
            t->pstate = PS_GROUND;
        } else if (b == 'c') {
            term_reset(t);
            t->pstate = PS_GROUND;
        } else if (b == '=') {
            t->app_keypad = 1;
            t->pstate = PS_GROUND;
        } else if (b == '>') {
            t->app_keypad = 0;
            t->pstate = PS_GROUND;
        } else if (b == 0x1B) {
            /* stanna i ESC */
        } else if (b < 0x20) {
            control(t, b);
            t->pstate = PS_GROUND;
        } else {
            t->pstate = PS_GROUND;
        }
        break;
    case PS_ESC_INT:
        if (b == 0x1B) {
            t->pstate = PS_ESC;
        } else if (b >= 0x30 && b <= 0x7E) {
            if (t->p_inter == '#' && b == '8')
                decaln(t);
            else if (t->p_inter == '(')
                t->g0_gfx = (b == '0');
            else if (t->p_inter == ')')
                t->g1_gfx = (b == '0');
            t->pstate = PS_GROUND;
        } else if (b < 0x20) {
            control(t, b);
        }
        break;
    case PS_CSI_ENTRY:
        if (b >= '0' && b <= '9') {
            t->cur_val = b - '0';
            t->cur_digits = 1;
            t->pstate = PS_CSI_PARAM;
        } else if (b == ';' || b == ':') {
            push_param_sub(t, b == ':');
            t->pstate = PS_CSI_PARAM;
        } else if (b == '?' || b == '>' || b == '!' || b == '<' || b == '=') {
            t->p_private = b;
            t->pstate = PS_CSI_PARAM;
        } else if (b >= 0x20 && b <= 0x2F) {
            t->p_inter = b;
            t->pstate = PS_CSI_INT;
        } else if (b >= 0x40 && b <= 0x7E) {
            csi_finish(t, b);
        } else if (b == 0x1B) {
            t->pstate = PS_ESC;
        } else if (b == 0x18 || b == 0x1A) {
            t->pstate = PS_GROUND;
        }
        break;
    case PS_CSI_PARAM:
        if (b >= '0' && b <= '9') {
            if (t->cur_val < 100000)
                t->cur_val = t->cur_val * 10 + (b - '0');
            t->cur_digits = 1;
        } else if (b == ';' || b == ':') {
            push_param_sub(t, b == ':');
        } else if (b >= 0x20 && b <= 0x2F) {
            if (t->cur_digits || t->nparams > 0)
                push_param(t);
            t->p_inter = b;
            t->pstate = PS_CSI_INT;
        } else if (b >= 0x40 && b <= 0x7E) {
            csi_finish(t, b);
        } else if (b == 0x1B) {
            t->pstate = PS_ESC;
        } else if (b == 0x18 || b == 0x1A) {
            t->pstate = PS_GROUND;
        }
        break;
    case PS_CSI_INT:
        if (b >= 0x30 && b <= 0x3F) {
            /* ogiltig blandning; fortsätt ignorera */
        } else if (b >= 0x40 && b <= 0x7E) {
            csi_finish(t, b);
        } else if (b == 0x1B) {
            t->pstate = PS_ESC;
        } else if (b == 0x18 || b == 0x1A) {
            t->pstate = PS_GROUND;
        }
        break;
    case PS_OSC:
        if (b == 0x07) {
            osc_dispatch(t);
            t->pstate = PS_GROUND;
        } else if (b == 0x1B) {
            t->pstate = PS_OSC_ESC;
        } else {
            osc_put_byte(t, b);
        }
        break;
    case PS_OSC_ESC:
        if (b == '\\') {
            osc_dispatch(t);
            t->pstate = PS_GROUND;
        } else {
            t->pstate = PS_OSC;
            if (b != 0x1B)
                osc_put_byte(t, b);
        }
        break;
    case PS_STR:
        if (b == 0x1B) {
            t->pstate = PS_STR_ESC;
        } else if (b == 0x9C) {
            str_dispatch(t);
            t->pstate = PS_GROUND;
        } else if (b == 0x18 || b == 0x1A) {
            t->str_kind = 0;
            t->str_len = 0;
            t->str_drop = 0;
            t->pstate = PS_GROUND;
        } else {
            str_put(t, b);
        }
        break;
    case PS_STR_ESC:
        if (b == '\\') {
            str_dispatch(t);
            t->pstate = PS_GROUND;
        } else if (b == 0x1B) {
            /* stanna i PS_STR_ESC */
        } else if (b == 0x9C) {
            str_dispatch(t);
            t->pstate = PS_GROUND;
        } else {
            t->pstate = PS_STR;
            str_put(t, b);
        }
        break;
    default:
        t->pstate = PS_GROUND;
        break;
    }
}

void
term_feed(Term *t, const char *data, size_t len)
{
    if (len == 0)
        return;
    size_t i = 0;
    while (i < len) {
        unsigned char b = (unsigned char)data[i];
        /* Snabbspår: vanliga ASCII-tecken i normalläge, utan insättning. */
        if (t->pstate == PS_GROUND && b >= 0x20 && b < 0x7F && !t->insert_mode &&
            !(t->gl ? t->g1_gfx : t->g0_gfx)) {
            Cell *l;
            if (t->wrap_pending) {
                t->wrap_pending = 0;
                if (t->autowrap) {
                    wrap_mark(t);
                    t->cx = 0;
                    do_lf(t);
                }
            }
            if (t->cx >= t->cols)
                t->cx = t->cols - 1;
            l = srow(t, t->cy);
            if (t->cx > 0 && (l[t->cx - 1].flags & F_WIDE))
                l[t->cx - 1].flags &= (uint8_t)~F_WIDE;
            if ((l[t->cx].flags & F_WIDE) && t->cx + 1 < t->cols)
                l[t->cx + 1].flags &= (uint8_t)~F_CONT;
            if (t->cx + 1 < t->cols && (l[t->cx + 1].flags & F_CONT))
                l[t->cx + 1].flags &= (uint8_t)~F_CONT;
            l[t->cx].ch = b;
            l[t->cx].fg = t->fg;
            l[t->cx].bg = t->bg;
            l[t->cx].flags = t->flags;
            l[t->cx].link = (uint8_t)t->cur_link;
            l[t->cx].ulstyle = t->ulstyle;
            l[t->cx].ulcolor = t->ulcolor;
            t->last_cp = b;
            t->cx++;
            if (t->cx >= t->cols) {
                t->cx = t->cols - 1;
                if (t->autowrap)
                    t->wrap_pending = 1;
            }
            i++;
            continue;
        }
        feed_byte(t, b);
        i++;
    }
    t->dirty = 1;
}

/* ------------------------------------------------------------------------- */
/* Tangentbord                                                               */
/* ------------------------------------------------------------------------- */

static void
send_csi_tilde(Term *t, int code, int m)
{
    char buf[32];
    if (m == 1)
        snprintf(buf, sizeof(buf), "\x1b[%d~", code);
    else
        snprintf(buf, sizeof(buf), "\x1b[%d;%d~", code, m);
    term_write_str(t, buf);
}

static void
send_cursor_key(Term *t, char final, int m)
{
    char buf[32];
    if (m == 1) {
        if (t->app_cursor)
            snprintf(buf, sizeof(buf), "\x1bO%c", final);
        else
            snprintf(buf, sizeof(buf), "\x1b[%c", final);
    } else {
        snprintf(buf, sizeof(buf), "\x1b[1;%d%c", m, final);
    }
    term_write_str(t, buf);
}

static void
send_ss3(Term *t, char final, int m)
{
    char buf[32];
    if (m == 1)
        snprintf(buf, sizeof(buf), "\x1bO%c", final);
    else
        snprintf(buf, sizeof(buf), "\x1b[1;%d%c", m, final);
    term_write_str(t, buf);
}

void
term_key(Term *t, KeySym ks, const char *utf8, int ulen, unsigned mods)
{
    int shift = (mods & TM_SHIFT) != 0;
    int ctrl = (mods & TM_CTRL) != 0;
    int alt = (mods & TM_ALT) != 0;
    int m = 1 + (shift ? 1 : 0) + (alt ? 2 : 0) + (ctrl ? 4 : 0);
    char seq[8];

    switch (ks) {
    case XK_Up: send_cursor_key(t, 'A', m); return;
    case XK_Down: send_cursor_key(t, 'B', m); return;
    case XK_Right: send_cursor_key(t, 'C', m); return;
    case XK_Left: send_cursor_key(t, 'D', m); return;
    case XK_Home: send_cursor_key(t, 'H', m); return;
    case XK_End: send_cursor_key(t, 'F', m); return;
    case XK_Insert: send_csi_tilde(t, 2, m); return;
    case XK_Delete: send_csi_tilde(t, 3, m); return;
    case XK_Prior: send_csi_tilde(t, 5, m); return;
    case XK_Next: send_csi_tilde(t, 6, m); return;
    case XK_F1: send_ss3(t, 'P', m); return;
    case XK_F2: send_ss3(t, 'Q', m); return;
    case XK_F3: send_ss3(t, 'R', m); return;
    case XK_F4: send_ss3(t, 'S', m); return;
    case XK_F5: send_csi_tilde(t, 15, m); return;
    case XK_F6: send_csi_tilde(t, 17, m); return;
    case XK_F7: send_csi_tilde(t, 18, m); return;
    case XK_F8: send_csi_tilde(t, 19, m); return;
    case XK_F9: send_csi_tilde(t, 20, m); return;
    case XK_F10: send_csi_tilde(t, 21, m); return;
    case XK_F11: send_csi_tilde(t, 23, m); return;
    case XK_F12: send_csi_tilde(t, 24, m); return;
    case XK_BackSpace:
        if (alt)
            term_queue(t, "\x1b", 1);
        term_queue(t, ctrl ? "\x08" : "\x7f", 1);
        return;
    case XK_Tab:
        if (shift)
            term_write_str(t, "\x1b[Z");
        else
            term_queue(t, "\t", 1);
        return;
    case XK_ISO_Left_Tab:
        term_write_str(t, "\x1b[Z");
        return;
    case XK_Return:
    case XK_KP_Enter:
        if (alt)
            term_queue(t, "\x1b", 1);
        term_queue(t, "\r", 1);
        return;
    case XK_Escape:
        term_queue(t, "\x1b", 1);
        return;
    default:
        break;
    }

    /* Kitty-tangentbord och xterm modifyOtherKeys. */
    if ((t->kitty_flags != 0 || t->modify_other_keys > 0) && ks >= 0x20 && ks <= 0x10FFFF) {
        int km = 1 + (shift ? 1 : 0) + (alt ? 2 : 0) + (ctrl ? 4 : 0);
        int kitty = t->kitty_flags;
        if (kitty != 0) {
            int report = ctrl || alt || (shift && ulen == 0) || (kitty & 1) != 0 ||
                         ((kitty & 8) != 0 && ulen > 0);
            if (report) {
                uint32_t cp = (uint32_t)ks;
                if ((ctrl || alt) && cp >= 'A' && cp <= 'Z')
                    cp += 32;
                char kbuf[48];
                if (km > 1)
                    snprintf(kbuf, sizeof(kbuf), "\x1b[%u;%du", cp, km);
                else
                    snprintf(kbuf, sizeof(kbuf), "\x1b[%uu", cp);
                term_queue(t, kbuf, strlen(kbuf));
                return;
            }
        } else if (t->modify_other_keys > 0 &&
                   (ctrl || alt || (shift && t->modify_other_keys >= 2)) && ks >= 0x20 &&
                   ks <= 0x7E) {
            uint32_t cp = (uint32_t)ks;
            if (ctrl && cp >= 'A' && cp <= 'Z')
                cp += 32;
            char kbuf[48];
            snprintf(kbuf, sizeof(kbuf), "\x1b[27;%d;%u~", km, cp);
            term_queue(t, kbuf, strlen(kbuf));
            return;
        }
    }

    /* Ctrl + tangentbordstecken → kontrolltecken */
    if (ctrl && ks >= 0x20 && ks <= 0x7E) {
        int c = (int)ks;
        if (c >= 'a' && c <= 'z')
            c = c - 'a' + 1;
        else if (c >= 'A' && c <= 'Z')
            c = c - 'A' + 1;
        else if (c == ' ')
            c = 0;
        else if (c == '[')
            c = 27;
        else if (c == '\\')
            c = 28;
        else if (c == ']')
            c = 29;
        else if (c == '^')
            c = 30;
        else if (c == '_')
            c = 31;
        else if (c == '?')
            c = 127;
        else if (c == '@')
            c = 0;
        else
            return;
        if (alt)
            term_queue(t, "\x1b", 1);
        seq[0] = (char)c;
        term_queue(t, seq, 1);
        return;
    }

    if (alt && !ctrl && ks >= 0x80) {
        /* Alt + specialtecken utan text: skicka ESC och sedan texten. */
    }

    if (ulen > 0 && utf8 != NULL) {
        if (alt)
            term_queue(t, "\x1b", 1);
        term_queue(t, utf8, (size_t)ulen);
        return;
    }

    /* Sifferknappsats och enstaka specialtecken */
    if (ks >= XK_KP_0 && ks <= XK_KP_9) {
        seq[0] = (char)('0' + (ks - XK_KP_0));
        term_queue(t, seq, 1);
        return;
    }
    if (ks == XK_KP_Add) { term_queue(t, "+", 1); return; }
    if (ks == XK_KP_Subtract) { term_queue(t, "-", 1); return; }
    if (ks == XK_KP_Multiply) { term_queue(t, "*", 1); return; }
    if (ks == XK_KP_Divide) { term_queue(t, "/", 1); return; }
    if (ks == XK_KP_Decimal) { term_queue(t, ".", 1); return; }
    if (ks == XK_KP_Separator) { term_queue(t, ",", 1); return; }
}

/* ------------------------------------------------------------------------- */
/* Inklistring                                                               */
/* ------------------------------------------------------------------------- */

void
term_paste(Term *t, const char *text, size_t len)
{
    if (len == 0)
        return;
    char *buf = malloc(len + 1);
    if (buf == NULL)
        return;
    size_t n = 0;
    for (size_t i = 0; i < len; i++) {
        unsigned char c = (unsigned char)text[i];
        if (c == '\r') {
            if (i + 1 < len && text[i + 1] == '\n')
                i++;
            buf[n++] = '\r';
        } else if (c == '\n') {
            buf[n++] = '\r';
        } else if (c == '\t') {
            buf[n++] = '\t';
        } else if (c < 0x20 || c == 0x7F) {
            /* hoppa över övriga kontrolltecken */
        } else {
            buf[n++] = (char)c;
        }
    }
    if (t->bracketed_paste) {
        term_write_str(t, "\x1b[200~");
        term_queue(t, buf, n);
        term_write_str(t, "\x1b[201~");
    } else {
        term_queue(t, buf, n);
    }
    free(buf);
}

/* ------------------------------------------------------------------------- */
/* Mus                                                                       */
/* ------------------------------------------------------------------------- */

int
term_mouse_active(const Term *t)
{
    return t->mouse_mode != 0;
}

void
term_mouse(Term *t, int button, int press, int col, int row, unsigned mods)
{
    if (t->mouse_mode == 0)
        return;
    if (col < 0)
        col = 0;
    if (row < 0)
        row = 0;
    int b;
    if (button >= 1 && button <= 3)
        b = button - 1;
    else if (button == 4)
        b = 64;
    else if (button == 5)
        b = 65;
    else
        return;
    if (!press && b >= 64)
        return;
    int mm = (mods & TM_SHIFT ? 4 : 0) | (mods & TM_ALT ? 8 : 0) | (mods & TM_CTRL ? 16 : 0);
    char buf[48];
    if (t->mouse_sgr) {
        snprintf(buf, sizeof(buf), "\x1b[<%d;%d;%d%c", b + mm, col + 1, row + 1, press ? 'M' : 'm');
        term_write_str(t, buf);
    } else {
        if (col + 1 > 223 || row + 1 > 223)
            return;
        buf[0] = 0x1b;
        buf[1] = '[';
        buf[2] = 'M';
        buf[3] = (char)(32 + b + mm);
        buf[4] = (char)(33 + col);
        buf[5] = (char)(33 + row);
        term_queue(t, buf, 6);
    }
}

void
term_mouse_motion(Term *t, int button_down, int col, int row, unsigned mods)
{
    if (t->mouse_mode != 1002 && t->mouse_mode != 1003)
        return;
    if (t->mouse_mode == 1002 && button_down == 0)
        return;
    if (col < 0)
        col = 0;
    if (row < 0)
        row = 0;
    int cb = 32 + (button_down >= 1 && button_down <= 3 ? button_down - 1 : 3);
    int mm = (mods & TM_SHIFT ? 4 : 0) | (mods & TM_ALT ? 8 : 0) | (mods & TM_CTRL ? 16 : 0);
    char buf[48];
    if (t->mouse_sgr) {
        snprintf(buf, sizeof(buf), "\x1b[<%d;%d;%dM", cb + mm, col + 1, row + 1);
        term_write_str(t, buf);
    } else {
        if (col + 1 > 223 || row + 1 > 223)
            return;
        buf[0] = 0x1b;
        buf[1] = '[';
        buf[2] = 'M';
        buf[3] = (char)(cb + mm);
        buf[4] = (char)(33 + col);
        buf[5] = (char)(33 + row);
        term_queue(t, buf, 6);
    }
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
    if (strlen(tmp) >= psz)
        return 0;
    memcpy(path, tmp, strlen(tmp) + 1);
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
