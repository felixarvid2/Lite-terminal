/* Säkerhetstester för terminalkärnan (term.c) och inställningarna (config.c).
 *
 * Byggs med AddressSanitizer, LeakSanitizer och UBSan av "make security".
 * Testerna prövar fientlig terminalutdata och skadliga inställningsfiler:
 * hyperlänkstabellen (OSC 8), urklippsförfrågningar (OSC 52), styrtecken i
 * titel och arbetskatalog, inklistring, tolkgränser och sanering av config.
 */
#include "lightterm.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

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

static int
has_control(const char *s)
{
    for (const unsigned char *p = (const unsigned char *)s; *p != '\0'; p++) {
        if (*p < 0x20 || *p == 0x7F)
            return 1;
    }
    return 0;
}

static int
theme_known(const char *id)
{
    for (int i = 0; i < theme_count(); i++) {
        if (strcmp(theme_at(i)->id, id) == 0)
            return 1;
    }
    return 0;
}

/* OSC 8: en fientlig program kan skicka tusentals unika URI:er. Tabellen får
 * aldrig svämma över och varje cell ska peka på en giltig post. */
static void
test_osc8_flood(void)
{
    Term t;
    term_init(&t, 40, 10, 200);
    char uri[256];
    for (int i = 0; i < 1500; i++) {
        int n = snprintf(uri, sizeof(uri), "https://example.com/%d/%s", i,
                         "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa");
        feed(&t, "\x1b]8;;");
        term_feed(&t, uri, (size_t)n);
        feed(&t, "\x1b\\X");
        feed(&t, "\x1b]8;;");
        feed(&t, "\x1b\\");
    }
    int used = 0;
    for (int i = 1; i < 256; i++) {
        if (t.uris[i] != NULL) {
            used++;
            CHECK(strlen(t.uris[i]) < 8192);
        }
    }
    CHECK(used > 0 && used <= 255);
    CHECK(t.cur_link >= 0 && t.cur_link < 256);
    if (t.cur_link > 0)
        CHECK(t.uris[t.cur_link] != NULL);

    long count = term_line_count(&t);
    CHECK(count > 0);
    for (long line = 0; line < count; line++) {
        Cell *cells = term_line(&t, line);
        if (cells == NULL)
            continue;
        for (int x = 0; x < t.cols; x++) {
            if (cells[x].link != 0) {
                CHECK(cells[x].link < 256);
                CHECK(t.uris[cells[x].link] != NULL);
            }
        }
    }

    /* Samma URI om och om igen ska återanvända posten, inte fylla tabellen. */
    int before = used;
    for (int i = 0; i < 300; i++) {
        feed(&t, "\x1b]8;;https://example.com/samma\x1b\\Y\x1b]8;;\x1b\\");
    }
    used = 0;
    for (int i = 1; i < 256; i++) {
        if (t.uris[i] != NULL)
            used++;
    }
    CHECK(used == before);
    term_free(&t);
}

/* OSC 8 med mycket lång URI och med inbäddade nolltecken. */
static void
test_osc8_oversized(void)
{
    Term t;
    term_init(&t, 40, 10, 50);
    size_t len = 100000;
    char *big = malloc(len + 1);
    CHECK(big != NULL);
    if (big != NULL) {
        memset(big, 'a', len);
        big[len] = '\0';
        feed(&t, "\x1b]8;;https://example.com/");
        term_feed(&t, big, len);
        feed(&t, "\x1b\\Z\x1b]8;;\x1b\\");
        int used = 0;
        for (int i = 1; i < 256; i++) {
            if (t.uris[i] != NULL) {
                used++;
                CHECK(strlen(t.uris[i]) < 8192);
            }
        }
        CHECK(used <= 255);
        free(big);
    }
    term_free(&t);

    term_init(&t, 20, 5, 10);
    const char with_nul[] = "\x1b]8;;https://e\x00vil\x1b\\x\x1b]8;;\x1b\\";
    term_feed(&t, with_nul, sizeof(with_nul) - 1);
    for (int i = 1; i < 256; i++) {
        if (t.uris[i] != NULL)
            CHECK(strlen(t.uris[i]) < 8192);
    }
    term_free(&t);
}

