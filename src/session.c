/* LightTerm – beständiga sessioner: server, klientbrygga och kommandon.
 * SPDX-License-Identifier: MIT
 *
 * En användarserver äger skalens PTY:er och en rå utdatalog per session.
 * Ett fönster kör en liten brygga (--session-bridge NAMN) i sin egen PTY.
 * Bryggan skickar tangentbord till servern och skriver serverns utdata till
 * fönstrets terminal. När fönstret stängs dör bara bryggan; servern och
 * skalet lever vidare och en ny brygga spelar upp loggen igen.
 */
#include "lightterm.h"

#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <termios.h>
#include <time.h>
#include <unistd.h>

#define SESS_MAX 32
#define SESS_LOG_MAX (4u * 1024u * 1024u)
#define SESS_MSG_MAX 1024
#define SESS_RES_MAX 32
#define SESS_LAYOUT_CHUNK 300
/* Flödeskontroll: programmet pausas när en klient ligger så här långt efter,
 * och klienten när så här mycket inmatning väntar på programmet. */
#define SESS_OUT_HIGH (256u * 1024u)
#define SESS_IN_HIGH (64u * 1024u)
/* En klient som inte läst alls på så här länge får inte hejda de andra. */
#define SESS_STALL_MS 5000

typedef struct Sess {
    int used;
    char name[SESS_NAME_MAX];
    char base[SESS_NAME_MAX]; /* gruppens (sessionens) namn */
    int master;
    pid_t pid;
    int cols, rows;
    char *log;
    size_t log_len, log_cap;
    unsigned long long out_total; /* loggens slutposition i utdataströmmen */
    char *in;                     /* inmatning som programmet inte tagit emot än */
    size_t in_len, in_cap;
} Sess;

typedef struct Layout {
    int used;
    char base[SESS_NAME_MAX];
    char *data;
    size_t len;
} Layout;

/* Förhandsbokade panelnman mellan NEWNAME och ATTACH. */
typedef struct PaneRes {
    int used;
    char name[SESS_NAME_MAX];
    char base[SESS_NAME_MAX];
    time_t when;
} PaneRes;

typedef struct Conn {
    int fd;
    int attached;       /* index i sessions, -1 före ATTACH */
    char buf[SESS_MSG_MAX];
    size_t len;
    int want_close;
    /* Pågående LAYOUT-uppladdning från klienten. */
    char lay_base[SESS_NAME_MAX];
    char *lay_buf;
    size_t lay_len, lay_cap;
    int lay_err;
    /* Utdata: nästa position i sessionens ström och senaste framsteg. */
    unsigned long long pos;
    long long progress_ms;
    /* Resten av strömmen när sessionen har avslutats. */
    char *tail;
    size_t tail_len, tail_off;
} Conn;

static long long
mono_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (long long)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

static void
session_socket(char *buf, size_t sz)
{
    const char *rt = getenv("XDG_RUNTIME_DIR");
    if (rt != NULL && rt[0] != '\0') {
        snprintf(buf, sz, "%s/lightterm-session-%lu.sock", rt, (unsigned long)getuid());
    } else {
        char dir[160];
        snprintf(dir, sizeof(dir), "/tmp/lightterm-session-%lu", (unsigned long)getuid());
        mkdir(dir, 0700);
        chmod(dir, 0700);
        snprintf(buf, sz, "%s/sock", dir);
    }
}

int
session_name_valid(const char *name)
{
    if (name == NULL || name[0] == '\0' || strlen(name) >= SESS_NAME_MAX)
        return 0;
    for (const char *p = name; *p != '\0'; p++) {
        char c = *p;
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
              (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.'))
            return 0;
    }
    return 1;
}

static int
session_connect(char *path_out, size_t path_sz)
{
    char path[256];
    session_socket(path, sizeof(path));
    if (path_out != NULL)
        snprintf(path_out, path_sz, "%s", path);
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
    if (connect(fd, (struct sockaddr *)&sa, sizeof(sa)) != 0) {
        close(fd);
        return -1;
    }
    return fd;
}

/* Startar servern i bakgrunden om den inte redan svarar. */
int
session_ensure_server(void)
{
    char path[256];
    session_socket(path, sizeof(path));
    int probe = session_connect(NULL, 0);
    if (probe >= 0) {
        close(probe);
        return 0;
    }
    pid_t p = fork();
    if (p < 0)
        return -1;
    if (p == 0) {
        setsid();
        int devnull = open("/dev/null", O_RDWR);
        if (devnull >= 0) {
            dup2(devnull, 0);
            dup2(devnull, 1);
            dup2(devnull, 2);
            if (devnull > 2)
                close(devnull);
        }
        signal(SIGPIPE, SIG_IGN);
        /* Stäng ärvda fönsterfds och socketar. */
        long maxfd = sysconf(_SC_OPEN_MAX);
        if (maxfd < 0 || maxfd > 4096)
            maxfd = 4096;
        for (int fd = 3; fd < maxfd; fd++)
            close(fd);
        session_server_run();
        _exit(0);
    }
    for (int i = 0; i < 100; i++) {
        probe = session_connect(NULL, 0);
        if (probe >= 0) {
            close(probe);
            return 0;
        }
        struct timespec ts = {0, 10 * 1000 * 1000};
        nanosleep(&ts, NULL);
    }
    return -1;
}

static int
send_all(int fd, const void *data, size_t len)
{
    const char *p = data;
    size_t off = 0;
    int tries = 0;
    while (off < len) {
        ssize_t n = write(fd, p + off, len - off);
        if (n > 0) {
            off += (size_t)n;
            tries = 0;
            continue;
        }
        if (n < 0 && errno == EINTR)
            continue;
        if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK) && tries < 200) {
            struct pollfd pf = {fd, POLLOUT, 0};
            poll(&pf, 1, 10);
            tries++;
            continue;
        }
        return -1;
    }
    return 0;
}

static void
send_line(int fd, const char *fmt, ...)
{
    char buf[256];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    if (n > 0)
        send_all(fd, buf, (size_t)(n < (int)sizeof(buf) ? n : (int)sizeof(buf) - 1));
}

static void
session_state_path(char *buf, size_t sz)
{
    const char *st = getenv("XDG_STATE_HOME");
    char dir[256];
    if (st != NULL && st[0] != '\0') {
        snprintf(dir, sizeof(dir), "%s", st);
    } else {
        const char *home = getenv("HOME");
        snprintf(dir, sizeof(dir), "%s/.local/state", home != NULL ? home : "/tmp");
    }
    char sub[320];
    snprintf(sub, sizeof(sub), "%s/lightterm", dir);
    mkdir(dir, 0700);
    mkdir(sub, 0700);
    chmod(sub, 0700);
    snprintf(buf, sz, "%s/sessions.state", sub);
}

static int
hex_digit(int c)
{
    if (c >= '0' && c <= '9')
        return c - '0';
    if (c >= 'a' && c <= 'f')
        return c - 'a' + 10;
    if (c >= 'A' && c <= 'F')
        return c - 'A' + 10;
    return -1;
}

static Layout *
layout_find(Layout *layouts, const char *base)
{
    for (int i = 0; i < SESS_MAX; i++)
        if (layouts[i].used && strcmp(layouts[i].base, base) == 0)
            return &layouts[i];
    return NULL;
}

static void
layout_remove(Layout *layouts, const char *base)
{
    Layout *l = layout_find(layouts, base);
    if (l == NULL)
        return;
    free(l->data);
    memset(l, 0, sizeof(*l));
}

static void
layout_set(Layout *layouts, const char *base, const char *data, size_t len)
{
    Layout *l = layout_find(layouts, base);
    if (l == NULL) {
        if (len == 0)
            return;
        for (int i = 0; i < SESS_MAX; i++) {
            if (!layouts[i].used) {
                l = &layouts[i];
                break;
            }
        }
        if (l == NULL)
            return;
        memset(l, 0, sizeof(*l));
        l->used = 1;
        snprintf(l->base, sizeof(l->base), "%s", base);
    }
    if (len == 0) {
        layout_remove(layouts, base);
        return;
    }
    char *nd = malloc(len + 1);
    if (nd == NULL)
        return;
    memcpy(nd, data, len);
    nd[len] = '\0';
    free(l->data);
    l->data = nd;
    l->len = len;
}

