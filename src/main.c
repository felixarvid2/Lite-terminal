/* LightTerm – programstart, kommandorad och en enda process.
 * SPDX-License-Identifier: MIT
 */
#include "lightterm.h"

#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <fontconfig/fontconfig.h>
#include <limits.h>
#include <locale.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

static const char *g_prog = "lightterm";

static void
print_help(void)
{
    if (i18n_is_sv()) {
        printf("Användning:\n"
               "  %s [OPTION…] KOMMANDO [ARG...]\n"
               "\n"
               "En lättviktig terminal för Linux med flikar, paneler och sökning.\n"
               "\n"
               "Alternativ:\n"
               "  -d, --directory=KATALOG     Starta i den här katalogen\n"
               "  -e, --execute               Kör ett kommando i stället för skalet; resten av argumenten blir kommandot\n"
               "  -t, --toggle                Visa eller dölj fönstret i en redan startad LightTerm\n"
               "      --no-restore            Återställ inte föregående session\n"
               "      --migrate-config        Visa hur konfigurationen skulle migreras (torrkörning)\n"
               "      --profile NAMN          Använd inställningsprofilen NAMN\n"
               "      --install-integration [SKAL]  Installera skalintegration (bash, zsh, fish, nu)\n"
               "      --remove-integration [SKAL]   Ta bort skalintegration\n"
               "      --experimental-session  Starta i en beständig session\n"
               "      --no-session            Stäng av beständiga sessioner för den här starten\n"
               "  sessions                    Lista beständiga sessioner\n"
               "  attach NAMN                 Öppna ett fönster mot sessionen NAMN\n"
               "  detach NAMN                 Koppla loss fönstren från sessionen NAMN\n"
               "  kill NAMN                   Avsluta sessionen NAMN\n"
               "  -h, --help                  Visa den här hjälpen\n"
               "  -V, --version               Visa version och avsluta\n"
               "\n"
               "Exempel:\n"
               "  lightterm\n"
               "  lightterm -d ~/Projekt\n"
               "  lightterm -e htop\n"
               "  lightterm -e bash -c 'echo hej'\n"
               "\n"
               "Efter -e eller -- tolkas resten av argumenten som ett kommando.\n",
               g_prog);
    } else {
        printf("Usage:\n"
               "  %s [OPTION…] COMMAND [ARG...]\n"
               "\n"
               "A lightweight terminal for Linux with tabs, panes and search.\n"
               "\n"
               "Options:\n"
               "  -d, --directory=DIR         Start in this directory\n"
               "  -e, --execute               Run a command instead of the shell; the rest of the arguments become the command\n"
               "  -t, --toggle                Show or hide the window in an already running LightTerm\n"
               "      --no-restore            Do not restore the previous session\n"
               "      --migrate-config        Show how the configuration would be migrated (dry run)\n"
               "      --profile NAME          Use the settings profile NAME\n"
               "      --install-integration [SHELL]  Install shell integration (bash, zsh, fish, nu)\n"
               "      --remove-integration [SHELL]   Remove shell integration\n"
               "      --experimental-session  Start in a persistent session\n"
               "      --no-session            Disable persistent sessions for this start\n"
               "  sessions                    List persistent sessions\n"
               "  attach NAME                 Open a window on session NAME\n"
               "  detach NAME                 Detach windows from session NAME\n"
               "  kill NAME                   End session NAME\n"
               "  -h, --help                  Show this help\n"
               "  -V, --version               Show version and exit\n"
               "\n"
               "Examples:\n"
               "  lightterm\n"
               "  lightterm -d ~/Projects\n"
               "  lightterm -e htop\n"
               "  lightterm -e bash -c 'echo hello'\n"
               "\n"
               "After -e or --, the rest of the arguments are treated as a command.\n",
               g_prog);
    }
}

static const char *
msg_err(const char *sv, const char *en)
{
    return i18n_is_sv() ? sv : en;
}

static int
option_error(const char *msg)
{
    fprintf(stderr, "%s: %s\n%s\n", LIGHTTERM_NAME, msg,
            i18n_is_sv() ? "Kör ”--help” för hjälp." : "Run “--help” for help.");
    (void)g_prog;
    return 1;
}