/* OSC 52 och base64-avkodning. Standard ska urklipp vara avstängt. */
static void
test_osc52(void)
{
    Config c;
    config_set_defaults(&c);
    CHECK(c.allow_osc52 == 0);
    CHECK(c.hyperlinks == 1);

    int len = -1;
    unsigned char *out = lt_b64_decode("aGVsbG8=", 8, &len);
    CHECK(out != NULL && len == 5 && memcmp(out, "hello", 5) == 0 && out[5] == '\0');
    free(out);
    out = lt_b64_decode("AAECAwQFBgcICQoLDA0ODw==", 24, &len);
    CHECK(out != NULL && len == 16 && out[16] == '\0');
    free(out);
    out = lt_b64_decode("", 0, &len);
    CHECK(out != NULL && len == 0 && out[0] == '\0');
    free(out);
    out = lt_b64_decode(" \t\r\n", 4, &len);
    CHECK(out != NULL && len == 0);
    free(out);
    CHECK(lt_b64_decode("AAAA!", 5, &len) == NULL);
    out = lt_b64_decode("====", 4, &len);
    CHECK(out != NULL && len == 0);
    free(out);

    /* Stor indata: avkodningen ska rymmas och nolltermineras. */
    size_t biglen = 3u * 1024u * 1024u;
    char *big = malloc(biglen + 1);
    CHECK(big != NULL);
    if (big != NULL) {
        memset(big, 'A', biglen);
        big[biglen] = '\0';
        out = lt_b64_decode(big, biglen, &len);
        CHECK(out != NULL);
        if (out != NULL) {
            CHECK(len == (int)(biglen / 4 * 3));
            CHECK(out[len] == '\0');
            free(out);
        }
        free(big);
    }

    Term t;
    term_init(&t, 40, 10, 50);
    feed(&t, "\x1b]52;c;aGVsbG8=\x07");
    CHECK(t.clip_req != NULL && t.clip_req_len == 5 &&
          memcmp(t.clip_req, "hello", 5) == 0 && t.clip_req_sel == 0);
    CHECK(t.out_len == 0); /* terminalen svarar inte programmet */

    feed(&t, "\x1b]52;p;d29ybGQ=\x07");
    CHECK(t.clip_req != NULL && t.clip_req_len == 5 &&
          memcmp(t.clip_req, "world", 5) == 0 && t.clip_req_sel == 1);
    free(t.clip_req);
    t.clip_req = NULL;

    /* Inbäddat nolltecken i avkodad text ("A\0B"). */
    feed(&t, "\x1b]52;c;QQBC\x07");
    CHECK(t.clip_req != NULL && t.clip_req_len == 3 && t.clip_req[0] == 'A' &&
          t.clip_req[1] == '\0' && t.clip_req[2] == 'B' && t.clip_req[3] == '\0');
    free(t.clip_req);
    t.clip_req = NULL;

    /* För lång OSC-sekvens: bufferten ska klippas, inte svämma över. */
    feed(&t, "\x1b]52;c;");
    for (int i = 0; i < 20000; i++)
        feed(&t, "QUFB");
    feed(&t, "\x07");
    CHECK(t.clip_req == NULL || t.clip_req_len <= 1024 * 1024);
    free(t.clip_req);
    t.clip_req = NULL;

    feed(&t, "\x1b]52;c;!!!!\x07");
    CHECK(t.clip_req == NULL);
    term_free(&t);
}

/* Inklistrad text får inte kunna smuggla in styrtecken eller ESC-sekvenser. */
static void
test_paste_sanitize(void)
{
    Term t;
    term_init(&t, 40, 5, 10);
    const char evil[] = "ok\x1b]52;c;cHdu\x07\x1b[2J\x7f\x01slut";
    term_paste(&t, evil, sizeof(evil) - 1);
    CHECK(t.out_len > 0);
    for (int i = 0; i < t.out_len; i++) {
        unsigned char c = (unsigned char)t.out[i];
        CHECK(c == '\r' || c == '\t' || (c >= 0x20 && c != 0x7F));
    }
    CHECK(memchr(t.out, 0x1B, (size_t)t.out_len) == NULL);

    t.out_len = 0;
    feed(&t, "\x1b[?2004h");
    term_paste(&t, evil, sizeof(evil) - 1);
    CHECK(t.out_len > 0);
    if (t.out_len >= 12) {
        CHECK(memcmp(t.out, "\x1b[200~", 6) == 0);
        CHECK(memcmp(t.out + t.out_len - 6, "\x1b[201~", 6) == 0);
        for (int i = 6; i < t.out_len - 6; i++) {
            unsigned char c = (unsigned char)t.out[i];
            CHECK(c != 0x1B);
        }
    }
    term_free(&t);
}