static void
layouts_clear(Layout *layouts)
{
    for (int i = 0; i < SESS_MAX; i++) {
        free(layouts[i].data);
        layouts[i].data = NULL;
        layouts[i].used = 0;
        layouts[i].len = 0;
    }
}

/* Sant om layouttexten har en lövnod med exakt detta sessionnamn. */
static int
layout_has_leaf(const Layout *l, const char *name)
{
    if (l == NULL || l->data == NULL)
        return 0;
    const char *p = l->data;
    size_t nl = strlen(name);
    while (*p != '\0') {
        const char *e = strchr(p, '\n');
        size_t len = e != NULL ? (size_t)(e - p) : strlen(p);
        if (len == nl + 2 && p[0] == 'L' && p[1] == ' ' && memcmp(p + 2, name, nl) == 0)
            return 1;
        if (e == NULL)
            break;
        p = e + 1;
    }
    return 0;
}

static int
group_has_sess(Sess *sessions, const char *base)
{
    for (int i = 0; i < SESS_MAX; i++)
        if (sessions[i].used && strcmp(sessions[i].base, base) == 0)
            return 1;
    return 0;
}

static void
group_cleanup(Sess *sessions, Layout *layouts, const char *base)
{
    if (!group_has_sess(sessions, base))
        layout_remove(layouts, base);
}

static void
session_state_save(Sess *sessions, Layout *layouts)
{
    char path[512], tmp[540];
    session_state_path(path, sizeof(path));
    snprintf(tmp, sizeof(tmp), "%s.tmp", path);
    int fd = open(tmp, O_WRONLY | O_CREAT | O_TRUNC, 0600);
    if (fd < 0)
        return;
    FILE *fp = fdopen(fd, "w");
    if (fp == NULL) {
        close(fd);
        unlink(tmp);
        return;
    }
    fputs("lightterm-sessions 2\n", fp);
    for (int i = 0; i < SESS_MAX; i++) {
        if (!sessions[i].used)
            continue;
        char cwd[PATH_MAX];
        snprintf(cwd, sizeof(cwd), "%s", "/");
        if (sessions[i].pid > 0) {
            char pp[64];
            snprintf(pp, sizeof(pp), "/proc/%d/cwd", (int)sessions[i].pid);
            ssize_t l = readlink(pp, cwd, sizeof(cwd) - 1);
            if (l > 0)
                cwd[l] = '\0';
            else
                snprintf(cwd, sizeof(cwd), "%s", "/");
        }
        for (char *p = cwd; *p != '\0'; p++)
            if (*p == '\n' || *p == '\r' || *p == '\t')
                *p = ' ';
        fprintf(fp, "S %s %s %d %d %d %s\n", sessions[i].name, sessions[i].base,
                sessions[i].cols, sessions[i].rows, (int)sessions[i].pid, cwd);
    }
    static const char hx[] = "0123456789abcdef";
    for (int i = 0; i < SESS_MAX; i++) {
        if (!layouts[i].used || layouts[i].data == NULL || layouts[i].len == 0)
            continue;
        fprintf(fp, "L %s ", layouts[i].base);
        for (size_t j = 0; j < layouts[i].len; j++) {
            unsigned char c = (unsigned char)layouts[i].data[j];
            fputc(hx[c >> 4], fp);
            fputc(hx[c & 15], fp);
        }
        fputc('\n', fp);
    }
    if (fclose(fp) != 0) {
        unlink(tmp);
        return;
    }
    chmod(tmp, 0600);
    if (rename(tmp, path) != 0)
        unlink(tmp);
}

static int
sess_spawn(Sess *s, int cols, int rows, char *const cmdargs[], const char *cwd)
{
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
    char slave_path[256];
    snprintf(slave_path, sizeof(slave_path), "%s", slave_name);
    struct winsize ws;
    memset(&ws, 0, sizeof(ws));
    ws.ws_col = (unsigned short)(cols > 0 ? cols : 80);
    ws.ws_row = (unsigned short)(rows > 0 ? rows : 24);
    ioctl(master, TIOCSWINSZ, &ws);
    s->cols = ws.ws_col;
    s->rows = ws.ws_row;
    pid_t pid = fork();
    if (pid < 0) {
        close(master);
        return -1;
    }
    if (pid == 0) {
        setsid();
        int slave = open(slave_path, O_RDWR);
        if (slave < 0)
            _exit(127);
        ioctl(slave, TIOCSCTTY, 0);
        dup2(slave, 0);
        dup2(slave, 1);
        dup2(slave, 2);
        if (slave > 2)
            close(slave);
        close(master);
        signal(SIGPIPE, SIG_DFL);
        const char *shell = getenv("SHELL");
        if (shell == NULL || shell[0] == '\0')
            shell = "/bin/sh";
        const char *home = getenv("HOME");
        if (cmdargs == NULL) {
            if (cwd != NULL && cwd[0] != '\0' && chdir(cwd) == 0) {
                /* återställd katalog */
            } else if (home != NULL && home[0] != '\0' && chdir(home) != 0) {
                /* behåll aktuell katalog */
            }
        }
        setenv("TERM", "lightterm-256color", 1);
        setenv("LIGHTTERM", "1", 1);
        if (cmdargs != NULL) {
            execvp(cmdargs[0], cmdargs);
            _exit(127);
        }
        char *argv[3];
        argv[0] = (char *)shell;
        argv[1] = "-l";
        argv[2] = NULL;
        execv(shell, argv);
        execv("/bin/sh", (char *const[]){"/bin/sh", NULL});
        _exit(127);
    }
    int fl = fcntl(master, F_GETFL, 0);
    if (fl >= 0)
        fcntl(master, F_SETFL, fl | O_NONBLOCK);
    fcntl(master, F_SETFD, FD_CLOEXEC);
    s->master = master;
    s->pid = pid;
    return 0;
}

static void
sess_remove(Sess *sessions, Conn *conns, int nconns, int idx)
{
    Sess *s = &sessions[idx];
    if (!s->used)
        return;
    for (int i = 0; i < nconns; i++) {
        if (conns[i].attached == idx) {
            shutdown(conns[i].fd, SHUT_RDWR);
            conns[i].attached = -1;
            conns[i].want_close = 1;
        }
    }
    if (s->master >= 0)
        close(s->master);
    s->master = -1;
    if (s->pid > 0) {
        kill(-s->pid, SIGHUP);
        kill(s->pid, SIGHUP);
        waitpid(s->pid, NULL, WNOHANG);
    }
    free(s->log);
    free(s->in);
    memset(s, 0, sizeof(*s));
    s->master = -1;
}

/* Skickar så mycket som klienten tar emot. Resten väntar på POLLOUT. */
static void
conn_pump(Conn *c, const Sess *s)
{
    if (c->want_close)
        return;
    for (int rounds = 0; rounds < 16; rounds++) {
        const char *data;
        size_t len;
        if (c->tail != NULL) {
            data = c->tail + c->tail_off;
            len = c->tail_len - c->tail_off;
            if (len == 0) {
                c->want_close = 1;
                return;
            }
        } else {
            unsigned long long first = s->out_total - s->log_len;
            if (c->pos < first)
                c->pos = first;
            len = (size_t)(s->out_total - c->pos);
            data = s->log + (c->pos - first);
            if (len == 0)
                return;
        }
        if (len > 65536)
            len = 65536;
        ssize_t n = write(c->fd, data, len);
        if (n < 0 && errno == EINTR)
            continue;
        if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK))
            return;
        if (n <= 0) {
            c->want_close = 1;
            return;
        }
        if (c->tail != NULL)
            c->tail_off += (size_t)n;
        else
            c->pos += (size_t)n;
        c->progress_ms = mono_ms();
    }
}