static void
socket_path(char *buf, size_t sz)
{
    const char *disp = getenv("DISPLAY");
    if (disp == NULL || disp[0] == '\0')
        disp = ":0";
    const char *colon = strrchr(disp, ':');
    const char *num = colon != NULL ? colon + 1 : disp;
    char clean[32];
    int n = 0;
    for (const char *p = num; *p != '\0' && *p != '.' && n < 31; p++) {
        unsigned char c = (unsigned char)*p;
        clean[n++] = (char)(isalnum(c) ? c : '_');
    }
    clean[n] = '\0';
    if (n == 0)
        snprintf(clean, sizeof(clean), "0");
    const char *rt = getenv("XDG_RUNTIME_DIR");
    if (rt != NULL && rt[0] != '\0')
        snprintf(buf, sz, "%s/lightterm-%s.sock", rt, clean);
    else
        snprintf(buf, sz, "/tmp/lightterm-%lu-%s.sock", (unsigned long)getuid(), clean);
}

/* Skickar katalogen och kommandot till en redan startad process. */
static int
try_send(const char *path, const char *cwd, char **cmd)
{
    int fd = socket(AF_UNIX, SOCK_STREAM, 0);
    if (fd < 0)
        return 0;
    struct sockaddr_un sa;
    memset(&sa, 0, sizeof(sa));
    sa.sun_family = AF_UNIX;
    if (strlen(path) >= sizeof(sa.sun_path))
        path = "";
    memcpy(sa.sun_path, path, strlen(path) + 1);
    if (sa.sun_path[0] == '\0' || connect(fd, (struct sockaddr *)&sa, sizeof(sa)) != 0) {
        close(fd);
        return 0;
    }
    size_t cap = strlen(cwd) + 16;
    if (cmd != NULL) {
        for (int i = 0; cmd[i] != NULL; i++)
            cap += strlen(cmd[i]) + 1;
    }
    char *msg = calloc(1, cap + 1);
    if (msg == NULL) {
        close(fd);
        return 0;
    }
    size_t len = strlen(cwd) + 1;
    memcpy(msg, cwd, len);
    if (cmd != NULL) {
        for (int i = 0; cmd[i] != NULL; i++) {
            size_t l = strlen(cmd[i]) + 1;
            memcpy(msg + len, cmd[i], l);
            len += l;
        }
    }
    len++; /* avslutande tom sträng */
    size_t off = 0;
    while (off < len) {
        ssize_t n = write(fd, msg + off, len - off);
        if (n > 0) {
            off += (size_t)n;
            continue;
        }
        if (n < 0 && errno == EINTR)
            continue;
        break;
    }
    free(msg);
    close(fd);
    return 1;
}

static int
listen_socket(const char *path)
{
    unlink(path);
    int fd = socket(AF_UNIX, SOCK_STREAM, 0);
    if (fd < 0)
        return -1;
    struct sockaddr_un sa;
    memset(&sa, 0, sizeof(sa));
    sa.sun_family = AF_UNIX;
    if (strlen(path) >= sizeof(sa.sun_path)) {
        close(fd);
        return -1;
    }
    memcpy(sa.sun_path, path, strlen(path) + 1);
    if (bind(fd, (struct sockaddr *)&sa, sizeof(sa)) != 0) {
        close(fd);
        return -1;
    }
    chmod(path, 0600);
    if (listen(fd, 8) != 0) {
        close(fd);
        unlink(path);
        return -1;
    }
    int fl = fcntl(fd, F_GETFL, 0);
    if (fl >= 0)
        fcntl(fd, F_SETFL, fl | O_NONBLOCK);
    fcntl(fd, F_SETFD, FD_CLOEXEC);
    return fd;
}

static int
integration_shell_ok(const char *s)
{
    return s != NULL && (strcmp(s, "bash") == 0 || strcmp(s, "zsh") == 0 ||
                         strcmp(s, "fish") == 0 || strcmp(s, "nu") == 0);
}

static const char *
integration_script(const char *shell)
{
    if (strcmp(shell, "zsh") == 0) return "/usr/local/share/lightterm/lightterm-integration.zsh";
    if (strcmp(shell, "fish") == 0) return "/usr/local/share/lightterm/lightterm-integration.fish";
    if (strcmp(shell, "nu") == 0) return "/usr/local/share/lightterm/lightterm-integration.nu";
    return "/usr/local/share/lightterm/lightterm-integration.bash";
}

