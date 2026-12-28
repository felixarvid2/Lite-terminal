/* Enhetstester för terminalkärnan (term.c). Byggs och körs av "make test". */
#include "lightterm.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int g_fail = 0;
static int g_run = 0;

#define CHECK(cond)                                                       \
    do {                                                                  \
        g_run++;                                                          \
        if (!(cond)) {                                                    \
            g_fail++;                                                     \
            fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        }                                                                 \
    } while (0)

static void
feed(Term *t, const char *s)
{
    term_feed(t, s, strlen(s));
}

/* Hämtar texten på en logisk rad och jämför med förväntad sträng. */
static int
line_is(Term *t, long line, const char *want)
{
    char buf[512];
    int n = term_line_text(t, line, buf, (int)sizeof(buf), NULL, 0);
    if (n < 0)
        return 0;
    /* Trimma avslutande blanksteg. */
    size_t l = strlen(buf);
    while (l > 0 && buf[l - 1] == ' ')
        buf[--l] = '\0';
    return strcmp(buf, want) == 0;
}

static void
test_utf8(void)
{
    char b[8];
    CHECK(lt_utf8_encode('A', b) == 1 && b[0] == 'A');
    CHECK(lt_utf8_encode(0xE5, b) == 2 && (unsigned char)b[0] == 0xC3 &&
          (unsigned char)b[1] == 0xA5);
    CHECK(lt_utf8_encode(0x20AC, b) == 3);
    CHECK(lt_utf8_encode(0x1F600, b) == 4);
    uint32_t cp = 0;
    int n = 0;
    lt_utf8_decode(b, &cp, &n);
    CHECK(cp == 0x1F600 && n == 4);
    lt_utf8_decode("A", &cp, &n);
    CHECK(cp == 'A' && n == 1);
    lt_utf8_decode("\xFF", &cp, &n);
    CHECK(cp == 0xFFFD && n == 1);
    CHECK(lt_utf8_encode(0x110000, b) == 1 && b[0] == '?');
}

static void
test_width(void)
{
    CHECK(lt_char_width('a') == 1);
    CHECK(lt_char_width(0x0301) == 0);  /* kombinerande accent */
    CHECK(lt_char_width(0x4E2D) == 2);  /* CJK */
    CHECK(lt_char_width(0x1F600) == 2); /* emoji */
    CHECK(lt_char_width(0x1F1E6) == 2); /* regional indikator */
    CHECK(lt_char_width(0x231A) == 2);  /* klocka */
    CHECK(lt_char_width(0x2500) == 1);  /* boxritning */
    CHECK(lt_char_width(0xFE0F) == 0);  /* variation selector */
    CHECK(lt_char_width(0x1FA70) == 2); /* emoji */
}

static void
test_text_helpers(void)
{
    CHECK(!lt_text_has_newline("abc", 3));
    CHECK(lt_text_has_newline("a\nb", 3));
    CHECK(lt_text_has_newline("a\rb", 3));
    CHECK(lt_count_lines("abc", 3) == 0);
    CHECK(lt_count_lines("a\nb", 3) == 1);
    CHECK(lt_count_lines("a\r\nb\r\nc", 7) == 2);
    CHECK(lt_count_lines("\n\n", 2) == 2);

    int len = -1;
    unsigned char *out = lt_b64_decode("aGVsbG8=", 8, &len);
    CHECK(out != NULL && len == 5 && memcmp(out, "hello", 5) == 0 && out[5] == '\0');
    free(out);
    out = lt_b64_decode("YQ==", 4, &len);
    CHECK(out != NULL && len == 1 && out[0] == 'a');
    free(out);
    out = lt_b64_decode("", 0, &len);
    CHECK(out != NULL && len == 0);
    free(out);
    CHECK(lt_b64_decode("not base64!!", 12, &len) == NULL);
}