/* Tolken ska begränsa parametrar, siffror, titel och arbetskatalog. */
static void
test_parser_limits(void)
{
    Term t;
    term_init(&t, 80, 24, 50);
    feed(&t, "\x1b[");
    for (int i = 0; i < 5000; i++) {
        feed(&t, ";");
        CHECK(t.nparams <= 24);
    }
    feed(&t, "m");

    feed(&t, "\x1b[");
    for (int i = 0; i < 20000; i++)
        feed(&t, "9");
    feed(&t, "H");
    CHECK(t.cx >= 0 && t.cx < t.cols);
    CHECK(t.cy >= 0 && t.cy < t.rows);

    /* Titel: styrtecken ska städas bort och längden begränsas. */
    feed(&t, "\x1b]2;");
    for (int i = 0; i < 300; i++)
        feed(&t, "\x01A\x7f");
    feed(&t, "\x07");
    CHECK(strlen(t.title) < sizeof(t.title));
    CHECK(!has_control(t.title));

    /* Arbetskatalog (OSC 7): även procentkodade styrtecken ska bort. */
    feed(&t, "\x1b]7;file://host/tmp/%1b%0a%07dir\x07");
    CHECK(strlen(t.osc_cwd) < sizeof(t.osc_cwd));
    CHECK(t.osc_cwd[0] == '/');
    CHECK(!has_control(t.osc_cwd));

    /* Procentkodat nolltecken får inte ge trasig sträng. */
    feed(&t, "\x1b]7;file://host/tmp/a%00b\x07");
    CHECK(strlen(t.osc_cwd) < sizeof(t.osc_cwd));
    CHECK(t.osc_cwd[0] == '/');
    term_free(&t);
}

/* Konfigurationsfilen kan vara skadad eller fientlig. Alla värden ska
 * saneras till giltiga intervall och kända id:n. */
static void
test_config_hostile(void)
{
    char tmpl[] = "/tmp/lt-sec-cfg-XXXXXX";
    char *dir = mkdtemp(tmpl);
    CHECK(dir != NULL);
    if (dir == NULL)
        return;
    setenv("XDG_CONFIG_HOME", dir, 1);
    char ldir[512];
    snprintf(ldir, sizeof(ldir), "%s/lightterm", dir);
    mkdir(ldir, 0700);
    char path[600];
    snprintf(path, sizeof(path), "%s/lightterm.ini", ldir);

    FILE *fp = fopen(path, "w");
    CHECK(fp != NULL);
    if (fp != NULL) {
        fprintf(fp, "[appearance]\ntheme=");
        for (int i = 0; i < 500; i++)
            fputc('x', fp);
        fputc('\n', fp);
        fprintf(fp, "font=");
        for (int i = 0; i < 4000; i++)
            fputc('F', fp);
        fputc('\n', fp);
        fprintf(fp, "font_size=99999999\n");
        fprintf(fp, "cursor_shape=evil\n");
        fprintf(fp, "cursor_blink=kanske\n");
        fprintf(fp, "[behavior]\n");
        fprintf(fp, "scrollback=-999\n");
        fprintf(fp, "shell=");
        for (int i = 0; i < 2000; i++)
            fputc('s', fp);
        fputc('\n', fp);
        fprintf(fp, "allow_osc52=true\n");
        fprintf(fp, "restore_session=false\n");
        fprintf(fp, "hyperlinks=false\n");
        fprintf(fp, "language=xx\n");
        fprintf(fp, "[window]\nwidth=99999999\nheight=-5\n");
        fprintf(fp, "#");
        for (int i = 0; i < 5000; i++)
            fputc('c', fp);
        fputc('\n', fp);
        fputs("okänd rad utan likhetstecken\n", fp);
        fwrite("theme=dark\0junk\n", 1, 16, fp);
        fclose(fp);
    }
    Config c;
    config_load(&c);
    CHECK(theme_known(c.theme));
    CHECK(c.font_family[0] != '\0' && strlen(c.font_family) < sizeof(c.font_family));
    CHECK(c.font_size >= 6 && c.font_size <= 48);
    CHECK(c.scrollback >= 0 && c.scrollback <= 200000);
    CHECK(strcmp(c.cursor_shape, "block") == 0 || strcmp(c.cursor_shape, "ibeam") == 0 ||
          strcmp(c.cursor_shape, "underline") == 0);
    CHECK(strcmp(c.language, "auto") == 0 || strcmp(c.language, "en") == 0 ||
          strcmp(c.language, "sv") == 0);
    CHECK(c.window_width >= 420 && c.window_width <= 10000);
    CHECK(c.window_height >= 280 && c.window_height <= 10000);
    CHECK(strlen(c.shell) < sizeof(c.shell));
    CHECK(strchr(c.shell, '\n') == NULL && strchr(c.shell, '\r') == NULL);
    CHECK(c.allow_osc52 == 1);
    CHECK(c.restore_session == 0);
    CHECK(c.hyperlinks == 0);

    /* Spara och läs tillbaka: värdena ska fortfarande vara giltiga. */
    CHECK(config_save(&c) == 1);
    Config d;
    config_load(&d);
    CHECK(theme_known(d.theme));
    CHECK(d.font_size == c.font_size);
    CHECK(d.scrollback == c.scrollback);
    CHECK(strcmp(d.language, c.language) == 0);
    CHECK(d.allow_osc52 == 1);
    CHECK(d.restore_session == 0);
}