/* Sant om sessionens program ska vänta på en klient som ligger efter. */
static int
sess_paused(const Sess *s, int idx, const Conn *conns, int nconns, long long now)
{
    int current = 0, stalled = 0;
    for (int i = 0; i < nconns; i++) {
        const Conn *c = &conns[i];
        if (c->attached != idx || c->want_close)
            continue;
        if (s->out_total - c->pos < SESS_OUT_HIGH)
            current = 1;
        else if (now - c->progress_ms < SESS_STALL_MS)
            return 1;
        else
            stalled = 1;
    }
    return stalled && !current;
}

/* Skalet är avslutat: låt klienterna läsa klart och ta bort sessionen. */
static void
sess_finish(Sess *sessions, Conn *conns, int nconns, int idx)
{
    Sess *s = &sessions[idx];
    for (int i = 0; i < nconns; i++) {
        Conn *c = &conns[i];
        if (c->attached != idx || c->want_close)
            continue;
        conn_pump(c, s);
        size_t left = (size_t)(s->out_total - c->pos);
        if (c->want_close || left == 0)
            continue;
        c->tail = malloc(left);
        if (c->tail == NULL)
            continue;
        memcpy(c->tail, s->log + (s->log_len - left), left);
        c->tail_len = left;
        c->tail_off = 0;
        c->attached = -1;
    }
    sess_remove(sessions, conns, nconns, idx);
}

/* Skriver köad inmatning till programmet. Resten väntar på POLLOUT. */
static void
sess_flush_input(Sess *s)
{
    size_t off = 0;
    while (off < s->in_len) {
        ssize_t n = write(s->master, s->in + off, s->in_len - off);
        if (n > 0) {
            off += (size_t)n;
            continue;
        }
        if (n < 0 && errno == EINTR)
            continue;
        if (n < 0 && errno != EAGAIN && errno != EWOULDBLOCK)
            off = s->in_len; /* ingen läser längre */
        break;
    }
    if (off > 0) {
        s->in_len -= off;
        memmove(s->in, s->in + off, s->in_len);
    }
}

static void
sess_input(Sess *s, const char *data, size_t len)
{
    if (s->in_len + len > s->in_cap) {
        size_t ncap = s->in_cap == 0 ? 4096 : s->in_cap;
        while (ncap < s->in_len + len)
            ncap *= 2;
        char *nb = realloc(s->in, ncap);
        if (nb == NULL)
            return;
        s->in = nb;
        s->in_cap = ncap;
    }
    memcpy(s->in + s->in_len, data, len);
    s->in_len += len;
    sess_flush_input(s);
}

static void
sess_log_append(Sess *s, const char *data, size_t len)
{
    if (len > SESS_LOG_MAX)
        len = SESS_LOG_MAX;
    if (s->log_len + len > SESS_LOG_MAX) {
        size_t drop = s->log_len + len - SESS_LOG_MAX;
        if (drop > s->log_len)
            drop = s->log_len;
        memmove(s->log, s->log + drop, s->log_len - drop);
        s->log_len -= drop;
    }
    if (s->log_len + len + 1 > s->log_cap) {
        size_t ncap = s->log_cap == 0 ? 8192 : s->log_cap;
        while (ncap < s->log_len + len + 1)
            ncap *= 2;
        if (ncap > SESS_LOG_MAX + 1)
            ncap = SESS_LOG_MAX + 1;
        char *nl = realloc(s->log, ncap);
        if (nl == NULL)
            return;
        s->log = nl;
        s->log_cap = ncap;
    }
    memcpy(s->log + s->log_len, data, len);
    s->log_len += len;
    s->out_total += len;
    s->log[s->log_len] = '\0';
}

/* Tar bort stängda anslutningar. */
static void
conns_sweep(Conn *conns, int *nconns)
{
    for (int i = 0; i < *nconns; ) {
        Conn *c = &conns[i];
        if (!c->want_close) {
            i++;
            continue;
        }
        close(c->fd);
        free(c->lay_buf);
        free(c->tail);
        *c = conns[--(*nconns)];
    }
}

static int
sess_by_name(Sess *sessions, const char *name)
{
    for (int i = 0; i < SESS_MAX; i++) {
        if (sessions[i].used && strcmp(sessions[i].name, name) == 0)
            return i;
    }
    return -1;
}

static int
sess_new(Sess *sessions, const char *name, const char *base, int cols, int rows,
         char *const cmdargs[], const char *cwd)
{
    for (int i = 0; i < SESS_MAX; i++) {
        if (!sessions[i].used) {
            Sess *s = &sessions[i];
            memset(s, 0, sizeof(*s));
            s->master = -1;
            snprintf(s->name, sizeof(s->name), "%s", name);
            snprintf(s->base, sizeof(s->base), "%s", base);
            if (sess_spawn(s, cols, rows, cmdargs, cwd) != 0)
                return -1;
            s->used = 1;
            return i;
        }
    }
    return -1;
}