static void
test_basic_feed(void)
{
    Term t;
    term_init(&t, 20, 5, 10);
    feed(&t, "hello");
    CHECK(line_is(&t, 0, "hello"));
    CHECK(t.cx == 5 && t.cy == 0);
    feed(&t, "\x1b[2;3H");
    CHECK(t.cx == 2 && t.cy == 1);
    feed(&t, "x");
    CHECK(line_is(&t, 1, "  x"));
    feed(&t, "\r\nend");
    CHECK(line_is(&t, 2, "end"));
    CHECK(t.dirty == 1);
    /* Radbrytning och scrollning */
    for (int i = 0; i < 10; i++)
        feed(&t, "line\r\n");
    CHECK(term_line_count(&t) >= 5);
    term_free(&t);
}

static void
test_sgr(void)
{
    Term t;
    term_init(&t, 20, 5, 10);
    feed(&t, "\x1b[1;38;2;10;20;30mA\x1b[0mB");
    Cell *l = term_line(&t, 0);
    CHECK(l != NULL);
    CHECK((l[0].flags & F_BOLD) != 0);
    CHECK(l[0].fg == COLOR_CUSTOM);
    CHECK(t.colors[l[0].fg] == 0x0A141E);
    CHECK(l[1].fg == COLOR_DEF_FG);
    feed(&t, "\x1b[38;5;196mR");
    l = term_line(&t, 0);
    CHECK(l[2].fg >= COLOR_CUSTOM || l[2].fg == 1);
    feed(&t, "\x1b[48;2;1;2;3mG\x1b[7mI\x1b[27m");
    l = term_line(&t, 0);
    CHECK(l[3].fg >= COLOR_CUSTOM);
    CHECK(l[3].bg >= COLOR_CUSTOM && t.colors[l[3].bg] == 0x010203);
    term_free(&t);
}

static void
test_alt_screen(void)
{
    Term t;
    term_init(&t, 20, 5, 10);
    feed(&t, "main");
    feed(&t, "\x1b[?1049h");
    CHECK(t.in_alt == 1);
    feed(&t, "\x1b[Halt");
    CHECK(line_is(&t, 0, "alt"));
    feed(&t, "\x1b[?1049l");
    CHECK(t.in_alt == 0);
    CHECK(line_is(&t, 0, "main"));
    term_free(&t);
}

static void
test_paste(void)
{
    Term t;
    term_init(&t, 20, 5, 10);
    term_paste(&t, "a\nb", 3);
    CHECK(t.out_len == 3 && memcmp(t.out, "a\rb", 3) == 0);
    t.out_len = 0;
    feed(&t, "\x1b[?2004h");
    CHECK(t.bracketed_paste == 1);
    term_paste(&t, "x\r\ny", 4);
    CHECK(t.out_len == 15 && memcmp(t.out, "\x1b[200~x\ry\x1b[201~", 15) == 0);
    term_free(&t);
}

static void
test_osc(void)
{
    Term t;
    term_init(&t, 20, 5, 10);
    feed(&t, "\x1b]2;My Title\x07");
    CHECK(strcmp(t.title, "My Title") == 0);
    feed(&t, "\x1b]7;file://host/tmp/dir\x07");
    CHECK(strcmp(t.osc_cwd, "/tmp/dir") == 0);
    feed(&t, "\x1b]8;;https://example.com\x1b\\link\x1b]8;;\x1b\\");
    CHECK(t.cur_link == 0);
    CHECK(t.uris[1] != NULL && strcmp(t.uris[1], "https://example.com") == 0);

    /* OSC 52: urklippsförfrågan sparas för gränssnittet */
    feed(&t, "\x1b]52;c;aGVsbG8=\x07");
    CHECK(t.clip_req != NULL && t.clip_req_len == 5 &&
          memcmp(t.clip_req, "hello", 5) == 0 && t.clip_req_sel == 0);
    free(t.clip_req);
    t.clip_req = NULL;
    feed(&t, "\x1b]52;p;d29ybGQ=\x07");
    CHECK(t.clip_req != NULL && t.clip_req_len == 5 &&
          memcmp(t.clip_req, "world", 5) == 0 && t.clip_req_sel == 1);
    /* Fråga (?) och ogiltig base64 ska inte ge någon förfrågan */
    feed(&t, "\x1b]52;c;?\x07");
    CHECK(t.clip_req != NULL && t.clip_req_len == 5);
    free(t.clip_req);
    t.clip_req = NULL;
    feed(&t, "\x1b]52;c;!!!!\x07");
    CHECK(t.clip_req == NULL);

    /* OSC 10/11 färgfråga */
    t.out_len = 0;
    term_set_theme(&t, theme_get("dark"));
    feed(&t, "\x1b]11;?\x07");
    CHECK(t.out != NULL && memmem(t.out, (size_t)t.out_len, "rgb:", 4) != NULL);
    term_free(&t);
}

