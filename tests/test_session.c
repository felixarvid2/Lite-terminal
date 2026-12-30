/* Tester för sessionsservern: ingen in- eller utdata får försvinna när ena
 * sidan är långsam. Byggs med sanitizers och körs av "make test".
 * SPDX-License-Identifier: MIT
 */
#include "lightterm.h"

#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <time.h>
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

static char g_dir[] = "/tmp/lt-test-session.XXXXXX";

static long long
ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (long long)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

static void
nap(int milli)
{
    struct timespec ts = {milli / 1000, (milli % 1000) * 1000000L};
    nanosleep(&ts, NULL);
}

static int
dial(void)
{
    struct sockaddr_un sa;
    memset(&sa, 0, sizeof(sa));
    sa.sun_family = AF_UNIX;
    snprintf(sa.sun_path, sizeof(sa.sun_path), "%s/lightterm-session-%lu.sock", g_dir,
             (unsigned long)getuid());
    for (int i = 0; i < 100; i++) {
        int fd = socket(AF_UNIX, SOCK_STREAM, 0);
        if (fd >= 0 && connect(fd, (struct sockaddr *)&sa, sizeof(sa)) == 0)
            return fd;
        if (fd >= 0)
            close(fd);
        nap(20);
    }
    return -1;
}

/* Ansluter till en session som kör skriptet och läser OK-raden. */
static int
attach(const char *name, const char *script)
{
    int fd = dial();
    if (fd < 0)
        return -1;
    char msg[1000];
    const char *args[] = {"sh", "-c", script};
    int n = snprintf(msg, sizeof(msg), "ATTACH %s 80 24", name);
    for (int i = 0; script != NULL && i < 3; i++) {
        n += snprintf(msg + n, sizeof(msg) - (size_t)n, "%c", i == 0 ? ' ' : ',');
        for (const char *p = args[i]; *p != '\0'; p++)
            n += snprintf(msg + n, sizeof(msg) - (size_t)n, "%02x", (unsigned char)*p);
    }
    n += snprintf(msg + n, sizeof(msg) - (size_t)n, "\n");
    char ok[4] = "";
    if (write(fd, msg, (size_t)n) != n || read(fd, ok, 3) != 3 || strcmp(ok, "OK\n") != 0) {
        close(fd);
        return -1;
    }
    return fd;
}

typedef struct Lines {
    long next; /* nästa väntade tal i raden 1, 2, 3 ... */
    long gaps;
    int done;  /* slutmarkören har kommit */
    char line[64];
    size_t len;
} Lines;

static void
lines_feed(Lines *l, const char *buf, ssize_t n)
{
    for (ssize_t i = 0; i < n; i++) {
        if (buf[i] == '\r')
            continue;
        if (buf[i] != '\n') {
            if (l->len + 1 < sizeof(l->line))
                l->line[l->len++] = buf[i];
            continue;
        }
        l->line[l->len] = '\0';
        l->len = 0;
        if (strcmp(l->line, "KLART") == 0) {
            l->done = 1;
        } else {
            long v = strtol(l->line, NULL, 10);
            if (v != l->next)
                l->gaps++;
            l->next = v + 1;
        }
    }
}

/* Läser tills slutmarkören, anslutningens slut eller tidsgränsen. */
static void
lines_read(int fd, Lines *l, int pause_ms, int limit_ms)
{
    char buf[65536];
    long long end = ms() + limit_ms;
    while (!l->done && ms() < end) {
        struct pollfd pf = {fd, POLLIN, 0};
        if (poll(&pf, 1, 100) <= 0)
            continue;
        ssize_t n = read(fd, buf, sizeof(buf));
        if (n <= 0)
            break;
        lines_feed(l, buf, n);
        if (pause_ms > 0)
            nap(pause_ms);
    }
}

/* Programmet hinner avsluta långt innan klienten har läst klart. */
static void
test_slow_reader(void)
{
    int fd = attach("slow", "seq 1 300000; echo KLART");
    CHECK(fd >= 0);
    nap(1300);
    Lines l = {.next = 1};
    lines_read(fd, &l, 2, 20000);
    CHECK(l.done);
    CHECK(l.gaps == 0);
    CHECK(l.next == 300001);
    char c;
    CHECK(read(fd, &c, 1) == 0); /* sessionen är slut */
    close(fd);
}

static void
test_input_waits_for_program(void)
{
    int fd = attach("input", "stty raw -echo; echo; echo REDO; sleep 1; "
                             "head -c 200000 | tr -d x | wc -c; head -c 1 >/dev/null");
    CHECK(fd >= 0);
    char buf[256];
    size_t len = 0;
    memset(buf, 0, sizeof(buf));
    while (len < sizeof(buf) - 1 && strstr(buf, "REDO") == NULL) {
        ssize_t n = read(fd, buf + len, sizeof(buf) - 1 - len);
        if (n <= 0)
            break;
        len += (size_t)n;
    }
    /* 200000 tecken, varav 100000 x: svaret ska bli exakt 100000. */
    char *paste = malloc(200000);
    if (paste == NULL)
        abort();
    for (int i = 0; i < 200000; i++)
        paste[i] = (i % 2) != 0 ? 'x' : 'a';
    size_t off = 0;
    long long end = ms() + 15000;
    while (off < 200000 && ms() < end) {
        ssize_t n = send(fd, paste + off, 200000 - off, MSG_DONTWAIT | MSG_NOSIGNAL);
        if (n > 0)
            off += (size_t)n;
        else
            nap(5);
    }
    free(paste);
    CHECK(off == 200000);
    len = 0;
    memset(buf, 0, sizeof(buf));
    while (len < sizeof(buf) - 1 && strstr(buf, "100000") == NULL && ms() < end) {
        struct pollfd pf = {fd, POLLIN, 0};
        if (poll(&pf, 1, 100) <= 0)
            continue;
        ssize_t n = read(fd, buf + len, sizeof(buf) - 1 - len);
        if (n <= 0)
            break;
        len += (size_t)n;
    }
    CHECK(strstr(buf, "100000") != NULL);
    close(fd);
}

