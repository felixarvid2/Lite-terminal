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
    CHECK(c.opacity == 1.0 && c.padding == 8);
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
    CHECK(strcmp(c.term_name, "xterm-256color") == 0);
    CHECK(c.allow_osc52 == 1 && c.restore_session == 0);
    CHECK(strcmp(c.language, "sv") == 0);
    CHECK(c.window_width == 420 && c.window_height == 10000);

    /* Ogiltigt språk och tema faller tillbaka */
    CHECK(write_text(path, "[appearance]\ntheme=nope\n[behavior]\nlanguage=de\nterm_name=lightterm-256color\n"));
    config_load(&c);
    CHECK(strcmp(c.theme, "dark") == 0);
    CHECK(strcmp(c.language, "auto") == 0);
    CHECK(strcmp(c.term_name, "lightterm-256color") == 0);
    CHECK(write_text(path, "[behavior]\nterm_name=bad name!\n"));
    config_load(&c);
    CHECK(strcmp(c.term_name, "xterm-256color") == 0);
    CHECK(write_text(path, "[behavior]\nterm_name=\n"));
    config_load(&c);
    CHECK(strcmp(c.term_name, "xterm-256color") == 0);

    /* Spara och läs tillbaka */
    config_set_defaults(&c);
    snprintf(c.theme, sizeof(c.theme), "gruvbox-dark");
    c.allow_osc52 = 1;
    c.restore_session = 0;
    snprintf(c.language, sizeof(c.language), "en");
    snprintf(c.term_name, sizeof(c.term_name), "lightterm-256color");
    c.scrollback = 4321;
    CHECK(config_save(&c) == 1);
    Config d;
    config_load(&d);
    CHECK(strcmp(d.theme, "gruvbox-dark") == 0);
    CHECK(d.allow_osc52 == 1 && d.restore_session == 0);
    CHECK(strcmp(d.language, "en") == 0);
    CHECK(strcmp(d.term_name, "lightterm-256color") == 0);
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
        CHECK(strstr(buf, "term_name=lightterm-256color") != NULL);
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
    CHECK(lt_prefs_key_count() == 28);
    CHECK(strcmp(lt_prefs_key_at(0), "theme") == 0);
    CHECK(lt_prefs_key_at(27) != NULL);
    CHECK(lt_prefs_key_at(28) == NULL);
    {
        Config p;
        config_set_defaults(&p);
        int focus = 0, dd = -1, dsel = 0;
        CHECK(lt_prefs_key(&p, &focus, &dd, &dsel, XK_Tab, 0) == 0 && focus == 1);
        CHECK(lt_prefs_key(&p, &focus, &dd, &dsel, XK_ISO_Left_Tab, 1) == 0 && focus == 0);
        CHECK(lt_prefs_key(&p, &focus, &dd, &dsel, XK_space, 0) == 0 && dd == 0);
        dd = -1;
        focus = 8;
        CHECK(p.cursor_blink == 1);
        CHECK(lt_prefs_key(&p, &focus, &dd, &dsel, XK_space, 0) == 0 && p.cursor_blink == 0);
        focus = 7;
        int sb = p.scrollback;
        CHECK(lt_prefs_key(&p, &focus, &dd, &dsel, XK_Left, 0) == 0 && p.scrollback == sb - 500);
        focus = 23;
        CHECK(lt_prefs_key(&p, &focus, &dd, &dsel, XK_Return, 0) == 1);
        focus = 24;
        CHECK(lt_prefs_key(&p, &focus, &dd, &dsel, XK_space, 0) == 2);
        focus = 22;
        CHECK(lt_prefs_key(&p, &focus, &dd, &dsel, XK_Return, 0) == 3);
    }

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