static void
test_mouse(void)
{
    Term t;
    term_init(&t, 20, 5, 10);
    feed(&t, "\x1b[?1000h\x1b[?1006h");
    CHECK(t.mouse_mode == 1000 && t.mouse_sgr == 1);
    CHECK(term_mouse_active(&t));
    term_mouse(&t, 1, 1, 4, 2, 0);
    CHECK(t.out_len == 9 && memcmp(t.out, "\x1b[<0;5;3M", 9) == 0);
    t.out_len = 0;
    term_mouse(&t, 1, 0, 4, 2, TM_SHIFT);
    CHECK(t.out_len == 9 && memcmp(t.out, "\x1b[<4;5;3m", 9) == 0);
    t.out_len = 0;
    term_mouse(&t, 4, 1, 0, 0, 0); /* hjul upp */
    CHECK(t.out_len == 10 && memcmp(t.out, "\x1b[<64;1;1M", 10) == 0);
    /* Rörelserapporter i 1002-läge */
    feed(&t, "\x1b[?1002h");
    t.out_len = 0;
    term_mouse_motion(&t, 0, 1, 1, 0);
    CHECK(t.out_len == 0);
    term_mouse_motion(&t, 1, 1, 1, 0);
    CHECK(t.out_len == 10 && memcmp(t.out, "\x1b[<32;2;2M", 10) == 0);
    /* Klassisk kodning */
    feed(&t, "\x1b[?1006l");
    t.out_len = 0;
    term_mouse(&t, 1, 1, 0, 0, 0);
    CHECK(t.out_len == 6 && t.out[0] == 0x1b && t.out[2] == 'M' &&
          (unsigned char)t.out[3] == 32);
    feed(&t, "\x1b[?1002l\x1b[?1000l");
    CHECK(!term_mouse_active(&t));
    term_free(&t);
}

static void
test_compat(void)
{
    Term t;
    term_init(&t, 20, 5, 10);

    /* DEC specialgrafik i G0 */
    feed(&t, "\x1b(0ql\x1b(Bx");
    Cell *l = term_line(&t, 0);
    CHECK(l[0].ch == 0x2500 && l[1].ch == 0x250C && l[2].ch == 'x');

    /* G1 med SO/SI */
    feed(&t, "\r\n\x1b)0\x0eq\x0fx");
    l = term_line(&t, 1);
    CHECK(l[0].ch == 0x2500 && l[1].ch == 'x');

    /* REP */
    feed(&t, "\r\nab\x1b[3b");
    CHECK(line_is(&t, 2, "abbbb"));

    /* DECSCUSR */
    feed(&t, "\x1b[4 q");
    CHECK(t.cursor_style == 2);
    feed(&t, "\x1b[6 q");
    CHECK(t.cursor_style == 3);
    feed(&t, "\x1b[2 q");
    CHECK(t.cursor_style == 1);

    /* DECRQM: kända och okända lägen */
    t.out_len = 0;
    feed(&t, "\x1b[?2004h\x1b[?2004$p\x1b[?9999$p");
    CHECK(t.out != NULL &&
          memmem(t.out, (size_t)t.out_len, "\x1b[?2004;1$y", 11) != NULL);
    CHECK(memmem(t.out, (size_t)t.out_len, "\x1b[?9999;0$y", 11) != NULL);
    t.out_len = 0;
    feed(&t, "\x1b[4h\x1b[4$p");
    CHECK(t.out != NULL && memmem(t.out, (size_t)t.out_len, "\x1b[4;1$y", 7) != NULL);

    /* Fokusrapportering */
    feed(&t, "\x1b[?1004h");
    CHECK(t.focus_report == 1);
    t.out_len = 0;
    feed(&t, "\x1b[?1004$p");
    CHECK(memmem(t.out, (size_t)t.out_len, "\x1b[?1004;1$y", 11) != NULL);

    /* DECALN och ignorering av okända sekvenser */
    feed(&t, "\x1b#8");
    CHECK(line_is(&t, 0, "EEEEEEEEEEEEEEEEEEEE"));
    feed(&t, "\x1b[999z\x1bPabc\x1b\\\x1b]999;x\x07ok");

    /* Återställning nollar nya lägen */
    feed(&t, "\x1b[?1004h\x1b(0");
    term_reset(&t);
    CHECK(t.focus_report == 0 && t.g0_gfx == 0 && t.cursor_style == 0);
    CHECK(t.clip_req == NULL);
    term_free(&t);
}