static void
integration_rc_path(const char *shell, char *out, size_t sz)
{
    const char *home = getenv("HOME");
    if (home == NULL || home[0] == '\0')
        home = "/";
    const char *xdg = getenv("XDG_CONFIG_HOME");
    if (strcmp(shell, "bash") == 0) {
        snprintf(out, sz, "%s/.bashrc", home);
    } else if (strcmp(shell, "zsh") == 0) {
        const char *zd = getenv("ZDOTDIR");
        snprintf(out, sz, "%s/.zshrc", (zd != NULL && zd[0] != '\0') ? zd : home);
    } else if (strcmp(shell, "fish") == 0) {
        if (xdg != NULL && xdg[0] != '\0')
            snprintf(out, sz, "%s/fish/config.fish", xdg);
        else
            snprintf(out, sz, "%s/.config/fish/config.fish", home);
    } else {
        if (xdg != NULL && xdg[0] != '\0')
            snprintf(out, sz, "%s/nushell/config.nu", xdg);
        else
            snprintf(out, sz, "%s/.config/nushell/config.nu", home);
    }
}

static void
integration_line(const char *shell, char *out, size_t sz)
{
    const char *script = integration_script(shell);
    if (strcmp(shell, "fish") == 0)
        snprintf(out, sz, "test -n \"$LIGHTTERM\"; and source %s", script);
    else if (strcmp(shell, "nu") == 0)
        snprintf(out, sz, "if ($env.LIGHTTERM? != null) { source \"%s\" }", script);
    else
        snprintf(out, sz, "[ -n \"$LIGHTTERM\" ] && . %s", script);
}

static int
integration_mkdirs(const char *path)
{
    char tmp[PATH_MAX];
    snprintf(tmp, sizeof(tmp), "%s", path);
    char *slash = strrchr(tmp, '/');
    if (slash == NULL || slash == tmp)
        return 0;
    *slash = '\0';
    for (char *p = tmp + 1; *p != '\0'; p++) {
        if (*p == '/') {
            *p = '\0';
            mkdir(tmp, 0700);
            *p = '/';
        }
    }
    if (mkdir(tmp, 0700) != 0 && errno != EEXIST)
        return -1;
    return 0;
}

static char *
integration_read(const char *path)
{
    FILE *fp = fopen(path, "rb");
    if (fp == NULL)
        return NULL;
    char *buf = NULL;
    size_t len = 0, cap = 0;
    char chunk[4096];
    size_t n;
    while ((n = fread(chunk, 1, sizeof(chunk), fp)) > 0) {
        if (len + n + 1 > cap) {
            size_t ncap = cap == 0 ? 8192 : cap * 2;
            while (ncap < len + n + 1)
                ncap *= 2;
            char *nb = realloc(buf, ncap);
            if (nb == NULL) {
                free(buf);
                fclose(fp);
                return NULL;
            }
            buf = nb;
            cap = ncap;
        }
        memcpy(buf + len, chunk, n);
        len += n;
    }
    fclose(fp);
    if (buf == NULL)
        buf = calloc(1, 1);
    else
        buf[len] = '\0';
    return buf;
}

static void
integration_backup(const char *path)
{
    char bak[PATH_MAX + 8];
    snprintf(bak, sizeof(bak), "%s.bak", path);
    char *data = integration_read(path);
    if (data == NULL)
        return;
    FILE *fp = fopen(bak, "wb");
    if (fp != NULL) {
        fwrite(data, 1, strlen(data), fp);
        fclose(fp);
    }
    free(data);
}

static int
integration_has_line(const char *data, const char *shell)
{
    char ext[16];
    snprintf(ext, sizeof(ext), "lightterm-integration.%s",
             strcmp(shell, "nu") == 0 ? "nu" : shell);
    return strstr(data, ext) != NULL;
}