/* Kör serverns händelseloop. Anropas i barnprocessen efter fork. */
void
session_server_run(void)
{
    char path[256];
    session_socket(path, sizeof(path));
    int lfd = socket(AF_UNIX, SOCK_STREAM, 0);
    if (lfd < 0)
        return;
    struct sockaddr_un sa;
    memset(&sa, 0, sizeof(sa));
    sa.sun_family = AF_UNIX;
    if (strlen(path) >= sizeof(sa.sun_path)) {
        close(lfd);
        return;
    }
    memcpy(sa.sun_path, path, strlen(path) + 1);
    if (bind(lfd, (struct sockaddr *)&sa, sizeof(sa)) != 0) {
        int e = errno;
        int live = 0;
        if (e == EADDRINUSE) {
            int probe = session_connect(NULL, 0);
            if (probe >= 0) {
                close(probe);
                live = 1;
            }
        }
        /* Rör aldrig socketen eller tillståndet om en annan server lever. */
        if (live || e != EADDRINUSE) {
            close(lfd);
            return;
        }
        unlink(path);
        if (bind(lfd, (struct sockaddr *)&sa, sizeof(sa)) != 0) {
            close(lfd);
            return;
        }
    }
    if (listen(lfd, 16) != 0) {
        close(lfd);
        unlink(path);
        return;
    }
    chmod(path, 0600);
    struct stat bound_st;
    if (stat(path, &bound_st) != 0)
        memset(&bound_st, 0, sizeof(bound_st));
    int fl = fcntl(lfd, F_GETFL, 0);
    if (fl >= 0)
        fcntl(lfd, F_SETFL, fl | O_NONBLOCK);
    fcntl(lfd, F_SETFD, FD_CLOEXEC);

    Sess sessions[SESS_MAX];
    Layout layouts[SESS_MAX];
    for (int i = 0; i < SESS_MAX; i++) {
        memset(&sessions[i], 0, sizeof(sessions[i]));
        sessions[i].master = -1;
        memset(&layouts[i], 0, sizeof(layouts[i]));
    }
    PaneRes res[SESS_RES_MAX];
    memset(res, 0, sizeof(res));
    Conn *conns = calloc(SESS_MAX * 4, sizeof(Conn));
    if (conns == NULL) {
        close(lfd);
        unlink(path);
        return;
    }
    int maxconns = SESS_MAX * 4;
    int nconns = 0;
    int had_activity = 0;
    int idle_ticks = 0;
    int socket_ours = 1;
    int clean_exit = 0;
    {
        char sp[512];
        session_state_path(sp, sizeof(sp));
        FILE *sf = fopen(sp, "r");
        if (sf != NULL) {
            int ver = 0;
            char *ln = NULL;
            size_t cap = 0;
            ssize_t ll = getline(&ln, &cap, sf);
            if (ll > 0 && strncmp(ln, "lightterm-sessions 1", 20) == 0)
                ver = 1;
            else if (ll > 0 && strncmp(ln, "lightterm-sessions 2", 20) == 0)
                ver = 2;
            if (ver == 0) {
                free(ln);
                ln = NULL;
                fclose(sf);
                sf = NULL;
            }
            while (sf != NULL && getline(&ln, &cap, sf) > 0) {
                size_t l = strlen(ln);
                while (l > 0 && (ln[l - 1] == '\n' || ln[l - 1] == '\r'))
                    ln[--l] = '\0';
                if (ln[0] == 'L' && ln[1] == ' ' && ver == 2) {
                    const char *p = ln + 2;
                    size_t bl = 0;
                    while (p[bl] != '\0' && p[bl] != ' ')
                        bl++;
                    if (bl == 0 || bl >= SESS_NAME_MAX)
                        continue;
                    char base[SESS_NAME_MAX];
                    memcpy(base, p, bl);
                    base[bl] = '\0';
                    if (!session_name_valid(base))
                        continue;
                    const char *h = p + bl;
                    while (*h == ' ')
                        h++;
                    size_t hl = strlen(h);
                    if (hl == 0 || (hl % 2) != 0 || hl / 2 > SESS_LAYOUT_MAX)
                        continue;
                    char *buf = malloc(hl / 2 + 1);
                    if (buf == NULL)
                        continue;
                    int ok = 1;
                    for (size_t k = 0; k < hl / 2; k++) {
                        int hi = hex_digit((unsigned char)h[k * 2]);
                        int lo = hex_digit((unsigned char)h[k * 2 + 1]);
                        if (hi < 0 || lo < 0) {
                            ok = 0;
                            break;
                        }
                        buf[k] = (char)((hi << 4) | lo);
                    }
                    if (ok) {
                        buf[hl / 2] = '\0';
                        layout_set(layouts, base, buf, hl / 2);
                    }
                    free(buf);
                } else if (ln[0] == 'S' && ln[1] == ' ') {
                    char nm[SESS_NAME_MAX], bs[SESS_NAME_MAX], cw[PATH_MAX];
                    int cl = 0, rw = 0, pid = 0, used = 0;
                    cw[0] = '\0';
                    bs[0] = '\0';
                    if (ver == 2) {
                        if (sscanf(ln, "S %63s %63s %d %d %d %n", nm, bs, &cl, &rw, &pid, &used) < 5)
                            continue;
                    } else {
                        if (sscanf(ln, "S %63s %d %d %d %n", nm, &cl, &rw, &pid, &used) < 4)
                            continue;
                        snprintf(bs, sizeof(bs), "%s", nm);
                    }
                    if (!session_name_valid(nm) || !session_name_valid(bs) || cl < 1 || rw < 1 ||
                        cl > 1000 || rw > 1000)
                        continue;
                    snprintf(cw, sizeof(cw), "%s", ln + used);
                    size_t wl = strlen(cw);
                    while (wl > 0 && (cw[wl - 1] == '\n' || cw[wl - 1] == '\r'))
                        cw[--wl] = '\0';
                    if (sess_by_name(sessions, nm) < 0)
                        (void)sess_new(sessions, nm, bs, cl, rw, NULL, cw[0] ? cw : NULL);
                }
            }
            free(ln);
            if (sf != NULL)
                fclose(sf);
        }
        /* Layout utan levande panel i gruppen är föråldrad. */
        for (int i = 0; i < SESS_MAX; i++) {
            if (layouts[i].used && !group_has_sess(sessions, layouts[i].base)) {
                char base[SESS_NAME_MAX];
                snprintf(base, sizeof(base), "%s", layouts[i].base);
                layout_remove(layouts, base);
            }
        }
    }

    for (;;) {
        struct pollfd pfds[SESS_MAX * 4 + SESS_MAX + 1];
        int ptype[SESS_MAX * 4 + SESS_MAX + 1];
        int pidx[SESS_MAX * 4 + SESS_MAX + 1];
        int pn = 0;
        long long now = mono_ms();
        conns_sweep(conns, &nconns);
        pfds[pn].fd = lfd;
        pfds[pn].events = POLLIN;
        pfds[pn].revents = 0;
        ptype[pn] = 0;
        pidx[pn] = 0;
        pn++;
        for (int i = 0; i < nconns; i++) {
            Conn *c = &conns[i];
            short ev = 0;
            if (c->tail != NULL) {
                ev = POLLOUT;
            } else if (c->attached < 0) {
                ev = POLLIN;
            } else {
                Sess *s = &sessions[c->attached];
                if (s->in_len < SESS_IN_HIGH)
                    ev |= POLLIN;
                if (c->pos < s->out_total)
                    ev |= POLLOUT;
                else
                    c->progress_ms = now;
            }
            pfds[pn].fd = c->fd;
            pfds[pn].events = ev;
            pfds[pn].revents = 0;
            ptype[pn] = 1;
            pidx[pn] = i;
            pn++;
        }
        for (int i = 0; i < SESS_MAX; i++) {
            if (!sessions[i].used || sessions[i].master < 0)
                continue;
            short ev = 0;
            if (!sess_paused(&sessions[i], i, conns, nconns, now))
                ev |= POLLIN;
            if (sessions[i].in_len > 0)
                ev |= POLLOUT;
            if (ev == 0)
                continue; /* annars skulle POLLHUP väcka oss hela tiden */
            pfds[pn].fd = sessions[i].master;
            pfds[pn].events = ev;
            pfds[pn].revents = 0;
            ptype[pn] = 2;
            pidx[pn] = i;
            pn++;
        }
        int r = poll(pfds, (nfds_t)pn, 1000);
        if (r < 0) {
            if (errno == EINTR)
                continue;
            break;
        }
        if (r == 0) {
            struct stat now_st;
            if (stat(path, &now_st) != 0 || now_st.st_ino != bound_st.st_ino ||
                now_st.st_dev != bound_st.st_dev) {
                /* Socketen är borta eller ersatt: lämna tillståndet orört. */
                socket_ours = 0;
                break;
            }
            /* Städa döda skal. */
            for (int i = 0; i < SESS_MAX; i++) {
                if (!sessions[i].used || sessions[i].pid <= 0)
                    continue;
                /* Pausad: programmets sista utdata är inte läst än. */
                if (sess_paused(&sessions[i], i, conns, nconns, now))
                    continue;
                int st;
                if (waitpid(sessions[i].pid, &st, WNOHANG) == sessions[i].pid) {
                    char base[SESS_NAME_MAX];
                    snprintf(base, sizeof(base), "%s", sessions[i].base);
                    sessions[i].pid = 0;
                    sess_finish(sessions, conns, nconns, i);
                    group_cleanup(sessions, layouts, base);
                    session_state_save(sessions, layouts);
                }
            }
            if (had_activity && nconns == 0) {
                int any = 0;
                for (int i = 0; i < SESS_MAX; i++)
                    if (sessions[i].used)
                        any = 1;
                if (!any && ++idle_ticks >= 3) {
                    clean_exit = 1;
                    break;
                }
            }
            continue;
        }
        idle_ticks = 0;
        for (int k = 0; k < pn; k++) {
            if (pfds[k].revents == 0)
                continue;
            if (ptype[k] == 0) {
                for (;;) {
                    int cfd = accept(lfd, NULL, NULL);
                    if (cfd < 0)
                        break;
                    struct ucred cred;
                    socklen_t cl = sizeof(cred);
                    if (getsockopt(cfd, SOL_SOCKET, SO_PEERCRED, &cred, &cl) != 0 ||
                        cred.uid != getuid()) {
                        close(cfd);
                        continue;
                    }
                    if (nconns >= maxconns) {
                        close(cfd);
                        continue;
                    }
                    int cf = fcntl(cfd, F_GETFL, 0);
                    if (cf >= 0)
                        fcntl(cfd, F_SETFL, cf | O_NONBLOCK);
                    fcntl(cfd, F_SETFD, FD_CLOEXEC);
                    memset(&conns[nconns], 0, sizeof(Conn));
                    conns[nconns].fd = cfd;
                    conns[nconns].attached = -1;
                    nconns++;
                    had_activity = 1;
                }
            } else if (ptype[k] == 1) {
                int ci = pidx[k];
                if (ci >= nconns || conns[ci].want_close)
                    continue;
                Conn *c = &conns[ci];
                if (c->tail != NULL || (pfds[k].revents & POLLOUT) != 0)
                    conn_pump(c, c->tail != NULL ? NULL : &sessions[c->attached]);
                if (c->tail != NULL || c->want_close ||
                    (pfds[k].revents & (POLLIN | POLLHUP | POLLERR)) == 0)
                    continue;
                char tmp[2048];
                ssize_t n = read(c->fd, tmp, sizeof(tmp));
                if (n <= 0) {
                    if (n < 0 && (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK))
                        continue;
                    c->want_close = 1;
                    continue;
                }
                if (c->attached >= 0) {
                    Sess *s = &sessions[c->attached];
                    if (s->used && s->master >= 0)
                        sess_input(s, tmp, (size_t)n);
                    continue;
                }
                if (c->len + (size_t)n >= sizeof(c->buf)) {
                    send_line(c->fd, "ERR message too long\n");
                    c->want_close = 1;
                    continue;
                }
                memcpy(c->buf + c->len, tmp, (size_t)n);
                c->len += (size_t)n;
                c->buf[c->len] = '\0';
                /* Flera kommandon kan ligga i bufferten (t.ex. LAYOUT). */
                for (;;) {
                    if (c->want_close || c->attached >= 0)
                        break;
                    char *nl = memchr(c->buf, '\n', c->len);
                    if (nl == NULL)
                        break;
                    *nl = '\0';
                    size_t used = (size_t)(nl - c->buf) + 1;
                    char line[SESS_MSG_MAX];
                    snprintf(line, sizeof(line), "%s", c->buf);
                    memmove(c->buf, c->buf + used, c->len - used);
                    c->len -= used;
                    c->buf[c->len] = '\0';
                    char cmd[16] = "", arg[128] = "", cmdhex[900] = "";
                    int cols = 0, rows = 0;
                    if (sscanf(line, "%15s %127s %d %d %899s", cmd, arg, &cols, &rows, cmdhex) < 1) {
                        send_line(c->fd, "ERR bad command\n");
                        c->want_close = 1;
                        break;
                    }
                    if (strcmp(cmd, "LIST") == 0) {
                        char seen[SESS_MAX][SESS_NAME_MAX];
                        int nseen = 0;
                        for (int i = 0; i < SESS_MAX; i++) {
                            if (!sessions[i].used)
                                continue;
                            const char *b = sessions[i].base[0] != '\0' ? sessions[i].base
                                                                        : sessions[i].name;
                            int have = 0;
                            for (int j = 0; j < nseen; j++)
                                if (strcmp(seen[j], b) == 0)
                                    have = 1;
                            if (have)
                                continue;
                            snprintf(seen[nseen++], SESS_NAME_MAX, "%s", b);
                            int rep = -1;
                            for (int j = 0; j < SESS_MAX; j++)
                                if (sessions[j].used && strcmp(sessions[j].base, b) == 0 &&
                                    strcmp(sessions[j].name, b) == 0)
                                    rep = j;
                            if (rep < 0)
                                for (int j = 0; j < SESS_MAX; j++)
                                    if (sessions[j].used && strcmp(sessions[j].base, b) == 0) {
                                        rep = j;
                                        break;
                                    }
                            if (rep >= 0)
                                send_line(c->fd, "SESSION %s %dx%d %d\n", b, sessions[rep].cols,
                                          sessions[rep].rows, (int)sessions[rep].pid);
                        }
                        send_line(c->fd, "END\n");
                        c->want_close = 1;
                    } else if (strcmp(cmd, "KILL") == 0 && session_name_valid(arg)) {
                        int whole = layout_find(layouts, arg) != NULL;
                        for (int i = 0; i < SESS_MAX; i++)
                            if (sessions[i].used && strcmp(sessions[i].base, arg) == 0)
                                whole = 1;
                        int idx = sess_by_name(sessions, arg);
                        if (!whole && idx < 0) {
                            send_line(c->fd, "ERR no such session\n");
                        } else {
                            if (whole) {
                                for (int i = 0; i < SESS_MAX; i++)
                                    if (sessions[i].used && strcmp(sessions[i].base, arg) == 0)
                                        sess_remove(sessions, conns, nconns, i);
                                layout_remove(layouts, arg);
                            } else {
                                char base[SESS_NAME_MAX];
                                snprintf(base, sizeof(base), "%s", sessions[idx].base);
                                sess_remove(sessions, conns, nconns, idx);
                                group_cleanup(sessions, layouts, base);
                            }
                            session_state_save(sessions, layouts);
                            send_line(c->fd, "OK\n");
                        }
                        c->want_close = 1;
                    } else if (strcmp(cmd, "DETACH") == 0 && session_name_valid(arg)) {
                        int found = layout_find(layouts, arg) != NULL;
                        for (int i = 0; i < SESS_MAX; i++)
                            if (sessions[i].used && (strcmp(sessions[i].base, arg) == 0 ||
                                                     strcmp(sessions[i].name, arg) == 0))
                                found = 1;
                        if (!found) {
                            send_line(c->fd, "ERR no such session\n");
                        } else {
                            for (int i = 0; i < SESS_MAX; i++) {
                                if (!sessions[i].used)
                                    continue;
                                if (strcmp(sessions[i].base, arg) != 0 &&
                                    strcmp(sessions[i].name, arg) != 0)
                                    continue;
                                for (int j = 0; j < nconns; j++) {
                                    if (conns[j].attached == i) {
                                        shutdown(conns[j].fd, SHUT_RDWR);
                                        conns[j].want_close = 1;
                                    }
                                }
                            }
                            send_line(c->fd, "OK\n");
                        }
                        c->want_close = 1;
                    } else if (strcmp(cmd, "LAYOUT") == 0) {
                        char sub[16] = "", base[SESS_NAME_MAX] = "", chunk[900] = "";
                        int nsub = sscanf(line, "LAYOUT %15s", sub);
                        int nf = 0;
                        if (nsub == 1 && strcmp(sub, "PART") == 0) {
                            nf = sscanf(line, "LAYOUT PART %899s", chunk);
                        } else if (nsub == 1) {
                            nf = sscanf(line, "LAYOUT %*15s %63s", base);
                        }
                        if (strcmp(sub, "GET") == 0 && nf >= 1 && session_name_valid(base)) {
                            for (int i = 0; i < SESS_MAX; i++)
                                if (sessions[i].used && strcmp(sessions[i].base, base) == 0)
                                    send_line(c->fd, "MEMBER %s\n", sessions[i].name);
                            Layout *l = layout_find(layouts, base);
                            if (l != NULL && l->data != NULL) {
                                static const char hx[] = "0123456789abcdef";
                                for (size_t off = 0; off < l->len; off += SESS_LAYOUT_CHUNK) {
                                    size_t cn = l->len - off;
                                    if (cn > SESS_LAYOUT_CHUNK)
                                        cn = SESS_LAYOUT_CHUNK;
                                    char out[8 + SESS_LAYOUT_CHUNK * 2 + 2];
                                    int o = snprintf(out, sizeof(out), "LAYOUT ");
                                    for (size_t j = 0; j < cn; j++) {
                                        unsigned char ch = (unsigned char)l->data[off + j];
                                        out[o++] = hx[ch >> 4];
                                        out[o++] = hx[ch & 15];
                                    }
                                    out[o++] = '\n';
                                    send_all(c->fd, out, (size_t)o);
                                }
                            }
                            send_line(c->fd, "END\n");
                            c->want_close = 1;
                        } else if (strcmp(sub, "BEGIN") == 0 && nf >= 1 && session_name_valid(base)) {
                            snprintf(c->lay_base, sizeof(c->lay_base), "%s", base);
                            c->lay_len = 0;
                            c->lay_err = 0;
                        } else if (strcmp(sub, "PART") == 0 && c->lay_base[0] != '\0' &&
                                   nf >= 1 && !c->lay_err) {
                            size_t hl = strlen(chunk);
                            if ((hl % 2) != 0 || hl / 2 > SESS_LAYOUT_CHUNK * 2) {
                                c->lay_err = 1;
                            } else {
                                size_t add = hl / 2;
                                if (c->lay_len + add > SESS_LAYOUT_MAX) {
                                    c->lay_err = 1;
                                } else {
                                    if (c->lay_len + add + 1 > c->lay_cap) {
                                        size_t nc = c->lay_cap == 0 ? 1024 : c->lay_cap;
                                        while (nc < c->lay_len + add + 1)
                                            nc *= 2;
                                        char *nb = realloc(c->lay_buf, nc);
                                        if (nb == NULL)
                                            c->lay_err = 1;
                                        else {
                                            c->lay_buf = nb;
                                            c->lay_cap = nc;
                                        }
                                    }
                                    if (!c->lay_err) {
                                        for (size_t j = 0; j < add; j++) {
                                            int hi = hex_digit((unsigned char)chunk[j * 2]);
                                            int lo = hex_digit((unsigned char)chunk[j * 2 + 1]);
                                            if (hi < 0 || lo < 0) {
                                                c->lay_err = 1;
                                                break;
                                            }
                                            c->lay_buf[c->lay_len + j] = (char)((hi << 4) | lo);
                                        }
                                        if (!c->lay_err)
                                            c->lay_len += add;
                                    }
                                }
                            }
                        } else if (strcmp(sub, "END") == 0 && c->lay_base[0] != '\0' &&
                                   (nf < 1 || strcmp(base, c->lay_base) == 0)) {
                            if (c->lay_err) {
                                send_line(c->fd, "ERR bad layout\n");
                            } else {
                                layout_set(layouts, c->lay_base, c->lay_len > 0 ? c->lay_buf : NULL,
                                           c->lay_len);
                                session_state_save(sessions, layouts);
                                send_line(c->fd, "OK\n");
                            }
                            c->lay_base[0] = '\0';
                            c->lay_err = 0;
                            c->want_close = 1;
                        } else {
                            send_line(c->fd, "ERR bad layout command\n");
                            c->want_close = 1;
                        }
                    } else if (strcmp(cmd, "NEWNAME") == 0 && session_name_valid(arg)) {
                        char cand[SESS_NAME_MAX];
                        int chosen = 0;
                        time_t nowt = time(NULL);
                        for (int pnum = 1; pnum < 10000 && !chosen; pnum++) {
                            int w = snprintf(cand, sizeof(cand), "%s.%d", arg, pnum);
                            if (w <= 0 || w >= (int)sizeof(cand))
                                break;
                            int taken = 0;
                            for (int i = 0; i < SESS_MAX; i++)
                                if (sessions[i].used && strcmp(sessions[i].name, cand) == 0)
                                    taken = 1;
                            for (int i = 0; i < SESS_RES_MAX; i++)
                                if (res[i].used && nowt - res[i].when <= 10 &&
                                    strcmp(res[i].name, cand) == 0)
                                    taken = 1;
                            Layout *l = layout_find(layouts, arg);
                            if (!taken && layout_has_leaf(l, cand))
                                taken = 1;
                            if (taken)
                                continue;
                            int slot = -1;
                            for (int i = 0; i < SESS_RES_MAX; i++)
                                if (!res[i].used || nowt - res[i].when > 10) {
                                    slot = i;
                                    break;
                                }
                            if (slot < 0)
                                break;
                            memset(&res[slot], 0, sizeof(res[slot]));
                            res[slot].used = 1;
                            snprintf(res[slot].name, sizeof(res[slot].name), "%.63s", cand);
                            snprintf(res[slot].base, sizeof(res[slot].base), "%.63s", arg);
                            res[slot].when = nowt;
                            send_line(c->fd, "OK %s\n", cand);
                            chosen = 1;
                        }
                        if (!chosen)
                            send_line(c->fd, "ERR no free pane name\n");
                        c->want_close = 1;
                    } else if (strcmp(cmd, "ATTACH") == 0 && session_name_valid(arg)) {
                        if (cols < 1) cols = 80;
                        if (rows < 1) rows = 24;
                        if (cols > 1000) cols = 1000;
                        if (rows > 1000) rows = 1000;
                        int idx = sess_by_name(sessions, arg);
                        int created = 0;
                        if (idx < 0) {
                            char base[SESS_NAME_MAX];
                            snprintf(base, sizeof(base), "%.*s", SESS_NAME_MAX - 1, arg);
                            time_t nowt = time(NULL);
                            for (int rr = 0; rr < SESS_RES_MAX; rr++) {
                                if (res[rr].used && nowt - res[rr].when <= 10 &&
                                    strcmp(res[rr].name, arg) == 0) {
                                    snprintf(base, sizeof(base), "%.63s", res[rr].base);
                                    res[rr].used = 0;
                                    break;
                                }
                            }
                            char *cargs[17];
                            int cn = 0;
                            char *save = NULL;
                            char *tok = cmdhex[0] != '\0' ? strtok_r(cmdhex, ",", &save) : NULL;
                            while (tok != NULL && cn < 16) {
                                size_t tl = strlen(tok);
                                if ((tl % 2) != 0 || tl / 2 >= 256) {
                                    cn = 0;
                                    break;
                                }
                                char *a = calloc(1, tl / 2 + 1);
                                if (a == NULL) {
                                    cn = 0;
                                    break;
                                }
                                int hv_ok = 1;
                                for (size_t q = 0; q < tl / 2; q++) {
                                    int hi = hex_digit((unsigned char)tok[q * 2]);
                                    int lo = hex_digit((unsigned char)tok[q * 2 + 1]);
                                    if (hi < 0 || lo < 0) {
                                        hv_ok = 0;
                                        break;
                                    }
                                    a[q] = (char)((hi << 4) | lo);
                                }
                                if (!hv_ok || a[0] == '\0') {
                                    free(a);
                                    cn = 0;
                                    break;
                                }
                                cargs[cn++] = a;
                                tok = strtok_r(NULL, ",", &save);
                            }
                            cargs[cn] = NULL;
                            if (cn == 0)
                                idx = sess_new(sessions, arg, base, cols, rows, NULL, NULL);
                            else
                                idx = sess_new(sessions, arg, base, cols, rows, cargs, NULL);
                            for (int q = 0; q < cn; q++)
                                free(cargs[q]);
                            created = 1;
                        }
                        if (idx < 0) {
                            send_line(c->fd, "ERR cannot start session\n");
                            c->want_close = 1;
                            break;
                        }
                        Sess *s = &sessions[idx];
                        if (created && s->used && s->cols > 0)
                            session_state_save(sessions, layouts);
                        send_line(c->fd, "OK\n");
                        /* Loggen spelas upp från början, i klientens takt. */
                        c->attached = idx;
                        c->pos = s->out_total - s->log_len;
                        c->progress_ms = mono_ms();
                        conn_pump(c, s);
                    } else {
                        send_line(c->fd, "ERR unknown command\n");
                        c->want_close = 1;
                    }
                }
            } else if (ptype[k] == 2) {
                int si = pidx[k];
                Sess *s = &sessions[si];
                if (!s->used || s->master < 0)
                    continue; /* borttagen tidigare i samma varv */
                if (s->in_len > 0)
                    sess_flush_input(s);
                if ((pfds[k].events & POLLIN) == 0)
                    continue; /* pausad: läs inte förrän klienterna hunnit ikapp */
                char buf[16384];
                int rounds = 0, died = 0;
                for (;;) {
                    ssize_t n = read(s->master, buf, sizeof(buf));
                    if (n > 0) {
                        sess_log_append(s, buf, (size_t)n);
                        for (int i = 0; i < nconns; i++)
                            if (conns[i].attached == si)
                                conn_pump(&conns[i], s);
                        if (++rounds >= 4)
                            break;
                        continue;
                    }
                    if (n == 0) {
                        died = 1;
                        break;
                    }
                    if (errno == EINTR)
                        continue;
                    if (errno == EAGAIN || errno == EWOULDBLOCK)
                        break;
                    died = 1;
                    break;
                }
                if (died) {
                    int st;
                    waitpid(s->pid, &st, WNOHANG);
                    s->pid = 0;
                    char base[SESS_NAME_MAX];
                    snprintf(base, sizeof(base), "%s", s->base);
                    sess_finish(sessions, conns, nconns, si);
                    group_cleanup(sessions, layouts, base);
                    session_state_save(sessions, layouts);
                }
            }
        }
        conns_sweep(conns, &nconns);
        if (had_activity && nconns == 0) {
            int any = 0;
            for (int i = 0; i < SESS_MAX; i++)
                if (sessions[i].used)
                    any = 1;
            if (!any && ++idle_ticks >= 3) {
                clean_exit = 1;
                break;
            }
        }
    }
    {
        int left = 0;
        for (int i = 0; i < SESS_MAX; i++)
            if (sessions[i].used)
                left = 1;
        for (int i = 0; i < SESS_MAX; i++)
            if (sessions[i].used)
                sess_remove(sessions, conns, nconns, i);
        /* Skriv aldrig över sparat tillstånd vid oväntad avslutning eller
         * när en annan server tagit över socketen. Bara en normal tom
         * avslutning får rensa filen. */
        if (clean_exit && socket_ours && !left)
            session_state_save(sessions, layouts);
    }
    layouts_clear(layouts);
    for (int i = 0; i < nconns; i++) {
        close(conns[i].fd);
        free(conns[i].lay_buf);
        free(conns[i].tail);
    }
    free(conns);
    close(lfd);
    if (socket_ours)
        unlink(path);
}

