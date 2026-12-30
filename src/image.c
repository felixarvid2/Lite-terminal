/* LightTerm – avkodning av Sixel-, Kitty- och PNG-bilder.
 * SPDX-License-Identifier: MIT
 */
#include "lightterm.h"

#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <zlib.h>

#define IMG_MAX_DIM 4096
#define IMG_MAX_PIXELS (4u * 1024u * 1024u)
#define IMG_DEFAULT_MAX (16u * 1024u * 1024u)

static int
img_check_size(int w, int h, size_t maxbytes, size_t bytes)
{
    if (w <= 0 || h <= 0 || w > IMG_MAX_DIM || h > IMG_MAX_DIM)
        return 0;
    if ((size_t)w > IMG_MAX_PIXELS / (size_t)h)
        return 0;
    if (maxbytes == 0)
        maxbytes = IMG_DEFAULT_MAX;
    return bytes <= maxbytes;
}

static uint32_t
read_u32be(const unsigned char *p)
{
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3];
}

/* ------------------------------------------------------------------------- */
/* Sixel                                                                     */
/* ------------------------------------------------------------------------- */

typedef struct {
    int capw, h;
    int maxw, maxh;
    int x, y;
    int maxx, maxy;
    int color;
    uint32_t pal[256];
    uint32_t **rows; /* 0xAARRGGBB, NULL = transparent rad */
    size_t painted;  /* målade bildpunkter, även de som målats över */
} SixelCanvas;

/* En bild som målar över sig själv fler gånger än så är inte en bild. */
#define SIXEL_MAX_PAINT (4u * IMG_MAX_PIXELS)

static void
sixel_free(SixelCanvas *c)
{
    if (c->rows != NULL) {
        for (int i = 0; i < c->h; i++)
            free(c->rows[i]);
        free(c->rows);
    }
    memset(c, 0, sizeof(*c));
}

static int
sixel_grow_width(SixelCanvas *c, int need)
{
    if (need <= c->capw)
        return 1;
    if (need > c->maxw)
        return 0;
    int nw = c->capw < 256 ? 256 : c->capw;
    while (nw < need)
        nw *= 2;
    if (nw > c->maxw)
        nw = c->maxw;
    if ((size_t)nw * (size_t)(c->h > 0 ? c->h : 1) > IMG_MAX_PIXELS)
        return 0;
    for (int y = 0; y < c->h; y++) {
        if (c->rows[y] == NULL)
            continue;
        uint32_t *nr = realloc(c->rows[y], sizeof(uint32_t) * (size_t)nw);
        if (nr == NULL)
            return 0;
        memset(nr + c->capw, 0, sizeof(uint32_t) * (size_t)(nw - c->capw));
        c->rows[y] = nr;
    }
    c->capw = nw;
    return 1;
}

static int
sixel_grow_height(SixelCanvas *c, int need)
{
    if (need <= c->h)
        return 1;
    if (need > c->maxh)
        return 0;
    int nh = c->h < 64 ? 64 : c->h;
    while (nh < need)
        nh *= 2;
    if (nh > c->maxh)
        nh = c->maxh;
    if ((size_t)nh * (size_t)c->capw > IMG_MAX_PIXELS)
        return 0;
    uint32_t **nr = realloc(c->rows, sizeof(uint32_t *) * (size_t)nh);
    if (nr == NULL)
        return 0;
    for (int y = c->h; y < nh; y++)
        nr[y] = NULL;
    c->rows = nr;
    c->h = nh;
    return 1;
}

/* Målar en sixel (sex bildpunkter på höjden) rep gånger och flyttar markören.
 * Returnerar 0 när bilden har målat orimligt mycket. */
static int
sixel_run(SixelCanvas *c, int val, int rep)
{
    int x0 = c->x;
    int x1 = rep < c->maxw - x0 ? x0 + rep : c->maxw;
    c->x = x1;
    if (val == 0 || x1 <= x0)
        return 1;
    if (!sixel_grow_width(c, x1)) {
        if (x0 >= c->capw)
            return 1;
        x1 = c->capw;
    }
    for (int b = 0; b < 6; b++) {
        int y = c->y + b;
        if ((val & (1 << b)) == 0 || y >= c->maxh || !sixel_grow_height(c, y + 1))
            continue;
        if (c->rows[y] == NULL) {
            c->rows[y] = calloc((size_t)c->capw, sizeof(uint32_t));
            if (c->rows[y] == NULL)
                continue;
        }
        uint32_t *row = c->rows[y];
        uint32_t px = c->pal[c->color];
        for (int x = x0; x < x1; x++)
            row[x] = px;
        if (x1 - 1 > c->maxx)
            c->maxx = x1 - 1;
        if (y > c->maxy)
            c->maxy = y;
        c->painted += (size_t)(x1 - x0);
    }
    return c->painted <= SIXEL_MAX_PAINT;
}

