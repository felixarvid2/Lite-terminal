/* Enhetstester för terminalkärnan (term.c). Byggs och körs av "make test". */
#include "lightterm.h"

#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <sys/stat.h>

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
    feed(&t, "\x1b[>4;9m"); /* okänd nivå ignoreras */
    term_key(&t, XK_a, "a", 1, TM_CTRL);
    CHECK(t.out_len == 1 && t.out[0] == 0x01);
    term_free(&t);
}

/* "clear" skickar CSI H, CSI 2 J och CSI 3 J: även historiken ska bort. */
static void
test_clear_history(void)
{
    static const char *const seq[] = {"\x1b[H\x1b[2J\x1b[3J", "\x1b[3J", "\x1b[?3J",
                                      "\x1b[?1049h\x1b[3J\x1b[?1049l"};
    for (int i = 0; i < 4; i++) {
        Term t;
        int idx = 0;
        term_init(&t, 20, 3, 50);
        for (int n = 0; n < 30; n++)
            feed(&t, "hemlig\r\n");
        feed(&t, "a\r\nb\r\nkvar");
        CHECK(term_hist_lines(&t) == 30);
        feed(&t, seq[i]);
        CHECK(term_hist_lines(&t) == 0);
        CHECK(term_search_count(&t, "hemlig", 0, 0, 0, 0, &idx) == 0);
        /* Bara CSI 2 J tömmer själva skärmen. */
        CHECK(term_search_count(&t, "kvar", 0, 0, 0, 0, &idx) == (i == 0 ? 0 : 1));
        /* Historiken ska växa som vanligt igen. */
        for (int n = 0; n < 30; n++)
            feed(&t, "ny\r\n");
        CHECK(term_hist_lines(&t) >= 27);
        term_free(&t);
    }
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

static int
has_line(Term *t, const char *want)
{
    long n = term_line_count(t);
    for (long L = 0; L < n; L++) {
        if (line_is(t, L, want))
            return 1;
    }
    return 0;
}

static void
test_reflow(void)
{
    Term t;
    term_init(&t, 10, 4, 20);
    feed(&t, "abcdefghijklmno");
    CHECK(line_is(&t, 0, "abcdefghij"));
    CHECK(line_is(&t, 1, "klmno"));
    CHECK(t.cx == 5 && t.cy == 1);
    term_set_size(&t, 20, 4);
    CHECK(line_is(&t, 0, "abcdefghijklmno"));
    CHECK(t.cx == 15 && t.cy == 0);
    term_set_size(&t, 10, 4);
    CHECK(line_is(&t, 0, "abcdefghij"));
    CHECK(line_is(&t, 1, "klmno"));
    CHECK(t.cx == 5 && t.cy == 1);
    term_free(&t);

    /* En hård radbrytning slås inte ihop med nästa rad. */
    term_init(&t, 10, 4, 20);
    feed(&t, "abc\r\ndef");
    term_set_size(&t, 20, 4);
    CHECK(line_is(&t, 0, "abc"));
    CHECK(line_is(&t, 1, "def"));
    term_free(&t);

    /* Breda tecken flyttas hela till nästa rad. */
    term_init(&t, 7, 3, 10);
    feed(&t, "abcd\xE4\xB8\xAD" "ef"); /* abcd, 中, ef */
    term_set_size(&t, 4, 3);
    CHECK(line_is(&t, 0, "abcd"));
    CHECK(line_is(&t, 1, "中ef"));
    term_set_size(&t, 7, 3);
    CHECK(line_is(&t, 0, "abcd中e"));
    CHECK(line_is(&t, 1, "f"));
    term_free(&t);

    /* Scrollback och komprimerade rader följer också med. */
    term_init(&t, 8, 3, 40);
    feed(&t, "0123456789ABCDEF\r\nsecond line\r\n");
    term_compact(&t, 1000);
    term_set_size(&t, 16, 3);
    CHECK(has_line(&t, "0123456789ABCDEF"));
    CHECK(has_line(&t, "second line"));
    term_free(&t);

    /* Markeringen följer texten vid reflow. */
    term_init(&t, 10, 4, 10);
    feed(&t, "abcdefghijklmno");
    term_sel_start(&t, 1, 0, 0);
    term_sel_update(&t, 1, 4);
    term_set_size(&t, 20, 4);
    char *txt = NULL;
    int len = term_sel_text(&t, &txt);
    CHECK(len == 5 && txt != NULL && memcmp(txt, "klmno", 5) == 0);
    free(txt);
    term_free(&t);
}

static void
test_sync_output(void)
{
    Term t;
    term_init(&t, 20, 5, 10);
    feed(&t, "\x1b[?2026h");
    CHECK(t.sync_output == 1);
    CHECK(term_sync_blocked(&t));
    t.out_len = 0;
    feed(&t, "\x1b[?2026$p");
    CHECK(t.out != NULL &&
          memmem(t.out, (size_t)t.out_len, "\x1b[?2026;1$y", 11) != NULL);
    feed(&t, "\x1b[?2026l");
    CHECK(t.sync_output == 0 && !term_sync_blocked(&t));
    term_free(&t);
}

static void
test_drop_helpers(void)
{
    char *q = lt_shell_quote("/tmp/a.txt");
    CHECK(q != NULL && strcmp(q, "/tmp/a.txt") == 0);
    free(q);
    q = lt_shell_quote("/tmp/my file.txt");
    CHECK(q != NULL && strcmp(q, "'/tmp/my file.txt'") == 0);
    free(q);
    q = lt_shell_quote("it's");
    CHECK(q != NULL && strcmp(q, "'it'\\''s'") == 0);
    free(q);
    q = lt_shell_quote("");
    CHECK(q != NULL && strcmp(q, "''") == 0);
    free(q);

    const char *list =
        "# kommentar\r\nfile:///tmp/my%20file.txt\r\nfile://localhost/tmp/b.txt\r\n";
    int lines = 0;
    char *txt = lt_uris_to_paste(list, strlen(list), &lines);
    CHECK(lines == 2);
    CHECK(txt != NULL && strcmp(txt, "'/tmp/my file.txt'\n/tmp/b.txt") == 0);
    free(txt);
    txt = lt_uris_to_paste("", 0, &lines);
    CHECK(txt != NULL && lines == 0 && txt[0] == '\0');
    free(txt);
}

static void
test_key_protocols(void)
{
    Term t;
    term_init(&t, 20, 4, 10);
    t.out_len = 0;
    term_key(&t, 'a', "a", 1, TM_CTRL);
    CHECK(t.out != NULL && t.out_len == 1 && t.out[0] == 0x01);

    feed(&t, "\x1b[>1u");
    CHECK(t.kitty_flags == 1);
    t.out_len = 0;
    term_key(&t, 'a', "a", 1, TM_CTRL);
    CHECK(t.out != NULL && memmem(t.out, (size_t)t.out_len, "\x1b[97;5u", 7) != NULL);
    t.out_len = 0;
    term_key(&t, 'a', "a", 1, 0);
    CHECK(t.out != NULL && memmem(t.out, (size_t)t.out_len, "\x1b[97u", 5) != NULL);

    feed(&t, "\x1b[>8;2u");
    CHECK(t.kitty_flags == 9);
    t.out_len = 0;
    term_key(&t, 'b', "b", 1, 0);
    CHECK(t.out != NULL && memmem(t.out, (size_t)t.out_len, "\x1b[98u", 5) != NULL);
    t.out_len = 0;
    feed(&t, "\x1b[?u");
    CHECK(t.out != NULL && memmem(t.out, (size_t)t.out_len, "\x1b[?9u", 5) != NULL);
    feed(&t, "\x1b[<1u");
    CHECK(t.kitty_flags == 0);

    feed(&t, "\x1b[>4;1m");
    CHECK(t.modify_other_keys == 1);
    t.out_len = 0;
    term_key(&t, 'a', "a", 1, TM_CTRL);
    CHECK(t.out != NULL && memmem(t.out, (size_t)t.out_len, "\x1b[27;5;97~", 10) != NULL);
    t.out_len = 0;
    feed(&t, "\x1b[?4m");
    CHECK(t.out != NULL && memmem(t.out, (size_t)t.out_len, "\x1b[>4;1m", 7) != NULL);
    feed(&t, "\x1b[>4;0m");
    CHECK(t.modify_other_keys == 0);
    t.out_len = 0;
    term_key(&t, 'a', "a", 1, 0);
    CHECK(t.out != NULL && t.out_len == 1 && t.out[0] == 'a');
    term_free(&t);
}

static void
test_osc52_stream(void)
{
    Term t;
    term_init(&t, 20, 4, 10);
    CHECK(t.osc52_max == 65536);
    size_t blen = 9000;
    char *b64 = malloc(blen + 1);
    char *seq = malloc(blen + 32);
    CHECK(b64 != NULL && seq != NULL);
    for (size_t i = 0; i < blen; i++)
        b64[i] = "QUJD"[i % 4];
    b64[blen] = '\0';
    snprintf(seq, blen + 32, "\x1b]52;c;%s\x1b\\", b64);
    feed(&t, seq);
    CHECK(t.clip_req != NULL && t.clip_req_len == 6750);
    CHECK(t.clip_req != NULL && memcmp(t.clip_req, "AB", 2) == 0);

    term_set_osc52_max(&t, 1024);
    free(t.clip_req);
    t.clip_req = NULL;
    t.clip_req_len = 0;
    feed(&t, seq);
    CHECK(t.clip_req == NULL);

    term_set_osc52_max(&t, 4096);
    feed(&t, "\x1b]52;c;QUJD\x1b\\");
    CHECK(t.clip_req != NULL && t.clip_req_len == 3);
    free(b64);
    free(seq);
    term_free(&t);
}

static void
test_emoji_art(void)
{
    const char *const *rows = NULL;
    CHECK(lt_emoji_art(0x1F600, &rows) && rows != NULL && strlen(rows[0]) == 16);
    CHECK(!lt_emoji_art('A', &rows));
    CHECK(lt_emoji_pixel('Y') == 0xffcc33);
    CHECK(lt_emoji_pixel('.') == 0);
}


/* Indata från den nya kärnan är bytefält utan avslutande nolltecken. */
static void
test_image_slices(void)
{
    const char partial[] = {'#', '1', ';', '2', ';', '9', '9'};
    const char repeat[] = {'!'};
    int w, h;
    unsigned char *rgba = NULL;
    CHECK(!lt_image_decode_sixel(partial, sizeof(partial), &w, &h, &rgba, 1024));
    CHECK(!lt_image_decode_sixel(repeat, sizeof(repeat), &w, &h, &rgba, 1024));
    CHECK(rgba == NULL);
}

static void
test_inline_images(void)
{
    Term t;
    term_init(&t, 20, 4, 10);
    /* Sixel: två röda pixlar (två kolumner, sex rader). */
    feed(&t, "\x1bPq#0;2;100;0;0#0~~\x1b\\");
    CHECK(term_image_count(&t) == 1);
    TermImage *im = term_image_list(&t);
    CHECK(im != NULL && im->w == 2 && im->h == 6);
    if (im != NULL) {
        CHECK(im->rgba[0] == 255 && im->rgba[1] == 0 && im->rgba[2] == 0 && im->rgba[3] == 255);
    }
    /* Kitty råformat RGB 2x2. */
    feed(&t, "\x1b_Ga=T,f=24,s=2,v=2;/wAAAP8AAAD/////\x1b\\");
    CHECK(term_image_count(&t) == 2);
    im = term_image_list(&t);
    CHECK(im != NULL && im->id == 2 && im->w == 2 && im->h == 2 && im->bytes == 16);
    if (im != NULL) {
        CHECK(im->rgba[0] == 255 && im->rgba[1] == 0 && im->rgba[2] == 0 && im->rgba[3] == 255);
        CHECK(im->rgba[4] == 0 && im->rgba[5] == 255 && im->rgba[6] == 0);
        CHECK(im->rgba[12] == 255 && im->rgba[13] == 255 && im->rgba[14] == 255);
    }
    /* Kitty PNG och delade meddelanden. */
    feed(&t, "\x1b_Ga=T,f=100,m=1;");
    feed(&t, "iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAYAAAAfFcSJ");
    feed(&t, "\x1b\\");
    CHECK(term_image_count(&t) == 2);
    feed(&t, "\x1b_Gm=0;");
    feed(&t, "AAAADUlEQVR4nGP4z8DwHwAFAAH/iZk9HQAAAABJRU5ErkJggg==");
    feed(&t, "\x1b\\");
    CHECK(term_image_count(&t) == 3);
    im = term_image_list(&t);
    CHECK(im != NULL && im->w == 1 && im->h == 1 && im->rgba[0] == 255 &&
          im->rgba[1] == 0 && im->rgba[2] == 0 && im->rgba[3] == 255);
    CHECK(term_image_bytes(&t) == 48 + 16 + 4);
    /* Bilden följer med scrollback och tas bort när raden lämnar historiken. */
    t.scrollback = 0;
    term_set_scrollback(&t, 0);
    t.cx = 0;
    feed(&t, "\r\n");
    feed(&t, "\r\n");
    feed(&t, "\r\n");
    feed(&t, "\r\n");
    feed(&t, "\r\n");
    CHECK(term_image_count(&t) == 0);
    CHECK(term_image_bytes(&t) == 0);
    /* Fientlig och för stor data ger inga bilder och inga läckor. */
    feed(&t, "\x1bPq#0;2;100;0;0#0!999999~\x1b\\");
    feed(&t, "\x1b_Ga=T,f=24,s=99999,v=99999;AAAA\x1b\\");
    feed(&t, "\x1b_Ga=T,f=100;notbase64!!\x1b\\");
    CHECK(term_image_count(&t) == 0);
    term_free(&t);
}

static void
test_block_selection(void)
{
    Term t;
    term_init(&t, 10, 3, 10);
    feed(&t, "AB\xe4\xb8\xad" "CD\r\nxy\r\n");
    term_sel_start(&t, 0, 0, 3);
    term_sel_update(&t, 1, 3);
    char *out = NULL;
    int n = term_sel_text(&t, &out);
    CHECK(n > 0 && out != NULL);
    if (out != NULL) {
        CHECK(strcmp(out, "AB\xe4\xb8\xad" "\nxy  ") == 0);
        free(out);
        out = NULL;
    }
    /* Val på en kort rad och en tom rad padderas med blanksteg. */
    term_sel_start(&t, 1, 0, 3);
    term_sel_update(&t, 2, 2);
    n = term_sel_text(&t, &out);
    CHECK(n > 0 && out != NULL);
    if (out != NULL) {
        CHECK(strcmp(out, "xy \n   ") == 0);
        free(out);
        out = NULL;
    }
    /* Omvänd dragning (uppåt och vänster) ger samma rektangel. */
    term_sel_start(&t, 1, 3, 3);
    term_sel_update(&t, 0, 0);
    n = term_sel_text(&t, &out);
    CHECK(n > 0 && out != NULL);
    if (out != NULL) {
        CHECK(strcmp(out, "AB\xe4\xb8\xad" "\nxy  ") == 0);
        free(out);
        out = NULL;
    }
    /* Tom markering ger ingen text. */
    term_sel_clear(&t);
    out = NULL;
    n = term_sel_text(&t, &out);
    CHECK(n == 0 && out == NULL);
    term_free(&t);
}

static void
test_search_count(void)
{
    Term t;
    term_init(&t, 20, 4, 10);
    feed(&t, "foo one\r\nbar foo\r\nnone\r\nfoofoo\r\n");
    int idx = 0;
    int total = term_search_count(&t, "foo", 0, 0, 0, 0, &idx);
    CHECK(total == 4 && idx == 1);
    total = term_search_count(&t, "foo", 0, 0, 1, 4, &idx);
    CHECK(total == 4 && idx == 2);
    total = term_search_count(&t, "foo", 0, 0, 3, 3, &idx);
    CHECK(total == 4 && idx == 4);
    total = term_search_count(&t, "bar", 0, 0, 1, 0, &idx);
    CHECK(total == 1 && idx == 1);
    total = term_search_count(&t, "zzz", 0, 0, 0, 0, &idx);
    CHECK(total == 0 && idx == 0);
    total = term_search_count(&t, "f.o", 0, 1, 0, 0, &idx);
    CHECK(total == 4 && idx == 1);
    CHECK(term_search_count(&t, "(", 0, 1, 0, 0, &idx) == -1);
    term_free(&t);
}

static void
test_editor_links(void)
{
    char tmpl[] = "/tmp/lt-edit-XXXXXX";
    int fd = mkstemp(tmpl);
    CHECK(fd >= 0);
    if (fd >= 0)
        close(fd);
    char uri[160], path[160];
    int line = 0, col = 0;
    snprintf(uri, sizeof(uri), "%s:12:4", tmpl);
    CHECK(lt_link_edit_target(uri, path, sizeof(path), &line, &col) == 1);
    CHECK(strcmp(path, tmpl) == 0 && line == 12 && col == 4);
    snprintf(uri, sizeof(uri), "%s:7", tmpl);
    CHECK(lt_link_edit_target(uri, path, sizeof(path), &line, &col) == 1);
    CHECK(line == 7 && col == 0);
    snprintf(uri, sizeof(uri), "file://%s:9:2", tmpl);
    CHECK(lt_link_edit_target(uri, path, sizeof(path), &line, &col) == 1);
    CHECK(line == 9 && col == 2);
    snprintf(uri, sizeof(uri), "%s:0", tmpl);
    CHECK(lt_link_edit_target(uri, path, sizeof(path), &line, &col) == 0);
    snprintf(uri, sizeof(uri), "%s", tmpl);
    CHECK(lt_link_edit_target(uri, path, sizeof(path), &line, &col) == 0);
    CHECK(lt_link_edit_target("https://example.com:8080/a:3", path, sizeof(path), &line, &col) == 0);
    CHECK(lt_link_edit_target("/tmp/no-such-file-lt:3", path, sizeof(path), &line, &col) == 0);

    char ed[] = "code -w";
    char p1[32], p2[32];
    char *argv[16];
    int argc = lt_editor_args(ed, "/tmp/x.c", 12, 4, p1, sizeof(p1), p2, sizeof(p2), argv, 16);
    CHECK(argc == 5 && strcmp(argv[0], "code") == 0 && strcmp(argv[1], "-w") == 0 &&
          strcmp(argv[2], "+12") == 0 && strcmp(argv[3], "+4") == 0 &&
          strcmp(argv[4], "/tmp/x.c") == 0 && argv[5] == NULL);
    char ed2[] = "vim";
    argc = lt_editor_args(ed2, "/tmp/y.c", 3, 0, p1, sizeof(p1), p2, sizeof(p2), argv, 16);
    CHECK(argc == 3 && strcmp(argv[0], "vim") == 0 && strcmp(argv[1], "+3") == 0 &&
          strcmp(argv[2], "/tmp/y.c") == 0);
    setenv("VISUAL", "vis", 1);
    setenv("EDITOR", "ed", 1);
    CHECK(strcmp(lt_editor_choice("cfg"), "vis") == 0);
    unsetenv("VISUAL");
    CHECK(strcmp(lt_editor_choice("cfg"), "ed") == 0);
    unsetenv("EDITOR");
    CHECK(strcmp(lt_editor_choice("cfg"), "cfg") == 0);
    CHECK(lt_editor_choice("") == NULL);
    unlink(tmpl);

    /* Ett filnamn får inte kunna tolkas som en flagga eller ett kommando. */
    char dir[] = "/tmp/lt-edit-dir-XXXXXX", old[4096];
    CHECK(mkdtemp(dir) != NULL && getcwd(old, sizeof(old)) != NULL && chdir(dir) == 0);
    const char *evil = "+!id";
    fd = open(evil, O_CREAT | O_WRONLY, 0600);
    CHECK(fd >= 0);
    close(fd);
    CHECK(lt_link_edit_target("+!id:1", path, sizeof(path), &line, &col) == 1);
    CHECK(strcmp(path, "./+!id") == 0);
    unlink(evil);
    CHECK(chdir(old) == 0);
    rmdir(dir);
}


static void
test_tab_layout(void)
{
    int want[20], w[20], first = 0;
    for (int i = 0; i < 20; i++)
        want[i] = 180;
    CHECK(lt_tab_layout(want, 1, 400, 0, &first, w) == 1 && w[0] >= 76 && first == 0);
    int want5[5];
    for (int i = 0; i < 5; i++)
        want5[i] = 120;
    first = 0;
    int n = lt_tab_layout(want5, 5, 700, 2, &first, w);
    CHECK(n == 5 && first == 0);
    int sum = 0;
    for (int i = 0; i < 5; i++) {
        CHECK(w[i] >= 46);
        sum += w[i] + 2;
    }
    CHECK(sum <= 700);
    first = 0;
    n = lt_tab_layout(want, 20, 400, 15, &first, w);
    CHECK(n == 8 && first == 8);
    for (int i = 0; i < n; i++)
        CHECK(w[i] >= 46);
    CHECK(15 >= first && 15 < first + n);
    first = 0;
    n = lt_tab_layout(want, 20, 400, 0, &first, w);
    CHECK(n == 8 && first == 0);
    first = 10;
    n = lt_tab_layout(want, 20, 400, 2, &first, w);
    CHECK(first == 2 && n == 8);
    first = 5;
    n = lt_tab_layout(want, 20, 400, -1, &first, w);
    CHECK(first == 5 && n == 8);
    first = 19;
    n = lt_tab_layout(want, 20, 400, -1, &first, w);
    CHECK(first == 12 && n == 8);
    first = 3;
    n = lt_tab_layout(want, 20, 400, 0, &first, w);
    CHECK(first == 0 && n == 8);
    CHECK(lt_tab_layout(want, 0, 400, 0, &first, w) == 0);

    char enc[64], dec[64];
    lt_pct_encode("min flik 100%", enc, sizeof(enc));
    CHECK(strcmp(enc, "min%20flik%20100%25") == 0);
    lt_pct_decode(enc, dec, sizeof(dec));
    CHECK(strcmp(dec, "min flik 100%") == 0);
    CHECK(lt_term_busy(NULL) == 0);
}


static void
test_notifications(void)
{
    Term t;
    term_init(&t, 20, 5, 10);
    feed(&t, "\x1b]9;hello there\x07");
    CHECK(t.notify_pending == 1);
    CHECK(strcmp(t.notify_body, "hello there") == 0);
    t.notify_pending = 0;
    feed(&t, "\x1b]777;notify;Rubrik;Text här\x07");
    CHECK(t.notify_pending == 1);
    CHECK(strcmp(t.notify_title, "Rubrik") == 0);
    CHECK(strcmp(t.notify_body, "Text här") == 0);
    t.notify_pending = 0;
    feed(&t, "\x1b]9;4;2;50\x1b\\");
    CHECK(t.progress_state == 2 && t.progress == 50);
    CHECK(t.notify_pending == 0);
    feed(&t, "\x07");
    CHECK(t.bell == 1);
    long long flash = 1000 + 150;
    CHECK(lt_bell_tick(&flash, 1000) == 1);
    CHECK(lt_bell_tick(&flash, 1149) == 1);
    CHECK(lt_bell_tick(&flash, 1150) == 2);
    CHECK(flash == 0);
    CHECK(lt_bell_tick(&flash, 1160) == 0);
    CHECK(lt_bell_tick(NULL, 1) == 0);

    char dir[] = "/tmp/lt-notify-XXXXXX";
    CHECK(mkdtemp(dir) != NULL);
    char script[512], logp[300];
    snprintf(script, sizeof(script), "%s/notify-send", dir);
    snprintf(logp, sizeof(logp), "%s/log.txt", dir);
    FILE *f = fopen(script, "w");
    CHECK(f != NULL);
    if (f != NULL) {
        fprintf(f, "#!/bin/sh\nprintf '%%s\\n' \"$@\" > '%s'\n", logp);
        fclose(f);
        chmod(script, 0755);
    }
    const char *oldpath = getenv("PATH");
    char newpath[1200];
    snprintf(newpath, sizeof(newpath), "%s:%s", dir, oldpath != NULL ? oldpath : "/usr/bin:/bin");
    setenv("PATH", newpath, 1);
    lt_notify("Titel", "Meddelande");
    int got = 0;
    for (int i = 0; i < 100 && !got; i++) {
        FILE *lf = fopen(logp, "r");
        if (lf != NULL) {
            char buf[512] = "";
            size_t n = fread(buf, 1, sizeof(buf) - 1, lf);
            buf[n] = '\0';
            fclose(lf);
            if (strstr(buf, "Titel") != NULL && strstr(buf, "Meddelande") != NULL)
                got = 1;
        }
        if (!got)
            usleep(10000);
    }
    CHECK(got == 1);

    /* Utan notify-send: gdbus med GVariant-argument som Notify kräver. */
    unlink(script);
    char dbus[512], log2[300];
    snprintf(dbus, sizeof(dbus), "%s/gdbus", dir);
    snprintf(log2, sizeof(log2), "%s/gdbus.txt", dir);
    f = fopen(dbus, "w");
    CHECK(f != NULL);
    if (f != NULL) {
        fprintf(f, "#!/bin/sh\nprintf '%%s\\n' \"$@\" > '%s'\n", log2);
        fclose(f);
        chmod(dbus, 0755);
    }
    lt_notify("Titel", "Meddelande");
    got = 0;
    for (int i = 0; i < 100 && !got; i++) {
        FILE *lf = fopen(log2, "r");
        if (lf != NULL) {
            char buf[2048] = "";
            size_t n = fread(buf, 1, sizeof(buf) - 1, lf);
            buf[n] = '\0';
            fclose(lf);
            if (strstr(buf, "call\n") != NULL && strstr(buf, "--session\n") != NULL &&
                strstr(buf, "--dest\norg.freedesktop.Notifications\n") != NULL &&
                strstr(buf, "--object-path\n/org/freedesktop/Notifications\n") != NULL &&
                strstr(buf, "--method\norg.freedesktop.Notifications.Notify\n") != NULL &&
                strstr(buf, "'LightTerm'\nuint32 0\n''\n'Titel'\n'Meddelande'\n") != NULL &&
                strstr(buf, "@as []\n@a{sv} {}\nint32 -1\n") != NULL &&
                strstr(buf, "dict:string") == NULL)
                got = 1;
        }
        if (!got)
            usleep(10000);
    }
    CHECK(got == 1);
    /* Citattecken och omvänt snedstreck escapas för GVariant-text. */
    unlink(log2);
    lt_notify("Tit'el", "a\\b");
    got = 0;
    for (int i = 0; i < 100 && !got; i++) {
        FILE *lf = fopen(log2, "r");
        if (lf != NULL) {
            char buf[2048] = "";
            size_t n = fread(buf, 1, sizeof(buf) - 1, lf);
            buf[n] = '\0';
            fclose(lf);
            if (strstr(buf, "'Tit\\'el'\n'a\\\\b'\n") != NULL)
                got = 1;
        }
        if (!got)
            usleep(10000);
    }
    CHECK(got == 1);
    if (oldpath != NULL)
        setenv("PATH", oldpath, 1);
    unlink(dbus);
    unlink(log2);
    char notifyp[512], log1[800];
    snprintf(notifyp, sizeof(notifyp), "%s/notify-send", dir);
    snprintf(log1, sizeof(log1), "%s/log.txt", dir);
    unlink(notifyp);
    unlink(log1);
    unlink(script);
    unlink(logp);
    rmdir(dir);
}

static void
test_underline_queries(void)
{
    Term t;
    term_init(&t, 30, 5, 10);
    term_set_theme(&t, theme_get("dark"));
    feed(&t, "\x1b[4:3mA\x1b[4:0mB\x1b[4:5;58:5:2mC\x1b[58:2::10:20:30mD\x1b[59mE\x1b[21mF");
    Cell *l = term_line(&t, 0);
    CHECK(l != NULL);
    CHECK((l[0].flags & F_UNDER) != 0 && l[0].ulstyle == 2);
    CHECK((l[1].flags & F_UNDER) == 0 && l[1].ulstyle == 0);
    CHECK((l[2].flags & F_UNDER) != 0 && l[2].ulstyle == 4);
    CHECK((l[2].flags & F_ULCOLOR) != 0 && l[2].ulcolor == 2);
    CHECK((l[3].flags & F_ULCOLOR) != 0 && t.colors[l[3].ulcolor] == 0x0A141E);
    CHECK((l[4].flags & F_ULCOLOR) == 0);
    CHECK((l[5].flags & F_UNDER) != 0 && l[5].ulstyle == 1);

    uint32_t old1 = t.colors[1];
    t.out_len = 0;
    feed(&t, "\x1b]4;1;#ff0000;2;rgb:00/ff/00;3;rgb:0/0/f\x07");
    CHECK(t.colors[1] == 0xFF0000 && t.colors[2] == 0x00FF00 && t.colors[3] == 0x0000FF);
    feed(&t, "\x1b]4;1;?\x07");
    CHECK(t.out != NULL && memmem(t.out, (size_t)t.out_len, "\x1b]4;1;rgb:ffff/0000/0000", 24) != NULL);
    feed(&t, "\x1b]104;1\x07");
    CHECK(t.colors[1] == old1 && t.colors[2] == 0x00FF00);
    feed(&t, "\x1b]104\x07");
    CHECK(t.colors[2] == t.default_colors[2] && t.colors[3] == t.default_colors[3]);
    feed(&t, "\x1b]4;bad;notacolor;99;#ffffff\x07");

    t.out_len = 0;
    feed(&t, "\x1b[1;4:3;31m\x1bP$qm\x1b\\");
    CHECK(memmem(t.out, (size_t)t.out_len, "\x1bP1$r0", 6) != NULL);
    CHECK(memmem(t.out, (size_t)t.out_len, ";4:3", 4) != NULL);
    CHECK(memmem(t.out, (size_t)t.out_len, "\x1bP1$r0", 6) != NULL);
    CHECK(memmem(t.out, (size_t)t.out_len, ";31m", 4) != NULL);
    t.out_len = 0;
    feed(&t, "\x1b[4 q\x1bP$q q\x1b\\");
    CHECK(memmem(t.out, (size_t)t.out_len, "\x1bP1$r4 q\x1b\\", 10) != NULL);
    t.out_len = 0;
    feed(&t, "\x1bP$qZZ\x1b\\");
    CHECK(memmem(t.out, (size_t)t.out_len, "\x1bP0$r", 5) != NULL);
    t.out_len = 0;
    feed(&t, "\x1bP+q544e\x1b\\");
    CHECK(memmem(t.out, (size_t)t.out_len, "\x1bP1+r544e=787465726d2d323536636f6c6f72", 38) != NULL);
    t.out_len = 0;
    feed(&t, "\x1bP+q436f;5a5a\x1b\\");
    CHECK(memmem(t.out, (size_t)t.out_len, "1+r436f=323536", 14) != NULL);
    CHECK(memmem(t.out, (size_t)t.out_len, "0+r5a5a", 7) != NULL);
    t.out_len = 0;
    feed(&t, "\x1bP+qzz\x1b\\");
    CHECK(t.out_len == 0);

    /* OSC 133: prompt- och kommandoläge med utgångsstatus. */
    CHECK(t.prompt_state == 0 && t.last_exit == 0);
    feed(&t, "\x1b]133;A\x07");
    CHECK(t.prompt_state == 1);
    feed(&t, "\x1b]133;C\x07");
    CHECK(t.prompt_state == 2);
    feed(&t, "\x1b]133;D;7\x07");
    CHECK(t.prompt_state == 1 && t.last_exit == 7 && t.cmd_done_pending == 1);
    feed(&t, "\x1b]133;D\x07");
    CHECK(t.last_exit == 0);
    term_free(&t);
}

static double
cpu_seconds(void)
{
    return (double)clock() / CLOCKS_PER_SEC;
}

/* Fientlig utdata får kosta minne och tid bara upp till en gräns. */
static void
test_output_limits(void)
{
    Term t;
    term_init(&t, 80, 24, 1000);
    double t0 = cpu_seconds();
    for (int i = 0; i < 200; i++)
        feed(&t, "\x1b[999999S");
    CHECK(cpu_seconds() - t0 < 1.0);
    CHECK(term_hist_lines(&t) <= 1000);
    feed(&t, "\x1b[3J\x1b[2J\x1b[Hrad1\x1b[2Hrad2\x1b[S");
    CHECK(term_line(&t, term_line_count(&t) - 24)[3].ch == '2');
    term_free(&t);

    /* Tusentals frågor utan att programmet läser svaren. */
    term_init(&t, 80, 24, 100);
    for (int i = 0; i < 400000; i++)
        term_feed(&t, "\x1b[c", 3);
    CHECK(t.out_len > 0 && t.out_len <= 1100000);
    int full = t.out_len;
    term_paste(&t, "klistrat", 8); /* användarens inmatning släpps alltid fram */
    CHECK(t.out_len == full + 8);
    term_free(&t);

    term_init(&t, 80, 24, 100);
    t0 = cpu_seconds();
    for (int i = 0; i < 20000; i++)
        feed(&t, "\x1bPq#1~\x1b\\");
    CHECK(term_image_count(&t) <= 1024);
    CHECK(cpu_seconds() - t0 < 5.0);
    feed(&t, "\x1b[2J");
    CHECK(term_image_count(&t) == 0);
    CHECK(term_image_bytes(&t) == 0);
    feed(&t, "\x1bPq#1~\x1b\\");
    CHECK(term_image_count(&t) == 1);
    /* En skärm utan bilder i den alternativa bufferten rör inte huvudbilden. */
    feed(&t, "\x1b[?1049h\x1b[2J\x1b[?1049l");
    CHECK(term_image_count(&t) == 1);
    term_free(&t);

    /* En rad som målar över sig själv om och om igen. */
    enum { REP = 20000 };
    char *six = malloc(REP * 7 + 1);
    if (six == NULL)
        abort();
    for (int i = 0; i < REP; i++)
        memcpy(six + i * 7, "!4095~$", 7);
    int w = 0, h = 0;
    unsigned char *rgba = NULL;
    t0 = cpu_seconds();
    (void)lt_image_decode_sixel(six, REP * 7, &w, &h, &rgba, 0);
    CHECK(cpu_seconds() - t0 < 1.0);
    free(rgba);
    free(six);
    /* Bilden får vara lika bred som raden: nästa band ska ändå ritas. */
    const char *full_rows = "\"1;1;10;18#1!10~-!10~-!10~";
    rgba = NULL;
    CHECK(lt_image_decode_sixel(full_rows, strlen(full_rows), &w, &h, &rgba, 0) == 1);
    CHECK(w == 10 && h == 18 && rgba != NULL && rgba[(17 * 10 + 9) * 4 + 3] == 255);
    free(rgba);
}

static void
test_reset_keyboard(void)
{
    Term t;
    term_init(&t, 20, 4, 10);
    feed(&t, "\x1b[>1u\x1b[>4;2m");
    CHECK(t.kitty_flags == 1 && t.modify_other_keys == 2);
    feed(&t, "\x1b" "c");
    CHECK(t.kitty_flags == 0 && t.modify_other_keys == 0);
    feed(&t, "\x1b[<u");
    CHECK(t.kitty_flags == 0);
    term_free(&t);
}

static void
test_search_case(void)
{
    Term t;
    term_init(&t, 40, 4, 10);
    feed(&t, "hello Hello HELLO");
    const char *words[] = {"hello", "Hello", "HELLO"};
    for (int i = 0; i < 3; i++) {
        for (int cs = 0; cs < 2; cs++) {
            LtPat p;
            int n = 0, col = 0, c0 = 0, c1 = 0;
            long line = 0, ol = 0;
            CHECK(lt_pat_prepare(&p, words[i], cs, 0) == 0);
            while (n < 10 && lt_search_find(&t, &p, line, col, 1, &ol, &c0, &c1)) {
                if (ol < line || (ol == line && c0 < col))
                    break;
                n++;
                line = ol;
                col = c0 + 1;
            }
            CHECK(n == (cs ? 1 : 3));
            lt_pat_free(&p);
        }
    }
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
    test_clear_history();
    test_selection();
    test_prompt_output();
    test_reflow();
    test_sync_output();
    test_drop_helpers();
    test_key_protocols();
    test_osc52_stream();
    test_emoji_art();
    test_image_slices();
    test_inline_images();
    test_block_selection();
    test_search_count();
    test_editor_links();
    test_tab_layout();
    test_notifications();
    test_underline_queries();
    test_output_limits();
    test_reset_keyboard();
    test_search_case();
    if (g_fail > 0) {
        fprintf(stderr, "%d av %d kontroller misslyckades\n", g_fail, g_run);
        return 1;
    }
    printf("test_term: %d kontroller godkända\n", g_run);
    return 0;
}