/* Brygga i fönstrets PTY: stdin -> server, server -> stdout. */
int
session_bridge(const char *name)
{
    return session_bridge_args(name, NULL);
}

int
session_bridge_args(const char *name, char *const args[])
{
    if (!session_name_valid(name)) {
        fprintf(stderr, "%s: invalid session name\n", LIGHTTERM_NAME);
        return 2;
    }
    int fd = session_connect(NULL, 0);
    if (fd < 0)
        return 1;
    struct winsize ws;
    memset(&ws, 0, sizeof(ws));
    if (ioctl(STDOUT_FILENO, TIOCGWINSZ, &ws) != 0)
        memset(&ws, 0, sizeof(ws));
    char msg[1024];
    static const char hx[] = "0123456789abcdef";
    int n = snprintf(msg, sizeof(msg), "ATTACH %s %d %d", name,
                     ws.ws_col > 0 ? ws.ws_col : 80, ws.ws_row > 0 ? ws.ws_row : 24);
    if (args != NULL) {
        int first = 1;
        for (int i = 0; args[i] != NULL && i < 16; i++) {
            size_t al = strlen(args[i]);
            if (n + (int)(al * 2) + 4 >= (int)sizeof(msg))
                break;
            msg[n++] = first ? ' ' : ',';
            first = 0;
            for (size_t k = 0; k < al; k++) {
                unsigned char c = (unsigned char)args[i][k];
                msg[n++] = hx[c >> 4];
                msg[n++] = hx[c & 15];
            }
        }
    }
    msg[n++] = '\n';
    msg[n] = '\0';
    if (send_all(fd, msg, (size_t)n) != 0) {
        close(fd);
        return 1;
    }
    /* Läs OK-raden. */
    char ok[32];
    size_t ol = 0;
    while (ol + 1 < sizeof(ok)) {
        char ch;
        ssize_t r = read(fd, &ch, 1);
        if (r <= 0) {
            if (r < 0 && errno == EINTR)
                continue;
            close(fd);
            return 1;
        }
        if (ch == '\n')
            break;
        ok[ol++] = ch;
    }
    ok[ol] = '\0';
    if (strncmp(ok, "OK", 2) != 0) {
        close(fd);
        return 1;
    }
    /* Rå läge på fönstrets PTY så tecken och utdata passerar oförändrade. */
    struct termios tio;
    if (tcgetattr(STDIN_FILENO, &tio) == 0) {
        cfmakeraw(&tio);
        tcsetattr(STDIN_FILENO, TCSANOW, &tio);
    }
    fcntl(fd, F_SETFL, fcntl(fd, F_GETFL, 0) | O_NONBLOCK);
    int kill_on_close = getenv("LIGHTTERM_SESSION_KILL_ON_CLOSE") != NULL;
    int stdin_open = 1;
    /* Tangentbord och utdata får aldrig vänta på varandra: servern slutar läsa
     * när programmet inte tar emot, och då måste utdata ändå kunna passera. */
    signal(SIGPIPE, SIG_IGN);
    char up[65536];
    size_t up_len = 0;
    for (;;) {
        struct pollfd pf[2];
        int pn = 0;
        int i_stdin = -1, i_srv = -1;
        if (stdin_open && up_len < sizeof(up)) {
            i_stdin = pn;
            pf[pn].fd = STDIN_FILENO;
            pf[pn].events = POLLIN;
            pf[pn].revents = 0;
            pn++;
        }
        i_srv = pn;
        pf[pn].fd = fd;
        pf[pn].events = (short)(up_len > 0 ? POLLIN | POLLOUT : POLLIN);
        pf[pn].revents = 0;
        pn++;
        int pr = poll(pf, (nfds_t)pn, 200);
        if (pr < 0) {
            if (errno == EINTR)
                continue;
            break;
        }
        if (i_stdin >= 0 && (pf[i_stdin].revents & (POLLIN | POLLHUP | POLLERR))) {
            ssize_t r = read(STDIN_FILENO, up + up_len, sizeof(up) - up_len);
            if (r > 0) {
                up_len += (size_t)r;
            } else {
                stdin_open = 0;
                if (kill_on_close) {
                    int kfd = session_connect(NULL, 0);
                    if (kfd >= 0) {
                        char km[160];
                        int kn = snprintf(km, sizeof(km), "KILL %s\n", name);
                        send_all(kfd, km, (size_t)kn);
                        char kr[32];
                        if (read(kfd, kr, sizeof(kr)) < 0) { /* inget svar behövs */ }
                        close(kfd);
                    }
                    goto done;
                }
            }
        }
        if (up_len > 0) {
            ssize_t w = write(fd, up, up_len);
            if (w > 0) {
                up_len -= (size_t)w;
                memmove(up, up + w, up_len);
            } else if (w < 0 && errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR) {
                up_len = 0; /* sessionen är slut; läs klart utdata */
            }
        }
        if (pf[i_srv].revents & (POLLIN | POLLHUP | POLLERR)) {
            char buf[16384];
            /* Högst fyra block per varv så att Ctrl+C hinner fram. */
            for (int rounds = 0; rounds < 4; rounds++) {
                ssize_t r = read(fd, buf, sizeof(buf));
                if (r > 0) {
                    if (send_all(STDOUT_FILENO, buf, (size_t)r) != 0)
                        goto done;
                    continue;
                }
                if (r < 0 && errno == EINTR)
                    continue;
                if (r < 0 && (errno == EAGAIN || errno == EWOULDBLOCK))
                    break;
                goto done;
            }
        }
    }
done:
    close(fd);
    return 0;
}

