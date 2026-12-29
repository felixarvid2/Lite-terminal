/* Enhetstester för inställningar (config.c), teman och översättning (i18n.c). */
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

static int
write_text(const char *path, const char *text)
{
    FILE *fp = fopen(path, "w");
    if (fp == NULL)
        return 0;
    fputs(text, fp);
    return fclose(fp) == 0;
}

static void
test_defaults(void)
{
    Config c;
    config_set_defaults(&c);
    CHECK(strcmp(c.theme, "dark") == 0);
    CHECK(c.font_size == 11);
    CHECK(c.scrollback == 5000);
    CHECK(c.copy_on_select == 1);
    CHECK(c.bold_is_bright == 1);
    CHECK(c.allow_osc52 == 0);
    CHECK(c.restore_session == 1);
    CHECK(strcmp(c.language, "auto") == 0);
    CHECK(strcmp(c.cursor_shape, "block") == 0);
    CHECK(c.window_width == 980 && c.window_height == 620);
}

static void
test_themes(void)
{
    CHECK(theme_count() == 19);
    CHECK(strcmp(theme_get("nord")->id, "nord") == 0);
    CHECK(strcmp(theme_get("tokyo-night")->id, "tokyo-night") == 0);
    CHECK(strcmp(theme_get("one-dark")->id, "one-dark") == 0);
    CHECK(strcmp(theme_get("rose-pine")->id, "rose-pine") == 0);
    CHECK(strcmp(theme_get("kanagawa")->id, "kanagawa") == 0);
    CHECK(strcmp(theme_get("monokai")->id, "monokai") == 0);
    CHECK(strcmp(theme_get("everforest-dark")->id, "everforest-dark") == 0);
    CHECK(strcmp(theme_get("ayu-mirage")->id, "ayu-mirage") == 0);
    CHECK(strcmp(theme_get("palenight")->id, "palenight") == 0);
    CHECK(strcmp(theme_get("cobalt2")->id, "cobalt2") == 0);
    CHECK(strcmp(theme_get("zenburn")->id, "zenburn") == 0);
    CHECK(strcmp(theme_get("nightfox")->id, "nightfox") == 0);
    CHECK(strcmp(theme_get("github-dark")->id, "github-dark") == 0);
    CHECK(theme_get("light")->dark == 0);
    CHECK(strcmp(theme_get("finns-inte")->id, "dark") == 0);
    CHECK(theme_get(NULL)->dark == 1);
    CHECK(theme_at(-1) == NULL && theme_at(99) == NULL);
    CHECK(color_parse_hex("#ff8000", 0) == 0xFF8000);
    CHECK(color_parse_hex("00FF00", 0) == 0x00FF00);
    CHECK(color_parse_hex("xyz", 0x123456) == 0x123456);
    CHECK(color_parse_hex(NULL, 0xABCDEF) == 0xABCDEF);
}