static void
test_scrollback_and_keys(void)
{
    Term t;
    term_init(&t, 20, 3, 8);
    for (int i = 0; i < 30; i++) {
        char buf[32];
        snprintf(buf, sizeof(buf), "row%d\r\n", i);
        feed(&t, buf);
    }
    CHECK(term_hist_lines(&t) <= 8);
    CHECK(term_hist_lines(&t) > 0);
    long last = term_line_count(&t) - 1;
    CHECK(line_is(&t, last - 1, "row29"));
    /* Komprimering bevarar texten */
    CHECK(term_compact(&t, 1000) >= 0);
    CHECK(line_is(&t, last - 1, "row29"));

    t.out_len = 0;
    term_key(&t, XK_Up, NULL, 0, 0);
    CHECK(t.out_len == 3 && memcmp(t.out, "\x1b[A", 3) == 0);
    t.out_len = 0;
    feed(&t, "\x1b[?1h");
    term_key(&t, XK_Up, NULL, 0, 0);
    CHECK(t.out_len == 3 && memcmp(t.out, "\x1bOA", 3) == 0);
    t.out_len = 0;
    feed(&t, "\x1b[>4;2m"); /* okänd modifierare ignoreras */
    term_key(&t, XK_a, "a", 1, TM_CTRL);
    CHECK(t.out_len == 1 && t.out[0] == 0x01);
    term_free(&t);
}

static void
test_selection(void)
{
    Term t;
    term_init(&t, 20, 5, 10);
    feed(&t, "abc\r\ndef");
    term_sel_start(&t, 0, 0, 0);
    term_sel_update(&t, 1, 2);
    char *txt = NULL;
    int len = term_sel_text(&t, &txt);
    CHECK(len == 7 && txt != NULL && memcmp(txt, "abc\ndef", (size_t)len) == 0);
    free(txt);
    term_sel_clear(&t);
    CHECK(t.sel_active == 0);
    term_free(&t);
}

static void
test_prompt_output(void)
{
    Term t;
    term_init(&t, 30, 5, 20);
    feed(&t, "\x1b]133;A\x07$ ");
    feed(&t, "\x1b]133;C\x07" "echo hi\r\nhi\r\n");
    feed(&t, "\x1b]133;D\x07");
    const char *p = NULL;
    long top = term_top_line(&t);
    long jumped = term_prompt_jump(&t, top, -1);
    (void)jumped;
    (void)p;
    char *out = NULL;
    int n = term_cmd_output(&t, &out);
    CHECK(n >= 0);
    free(out);
    term_free(&t);
}

int
main(void)
{
    test_utf8();
    test_width();
    test_text_helpers();
    test_basic_feed();
    test_sgr();
    test_alt_screen();
    test_paste();
    test_osc();
    test_mouse();
    test_compat();
    test_scrollback_and_keys();
    test_selection();
    test_prompt_output();
    if (g_fail > 0) {
        fprintf(stderr, "%d av %d kontroller misslyckades\n", g_fail, g_run);
        return 1;
    }
    printf("test_term: %d kontroller godkända\n", g_run);
    return 0;
}