int
session_list_cmd(void)
{
    int fd = session_connect(NULL, 0);
    if (fd < 0) {
        printf("No sessions.\n");
        return 0;
    }
    const char *msg = "LIST\n";
    if (send_all(fd, msg, strlen(msg)) != 0) {
        close(fd);
        return 1;
    }
    char buf[4096];
    char line[512];
    size_t ll = 0;
    int any = 0;
    for (;;) {
        ssize_t n = read(fd, buf, sizeof(buf));
        if (n < 0 && errno == EINTR)
            continue;
        if (n <= 0)
            break;
        for (ssize_t i = 0; i < n; i++) {
            if (buf[i] == '\n') {
                line[ll] = '\0';
                if (strncmp(line, "SESSION ", 8) == 0) {
                    char name[64], dim[32];
                    int pid = 0;
                    if (sscanf(line + 8, "%63s %31s %d", name, dim, &pid) >= 2) {
                        printf("%s\t%s\t%d\n", name, dim, pid);
                        any = 1;
                    }
                }
                ll = 0;
            } else if (ll + 1 < sizeof(line)) {
                line[ll++] = buf[i];
            }
        }
    }
    close(fd);
    if (!any)
        printf("No sessions.\n");
    return 0;
}

int
session_detach_cmd(const char *name)
{
    if (!session_name_valid(name)) {
        fprintf(stderr, "%s: invalid session name\n", LIGHTTERM_NAME);
        return 2;
    }
    int fd = session_connect(NULL, 0);
    if (fd < 0) {
        fprintf(stderr, "%s: no session server\n", LIGHTTERM_NAME);
        return 1;
    }
    char msg[160];
    int n = snprintf(msg, sizeof(msg), "DETACH %s\n", name);
    if (send_all(fd, msg, (size_t)n) != 0) {
        close(fd);
        return 1;
    }
    char reply[64];
    ssize_t r = read(fd, reply, sizeof(reply) - 1);
    close(fd);
    if (r <= 0)
        return 1;
    reply[r] = '\0';
    if (strncmp(reply, "OK", 2) == 0) {
        printf("Session %s detached.\n", name);
        return 0;
    }
    fprintf(stderr, "%s: %s", LIGHTTERM_NAME, reply);
    return 1;
}