static int
sixel_parse_num(const char **pp, const char *end, int *out)
{
    const char *p = *pp;
    if (p >= end || *p < '0' || *p > '9') {
        *out = 0;
        return 0;
    }
    long v = 0;
    while (p < end && *p >= '0' && *p <= '9') {
        if (v < 1000000)
            v = v * 10 + (*p - '0');
        p++;
    }
    *pp = p;
    *out = (int)v;
    return 1;
}

int
lt_image_decode_sixel(const char *data, size_t len, int *ow, int *oh,
                      unsigned char **orgba, size_t maxbytes)
{
    if (ow == NULL || oh == NULL || orgba == NULL)
        return 0;
    *ow = *oh = 0;
    *orgba = NULL;
    if (data == NULL || len == 0)
        return 0;
    SixelCanvas c;
    memset(&c, 0, sizeof(c));
    c.maxw = IMG_MAX_DIM;
    c.maxh = IMG_MAX_DIM;
    c.capw = 256;
    for (int i = 0; i < 256; i++) {
        /* Ljusgrå standardpalett tills programmet sätter egna färger. */
        unsigned v = (unsigned)((i * 255) / 255);
        c.pal[i] = 0xFF000000u | (v << 16) | (v << 8) | v;
    }
    const char *p = data;
    const char *end = data + len;
    int bad = 0;
    while (p < end) {
        unsigned char ch = (unsigned char)*p++;
        if (ch == '"') {
            int pan = 0, pad = 0, ph = 0, pv = 0;
            if (p < end && *p >= '0' && *p <= '9') {
                sixel_parse_num(&p, end, &pan);
                if (p < end && *p == ';') { p++; sixel_parse_num(&p, end, &pad); }
                if (p < end && *p == ';') { p++; sixel_parse_num(&p, end, &ph); }
                if (p < end && *p == ';') { p++; sixel_parse_num(&p, end, &pv); }
            }
            (void)pan;
            (void)pad;
            if (ph > 0) {
                if (ph > IMG_MAX_DIM)
                    ph = IMG_MAX_DIM;
                c.maxw = ph;
            }
            if (pv > 0) {
                if (pv > IMG_MAX_DIM)
                    pv = IMG_MAX_DIM;
                c.maxh = pv;
            }
        } else if (ch == '#') {
            int idx = 0, kind = 0;
            if (!sixel_parse_num(&p, end, &idx)) {
                /* ogiltig färg: ignorera */
                while (p < end && *p != ';' && *p != '#' && *p >= '0' && *p <= '9')
                    p++;
                continue;
            }
            if (idx < 0 || idx > 255)
                idx = 0;
            if (p < end && *p == ';') {
                p++;
                if (sixel_parse_num(&p, end, &kind) && kind == 2) {
                    int r = 0, g = 0, b = 0;
                    if (p < end && *p == ';') { p++; sixel_parse_num(&p, end, &r); }
                    if (p < end && *p == ';') { p++; sixel_parse_num(&p, end, &g); }
                    if (p < end && *p == ';') { p++; sixel_parse_num(&p, end, &b); }
                    if (r < 0) r = 0;
                    if (r > 100) r = 100;
                    if (g < 0) g = 0;
                    if (g > 100) g = 100;
                    if (b < 0) b = 0;
                    if (b > 100) b = 100;
                    unsigned rr = (unsigned)(r * 255 / 100);
                    unsigned gg = (unsigned)(g * 255 / 100);
                    unsigned bb = (unsigned)(b * 255 / 100);
                    c.pal[idx] = 0xFF000000u | (rr << 16) | (gg << 8) | bb;
                } else if (kind == 1) {
                    /* HLS stöds inte fullt ut; hoppa över parametrarna. */
                    while (p < end && *p >= '0' && *p <= '9')
                        p++;
                    for (int k = 0; k < 2 && p < end && *p == ';'; k++) {
                        p++;
                        int dummy = 0;
                        sixel_parse_num(&p, end, &dummy);
                    }
                }
            }
            c.color = idx;
        } else if (ch == '!') {
            int rep = 0;
            if (!sixel_parse_num(&p, end, &rep))
                continue;
            if (rep < 1)
                rep = 1;
            if (rep > IMG_MAX_DIM) {
                bad = 1;
                break;
            }
            if (p >= end)
                break;
            unsigned char valch = (unsigned char)*p++;
            int val = (int)valch - '?';
            if (val < 0 || val > 63)
                continue;
            if (!sixel_run(&c, val, rep))
                break;
        } else if (ch == '$') {
            c.x = 0;
        } else if (ch == '-') {
            c.x = 0;
            c.y += 6;
            if (c.y >= c.maxh)
                break;
        } else if (ch >= '?' && ch <= '~') {
            if (!sixel_run(&c, (int)ch - '?', 1))
                break;
        } else {
            /* blanksteg, radbrytningar och okända tecken ignoreras */
        }
    }
    int w = c.maxx + 1, h = c.maxy + 1;
    if (bad || c.maxx < 0 || c.maxy < 0 || c.rows == NULL) {
        sixel_free(&c);
        return 0;
    }
    if (w > c.maxw)
        w = c.maxw;
    if (h > c.maxh)
        h = c.maxh;
    size_t bytes = (size_t)w * (size_t)h * 4;
    if (!img_check_size(w, h, maxbytes, bytes)) {
        sixel_free(&c);
        return 0;
    }
    unsigned char *out = calloc(1, bytes);
    if (out == NULL) {
        sixel_free(&c);
        return 0;
    }
    for (int y = 0; y < h; y++) {
        if (c.rows[y] == NULL)
            continue;
        for (int x = 0; x < w; x++) {
            uint32_t px = c.rows[y][x];
            unsigned a = px >> 24;
            if (a == 0)
                continue;
            unsigned char *d = &out[((size_t)y * (size_t)w + (size_t)x) * 4];
            d[0] = (unsigned char)((px >> 16) & 0xFF);
            d[1] = (unsigned char)((px >> 8) & 0xFF);
            d[2] = (unsigned char)(px & 0xFF);
            d[3] = (unsigned char)a;
        }
    }
    sixel_free(&c);
    *ow = w;
    *oh = h;
    *orgba = out;
    return 1;
}