static void
test_profiles_keys_themes(void)
{
    char tmpl[] = "/tmp/lt-22-XXXXXX";
    char *dir = mkdtemp(tmpl);
    CHECK(dir != NULL);
    if (dir == NULL)
        return;
    setenv("XDG_CONFIG_HOME", dir, 1);
    char ldir[512], tdir[600], pdir[600];
    snprintf(ldir, sizeof(ldir), "%s/lightterm", dir);
    snprintf(tdir, sizeof(tdir), "%s/themes", ldir);
    snprintf(pdir, sizeof(pdir), "%s/profiles", ldir);
    mkdir(ldir, 0700);
    mkdir(tdir, 0700);
    mkdir(pdir, 0700);
    char tpath[700], path[700], ppath[700];
    snprintf(tpath, sizeof(tpath), "%s/ocean.ini", tdir);
    snprintf(path, sizeof(path), "%s/lightterm.ini", ldir);
    snprintf(ppath, sizeof(ppath), "%s/work.ini", pdir);
    CHECK(write_text(tpath,
                     "label=Ocean\nbg=#001122\nfg=#eeffdd\ndark=true\ncolor0=#010203\ncolor9=#090909\ncolor10=#101010\ncolor15=#f0f0f0\ncolor16=#161616\ncolor1x=#ffffff\n"));
    CHECK(write_text(path,
                     "version=2\n[appearance]\ntheme=ocean\nfont_size=14\n"
                     "[keys]\nnew_tab=ctrl+alt+t\ncopy=ctrl+alt+t\n"
                     "not_an_action=ctrl+x\nzoom_out=inte+giltig\n"));
    CHECK(write_text(ppath,
                     "version=2\n[appearance]\ntheme=light\nfont_size=18\n"
                     "[keys]\nnew_tab=ctrl+t\n"));

    CHECK(config_profile_valid("work") == 1);
    CHECK(config_profile_valid("../evil") == 0);
    CHECK(config_profile_valid("a/b") == 0);
    Config c;
    config_load(&c);
    CHECK(theme_count() == 20);
    const Theme *o = theme_get("ocean");
    CHECK(strcmp(o->id, "ocean") == 0);
    CHECK(strcmp(o->label, "Ocean") == 0);
    CHECK(strcmp(o->bg, "#001122") == 0);
    CHECK(strcmp(o->palette[0], "#010203") == 0);
    CHECK(strcmp(o->palette[9], "#090909") == 0);
    CHECK(strcmp(o->palette[10], "#101010") == 0);
    CHECK(strcmp(o->palette[15], "#f0f0f0") == 0);
    CHECK(strcmp(o->palette[1], "#ffffff") != 0);
    CHECK(strcmp(theme_at(19)->id, "ocean") == 0);
    CHECK(strcmp(c.theme, "ocean") == 0 && c.font_size == 14);
    CHECK(c.nkeys == 1);
    CHECK(c.keys[0].action == A_NEW_TAB && strcmp(c.keys[0].spec, "ctrl+alt+t") == 0);
    CHECK(keybind_conflicts(&c) == 0);
    CHECK(keybind_action(&c, 0, 1, 1, 0, 't') == A_NEW_TAB);
    CHECK(keybind_action(&c, 1, 1, 0, 0, 't') == -1);
    CHECK(keybind_action(&c, 1, 1, 0, 0, 'c') == A_COPY);
    unsigned km = 0;
    uint32_t kk = 0;
    char norm[LT_KEY_SPEC_MAX];
    CHECK(keybind_parse("Ctrl+Shift+Page_Up", &km, &kk, norm, sizeof(norm)) == 1);
    CHECK(km == (LT_MOD_CTRL | LT_MOD_SHIFT) && kk == (uint32_t)XK_Page_Up);
    CHECK(strcmp(norm, "ctrl+shift+page_up") == 0);
    CHECK(keybind_parse("ctrl+", &km, &kk, norm, sizeof(norm)) == 0);
    CHECK(keybind_parse("ctrl+nonsense", &km, &kk, norm, sizeof(norm)) == 0);

    config_load_profile(&c, "work");
    CHECK(strcmp(c.profile, "work") == 0);
    CHECK(strcmp(c.theme, "light") == 0 && c.font_size == 18);
    CHECK(c.nkeys == 1 && c.keys[0].action == A_NEW_TAB &&
          strcmp(c.keys[0].spec, "ctrl+t") == 0);
    CHECK(keybind_action(&c, 0, 1, 0, 0, 't') == A_NEW_TAB);
    CHECK(config_save(&c) == 1);
    char buf[4096] = "";
    FILE *fp = fopen(ppath, "r");
    if (fp != NULL) {
        size_t n = fread(buf, 1, sizeof(buf) - 1, fp);
        buf[n] = '\0';
        fclose(fp);
    }
    CHECK(strstr(buf, "new_tab=ctrl+t") != NULL);
    config_load_profile(&c, "work");
    CHECK(c.font_size == 18 && c.nkeys == 1);
    config_reset_keybinds(&c);
    CHECK(c.nkeys == 0);
    CHECK(keybind_action(&c, 1, 1, 0, 0, 't') == A_NEW_TAB);
    config_load_profile(&c, "../evil");
    CHECK(c.profile[0] == '\0');

    /* Opacitet, marginal och temafilter. */
    CHECK(write_text(path, "version=2\n[appearance]\nopacity=0.55\npadding=14\n"));
    config_load(&c);
    CHECK(c.opacity > 0.54 && c.opacity < 0.56);
    CHECK(c.ui_scale == 1.0f);
    CHECK(c.padding == 14);
    CHECK(write_text(path, "version=2\n[appearance]\nui_scale=1.5\n"));
    config_load(&c);
    CHECK(c.ui_scale > 1.49f && c.ui_scale < 1.51f);
    CHECK(write_text(path, "version=2\n[appearance]\nui_scale=9\n"));
    config_load(&c);
    CHECK(c.ui_scale == 1.0f);
    CHECK(write_text(path, "version=2\n[appearance]\nopacity=0.1\npadding=999\n"));
    config_load(&c);
    CHECK(c.opacity == 0.3);
    CHECK(c.padding == 40);
    CHECK(write_text(path, "version=2\n[appearance]\nopacity=abc\npadding=-5\n"));
    config_load(&c);
    CHECK(c.opacity == 1.0 && c.padding == 0);
    CHECK(theme_filter_count("") == theme_count());
    CHECK(theme_filter_count("ocean") == 1);
    CHECK(theme_filter_at("ocean", 0) >= 19);
    CHECK(theme_filter_count("ZZZ-nope") == 0);
    CHECK(theme_filter_at("ZZZ-nope", 0) == -1);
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
    test_profiles_keys_themes();
    if (g_fail > 0) {
        fprintf(stderr, "%d av %d kontroller misslyckades\n", g_fail, g_run);
        return 1;
    }
    printf("test_config: %d kontroller godkända\n", g_run);
    return 0;
}
