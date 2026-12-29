/* Fuzzning av terminaltolken (term.c).
 *
 * Kör deterministiskt genererade teckenströmmar med många ESC-, CSI-, OSC-,
 * DCS- och UTF-8-sekvenser, blandade med normal text och slumpmässiga
 * storleksändringar. Byggs med AddressSanitizer och UBSan av "make fuzz".
 *
 * Användning: fuzz_term [antal iterationer] [startfrö]
 */
#include "lightterm.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint64_t g_rng = 0x9E3779B97F4A7C15ULL;

static uint32_t
rnd(void)
{
    g_rng ^= g_rng << 13;
    g_rng ^= g_rng >> 7;
    g_rng ^= g_rng << 17;
    return (uint32_t)(g_rng >> 16);
}

static uint32_t
rnd_range(uint32_t lo, uint32_t hi)
{
    return lo + rnd() % (hi - lo + 1);
}

/* Kända och besvärliga sekvenser som ofta förekommer i riktiga program. */
static const char *const corpus[] = {
    "\x1b[?1049h\x1b[?1049l",
    "\x1b[?2004h\x1b[?2004l",
    "\x1b[?1000h\x1b[?1006h\x1b[?1002h\x1b[?1003h\x1b[?1006l\x1b[?1000l",
    "\x1b[38;2;255;128;0m\x1b[48;5;196mtruecolor\x1b[0m",
    "\x1b[38;2;1;2m\x1b[38;5m\x1b[38;5;999m\x1b[m",
    "\x1b[2J\x1b[3J\x1b[H\x1b[1;1H\x1b[999;999H\x1b[0;0H",
    "\x1b[1;5r\x1b[2S\x1b[2T\x1b[r\x1b[L\x1b[M\x1b[P\x1b[@\x1b[X",
    "\x1b[?6h\x1b[?6l\x1b[?7l\x1b[?7h\x1b[?25l\x1b[?25h",
    "\x1b[?1004h\x1b[?1004$p\x1b[?2004$p\x1b[4$p\x1b[?9999$p",
    "\x1b[4 q\x1b[6 q\x1b[0 q\x1b[2 q",
    "\x1b(0lqqk\x1b(Bx\x1b)0\x0el\x0f",
    "\x1b#8\x1b[3b\x1b[100b\x1b[999999b",
    "\x1b]0;title\x07\x1b]2;t2\x1b\\\x1b]52;c;aGVsbG8=\x07\x1b]52;p;?\x07",
    "\x1b]52;c;!!!\x07\x1b]52;;YQ==\x07",
    "\x1b]8;;https://example.com\x1b\\länk\x1b]8;;\x1b\\",
    "\x1b]7;file://v%C3%A4g/tmp\x07\x1b]9;4;1;50\x07\x1b]9;4;2;100\x07",
    "\x1b]10;?\x07\x1b]11;?\x07\x1b]133;A\x07\x1b]133;C\x07\x1b]133;D\x07",
    "\x1b[>c\x1b[c\x1b[5n\x1b[6n\x1b[?6n\x1b[?5n",
    "\x1b[1;2;3;4;5;6;7;8;9;10;11;12;13;14;15;16;17;18;19;20;21;22;23;24;25m",
    "\x1bP1$r0m\x1b\\\x1b_apc\x1b\\\x1b^pm\x1b\\\x1bXsos\x1b\\",
    "\x1b[?1h\x1b=\x1b[?1l\x1b>",
    "\r\n\t\b\x07\x00\x0e\x0fline",
    "hej åäö € 😀 中文 ｶﾅ \xF0\x9F\x91\xA8\xE2\x80\x8D\xF0\x9F\x91\xA9",
    "\xff\xfe\xc3\x28\xe2\x82\xf0\x9f\x98\x80\xed\xa0\x80\xf4\x90\x80\x80",
    "a\x1b[1;2;3;4;5;6;7;8;9;10;11;12b",
    "\x1b[?1049h\x1b[2Jlots of alt screen text\r\n\x1b[?1049l",
    "\x1bPq#0;2;100;0;0#0~~\x1b\\",
    "\x1bPq#0;2;100;0;0#0!999999~-!5~\x1b\\",
    "\x1bPq\"1;1;1;1#1!10~\x1b\\\x1bPq#0!3~\x1b\\",
    "\x1b_Ga=T,f=24,s=2,v=2;/wAAAP8AAAD/////\x1b\\",
    "\x1b_Ga=T,f=100,m=1;iVBORw0KGgo\x1b\\\x1b_Gm=0;AAAA\x1b\\",
    "\x1b_Ga=T,f=32,s=2,v=2;////AAAA\x1b\\\x1b_Ga=T,f=24;!!\x1b\\",
    "\x1b[4:0m\x1b[4:1m\x1b[4:5m\x1b[21m\x1b[24m\x1b[58:5:3m\x1b[58:2::1:2:3m\x1b[59m",
    "\x1b[58;5;1m\x1b[58;2;1;2;3m\x1b[58:2:1:2m\x1b[4:99m",
    "\x1b]4;1;?\x07\x1b]4;1;#ff0000;2;rgb:00/f/f\x07\x1b]104;1\x07\x1b]104\x07",
    "\x1b]4;bad;\x07\x1b]4;999;rgb:zz\x07\x1b]104;bad;99\x07",
    "\x1bP$qm\x1b\\\x1bP$q q\x1b\\\x1bP$q\x1b\\",
    "\x1bP+q544e\x1b\\\x1bP+q436f;5a5a;52;5353\x1b\\\x1bP+q\x1b\\\x1bP+qzz\x1b\\",
};