int
session_kill_cmd(const char *name)
{
    if (!session_name_valid(name)) {
        fprintf(stderr, "%s: invalid session name\n", LIGHTTERM_NAME);
        return 2;
    }
    int fd = session_connect(NULL, 0);
    if (fd < 0) {
        fprintf(stderr, "%s: no session server\n", LIGHTTERM_NAME);
        return 1;
    }
    char msg[160];
    int n = snprintf(msg, sizeof(msg), "KILL %s\n", name);
    if (send_all(fd, msg, (size_t)n) != 0) {
        close(fd);
        return 1;
    }
    char reply[64];
    ssize_t r = read(fd, reply, sizeof(reply) - 1);
    close(fd);
    if (r <= 0)
        return 1;
    reply[r] = '\0';
    if (strncmp(reply, "OK", 2) == 0) {
        printf("Session %s ended.\n", name);
        return 0;
    }
    fprintf(stderr, "%s: %s", LIGHTTERM_NAME, reply);
    return 1;
}

/* Läser en rad (utan '\n') från en socket. -1 vid fel eller slut. */
static int
recv_line(int fd, char *buf, size_t sz)
{
    size_t n = 0;
    for (;;) {
        char ch;
        ssize_t r = read(fd, &ch, 1);
        if (r == 0)
            return n > 0 ? (int)n : -1;
        if (r < 0) {
            if (errno == EINTR)
                continue;
            return -1;
        }
        if (ch == '\n')
            break;
        if (n + 1 < sz)
            buf[n++] = ch;
    }
    buf[n] = '\0';
    return (int)n;
}