/* ------------------------------------------------------------------------- */
/* PNG (8-bitars RGB/RGBA, icke-sammanflätad)                                */
/* ------------------------------------------------------------------------- */

int
lt_image_decode_png(const unsigned char *data, size_t len, int *ow, int *oh,
                    unsigned char **orgba, size_t maxbytes)
{
    if (data == NULL || ow == NULL || oh == NULL || orgba == NULL)
        return 0;
    *ow = *oh = 0;
    *orgba = NULL;
    static const unsigned char sig[8] = {137, 80, 78, 71, 13, 10, 26, 10};
    if (len < 33 || memcmp(data, sig, 8) != 0)
        return 0;
    int w = 0, h = 0, depth = 0, type = 0, interlace = 0;
    unsigned char *idat = NULL;
    size_t idat_len = 0, idat_cap = 0;
    size_t pos = 8;
    while (pos + 12 <= len) {
        uint32_t clen = read_u32be(data + pos);
        const unsigned char *typ = data + pos + 4;
        if (clen > len - pos - 12)
            break;
        const unsigned char *chunk = data + pos + 8;
        if (memcmp(typ, "IHDR", 4) == 0 && clen >= 13) {
            w = (int)read_u32be(chunk);
            h = (int)read_u32be(chunk + 4);
            depth = chunk[8];
            type = chunk[9];
            interlace = chunk[12];
        } else if (memcmp(typ, "IDAT", 4) == 0 && clen > 0) {
            if (idat_len + clen > 32u * 1024u * 1024u) {
                free(idat);
                return 0;
            }
            if (idat_len + clen > idat_cap) {
                size_t nc = idat_cap == 0 ? 4096 : idat_cap;
                while (nc < idat_len + clen)
                    nc *= 2;
                unsigned char *ni = realloc(idat, nc);
                if (ni == NULL) {
                    free(idat);
                    return 0;
                }
                idat = ni;
                idat_cap = nc;
            }
            memcpy(idat + idat_len, chunk, clen);
            idat_len += clen;
        } else if (memcmp(typ, "IEND", 4) == 0) {
            break;
        }
        pos += 12 + clen;
    }
    if (w <= 0 || h <= 0 || depth != 8 || interlace != 0 || (type != 2 && type != 6)) {
        free(idat);
        return 0;
    }
    int chans = type == 6 ? 4 : 3;
    size_t rowbytes = (size_t)w * (size_t)chans;
    size_t rawlen = (rowbytes + 1) * (size_t)h;
    if (rawlen > 32u * 1024u * 1024u || w > IMG_MAX_DIM || h > IMG_MAX_DIM ||
        (size_t)w > IMG_MAX_PIXELS / (size_t)h) {
        free(idat);
        return 0;
    }
    size_t outbytes = (size_t)w * (size_t)h * 4;
    if (!img_check_size(w, h, maxbytes, outbytes)) {
        free(idat);
        return 0;
    }
    unsigned char *raw = malloc(rawlen);
    if (raw == NULL) {
        free(idat);
        return 0;
    }
    uLongf dlen = (uLongf)rawlen;
    int zr = uncompress(raw, &dlen, idat, (uLong)idat_len);
    free(idat);
    if (zr != Z_OK || dlen != (uLongf)rawlen) {
        free(raw);
        return 0;
    }
    unsigned char *out = malloc(outbytes);
    if (out == NULL) {
        free(raw);
        return 0;
    }
    unsigned char *prev = calloc(rowbytes, 1);
    if (prev == NULL) {
        free(raw);
        free(out);
        return 0;
    }
    int ok = 1;
    for (int y = 0; y < h && ok; y++) {
        unsigned char *row = raw + (size_t)y * (rowbytes + 1);
        unsigned f = row[0];
        const unsigned char *src = row + 1;
        unsigned char *line = malloc(rowbytes);
        if (line == NULL) {
            ok = 0;
            break;
        }
        for (size_t i = 0; i < rowbytes; i++) {
            unsigned a = i >= (size_t)chans ? line[i - (size_t)chans] : 0;
            unsigned b = prev[i];
            unsigned c = i >= (size_t)chans ? prev[i - (size_t)chans] : 0;
            unsigned v = src[i];
            switch (f) {
            case 0: break;
            case 1: v += a; break;
            case 2: v += b; break;
            case 3: v += (a + b) >> 1; break;
            case 4: {
                int pa = abs((int)b - (int)c);
                int pb = abs((int)a - (int)c);
                int pc = abs((int)a + (int)b - 2 * (int)c);
                unsigned pr = pa <= pb && pa <= pc ? a : (pb <= pc ? b : c);
                v += pr;
                break;
            }
            default: ok = 0; break;
            }
            line[i] = (unsigned char)(v & 255);
        }
        if (!ok) {
            free(line);
            break;
        }
        for (int x = 0; x < w; x++) {
            unsigned char *d = &out[((size_t)y * (size_t)w + (size_t)x) * 4];
            const unsigned char *s = &line[(size_t)x * (size_t)chans];
            d[0] = s[0];
            d[1] = s[1];
            d[2] = s[2];
            d[3] = chans == 4 ? s[3] : 255;
        }
        memcpy(prev, line, rowbytes);
        free(line);
    }
    free(prev);
    free(raw);
    if (!ok) {
        free(out);
        return 0;
    }
    *ow = w;
    *oh = h;
    *orgba = out;
    return 1;
}