static void
exercise(Term *t)
{
    /* Blanda läsning av rader, markering, sökning och komprimering. */
    long count = term_line_count(t);
    if (count > 0) {
        long line = (long)(rnd() % (uint32_t)count);
        char buf[256];
        int cmap[64];
        (void)term_line_text(t, line, buf, (int)sizeof(buf), cmap, 64);
        Cell *cells = term_line(t, line);
        if (cells != NULL)
            (void)term_word_start(cells, t->cols, (int)(rnd() % (uint32_t)t->cols));
        if ((rnd() & 7) == 0) {
            term_sel_start(t, line, (int)(rnd() % (uint32_t)t->cols), (int)(rnd() % 3));
            term_sel_update(t, (long)(rnd() % (uint32_t)count), (int)(rnd() % (uint32_t)t->cols));
            char *txt = NULL;
            int n = term_sel_text(t, &txt);
            free(txt);
            (void)n;
            term_sel_clear(t);
        }
        if ((rnd() & 15) == 0) {
            long top = term_top_line(t);
            (void)term_prompt_jump(t, top, (rnd() & 1) ? 1 : -1);
            char *out = NULL;
            (void)term_cmd_output(t, &out);
            free(out);
        }
        if ((rnd() & 31) == 0)
            (void)term_compact(t, 64);
        if ((rnd() & 31) == 1)
            term_scroll_to(t, (int)(rnd_range(0, 200)));
    }
}