/* Hämtar gruppens levande panelnman och den sparade layouttexten. */
char *
session_layout_get(const char *base, char members[][SESS_NAME_MAX], int max_members,
                    int *nmembers)
{
    if (nmembers != NULL)
        *nmembers = 0;
    if (!session_name_valid(base))
        return NULL;
    int fd = session_connect(NULL, 0);
    if (fd < 0)
        return NULL;
    char msg[160];
    int n = snprintf(msg, sizeof(msg), "LAYOUT GET %s\n", base);
    if (send_all(fd, msg, (size_t)n) != 0) {
        close(fd);
        return NULL;
    }
    char *out = NULL;
    size_t len = 0, cap = 0;
    char line[1024];
    int ok = 0;
    for (;;) {
        int rl = recv_line(fd, line, sizeof(line));
        if (rl < 0)
            break;
        if (strcmp(line, "END") == 0) {
            ok = 1;
            break;
        }
        if (strncmp(line, "MEMBER ", 7) == 0 && members != NULL && nmembers != NULL) {
            const char *nm = line + 7;
            if (session_name_valid(nm) && *nmembers < max_members) {
                snprintf(members[*nmembers], SESS_NAME_MAX, "%.63s", nm);
                (*nmembers)++;
            }
        } else if (strncmp(line, "LAYOUT ", 7) == 0) {
            const char *hx = line + 7;
            size_t hl = strlen(hx);
            if ((hl % 2) != 0)
                continue;
            size_t add = hl / 2;
            if (len + add > SESS_LAYOUT_MAX)
                continue;
            if (len + add + 1 > cap) {
                size_t nc = cap == 0 ? 1024 : cap;
                while (nc < len + add + 1)
                    nc *= 2;
                char *nb = realloc(out, nc);
                if (nb == NULL) {
                    free(out);
                    close(fd);
                    return NULL;
                }
                out = nb;
                cap = nc;
            }
            int bad = 0;
            for (size_t j = 0; j < add; j++) {
                int hi = hex_digit((unsigned char)hx[j * 2]);
                int lo = hex_digit((unsigned char)hx[j * 2 + 1]);
                if (hi < 0 || lo < 0) {
                    bad = 1;
                    break;
                }
                out[len + j] = (char)((hi << 4) | lo);
            }
            if (!bad)
                len += add;
        }
    }
    close(fd);
    if (!ok) {
        free(out);
        return NULL;
    }
    if (out == NULL) {
        out = calloc(1, 1);
        if (out == NULL)
            return NULL;
    }
    out[len] = '\0';
    return out;
}

/* Skickar en layouttext till servern för en session. */
int
session_layout_set(const char *base, const char *data, size_t len)
{
    if (!session_name_valid(base))
        return -1;
    if (data == NULL)
        len = 0;
    if (len > SESS_LAYOUT_MAX)
        return -1;
    int fd = session_connect(NULL, 0);
    if (fd < 0)
        return -1;
    char msg[160];
    int n = snprintf(msg, sizeof(msg), "LAYOUT BEGIN %s\n", base);
    if (send_all(fd, msg, (size_t)n) != 0) {
        close(fd);
        return -1;
    }
    static const char hx[] = "0123456789abcdef";
    size_t off = 0;
    while (off < len) {
        size_t chunk = len - off;
        if (chunk > SESS_LAYOUT_CHUNK)
            chunk = SESS_LAYOUT_CHUNK;
        char line[16 + SESS_LAYOUT_CHUNK * 2 + 2];
        int p = snprintf(line, sizeof(line), "LAYOUT PART ");
        for (size_t j = 0; j < chunk; j++) {
            unsigned char ch = (unsigned char)data[off + j];
            line[p++] = hx[ch >> 4];
            line[p++] = hx[ch & 15];
        }
        line[p++] = '\n';
        if (send_all(fd, line, (size_t)p) != 0) {
            close(fd);
            return -1;
        }
        off += chunk;
    }
    n = snprintf(msg, sizeof(msg), "LAYOUT END %s\n", base);
    if (send_all(fd, msg, (size_t)n) != 0) {
        close(fd);
        return -1;
    }
    char reply[64];
    int rl = recv_line(fd, reply, sizeof(reply));
    close(fd);
    return (rl > 0 && strncmp(reply, "OK", 2) == 0) ? 0 : -1;
}

/* Ber servern boka ett nytt panelnamn i sessionen. */
int
session_new_pane_name(const char *base, char *out, size_t outsz)
{
    if (!session_name_valid(base) || out == NULL || outsz == 0)
        return -1;
    int fd = session_connect(NULL, 0);
    if (fd < 0)
        return -1;
    char msg[160];
    int n = snprintf(msg, sizeof(msg), "NEWNAME %s\n", base);
    if (send_all(fd, msg, (size_t)n) != 0) {
        close(fd);
        return -1;
    }
    char reply[128];
    int rl = recv_line(fd, reply, sizeof(reply));
    close(fd);
    if (rl > 0 && strncmp(reply, "OK ", 3) == 0 && session_name_valid(reply + 3)) {
        snprintf(out, outsz, "%s", reply + 3);
        return 0;
    }
    return -1;
}

/* Avslutar en panel utan att skriva ut något (för fönsterstängning). */
int
session_kill_pane(const char *name)
{
    if (!session_name_valid(name))
        return -1;
    int fd = session_connect(NULL, 0);
    if (fd < 0)
        return -1;
    char msg[160];
    int n = snprintf(msg, sizeof(msg), "KILL %s\n", name);
    if (send_all(fd, msg, (size_t)n) != 0) {
        close(fd);
        return -1;
    }
    char reply[64];
    int rl = recv_line(fd, reply, sizeof(reply));
    close(fd);
    return (rl > 0 && strncmp(reply, "OK", 2) == 0) ? 0 : -1;
}