static int
integration_edit(const char *shell, int remove)
{
    char rc[PATH_MAX];
    integration_rc_path(shell, rc, sizeof(rc));
    char line[PATH_MAX + 128];
    integration_line(shell, line, sizeof(line));
    char *data = integration_read(rc);
    if (remove) {
        if (data == NULL) {
            printf(i18n_is_sv() ? "Ingen skalintegration i %s.\n" : "No shell integration in %s.\n", rc);
            return 0;
        }
        if (!integration_has_line(data, shell)) {
            printf(i18n_is_sv() ? "Ingen skalintegration i %s.\n" : "No shell integration in %s.\n", rc);
            free(data);
            return 0;
        }
        integration_backup(rc);
        char tmp[PATH_MAX + 8];
        snprintf(tmp, sizeof(tmp), "%s.tmp", rc);
        FILE *out = fopen(tmp, "wb");
        if (out == NULL) {
            fprintf(stderr, "%s: %s: %s\n", LIGHTTERM_NAME, rc, strerror(errno));
            free(data);
            return 1;
        }
        char *p = data;
        while (*p != '\0') {
            char *nl = strchr(p, '\n');
            size_t len = nl != NULL ? (size_t)(nl - p) : strlen(p);
            if (len < 4096 && !(memmem(p, len, "lightterm-integration.", 21) != NULL &&
                                 memmem(p, len, "LIGHTTERM", 10) != NULL))
                fwrite(p, 1, len + (nl != NULL ? 1 : 0), out);
            p += len + (nl != NULL ? 1 : 0);
        }
        fclose(out);
        if (rename(tmp, rc) != 0) {
            fprintf(stderr, "%s: %s: %s\n", LIGHTTERM_NAME, rc, strerror(errno));
            unlink(tmp);
            free(data);
            return 1;
        }
        free(data);
        printf(i18n_is_sv() ? "Skalintegration borttagen från %s.\n" : "Shell integration removed from %s.\n", rc);
        return 0;
    }
    printf(i18n_is_sv() ? "Installera skalintegration för %s i %s? [j/N] " : "Install shell integration for %s in %s? [y/N] ", shell, rc);
    fflush(stdout);
    char ans[32] = "";
    if (fgets(ans, sizeof(ans), stdin) == NULL) {
        printf("\n");
        free(data);
        return 0;
    }
    if (!(ans[0] == 'y' || ans[0] == 'Y' || ans[0] == 'j' || ans[0] == 'J')) {
        printf(i18n_is_sv() ? "Avbrutet.\n" : "Cancelled.\n");
        free(data);
        return 0;
    }
    if (data != NULL && integration_has_line(data, shell)) {
        printf(i18n_is_sv() ? "Skalintegrationen finns redan i %s.\n" : "Shell integration is already in %s.\n", rc);
        free(data);
        return 0;
    }
    if (integration_mkdirs(rc) != 0) {
        fprintf(stderr, "%s: %s: %s\n", LIGHTTERM_NAME, rc, strerror(errno));
        free(data);
        return 1;
    }
    if (data != NULL)
        integration_backup(rc);
    int need_nl = data != NULL && data[0] != '\0' && data[strlen(data) - 1] != '\n';
    free(data);
    FILE *fp = fopen(rc, "ab");
    if (fp == NULL) {
        fprintf(stderr, "%s: %s: %s\n", LIGHTTERM_NAME, rc, strerror(errno));
        return 1;
    }
    if (need_nl)
        fputc('\n', fp);
    fprintf(fp, "%s\n", line);
    fclose(fp);
    printf(i18n_is_sv() ? "Skalintegration installerad i %s.\n" : "Shell integration installed in %s.\n", rc);
    return 0;
}