/* Stor inklistring genom bryggan till ett program som ekar allt: in- och
 * utdata går samtidigt åt båda hållen och får inte låsa varandra. */
static void
test_bridge_echo(void)
{
    int fd = attach("echo", "stty raw -echo; exec cat");
    CHECK(fd >= 0);
    nap(300);
    close(fd);
    int in[2], out[2];
    if (pipe(in) != 0 || pipe(out) != 0)
        abort();
    pid_t p = fork();
    if (p == 0) {
        dup2(in[0], 0);
        dup2(out[1], 1);
        close(in[0]);
        close(in[1]);
        close(out[0]);
        close(out[1]);
        _exit(session_bridge("echo"));
    }
    close(in[0]);
    close(out[1]);
    fcntl(in[1], F_SETFL, O_NONBLOCK);
    const size_t total = 1000000;
    size_t sent = 0, got = 0, wrong = 0;
    long long end = ms() + 20000;
    while (got < total && ms() < end) {
        struct pollfd pf[2] = {{out[0], POLLIN, 0}, {in[1], POLLOUT, 0}};
        poll(pf, sent < total ? 2 : 1, 100);
        char buf[8192];
        if (sent < total && (pf[1].revents & POLLOUT) != 0) {
            size_t n = total - sent < sizeof(buf) ? total - sent : sizeof(buf);
            for (size_t i = 0; i < n; i++)
                buf[i] = (char)('a' + (sent + i) % 23);
            ssize_t w = write(in[1], buf, n);
            if (w > 0)
                sent += (size_t)w;
        }
        if ((pf[0].revents & (POLLIN | POLLHUP)) != 0) {
            ssize_t n = read(out[0], buf, sizeof(buf));
            if (n <= 0)
                break;
            for (ssize_t i = 0; i < n; i++)
                if (buf[i] != (char)('a' + (got + (size_t)i) % 23))
                    wrong++;
            got += (size_t)n;
        }
    }
    CHECK(sent == total);
    CHECK(got == total);
    CHECK(wrong == 0);
    kill(p, SIGKILL);
    waitpid(p, NULL, 0);
    close(in[1]);
    close(out[0]);
}

/* En klient som aldrig läser får inte frysa sessionen för de andra. */
static void
test_stalled_client(void)
{
    int stuck = attach("stall", "sleep 0.5; seq 1 400000; echo KLART; sleep 60");
    int live = attach("stall", NULL);
    CHECK(stuck >= 0 && live >= 0);
    Lines l = {.next = 1};
    lines_read(live, &l, 0, 20000);
    CHECK(l.done);
    CHECK(l.gaps == 0);
    CHECK(l.next == 400001);
    close(live);
    close(stuck);
}

static void
kill_session(const char *name)
{
    int fd = dial();
    if (fd < 0)
        return;
    char msg[64];
    int n = snprintf(msg, sizeof(msg), "KILL %s\n", name);
    if (write(fd, msg, (size_t)n) == n && read(fd, msg, sizeof(msg)) < 0)
        CHECK(!"inget svar på KILL");
    close(fd);
}

int
main(void)
{
    signal(SIGPIPE, SIG_IGN);
    if (mkdtemp(g_dir) == NULL)
        return 1;
    setenv("XDG_RUNTIME_DIR", g_dir, 1);
    setenv("XDG_STATE_HOME", g_dir, 1);
    setenv("HOME", g_dir, 1);
    unsetenv("LIGHTTERM_SESSION_KILL_ON_CLOSE");
    pid_t server = fork();
    if (server == 0) {
        session_server_run();
        exit(0); /* ger LeakSanitizer chansen att kontrollera servern */
    }
    test_slow_reader();
    test_input_waits_for_program();
    test_bridge_echo();
    test_stalled_client();
    kill_session("input");
    kill_session("echo");
    kill_session("stall");

    /* Servern avslutar sig själv när inget är kvar. */
    int st = -1;
    for (int i = 0; i < 100 && waitpid(server, &st, WNOHANG) == 0; i++)
        nap(100);
    CHECK(WIFEXITED(st) && WEXITSTATUS(st) == 0);
    if (st == -1)
        kill(server, SIGKILL);
    char path[128];
    snprintf(path, sizeof(path), "%s/lightterm/sessions.state", g_dir);
    unlink(path);
    snprintf(path, sizeof(path), "%s/lightterm", g_dir);
    rmdir(path);
    rmdir(g_dir);
    if (g_fail > 0) {
        fprintf(stderr, "%d av %d kontroller misslyckades\n", g_fail, g_run);
        return 1;
    }
    printf("test_session: %d kontroller godkända\n", g_run);
    return 0;
}