/* ------------------------------------------------------------------------- */
/* Kitty råformat (RGB/RGBA)                                                 */
/* ------------------------------------------------------------------------- */

int
lt_image_decode_kitty_raw(int fmt, int w, int h, const unsigned char *data, size_t len,
                          int *ow, int *oh, unsigned char **orgba, size_t maxbytes)
{
    if (ow == NULL || oh == NULL || orgba == NULL)
        return 0;
    *ow = *oh = 0;
    *orgba = NULL;
    if (fmt != 24 && fmt != 32)
        return 0;
    size_t chans = fmt == 32 ? 4 : 3;
    if (w <= 0 || h <= 0)
        return 0;
    size_t need = (size_t)w * (size_t)h * chans;
    if (need > len || need < (size_t)w * (size_t)h)
        return 0;
    size_t outbytes = (size_t)w * (size_t)h * 4;
    if (!img_check_size(w, h, maxbytes, outbytes))
        return 0;
    unsigned char *out = malloc(outbytes);
    if (out == NULL)
        return 0;
    if (chans == 4) {
        memcpy(out, data, outbytes);
    } else {
        for (size_t i = 0, n = (size_t)w * (size_t)h; i < n; i++) {
            out[i * 4 + 0] = data[i * 3 + 0];
            out[i * 4 + 1] = data[i * 3 + 1];
            out[i * 4 + 2] = data[i * 3 + 2];
            out[i * 4 + 3] = 255;
        }
    }
    *ow = w;
    *oh = h;
    *orgba = out;
    return 1;
}