int
main(int argc, char **argv)
{
    setlocale(LC_ALL, "");
    g_prog = argc > 0 ? argv[0] : "lightterm";
    const char *slash = strrchr(g_prog, '/');
    if (slash != NULL && slash[1] != '\0')
        g_prog = slash + 1;

    const char *profile = NULL;
    for (int i = 1; i < argc; i++) {
        char *a = argv[i];
        if (strcmp(a, "--migrate-config") == 0) {
            char out[8192];
            int r = config_migrate_dry_run(out, sizeof(out));
            fputs(out, stdout);
            return r < 0 ? 1 : 0;
        }
        if (strcmp(a, "--") == 0 || strcmp(a, "-e") == 0 || strcmp(a, "--execute") == 0)
            break;
        if (strcmp(a, "--profile") == 0 && i + 1 < argc) {
            profile = argv[++i];
            continue;
        }
        if (strncmp(a, "--profile=", 10) == 0) {
            profile = a + 10;
            continue;
        }
        if ((strcmp(a, "-d") == 0 || strcmp(a, "--directory") == 0) && i + 1 < argc)
            i++;
    }
    Config bootcfg;
    config_load_profile(&bootcfg, profile);
    i18n_init(bootcfg.language);

    const char *dir = NULL;
    char **cmd = NULL;
    int toggle = 0, no_restore = 0, session_flag = 0, no_session = 0;
    const char *attach_name = NULL;
    for (int i = 1; i < argc; i++) {
        char *a = argv[i];
        if (strcmp(a, "--") == 0) {
            if (i + 1 < argc)
                cmd = &argv[i + 1];
            break;
        }
        if (strcmp(a, "-e") == 0 || strcmp(a, "--execute") == 0) {
            if (i + 1 >= argc) {
                fprintf(stderr, "%s: %s\n", LIGHTTERM_NAME,
                        msg_err("Inget kommando angavs efter -e.", "No command given after -e."));
                return 1;
            }
            cmd = &argv[i + 1];
            break;
        }
        if (strcmp(a, "-t") == 0 || strcmp(a, "--toggle") == 0) {
            toggle = 1;
            continue;
        }
        if (strcmp(a, "--no-restore") == 0) {
            no_restore = 1;
            continue;
        }
        if (strcmp(a, "--experimental-session") == 0) {
            session_flag = 1;
            continue;
        }
        if (strcmp(a, "--no-session") == 0) {
            no_session = 1;
            continue;
        }
        if (strcmp(a, "--session-bridge") == 0) {
            if (i + 1 >= argc)
                return option_error("Missing session name after --session-bridge");
            return session_bridge_args(argv[i + 1], &argv[i + 2]);
        }
        if (strcmp(a, "sessions") == 0) {
            return session_list_cmd();
        }
        if (strcmp(a, "attach") == 0) {
            if (i + 1 >= argc)
                return option_error("Missing session name after attach");
            attach_name = argv[++i];
            continue;
        }
        if (strcmp(a, "detach") == 0) {
            if (i + 1 >= argc)
                return option_error("Missing session name after detach");
            return session_detach_cmd(argv[++i]);
        }
        if (strcmp(a, "kill") == 0) {
            if (i + 1 >= argc)
                return option_error("Missing session name after kill");
            return session_kill_cmd(argv[++i]);
        }
        if (strcmp(a, "--install-integration") == 0 ||
            strncmp(a, "--install-integration=", 22) == 0 ||
            strcmp(a, "--remove-integration") == 0 ||
            strncmp(a, "--remove-integration=", 21) == 0) {
            int remove = a[2] == 'r';
            const char *sh = NULL;
            const char *eq = strchr(a, '=');
            if (eq != NULL)
                sh = eq + 1;
            else if (i + 1 < argc && argv[i + 1][0] != '-')
                sh = argv[++i];
            if (sh == NULL || sh[0] == '\0') {
                const char *envsh = getenv("SHELL");
                if (envsh != NULL) {
                    const char *sl = strrchr(envsh, '/');
                    envsh = sl != NULL ? sl + 1 : envsh;
                }
                if (integration_shell_ok(envsh))
                    sh = envsh;
                else
                    sh = "bash";
            }
            if (!integration_shell_ok(sh)) {
                char msg[128];
                snprintf(msg, sizeof(msg), "Unknown shell %s (use bash, zsh, fish or nu)", sh);
                return option_error(msg);
            }
            return integration_edit(sh, remove);
        }
        if (strcmp(a, "--profile") == 0) {
            if (i + 1 >= argc) {
                char msg[128];
                snprintf(msg, sizeof(msg), "Missing argument for %s", a);
                return option_error(msg);
            }
            i++;
            continue;
        }
        if (strncmp(a, "--profile=", 10) == 0)
            continue;
        if (strcmp(a, "-h") == 0 || strcmp(a, "--help") == 0) {
            print_help();
            return 0;
        }
        if (strcmp(a, "-V") == 0 || strcmp(a, "--version") == 0) {
            printf("%s %s\n", LIGHTTERM_NAME, LIGHTTERM_VERSION);
            return 0;
        }
        if (strcmp(a, "-d") == 0 || strcmp(a, "--directory") == 0) {
            if (i + 1 >= argc) {
                char msg[128];
                snprintf(msg, sizeof(msg), "Missing argument for %s", a);
                return option_error(msg);
            }
            dir = argv[++i];
            continue;
        }
        if (strncmp(a, "--directory=", 12) == 0) {
            dir = a + 12;
            continue;
        }
        if (strncmp(a, "-d", 2) == 0 && a[2] != '\0') {
            dir = a + 2;
            continue;
        }
        if (a[0] == '-' && a[1] != '\0') {
            char msg[256];
            snprintf(msg, sizeof(msg), "Unknown option %s", a);
            return option_error(msg);
        }
        cmd = &argv[i];
        break;
    }

    char cwd[PATH_MAX];
    if (getcwd(cwd, sizeof(cwd)) == NULL) {
        const char *h = getenv("HOME");
        snprintf(cwd, sizeof(cwd), "%s", h != NULL ? h : "/");
    }
    char workdir[PATH_MAX];
    if (dir != NULL) {
        char joined[PATH_MAX * 2];
        if (dir[0] == '/')
            snprintf(joined, sizeof(joined), "%s", dir);
        else
            snprintf(joined, sizeof(joined), "%s/%s", cwd, dir);
        if (realpath(joined, workdir) == NULL) {
            fprintf(stderr, "%s: %s: %s\n", LIGHTTERM_NAME,
                    msg_err("Katalogen finns inte", "Directory does not exist"), joined);
            return 1;
        }
        struct stat st;
        if (stat(workdir, &st) != 0 || !S_ISDIR(st.st_mode)) {
            fprintf(stderr, "%s: %s: %s\n", LIGHTTERM_NAME,
                    msg_err("Katalogen finns inte", "Directory does not exist"), joined);
            return 1;
        }
    } else {
        snprintf(workdir, sizeof(workdir), "%s", cwd);
    }

    const char *sess_name = attach_name;
    if (sess_name == NULL &&
        (session_flag || (!no_session && bootcfg.persistent_sessions && cmd == NULL)))
        sess_name = "default";
    char self_path[PATH_MAX];
    ssize_t self_len = readlink("/proc/self/exe", self_path, sizeof(self_path) - 1);
    if (self_len > 0)
        self_path[self_len] = '\0';
    else
        snprintf(self_path, sizeof(self_path), "%s", argv[0] != NULL ? argv[0] : "lightterm");
    char *bargv[32];
    if (sess_name != NULL) {
        if (!session_name_valid(sess_name))
            return option_error("Invalid session name");
        if (session_ensure_server() != 0) {
            fprintf(stderr, "%s: could not start session server\n", LIGHTTERM_NAME);
            return 1;
        }
        if (!bootcfg.detach_on_close)
            setenv("LIGHTTERM_SESSION_KILL_ON_CLOSE", "1", 1);
        int bn = 0;
        bargv[bn++] = self_path;
        bargv[bn++] = (char *)"--session-bridge";
        bargv[bn++] = (char *)sess_name;
        if (cmd != NULL) {
            for (int j = 0; cmd[j] != NULL && bn < 31; j++)
                bargv[bn++] = cmd[j];
        }
        bargv[bn] = NULL;
        cmd = bargv;
        dir = NULL;
        no_restore = 1;
    }

    char path[256];
    socket_path(path, sizeof(path));
    if (toggle) {
        if (try_send(path, LIGHTTERM_TOGGLE_MSG, NULL))
            return 0;
        /* Ingen LightTerm är igång: starta ett vanligt fönster. */
    }
    if (try_send(path, workdir, cmd))
        return 0;

    App app;
    memset(&app, 0, sizeof(app));
    snprintf(app.self_path, sizeof(app.self_path), "%s", self_path);
    app.config = bootcfg;
    app.cfg_mtime = config_file_mtime_ns();

    if (ui_init(&app) != 0) {
        fprintf(stderr, "%s: %s\n", LIGHTTERM_NAME,
                msg_err("Kunde inte öppna bildskärmen. Kontrollera DISPLAY.",
                        "Could not open the display. Check DISPLAY."));
        return 1;
    }
    int lfd = listen_socket(path);
    ui_set_listen_fd(&app, lfd, lfd >= 0 ? path : NULL);
    int restored = 0;
    if (!no_restore && app.config.restore_session && cmd == NULL && dir == NULL && !toggle)
        restored = session_restore(&app);
    if (restored == 0)
        ui_window_new(&app, workdir, cmd);
    ui_run(&app);
    if (lfd >= 0)
        unlink(path);
    free(app.clip_text);
    free(app.prim_text);
    app.clip_text = NULL;
    app.prim_text = NULL;
    for (int i = 0; i < app.ncol; i++)
        XftColorFree(app.dpy, app.visual, app.cmap, &app.ccol[i].c);
    app.ncol = 0;
    if (app.im != NULL)
        XCloseIM(app.im);
    XCloseDisplay(app.dpy);
    FcFini();
    return 0;
}