/* Inline-bilder: fientliga dekodare, minnesgränser och återhämtning. */
static void
test_image_hostile(void)
{
    Term t;
    term_init(&t, 40, 10, 100);
    /* För långa och trasiga sexel- och kitty-strömmar avvisas. */
    feed(&t, "\x1bPq#0;2;100;0;0#0!999999~\x1b\\");
    feed(&t, "\x1bPq\"1;1;1;1#0!100000000~\x1b\\");
    feed(&t, "\x1bPq\"1;1;1;1\x1b\\");
    feed(&t, "\x1b_Ga=T,f=24,s=100000,v=100000;AAAA\x1b\\");
    feed(&t, "\x1b_Ga=T,f=32,s=10,v=10;!!!\x1b\\");
    feed(&t, "\x1b_Ga=T,f=100;notpng\x1b\\");
    CHECK(term_image_count(&t) == 0);
    /* Delat meddelande avbrutet av en ny bild får inte läcka eller hänga. */
    feed(&t, "\x1b_Ga=T,f=24,m=1,s=2,v=2;AAAA");
    feed(&t, "\x1b\\\x1bPq#0;2;0;100;0#0~\x1b\\");
    CHECK(term_image_count(&t) == 1);
    /* Över 64 MiB bilddata kastar äldsta bilderna. */
    size_t cap = 4096 + 1024 * 180;
    char *six = malloc(cap);
    CHECK(six != NULL);
    if (six != NULL) {
        size_t n = (size_t)snprintf(six, cap, "\x1bPq#0;2;100;0;0#0!1024~");
        for (int i = 0; i < 174; i++)
            n += (size_t)snprintf(six + n, cap - n, "-!1024~");
        snprintf(six + n, cap - n, "\x1b\\");
        for (int i = 0; i < 18; i++)
            term_feed(&t, six, strlen(six));
        free(six);
        CHECK(term_image_count(&t) >= 1);
        CHECK(term_image_bytes(&t) <= 64u * 1024u * 1024u);
    }
    /* För lång DCS-sträng (över 8 MiB) kastas utan att växa fritt. */
    size_t biglen = 9u * 1024u * 1024u;
    char *big = malloc(biglen + 16);
    CHECK(big != NULL);
    if (big != NULL) {
        memcpy(big, "\x1bPq#0;2;100;0;0#0", 16);
        memset(big + 16, '~', biglen - 16);
        size_t before = term_image_bytes(&t);
        term_feed(&t, big, biglen);
        feed(&t, "\x1b\\");
        CHECK(term_image_bytes(&t) == before);
        free(big);
    }
    term_free(&t);
}

int
main(void)
{
    test_image_hostile();
    test_osc8_flood();
    test_osc8_oversized();
    test_osc52();
    test_paste_sanitize();
    test_parser_limits();
    test_config_hostile();
    if (g_fail != 0) {
        fprintf(stderr, "test_security: %d av %d kontroller misslyckades\n", g_fail, g_run);
        return 1;
    }
    printf("test_security: %d kontroller godkända\n", g_run);
    return 0;
}