static void
test_load_save(void)
{
    char tmpl[] = "/tmp/lt-test-cfg-XXXXXX";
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

    /* Saknad fil ger standardvärden */
    Config c;
    config_load(&c);
    CHECK(strcmp(c.theme, "dark") == 0 && c.restore_session == 1 && c.allow_osc52 == 0);

    /* Läs in egna värden, inklusive ogiltiga som ska saneras */
    CHECK(write_text(path,
                     "[appearance]\n"
                     "theme=light\n"
                     "font=Hack\n"
                     "font_size=99\n"
                     "cursor_shape=triangel\n"
                     "cursor_blink=false\n"
                     "bold_is_bright=0\n"
                     "[behavior]\n"
                     "scrollback=1234\n"
                     "copy_on_select=false\n"
                     "audible_bell=true\n"
                     "hyperlinks=false\n"
                     "scroll_on_output=true\n"
                     "scroll_on_keystroke=false\n"
                     "shell=  /bin/dash  \n"
                     "editor=  /usr/bin/vim -f  \n"
                     "allow_osc52=true\n"
                     "restore_session=false\n"
                     "language=sv\n"
                     "[window]\n"
                     "width=100\n"
                     "height=90000\n"));
    config_load(&c);
    CHECK(strcmp(c.theme, "light") == 0);
    CHECK(strcmp(c.font_family, "Hack") == 0);
    CHECK(c.font_size == 48);
    CHECK(strcmp(c.cursor_shape, "block") == 0);
    CHECK(c.cursor_blink == 0 && c.bold_is_bright == 0);
    CHECK(c.scrollback == 1234);
    CHECK(c.copy_on_select == 0 && c.audible_bell == 1 && c.hyperlinks == 0);
    CHECK(c.scroll_on_output == 1 && c.scroll_on_keystroke == 0);
    CHECK(strcmp(c.shell, "/bin/dash") == 0);
    CHECK(strcmp(c.editor, "/usr/bin/vim -f") == 0);
    CHECK(c.allow_osc52 == 1 && c.restore_session == 0);
    CHECK(strcmp(c.language, "sv") == 0);
    CHECK(c.window_width == 420 && c.window_height == 10000);

    /* Ogiltigt språk och tema faller tillbaka */
    CHECK(write_text(path, "[appearance]\ntheme=nope\n[behavior]\nlanguage=de\n"));
    config_load(&c);
    CHECK(strcmp(c.theme, "dark") == 0);
    CHECK(strcmp(c.language, "auto") == 0);

    /* Spara och läs tillbaka */
    config_set_defaults(&c);
    snprintf(c.theme, sizeof(c.theme), "gruvbox-dark");
    c.allow_osc52 = 1;
    c.restore_session = 0;
    snprintf(c.language, sizeof(c.language), "en");
    c.scrollback = 4321;
    CHECK(config_save(&c) == 1);
    Config d;
    config_load(&d);
    CHECK(strcmp(d.theme, "gruvbox-dark") == 0);
    CHECK(d.allow_osc52 == 1 && d.restore_session == 0);
    CHECK(strcmp(d.language, "en") == 0);
    CHECK(d.scrollback == 4321);
    FILE *fp = fopen(path, "r");
    CHECK(fp != NULL);
    if (fp != NULL) {
        char buf[8192];
        size_t n = fread(buf, 1, sizeof(buf) - 1, fp);
        buf[n] = '\0';
        fclose(fp);
        CHECK(strstr(buf, "allow_osc52=true") != NULL);
        CHECK(strstr(buf, "restore_session=false") != NULL);
        CHECK(strstr(buf, "language=en") != NULL);
    }
    unlink(path);
    rmdir(ldir);
    rmdir(dir);
}

static void
test_i18n(void)
{
    unsetenv("LC_ALL");
    unsetenv("LC_MESSAGES");
    unsetenv("LANG");
    i18n_init("auto");
    CHECK(i18n_is_sv() == 0);
    CHECK(strcmp(tr("Stäng"), "Close") == 0);
    CHECK(strcmp(tr("Inställningar"), "Settings") == 0);
    CHECK(strcmp(tr("okänd text"), "okänd text") == 0);

    i18n_init("sv");
    CHECK(i18n_is_sv() == 1);
    CHECK(strcmp(tr("Stäng"), "Stäng") == 0);
    CHECK(strcmp(tr("Inställningar"), "Inställningar") == 0);

    i18n_init("en");
    CHECK(i18n_is_sv() == 0);
    CHECK(strcmp(tr("Stäng"), "Close") == 0);

    setenv("LANG", "sv_SE.UTF-8", 1);
    i18n_init("auto");
    CHECK(i18n_is_sv() == 1);
    setenv("LANG", "en_US.UTF-8", 1);
    i18n_init("auto");
    CHECK(i18n_is_sv() == 0);
    i18n_init(NULL);
    CHECK(i18n_is_sv() == 0);
}


static void
test_prefs_keys(void)
{
    CHECK(lt_prefs_key_count() == 22);
    CHECK(strcmp(lt_prefs_key_at(0), "theme") == 0);
    CHECK(lt_prefs_key_at(21) != NULL);
    CHECK(lt_prefs_key_at(22) == NULL);

    char dir[] = "/tmp/lt-cfgkeys-XXXXXX";
    CHECK(mkdtemp(dir) != NULL);
    setenv("XDG_CONFIG_HOME", dir, 1);
    Config c;
    config_set_defaults(&c);
    CHECK(config_save(&c) == 1);
    char path[600];
    snprintf(path, sizeof(path), "%s/lightterm/lightterm.ini", dir);
    FILE *fp = fopen(path, "r");
    CHECK(fp != NULL);
    if (fp != NULL) {
        char line[512];
        int found = 0;
        while (fgets(line, sizeof(line), fp) != NULL) {
            if (line[0] == '[' || line[0] == '#' || line[0] == '\n')
                continue;
            if (strncmp(line, "version=", 8) == 0)
                continue;
            char *eq = strchr(line, '=');
            if (eq == NULL)
                continue;
            *eq = '\0';
            const char *key = line;
            if (strcmp(key, "font") == 0)
                key = "font_family";
            else if (strcmp(key, "width") == 0)
                key = "window_width";
            else if (strcmp(key, "height") == 0)
                key = "window_height";
            int ok = 0;
            for (int i = 0; i < lt_prefs_key_count(); i++) {
                if (strcmp(lt_prefs_key_at(i), key) == 0)
                    ok = 1;
            }
            CHECK(ok == 1);
            found++;
        }
        fclose(fp);
        CHECK(found == lt_prefs_key_count());
    }
}


