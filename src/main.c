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

int
main(int argc, char **argv)
{
    setlocale(LC_ALL, "");
    g_prog = argc > 0 ? argv[0] : "lightterm";
    const char *slash = strrchr(g_prog, '/');
    if (slash != NULL && slash[1] != '\0')
        g_prog = slash + 1;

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
        if ((strcmp(a, "-d") == 0 || strcmp(a, "--directory") == 0) && i + 1 < argc)
            i++;
    }
    Config bootcfg;
    config_load(&bootcfg);
    i18n_init(bootcfg.language);

    const char *dir = NULL;
    char **cmd = NULL;
    int toggle = 0, no_restore = 0;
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
    app.config = bootcfg;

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