static void
run_case(uint32_t iters)
{
    Term t;
    int cols = (int)rnd_range(1, 120);
    int rows = (int)rnd_range(1, 40);
    int sb = (int)rnd_range(0, 2000);
    term_init(&t, cols, rows, sb);

    for (uint32_t i = 0; i < iters; i++) {
        /* Slumpmässig storleksändring ibland */
        if ((rnd() & 31) == 0)
            term_set_size(&t, (int)rnd_range(1, 160), (int)rnd_range(1, 60));

        unsigned kind = rnd() % 10;
        if (kind < 4) {
            /* Arkiverad sekvens */
            const char *s = corpus[rnd() % (sizeof(corpus) / sizeof(corpus[0]))];
            size_t len = strlen(s);
            /* dela upp i slumpmässiga bitar så att tillståndsmaskinen prövas */
            size_t off = 0;
            while (off < len) {
                size_t chunk = rnd_range(1, 7);
                if (off + chunk > len)
                    chunk = len - off;
                term_feed(&t, s + off, chunk);
                off += chunk;
            }
            char *sel = NULL;
            (void)term_sel_text(&t, &sel);
            free(sel);
        } else if (kind < 6) {
            /* Slumpmässig bytesström */
            unsigned char buf[64];
            size_t len = rnd_range(1, sizeof(buf));
            for (size_t j = 0; j < len; j++) {
                unsigned r = rnd() % 100;
                if (r < 40)
                    buf[j] = (unsigned char)rnd_range(0x20, 0x7E);
                else if (r < 55)
                    buf[j] = 0x1B;
                else if (r < 70)
                    buf[j] = (unsigned char)rnd_range(0, 0x1F);
                else if (r < 80)
                    buf[j] = (unsigned char)rnd_range(0x80, 0xFF);
                else if (r < 90) {
                    static const char meta[] = "[]();?$#>'\" 0123456789mHJKhlqsbP@XSTLMc";
                    buf[j] = (unsigned char)meta[rnd() % (sizeof(meta) - 1)];
                }
                else
                    buf[j] = 0x07;
            }
            term_feed(&t, (const char *)buf, len);
        } else if (kind == 6) {
            /* Slumpmässig CSI-sekvens med många parametrar */
            char buf[160];
            int n = snprintf(buf, sizeof(buf), "\x1b[%c", (rnd() & 1) ? '?' : (rnd() & 1) ? '>' : '[');
            if (buf[n - 1] == '[')
                n--;
            int np = (int)rnd_range(0, 12);
            for (int p = 0; p < np; p++)
                n += snprintf(buf + n, sizeof(buf) - (size_t)n, "%s%u", p ? ";" : "",
                              rnd() % 100000);
            const char finals[] = "ABCDEFGHIJKLMPSTXZ@`abcdefghlmnqrsu$'\" !";
            if (rnd() & 1)
                buf[n++] = (rnd() & 1) ? ' ' : '$';
            buf[n++] = finals[rnd() % (strlen(finals))];
            term_feed(&t, buf, (size_t)n);
        } else if (kind == 7) {
            /* Slumpmässig OSC-sekvens */
            char buf[256];
            int n = snprintf(buf, sizeof(buf), "\x1b]%u;", rnd() % 140);
            int np = (int)rnd_range(0, 16);
            for (int p = 0; p < np && n < (int)sizeof(buf) - 8; p++) {
                const char *alphabet = "abcXYZ0123456789;:/?%#.-_=";
                buf[n++] = alphabet[rnd() % strlen(alphabet)];
            }
            if (rnd() & 1)
                buf[n++] = 0x07;
            else {
                buf[n++] = 0x1B;
                buf[n++] = '\\';
            }
            term_feed(&t, buf, (size_t)n);
        } else if (kind == 8) {
            /* Klistra in slumpmässig text */
            char buf[128];
            size_t len = rnd_range(1, sizeof(buf));
            for (size_t j = 0; j < len; j++) {
                unsigned r = rnd() % 10;
                buf[j] = r < 7 ? (char)rnd_range(0x20, 0x7E) : r == 7 ? '\n' : r == 8 ? '\r' : '\t';
            }
            term_paste(&t, buf, len);
            (void)term_flush(&t);
        } else {
            /* Tangentbord och mus */
            static const KeySym keys[] = {XK_Up, XK_Down, XK_Left, XK_Right, XK_Home, XK_End,
                                          XK_F1, XK_F5, XK_F12, XK_Page_Up, XK_Insert, XK_Delete,
                                          XK_Return, XK_Tab, XK_BackSpace, XK_Escape, 'a', 0x20AC};
            KeySym ks = keys[rnd() % (sizeof(keys) / sizeof(keys[0]))];
            unsigned mods = rnd() % 8;
            const char *u8 = ks == 0x20AC ? "\xE2\x82\xAC" : ks == 'a' ? "a" : NULL;
            term_key(&t, ks, u8, u8 ? (ks == 'a' ? 1 : 3) : 0, mods);
            term_mouse(&t, (int)rnd_range(1, 5), (int)(rnd() & 1), (int)rnd_range(0, 200),
                       (int)rnd_range(0, 100), mods);
            term_mouse_motion(&t, (int)rnd_range(0, 3), (int)rnd_range(0, 200),
                              (int)rnd_range(0, 100), mods);
            if ((rnd() & 7) == 0)
                (void)term_flush(&t);
            t.out_len = 0; /* kasta utdata så bufferten inte växer */
        }
        if ((rnd() & 3) == 0)
            exercise(&t);
    }
    term_free(&t);
}

int
main(int argc, char **argv)
{
    uint32_t iters = argc > 1 ? (uint32_t)strtoul(argv[1], NULL, 10) : 2000;
    if (argc > 2)
        g_rng = strtoull(argv[2], NULL, 10) | 1ULL;
    if (iters == 0)
        iters = 1;
    uint32_t cases = iters < 50 ? iters : 50;
    uint32_t per = iters / cases;
    if (per < 1)
        per = 1;
    for (uint32_t c = 0; c < cases; c++)
        run_case(per);
    printf("fuzz_term: %u iterationer i %u fall, frö %llu – inga fel\n", cases * per, cases,
           (unsigned long long)g_rng);
    return 0;
}
