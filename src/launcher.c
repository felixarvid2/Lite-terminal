/* LightTerm – en ingång som väljer Wayland eller X11.
 * SPDX-License-Identifier: MIT
 */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif

#include "edition.h"
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static const char *
base_name(const char *p)
{
    const char *s = strrchr(p, '/');
    return s != NULL ? s + 1 : p;
}

/* Startprogrammet installeras även som lightterm-wayland. En kopia av det egna
 * programmet är ingen bakände: att köra den skulle bara börja om från början. */
static int
is_launcher(const char *path)
{
    struct stat a, b;
    if (stat("/proc/self/exe", &a) != 0 || stat(path, &b) != 0)
        return 0;
    if (a.st_dev == b.st_dev && a.st_ino == b.st_ino)
        return 1;
    if (a.st_size != b.st_size)
        return 0;
    FILE *fa = fopen("/proc/self/exe", "rb");
    FILE *fb = fopen(path, "rb");
    int same = fa != NULL && fb != NULL;
    while (same) {
        char ba[4096], bb[4096];
        size_t na = fread(ba, 1, sizeof(ba), fa);
        size_t nb = fread(bb, 1, sizeof(bb), fb);
        if (na != nb || memcmp(ba, bb, na) != 0 || ferror(fa) || ferror(fb))
            same = 0;
        else if (na == 0)
            break;
    }
    if (fa != NULL)
        fclose(fa);
    if (fb != NULL)
        fclose(fb);
    return same;
}

static int
try_exec(const char *dir, const char *name, char **argv)
{
    char path[2048];
    snprintf(path, sizeof(path), "%s/%s", dir, name);
    if (is_launcher(path))
        return ENOENT;
    execv(path, argv);
    return errno;
}

int
main(int argc, char **argv)
{
    const char *force = NULL;
    const char *me = base_name(argv[0]);
    if (strstr(me, "wayland") != NULL)
        force = "wayland";
    char **nargv = calloc((size_t)argc + 2, sizeof(char *));
    if (nargv == NULL)
        return 1;
    int n = 0;
    nargv[n++] = argv[0];
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--") == 0 || strcmp(argv[i], "-e") == 0 ||
            strcmp(argv[i], "--execute") == 0) {
            while (i < argc)
                nargv[n++] = argv[i++];
            break;
        }
        if (strncmp(argv[i], "--backend=", 10) == 0) {
            force = argv[i] + 10;
            continue;
        }
        if (strcmp(argv[i], "--backend") == 0) {
            if (i + 1 >= argc || strcmp(argv[i + 1], "--") == 0) {
                fprintf(stderr, "%s: --backend needs a value (x11 or wayland)\n", LIGHTTERM_NAME);
                free(nargv);
                return 2;
            }
            force = argv[++i];
            continue;
        }
        nargv[n++] = argv[i];
    }
    nargv[n] = NULL;
    if (force != NULL && strcmp(force, "x11") != 0 && strcmp(force, "wayland") != 0) {
        fprintf(stderr, "%s: ogiltig bakände '%s' (använd x11 eller wayland)\n",
                LIGHTTERM_NAME, force);
        free(nargv);
        return 2;
    }

    char exe[1024];
    ssize_t len = readlink("/proc/self/exe", exe, sizeof(exe) - 1);
    if (len <= 0) {
        fprintf(stderr, "%s: kan inte hitta programmets sökväg\n", LIGHTTERM_NAME);
        free(nargv);
        return 127;
    }
    exe[len] = '\0';
    char *slash = strrchr(exe, '/');
    if (slash != NULL)
        *slash = '\0';

    int want_wl;
    if (force != NULL)
        want_wl = strcmp(force, "wayland") == 0;
    else {
        const char *wd = getenv("WAYLAND_DISPLAY");
        want_wl = wd != NULL && wd[0] != '\0';
    }
#ifdef LT_BLOOD
    static const char *const wl_names[] = {LIGHTTERM_CMD "-wayland", NULL};
#else
    static const char *const wl_names[] = {"lightterm-backend-wayland", "lightterm-wayland", NULL};
#endif
    static const char *const x11_names[] = {LIGHTTERM_CMD "-x11", NULL};
    int last = 0;
    int passes = force != NULL ? 1 : 2;
    for (int pass = 0; pass < passes; pass++) {
        int use_wl = pass == 0 ? want_wl : !want_wl;
        const char *const *names = use_wl ? wl_names : x11_names;
        for (int i = 0; names[i] != NULL; i++) {
            int e = try_exec(exe, names[i], nargv);
            if (e != 0)
                last = e;
        }
    }
    fprintf(stderr, "%s: kunde inte starta någon bakände: %s\n",
            LIGHTTERM_NAME, strerror(last != 0 ? last : ENOENT));
    free(nargv);
    return 127;
}