static void
test_migration_and_deprecation(void)
{
    const char *v1 =
        "# min gamla konfiguration\n"
        "[appearance]\n"
        "theme=gruvbox-dark\n"
        "font=Hack\n"
        "font_size=99\n"
        "cursor_shape=block\n"
        "cursor_blink=yes\n"
        "\n"
        "[behavior]\n"
        "scrollback=1234\n"
        "audible_bell=off\n"
        "notifications=maybe\n"
        "shell=/bin/sh\n"
        "\n"
        "[window]\n"
        "width=800\n"
        "height=abc\n"
        "\n"
        "[unknown]\n"
        "foo=bar\n";
    char out[8192], report[2048];
    int w = lt_config_migrate_text(v1, out, sizeof(out), report, sizeof(report));
    CHECK(w == 4);
    CHECK(strncmp(out, "version=2\n", 10) == 0);
    CHECK(strstr(out, "font_family=Hack") != NULL);
    CHECK(strstr(out, "window_width=800") != NULL);
    CHECK(strstr(out, "window_height=620") != NULL);
    CHECK(strstr(out, "font_size=48") != NULL);
    CHECK(strstr(out, "notifications=false") != NULL);
    CHECK(strstr(out, "cursor_blink=true") != NULL);
    CHECK(strstr(out, "scrollback=1234") != NULL);
    CHECK(strstr(out, "shell=/bin/sh") != NULL);
    CHECK(strstr(out, "[keys]") != NULL);
    CHECK(strstr(out, "[themes]") != NULL);
    CHECK(strstr(out, "# min gamla konfiguration") != NULL);
    CHECK(strstr(report, "lightterm.ini:5:") != NULL);
    CHECK(strstr(report, "lightterm.ini:12:") != NULL);
    CHECK(strstr(report, "lightterm.ini:17:") != NULL);
    CHECK(strstr(report, "lightterm.ini:20:") != NULL);
    CHECK(strstr(out, "foo=bar") == NULL);

    /* Automatisk migrering med säkerhetskopia */
    char dir[] = "/tmp/lt-mig-XXXXXX";
    CHECK(mkdtemp(dir) != NULL);
    setenv("XDG_CONFIG_HOME", dir, 1);
    char ldir[600], path[640], bak[700];
    snprintf(ldir, sizeof(ldir), "%s/lightterm", dir);
    mkdir(ldir, 0700);
    snprintf(path, sizeof(path), "%s/lightterm.ini", ldir);
    snprintf(bak, sizeof(bak), "%s.v1.bak", path);
    FILE *f = fopen(path, "w");
    CHECK(f != NULL);
    if (f != NULL) {
        fputs(v1, f);
        fclose(f);
    }
    Config c;
    config_load(&c);
    CHECK(strcmp(c.font_family, "Hack") == 0);
    CHECK(c.window_width == 800);
    CHECK(c.scrollback == 1234);
    CHECK(c.font_size == 48);
    CHECK(c.notifications == 0);
    FILE *nf = fopen(path, "r");
    CHECK(nf != NULL);
    if (nf != NULL) {
        char buf[8192] = "";
        size_t n = fread(buf, 1, sizeof(buf) - 1, nf);
        buf[n] = '\0';
        fclose(nf);
        CHECK(strncmp(buf, "version=2\n", 10) == 0);
        CHECK(strstr(buf, "[keys]") != NULL);
    }
    FILE *bf = fopen(bak, "r");
    CHECK(bf != NULL);
    if (bf != NULL) {
        char buf[4096] = "";
        size_t n = fread(buf, 1, sizeof(buf) - 1, bf);
        buf[n] = '\0';
        fclose(bf);
        CHECK(strncmp(buf, "# min gamla konfiguration", 25) == 0);
    }

    /* Gammal nyckel i en v2-fil varnar men fungerar */
    Config d;
    config_load(&d);
    CHECK(config_deprecation_count() == 0);
    f = fopen(path, "w");
    if (f != NULL) {
        fputs("version=2\n[appearance]\nfont=Legacy\n", f);
        fclose(f);
    }
    config_load(&d);
    CHECK(config_deprecation_count() == 1);
    CHECK(strcmp(d.font_family, "Legacy") == 0);

    /* Ogiltiga värden och okända nycklar i en v2-fil rapporteras med radnummer. */
    f = fopen(path, "w");
    if (f != NULL) {
        fputs("version=2\n[appearance]\nfont_size=99\n[behavior]\nnotifications=maybe\nhello=1\n", f);
        fclose(f);
    }
    fflush(stderr);
    int saved = dup(2);
    FILE *cap = tmpfile();
    CHECK(saved >= 0 && cap != NULL);
    if (saved >= 0 && cap != NULL) {
        dup2(fileno(cap), 2);
        config_load(&d);
        fflush(stderr);
        dup2(saved, 2);
        close(saved);
        rewind(cap);
        char err[4096] = "";
        size_t en = fread(err, 1, sizeof(err) - 1, cap);
        err[en] = '\0';
        fclose(cap);
        CHECK(strstr(err, "lightterm.ini:3: font_size=99: out of range, clamped") != NULL);
        CHECK(strstr(err, "lightterm.ini:5: notifications=maybe: invalid value, using default") != NULL);
        CHECK(strstr(err, "lightterm.ini:6: hello=1: unknown key, skipped") != NULL);
    }
    CHECK(d.font_size == 48 && d.notifications == 0);

    /* --migrate-config: torrkörning ändrar varken fil eller säkerhetskopia */
    char dir2[] = "/tmp/lt-dry-XXXXXX";
    CHECK(mkdtemp(dir2) != NULL);
    setenv("XDG_CONFIG_HOME", dir2, 1);
    char ldir2[600], path2[640], bak2[700], dry[16384];
    snprintf(ldir2, sizeof(ldir2), "%s/lightterm", dir2);
    mkdir(ldir2, 0700);
    snprintf(path2, sizeof(path2), "%s/lightterm.ini", ldir2);
    snprintf(bak2, sizeof(bak2), "%s.v1.bak", path2);
    f = fopen(path2, "w");
    CHECK(f != NULL);
    if (f != NULL) {
        fputs(v1, f);
        fclose(f);
    }
    CHECK(config_migrate_dry_run(dry, sizeof(dry)) == 1);
    CHECK(strstr(dry, "Dry run:") != NULL);
    CHECK(strstr(dry, "lightterm.ini:5:") != NULL);
    nf = fopen(path2, "r");
    CHECK(nf != NULL);
    if (nf != NULL) {
        char buf[8192] = "";
        size_t n = fread(buf, 1, sizeof(buf) - 1, nf);
        buf[n] = '\0';
        fclose(nf);
        CHECK(strcmp(buf, v1) == 0);
    }
    CHECK(access(bak2, F_OK) != 0);
    f = fopen(path2, "w");
    CHECK(f != NULL);
    if (f != NULL) {
        fputs("version=2\n[appearance]\nfont_size=12\n", f);
        fclose(f);
    }
    CHECK(config_migrate_dry_run(dry, sizeof(dry)) == 0);
    CHECK(strstr(dry, "redan version 2") != NULL);
    unlink(path2);
    CHECK(config_migrate_dry_run(dry, sizeof(dry)) == -1);
    CHECK(strstr(dry, "Ingen konfigurationsfil") != NULL);
}

int
main(void)
{
    test_defaults();
    test_themes();
    test_load_save();
    test_i18n();
    test_prefs_keys();
    test_migration_and_deprecation();
    if (g_fail > 0) {
        fprintf(stderr, "%d av %d kontroller misslyckades\n", g_fail, g_run);
        return 1;
    }
    printf("test_config: %d kontroller godkända\n", g_run);
    return 0;
}
