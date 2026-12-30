/* LightTerm – Wayland-versionen: protokoll, plattform och programstart.
 * SPDX-License-Identifier: MIT
 */
#include "wl.h"

#include "fractional-scale-client-protocol.h"
#include "primary-selection-client-protocol.h"
#include "text-input-client-protocol.h"
#include "viewporter-client-protocol.h"
#include "xdg-decoration-client-protocol.h"
#include "xdg-shell-client-protocol.h"

#include <math.h>

#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <locale.h>
#include <poll.h>
#include <signal.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <time.h>
#include <xkbcommon/xkbcommon.h>

static int g_sig_r = -1;
static int g_sig_w = -1;
static const char *g_prog = LIGHTTERM_CMD "-wayland";

static uint64_t
now_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000u + (uint64_t)(ts.tv_nsec / 1000000);
}

/* ------------------------------------------------------------------------- */
/* shm-buffertar                                                             */
/* ------------------------------------------------------------------------- */

static void
buffer_release(void *data, struct wl_buffer *buffer)
{
    (void)buffer;
    WlShmBuf *b = data;
    b->busy = 0;
}

static const struct {
    void (*release)(void *data, struct wl_buffer *buffer);
} buffer_listener = {buffer_release};

static void
buf_free(WlShmBuf *b)
{
    if (b == NULL)
        return;
    if (b->cr != NULL)
        cairo_destroy(b->cr);
    if (b->surf != NULL)
        cairo_surface_destroy(b->surf);
    if (b->buffer != NULL)
        wl_buffer_destroy(b->buffer);
    if (b->data != NULL && b->data != MAP_FAILED)
        munmap(b->data, b->size);
    free(b);
}

static int
create_anon_file(size_t size)
{
    int fd = memfd_create(LIGHTTERM_CMD "-wayland", MFD_CLOEXEC);
    if (fd < 0)
        return -1;
    if (ftruncate(fd, (off_t)size) < 0) {
        close(fd);
        return -1;
    }
    return fd;
}

WlShmBuf *
wl_platform_get_buffer(WlWin *w)
{
    WlApp *app = w->app;
    if (app->shm == NULL || !w->configured || w->width < 1 || w->height < 1)
        return NULL;
    double sc = w->scale > 0.0 ? w->scale : 1.0;
    int pw = (int)(w->width * sc + 0.5);
    int ph = (int)(w->height * sc + 0.5);
    if (pw < 1)
        pw = 1;
    if (ph < 1)
        ph = 1;
    if (w->viewport != NULL)
        wp_viewport_set_destination(w->viewport, w->width, w->height);
    int slot = -1;
    for (int i = 0; i < 4; i++) {
        WlShmBuf *b = w->bufs[i];
        if (b == NULL) {
            if (slot < 0)
                slot = i;
            continue;
        }
        if (b->busy)
            continue;
        if (b->w == pw && b->h == ph)
            return b;
        buf_free(b);
        w->bufs[i] = NULL;
        if (slot < 0)
            slot = i;
    }
    if (slot < 0)
        return NULL;
    int stride = pw * 4;
    size_t size = (size_t)stride * (size_t)ph;
    int fd = create_anon_file(size);
    if (fd < 0)
        return NULL;
    void *data = mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (data == MAP_FAILED) {
        close(fd);
        return NULL;
    }
    struct wl_shm_pool *pool = wl_shm_create_pool(app->shm, fd, (int)size);
    if (pool == NULL) {
        munmap(data, size);
        close(fd);
        return NULL;
    }
    struct wl_buffer *wb = wl_shm_pool_create_buffer(pool, 0, pw, ph, stride,
                                                     WL_SHM_FORMAT_ARGB8888);
    wl_shm_pool_destroy(pool);
    close(fd);
    if (wb == NULL) {
        munmap(data, size);
        return NULL;
    }
    WlShmBuf *b = calloc(1, sizeof(*b));
    if (b == NULL) {
        wl_buffer_destroy(wb);
        munmap(data, size);
        return NULL;
    }
    b->win = w;
    b->buffer = wb;
    b->data = data;
    b->size = size;
    b->pix = data;
    b->w = pw;
    b->h = ph;
    b->stride = stride;
    b->surf = cairo_image_surface_create_for_data(data, CAIRO_FORMAT_ARGB32, pw, ph, stride);
    if (b->surf == NULL || cairo_surface_status(b->surf) != CAIRO_STATUS_SUCCESS) {
        if (b->surf != NULL)
            cairo_surface_destroy(b->surf);
        wl_buffer_destroy(wb);
        munmap(data, size);
        free(b);
        return NULL;
    }
    b->cr = cairo_create(b->surf);
    wl_proxy_add_listener((struct wl_proxy *)wb, (void (**)(void))&buffer_listener, b);
    w->bufs[slot] = b;
    return b;
}

void
wl_platform_window_destroy(WlWin *w)
{
    if (w == NULL)
        return;
    if (w->fscale != NULL) {
        wp_fractional_scale_v1_destroy(w->fscale);
        w->fscale = NULL;
    }
    if (w->viewport != NULL) {
        wp_viewport_destroy(w->viewport);
        w->viewport = NULL;
    }
    if (w->decoration != NULL) {
        zxdg_toplevel_decoration_v1_destroy(w->decoration);
        w->decoration = NULL;
    }
    if (w->toplevel != NULL) {
        xdg_toplevel_destroy(w->toplevel);
        w->toplevel = NULL;
    }
    if (w->xdg_surface != NULL) {
        xdg_surface_destroy(w->xdg_surface);
        w->xdg_surface = NULL;
    }
    if (w->surface != NULL) {
        wl_surface_destroy(w->surface);
        w->surface = NULL;
    }
    for (int i = 0; i < 4; i++) {
        if (w->bufs[i] != NULL) {
            w->bufs[i]->win = NULL;
            buf_free(w->bufs[i]);
            w->bufs[i] = NULL;
        }
    }
    wl_win_back_release(w);
    if (w->app != NULL) {
        if (w->app->pointer_win == w)
            w->app->pointer_win = NULL;
        if (w->app->focus_win == w)
            w->app->focus_win = NULL;
        if (w->app->ti_win == w)
            w->app->ti_win = NULL;
        if (w->app->drag_win == w)
            w->app->drag_win = NULL;
    }
}

/* ------------------------------------------------------------------------- */
/* xdg-shell                                                                 */
/* ------------------------------------------------------------------------- */

static void
wm_base_ping(void *data, struct xdg_wm_base *base, uint32_t serial)
{
    (void)data;
    xdg_wm_base_pong(base, serial);
}

static const struct xdg_wm_base_listener wm_base_listener = {wm_base_ping};

static void
xdg_surface_configure(void *data, struct xdg_surface *xs, uint32_t serial)
{
    WlWin *w = data;
    xdg_surface_ack_configure(xs, serial);
    int nw = w->pending_w, nh = w->pending_h;
    w->pending_w = 0;
    w->pending_h = 0;
    if (nw > 0 && nh > 0)
        wl_win_resize(w, nw, nh);
    if (!w->configured) {
        w->configured = 1;
        wl_layout(w);
    }
    w->dirty = 1;
}

static const struct xdg_surface_listener xdg_surface_listener = {xdg_surface_configure};

static void
toplevel_configure(void *data, struct xdg_toplevel *tl, int32_t ww, int32_t hh,
                   struct wl_array *states)
{
    (void)tl;
    WlWin *w = data;
    int maxed = 0, full = 0;
    uint32_t *s;
    for (s = states->data; (char *)(s + 1) <= (char *)states->data + states->size; s++) {
        if (*s == XDG_TOPLEVEL_STATE_MAXIMIZED)
            maxed = 1;
        else if (*s == XDG_TOPLEVEL_STATE_FULLSCREEN)
            full = 1;
    }
    w->maxed = maxed;
    w->fullscreen = full;
    if (ww > 0 && hh > 0) {
        w->pending_w = ww;
        w->pending_h = hh;
    }
    w->dirty = 1;
}

static void
toplevel_close(void *data, struct xdg_toplevel *tl)
{
    (void)tl;
    WlWin *w = data;
    wl_win_close(w);
}

static void
toplevel_configure_bounds(void *data, struct xdg_toplevel *tl, int32_t ww, int32_t hh)
{
    (void)data;
    (void)tl;
    (void)ww;
    (void)hh;
}

static void
toplevel_wm_capabilities(void *data, struct xdg_toplevel *tl, struct wl_array *caps)
{
    (void)data;
    (void)tl;
    (void)caps;
}

static const struct xdg_toplevel_listener toplevel_listener = {
    toplevel_configure,
    toplevel_close,
    toplevel_configure_bounds,
    toplevel_wm_capabilities,
};

static void
deco_configure(void *data, struct zxdg_toplevel_decoration_v1 *deco, uint32_t mode)
{
    (void)data;
    (void)deco;
    (void)mode;
}

static const struct zxdg_toplevel_decoration_v1_listener deco_listener = {deco_configure};

static void
fscale_preferred(void *data, struct wp_fractional_scale_v1 *fs, uint32_t scale)
{
    (void)fs;
    WlWin *w = data;
    if (w == NULL || w->app == NULL || w->app->viewporter == NULL)
        return;
    double s = (double)scale / 120.0;
    if (s < 1.0)
        s = 1.0;
    if (s > 4.0)
        s = 4.0;
    if (s != w->scale) {
        w->scale = s;
        w->dirty = 1;
    }
}

static const struct wp_fractional_scale_v1_listener fscale_listener = {fscale_preferred};

void
wl_win_create_objects(WlWin *w)
{
    WlApp *app = w->app;
    w->surface = wl_compositor_create_surface(app->compositor);
    w->xdg_surface = xdg_wm_base_get_xdg_surface(app->wm_base, w->surface);
    xdg_surface_add_listener(w->xdg_surface, &xdg_surface_listener, w);
    w->toplevel = xdg_surface_get_toplevel(w->xdg_surface);
    xdg_toplevel_add_listener(w->toplevel, &toplevel_listener, w);
    xdg_toplevel_set_app_id(w->toplevel, LIGHTTERM_APP_ID);
    xdg_toplevel_set_title(w->toplevel, LIGHTTERM_NAME);
    xdg_toplevel_set_min_size(w->toplevel, 420, 280);
    if (app->deco_mgr != NULL) {
        w->decoration = zxdg_decoration_manager_v1_get_toplevel_decoration(app->deco_mgr,
                                                                           w->toplevel);
        zxdg_toplevel_decoration_v1_add_listener(w->decoration, &deco_listener, w);
        zxdg_toplevel_decoration_v1_set_mode(w->decoration,
                                             ZXDG_TOPLEVEL_DECORATION_V1_MODE_CLIENT_SIDE);
    }
    w->scale = 1.0;
    if (app->viewporter != NULL) {
        w->viewport = wp_viewporter_get_viewport(app->viewporter, w->surface);
        if (w->viewport != NULL)
            wp_viewport_set_destination(w->viewport, w->width, w->height);
    }
    if (app->frac_mgr != NULL && app->viewporter != NULL) {
        w->fscale = wp_fractional_scale_manager_v1_get_fractional_scale(app->frac_mgr,
                                                                       w->surface);
        if (w->fscale != NULL)
            wp_fractional_scale_v1_add_listener(w->fscale, &fscale_listener, w);
    }
    wl_surface_set_buffer_scale(w->surface, 1);
    wl_surface_commit(w->surface);
}

void
wl_platform_set_title(WlWin *w, const char *title)
{
    if (w != NULL && w->toplevel != NULL && title != NULL)
        xdg_toplevel_set_title(w->toplevel, title);
}

void
wl_platform_set_minimized(WlWin *w)
{
    if (w != NULL && w->toplevel != NULL)
        xdg_toplevel_set_minimized(w->toplevel);
}

void
wl_platform_set_maximized(WlWin *w, int on)
{
    if (w == NULL || w->toplevel == NULL)
        return;
    if (on)
        xdg_toplevel_set_maximized(w->toplevel);
    else
        xdg_toplevel_unset_maximized(w->toplevel);
}

void
wl_platform_set_fullscreen(WlWin *w, int on)
{
    if (w == NULL || w->toplevel == NULL)
        return;
    w->fullscreen = on ? 1 : 0;
    if (on)
        xdg_toplevel_set_fullscreen(w->toplevel, NULL);
    else
        xdg_toplevel_unset_fullscreen(w->toplevel);
    w->dirty = 1;
}

static void
wl_open_xdg(WlApp *app, const char *uri)
{
    if (app == NULL || uri == NULL)
        return;
    pid_t p = fork();
    if (p != 0)
        return;
    setsid();
    int dn = open("/dev/null", O_RDWR);
    if (dn >= 0) {
        dup2(dn, 0);
        dup2(dn, 1);
        dup2(dn, 2);
        if (dn > 2)
            close(dn);
    }
    if (app->dpy != NULL) {
        int wfd = wl_display_get_fd(app->dpy);
        if (wfd > 2)
            close(wfd);
    }
    if (app->listen_fd > 2)
        close(app->listen_fd);
    if (app->sig_pipe[0] > 2)
        close(app->sig_pipe[0]);
    if (app->sig_pipe[1] > 2)
        close(app->sig_pipe[1]);
    execlp("xdg-open", "xdg-open", uri, (char *)NULL);
    _exit(127);
}

/* Öppnar en fillänk med radnummer i redigeraren, annars med xdg-open. */
void
wl_platform_open_uri(WlApp *app, const char *uri)
{
    if (app == NULL || uri == NULL || !app->config.hyperlinks)
        return;
    char path[1024];
    char edbuf[512];
    char plus1[32], plus2[32];
    char *argv[24];
    int line = 0, col = 0;
    if (access(uri, F_OK) != 0 && lt_link_edit_target(uri, path, sizeof(path), &line, &col)) {
        const char *ed = lt_editor_choice(app->config.editor);
        if (ed != NULL && strlen(ed) < sizeof(edbuf)) {
            memcpy(edbuf, ed, strlen(ed) + 1);
            if (lt_editor_args(edbuf, path, line, col, plus1, sizeof(plus1), plus2,
                               sizeof(plus2), argv, 24) > 0) {
                pid_t p = fork();
                if (p == 0) {
                    setsid();
                    int dn = open("/dev/null", O_RDWR);
                    if (dn >= 0) {
                        dup2(dn, 0);
                        dup2(dn, 1);
                        dup2(dn, 2);
                        if (dn > 2)
                            close(dn);
                    }
                    if (app->dpy != NULL) {
                        int wfd = wl_display_get_fd(app->dpy);
                        if (wfd > 2)
                            close(wfd);
                    }
                    if (app->listen_fd > 2)
                        close(app->listen_fd);
                    if (app->sig_pipe[0] > 2)
                        close(app->sig_pipe[0]);
                    if (app->sig_pipe[1] > 2)
                        close(app->sig_pipe[1]);
                    execvp(argv[0], argv);
                    _exit(127);
                }
                return;
            }
        }
    }
    wl_open_xdg(app, uri);
}

/* ------------------------------------------------------------------------- */
/* Inmatningsmetod via text-input-v3                                         */
/* ------------------------------------------------------------------------- */

static void
ti_enter(void *data, struct zwp_text_input_v3 *ti, struct wl_surface *surface)
{
    (void)ti;
    WlApp *app = data;
    WlWin *w = wl_find_win(app, surface);
    app->ti_win = w;
    if (w != NULL)
        wl_text_input_sync(w);
}

static void
ti_leave(void *data, struct zwp_text_input_v3 *ti, struct wl_surface *surface)
{
    (void)ti;
    (void)surface;
    WlApp *app = data;
    if (app->ti_win != NULL) {
        app->ti_win = NULL;
        wl_text_input_off(app);
    }
}

static void
ti_preedit(void *data, struct zwp_text_input_v3 *ti, const char *text, int32_t cb, int32_t ce)
{
    (void)data;
    (void)ti;
    (void)text;
    (void)cb;
    (void)ce;
}

static void
ti_commit(void *data, struct zwp_text_input_v3 *ti, const char *text)
{
    (void)ti;
    WlApp *app = data;
    if (app->focus_win != NULL && text != NULL && text[0] != '\0')
        wl_win_commit_text(app->focus_win, text);
}

static void
ti_delete(void *data, struct zwp_text_input_v3 *ti, uint32_t before, uint32_t after)
{
    (void)data;
    (void)ti;
    (void)before;
    (void)after;
}

static void
ti_done(void *data, struct zwp_text_input_v3 *ti, uint32_t serial)
{
    (void)data;
    (void)ti;
    (void)serial;
}

static const struct zwp_text_input_v3_listener ti_listener = {
    .enter = ti_enter,
    .leave = ti_leave,
    .preedit_string = ti_preedit,
    .commit_string = ti_commit,
    .delete_surrounding_text = ti_delete,
    .done = ti_done,
};

void
wl_text_input_sync(WlWin *w)
{
    if (w == NULL || w->app == NULL || w->app->text_input == NULL)
        return;
    WlApp *app = w->app;
    int px = 0, py = 0, pw = 1, ph = w->ch > 0 ? w->ch : 16;
    if (w->active != NULL && w->active_tab != NULL) {
        Term *T = &w->active->term;
        WlPane *p = w->active->pane;
        if (p != NULL) {
            px = p->gx + T->cx * w->cw;
            py = p->gy + T->cy * w->ch;
            pw = w->cw > 0 ? w->cw : 1;
        }
    }
    zwp_text_input_v3_enable(app->text_input);
    zwp_text_input_v3_set_content_type(app->text_input, ZWP_TEXT_INPUT_V3_CONTENT_HINT_NONE,
                                       ZWP_TEXT_INPUT_V3_CONTENT_PURPOSE_TERMINAL);
    zwp_text_input_v3_set_cursor_rectangle(app->text_input, px, py, pw, ph);
    zwp_text_input_v3_commit(app->text_input);
    wl_display_flush(app->dpy);
}

void
wl_text_input_off(WlApp *app)
{
    if (app == NULL || app->text_input == NULL)
        return;
    zwp_text_input_v3_disable(app->text_input);
    zwp_text_input_v3_commit(app->text_input);
    wl_display_flush(app->dpy);
}

/* ------------------------------------------------------------------------- */
/* Urklipp via wl_data_device                                                */
/* ------------------------------------------------------------------------- */

static void
ds_target(void *data, struct wl_data_source *src, const char *mime)
{
    (void)data;
    (void)src;
    (void)mime;
}

/* Skickar en markering till en annan klient. Läser klienten inte får den vara
 * utan: fönstret får inte frysa. */
static void
send_selection(int fd, const char *data, size_t len)
{
    int fl = fcntl(fd, F_GETFL, 0);
    if (fl < 0 || fcntl(fd, F_SETFL, fl | O_NONBLOCK) != 0)
        return;
    uint64_t end = now_ms() + 3000;
    while (len > 0) {
        ssize_t n = write(fd, data, len);
        if (n > 0) {
            data += n;
            len -= (size_t)n;
            continue;
        }
        if (n < 0 && errno == EINTR)
            continue;
        if (n == 0 || (errno != EAGAIN && errno != EWOULDBLOCK))
            return;
        uint64_t now = now_ms();
        struct pollfd pf = {fd, POLLOUT, 0};
        if (now >= end || poll(&pf, 1, end - now < 500 ? (int)(end - now) : 500) == 0)
            return;
    }
}

static void
ds_send(void *data, struct wl_data_source *src, const char *mime, int32_t fd)
{
    (void)src;
    (void)mime;
    WlApp *app = data;
    const char *p = app->clip_text != NULL ? app->clip_text : "";
    size_t len = app->clip_len > 0 ? (size_t)app->clip_len : 0;
    send_selection(fd, p, len);
    close(fd);
}

static void
ds_cancelled(void *data, struct wl_data_source *src)
{
    WlApp *app = data;
    if (app->data_source == src) {
        app->data_source = NULL;
        app->owns_clipboard = 0;
    }
    wl_data_source_destroy(src);
}

static const struct wl_data_source_listener ds_listener = {
    .target = ds_target,
    .send = ds_send,
    .cancelled = ds_cancelled,
};

static void
offer_offer(void *data, struct wl_data_offer *offer, const char *mime)
{
    (void)offer;
    WlOffer *o = data;
    if (mime == NULL)
        return;
    if (strcmp(mime, "text/plain;charset=utf-8") == 0 || strcmp(mime, "UTF8_STRING") == 0 ||
        strcmp(mime, "text/plain") == 0 || strcmp(mime, "TEXT") == 0)
        o->utf8 = 1;
    else if (strcmp(mime, "text/uri-list") == 0)
        o->uris = 1;
}

static const struct wl_data_offer_listener offer_listener = {
    .offer = offer_offer,
};

static void
offer_free(WlOffer *o)
{
    if (o == NULL)
        return;
    if (o->offer != NULL)
        wl_data_offer_destroy(o->offer);
    free(o);
}

static void
dd_data_offer(void *data, struct wl_data_device *dd, struct wl_data_offer *offer)
{
    (void)dd;
    WlApp *app = data;
    offer_free(app->pending_offer);
    app->pending_offer = NULL;
    WlOffer *o = calloc(1, sizeof(*o));
    if (o == NULL) {
        wl_data_offer_destroy(offer);
        return;
    }
    o->app = app;
    o->offer = offer;
    wl_data_offer_add_listener(offer, &offer_listener, o);
    app->pending_offer = o;
}

static void
dd_leave(void *data, struct wl_data_device *dd)
{
    (void)dd;
    WlApp *app = data;
    offer_free(app->drag_offer);
    app->drag_offer = NULL;
    app->drag_win = NULL;
}

static void
dd_enter(void *data, struct wl_data_device *dd, uint32_t serial, struct wl_surface *s,
          wl_fixed_t x, wl_fixed_t y, struct wl_data_offer *offer)
{
    (void)dd;
    (void)x;
    (void)y;
    WlApp *app = data;
    WlWin *w = s != NULL ? wl_find_win(app, s) : NULL;
    offer_free(app->drag_offer);
    app->drag_offer = NULL;
    app->drag_win = w;
    if (app->pending_offer != NULL && app->pending_offer->offer == offer) {
        app->drag_offer = app->pending_offer;
        app->pending_offer = NULL;
    } else if (offer != NULL && app->pending_offer == NULL) {
        WlOffer *o = calloc(1, sizeof(*o));
        if (o != NULL) {
            o->app = app;
            o->offer = offer;
            wl_data_offer_add_listener(offer, &offer_listener, o);
            app->drag_offer = o;
        }
    }
    if (app->drag_offer != NULL) {
        const char *mime = app->drag_offer->uris ? "text/uri-list" :
                           (app->drag_offer->utf8 ? "text/plain;charset=utf-8" : NULL);
        if (mime != NULL)
            wl_data_offer_accept(app->drag_offer->offer, serial, mime);
    }
}

static void
dd_motion(void *data, struct wl_data_device *dd, uint32_t time, wl_fixed_t x, wl_fixed_t y)
{
    (void)data;
    (void)dd;
    (void)time;
    (void)x;
    (void)y;
}

static size_t
read_pipe_all(int fd, char **out)
{
    size_t cap = 4096, len = 0;
    char *buf = malloc(cap);
    if (buf == NULL) {
        *out = NULL;
        return 0;
    }
    uint64_t deadline = now_ms() + 1500;
    for (;;) {
        uint64_t now = now_ms();
        if (now >= deadline)
            break;
        struct pollfd pf = {fd, POLLIN, 0};
        int pr = poll(&pf, 1, (int)(deadline - now));
        if (pr < 0) {
            if (errno == EINTR)
                continue;
            break;
        }
        if (pr == 0)
            break;
        if (len + 4096 > cap) {
            if (cap >= 8u * 1024u * 1024u)
                break;
            size_t ncap = cap * 2;
            char *nb = realloc(buf, ncap);
            if (nb == NULL)
                break;
            buf = nb;
            cap = ncap;
        }
        ssize_t n = read(fd, buf + len, cap - len - 1);
        if (n > 0) {
            len += (size_t)n;
            continue;
        }
        if (n == 0)
            break;
        if (errno == EINTR)
            continue;
        break;
    }
    buf[len] = '\0';
    *out = buf;
    return len;
}

/* Klistrar in det som en annan klient skriver till pipen p. */
static void
paste_from_pipe(WlWin *w, int p[2])
{
    wl_display_flush(w->app->dpy);
    close(p[1]);
    char *buf = NULL;
    size_t len = read_pipe_all(p[0], &buf);
    close(p[0]);
    if (len > 0 && buf != NULL)
        wl_win_paste_text(w, buf, len);
    free(buf);
}

static void
dd_drop(void *data, struct wl_data_device *dd)
{
    (void)dd;
    WlApp *app = data;
    WlOffer *o = app->drag_offer;
    WlWin *w = app->drag_win;
    app->drag_offer = NULL;
    app->drag_win = NULL;
    if (o == NULL)
        return;
    const char *mime = o->uris ? "text/uri-list" :
                       (o->utf8 ? "text/plain;charset=utf-8" : NULL);
    int uris = o->uris;
    int p[2];
    if (mime == NULL || pipe2(p, O_CLOEXEC) != 0) {
        offer_free(o);
        return;
    }
    wl_data_offer_accept(o->offer, app->input_serial, mime);
    wl_data_offer_receive(o->offer, mime, p[1]);
    wl_display_flush(app->dpy);
    close(p[1]);
    char *buf = NULL;
    size_t len = read_pipe_all(p[0], &buf);
    close(p[0]);
    if (wl_proxy_get_version((struct wl_proxy *)o->offer) >= WL_DATA_OFFER_FINISH_SINCE_VERSION)
        wl_data_offer_finish(o->offer);
    offer_free(o);
    if (len > 0 && buf != NULL && w != NULL) {
        if (uris) {
            int lines = 0;
            char *txt = lt_uris_to_paste(buf, len, &lines);
            if (txt != NULL && lines > 0)
                wl_win_paste_text(w, txt, strlen(txt));
            free(txt);
        } else {
            wl_win_paste_text(w, buf, len);
        }
    }
    free(buf);
}

static void
dd_selection(void *data, struct wl_data_device *dd, struct wl_data_offer *offer)
{
    (void)dd;
    WlApp *app = data;
    if (offer == NULL) {
        offer_free(app->offer);
        app->offer = NULL;
        return;
    }
    if (app->offer != NULL && app->offer->offer == offer)
        return;
    if (app->pending_offer != NULL && app->pending_offer->offer == offer) {
        offer_free(app->offer);
        app->offer = app->pending_offer;
        app->pending_offer = NULL;
        return;
    }
    offer_free(app->offer);
    app->offer = NULL;
    WlOffer *o = calloc(1, sizeof(*o));
    if (o == NULL) {
        wl_data_offer_destroy(offer);
        return;
    }
    o->app = app;
    o->offer = offer;
    o->utf8 = 1;
    wl_data_offer_add_listener(offer, &offer_listener, o);
    app->offer = o;
}

static const struct wl_data_device_listener dd_listener = {
    .data_offer = dd_data_offer,
    .enter = dd_enter,
    .leave = dd_leave,
    .motion = dd_motion,
    .drop = dd_drop,
    .selection = dd_selection,
};

void
wl_clipboard_set(WlApp *app, const char *txt, int len)
{
    if (app == NULL || app->data_device == NULL || txt == NULL || len <= 0)
        return;
    char *copy = malloc((size_t)len + 1);
    if (copy == NULL)
        return;
    memcpy(copy, txt, (size_t)len);
    copy[len] = '\0';
    if (app->data_source != NULL) {
        wl_data_source_destroy(app->data_source);
        app->data_source = NULL;
    }
    free(app->clip_text);
    app->clip_text = copy;
    app->clip_len = len;
    struct wl_data_source *src = wl_data_device_manager_create_data_source(app->ddm);
    wl_data_source_add_listener(src, &ds_listener, app);
    wl_data_source_offer(src, "text/plain;charset=utf-8");
    wl_data_source_offer(src, "UTF8_STRING");
    wl_data_source_offer(src, "text/plain");
    app->data_source = src;
    app->owns_clipboard = 1;
    wl_data_device_set_selection(app->data_device, src, app->input_serial);
    wl_display_flush(app->dpy);
}

int
wl_clipboard_has_text(WlApp *app)
{
    if (app == NULL)
        return 0;
    if (app->owns_clipboard && app->clip_text != NULL && app->clip_len > 0)
        return 1;
    return app->offer != NULL;
}

void
wl_clipboard_paste(WlWin *w)
{
    if (w == NULL || w->active == NULL)
        return;
    WlApp *app = w->app;
    /* Kompositorn skickar tillbaka det egna urklippet som ett erbjudande. Att
     * läsa det därifrån vore att vänta på sig själv. */
    if (app->owns_clipboard && app->clip_text != NULL && app->clip_len > 0) {
        wl_win_paste_text(w, app->clip_text, (size_t)app->clip_len);
        return;
    }
    if (app->offer == NULL)
        return;
    int p[2];
    if (pipe2(p, O_CLOEXEC) != 0)
        return;
    /* Erbjudandet gäller tills urklippet byts, så det kan klistras in igen. */
    wl_data_offer_receive(app->offer->offer, "text/plain;charset=utf-8", p[1]);
    paste_from_pipe(w, p);
}

/* ------------------------------------------------------------------------- */
/* Primärval via wp_primary_selection_unstable_v1                            */
/* ------------------------------------------------------------------------- */

static void
pso_offer(void *data, struct zwp_primary_selection_offer_v1 *offer, const char *mime)
{
    (void)offer;
    WlPrimOffer *o = data;
    if (mime == NULL)
        return;
    if (strcmp(mime, "text/plain;charset=utf-8") == 0 || strcmp(mime, "UTF8_STRING") == 0 ||
        strcmp(mime, "text/plain") == 0 || strcmp(mime, "TEXT") == 0)
        o->utf8 = 1;
}

static const struct zwp_primary_selection_offer_v1_listener pso_listener = {
    .offer = pso_offer,
};

static void
ps_offer_free(WlPrimOffer *o)
{
    if (o == NULL)
        return;
    if (o->offer != NULL)
        zwp_primary_selection_offer_v1_destroy(o->offer);
    free(o);
}

static void
psd_data_offer(void *data, struct zwp_primary_selection_device_v1 *dev,
               struct zwp_primary_selection_offer_v1 *offer)
{
    (void)dev;
    WlApp *app = data;
    ps_offer_free(app->prim_offer);
    app->prim_offer = NULL;
    WlPrimOffer *o = calloc(1, sizeof(*o));
    if (o == NULL) {
        zwp_primary_selection_offer_v1_destroy(offer);
        return;
    }
    o->app = app;
    o->offer = offer;
    zwp_primary_selection_offer_v1_add_listener(offer, &pso_listener, o);
    app->prim_offer = o;
}

static void
psd_selection(void *data, struct zwp_primary_selection_device_v1 *dev,
              struct zwp_primary_selection_offer_v1 *offer)
{
    (void)dev;
    WlApp *app = data;
    if (offer == NULL) {
        ps_offer_free(app->prim_offer);
        app->prim_offer = NULL;
        return;
    }
    if (app->prim_offer != NULL && app->prim_offer->offer == offer)
        return;
    /* Erbjudandet skapas i data_offer; okänt erbjudande ignoreras. */
}

static const struct zwp_primary_selection_device_v1_listener psd_listener = {
    .data_offer = psd_data_offer,
    .selection = psd_selection,
};

static void
pss_send(void *data, struct zwp_primary_selection_source_v1 *src, const char *mime, int32_t fd)
{
    (void)src;
    (void)mime;
    WlApp *app = data;
    const char *p = app->prim_text != NULL ? app->prim_text : "";
    size_t len = app->prim_len > 0 ? (size_t)app->prim_len : 0;
    send_selection(fd, p, len);
    close(fd);
}

static void
pss_cancelled(void *data, struct zwp_primary_selection_source_v1 *src)
{
    WlApp *app = data;
    if (app->prim_source == src) {
        app->prim_source = NULL;
        app->owns_prim = 0;
    }
    zwp_primary_selection_source_v1_destroy(src);
}

static const struct zwp_primary_selection_source_v1_listener pss_listener = {
    .send = pss_send,
    .cancelled = pss_cancelled,
};

void
wl_primary_selection_set(WlApp *app, const char *txt, int len)
{
    if (app == NULL || app->prim_device == NULL || app->prim_mgr == NULL || txt == NULL ||
        len <= 0)
        return;
    char *copy = malloc((size_t)len + 1);
    if (copy == NULL)
        return;
    memcpy(copy, txt, (size_t)len);
    copy[len] = '\0';
    if (app->prim_source != NULL) {
        zwp_primary_selection_source_v1_destroy(app->prim_source);
        app->prim_source = NULL;
    }
    free(app->prim_text);
    app->prim_text = copy;
    app->prim_len = len;
    ps_offer_free(app->prim_offer);
    app->prim_offer = NULL;
    struct zwp_primary_selection_source_v1 *src =
        zwp_primary_selection_device_manager_v1_create_source(app->prim_mgr);
    if (src == NULL)
        return;
    zwp_primary_selection_source_v1_add_listener(src, &pss_listener, app);
    zwp_primary_selection_source_v1_offer(src, "text/plain;charset=utf-8");
    zwp_primary_selection_source_v1_offer(src, "UTF8_STRING");
    zwp_primary_selection_source_v1_offer(src, "text/plain");
    app->prim_source = src;
    app->owns_prim = 1;
    zwp_primary_selection_device_v1_set_selection(app->prim_device, src, app->input_serial);
    wl_display_flush(app->dpy);
}

void
wl_primary_selection_paste(WlWin *w)
{
    if (w == NULL || w->active == NULL)
        return;
    WlApp *app = w->app;
    if (app->owns_prim && app->prim_text != NULL && app->prim_len > 0) {
        wl_win_paste_text(w, app->prim_text, (size_t)app->prim_len);
        return;
    }
    if (app->prim_offer != NULL) {
        int p[2];
        if (pipe2(p, O_CLOEXEC) != 0)
            return;
        zwp_primary_selection_offer_v1_receive(app->prim_offer->offer,
                                               "text/plain;charset=utf-8", p[1]);
        paste_from_pipe(w, p);
        return;
    }
    wl_clipboard_paste(w);
}

/* ------------------------------------------------------------------------- */
/* Tangentbord och pekare                                                    */
/* ------------------------------------------------------------------------- */

static unsigned
xkb_mods(WlApp *app)
{
    unsigned m = 0;
    if (app->xkb_state == NULL)
        return 0;
    if (xkb_state_mod_name_is_active(app->xkb_state, XKB_MOD_NAME_SHIFT,
                                     XKB_STATE_MODS_EFFECTIVE) > 0)
        m |= TM_SHIFT;
    if (xkb_state_mod_name_is_active(app->xkb_state, XKB_MOD_NAME_CTRL,
                                     XKB_STATE_MODS_EFFECTIVE) > 0)
        m |= TM_CTRL;
    if (xkb_state_mod_name_is_active(app->xkb_state, XKB_MOD_NAME_ALT,
                                     XKB_STATE_MODS_EFFECTIVE) > 0)
        m |= TM_ALT;
    return m;
}

static void
kb_keymap(void *data, struct wl_keyboard *kb, uint32_t format, int32_t fd, uint32_t size)
{
    (void)kb;
    WlApp *app = data;
    if (format != WL_KEYBOARD_KEYMAP_FORMAT_XKB_V1 || app->xkb_ctx == NULL || size == 0) {
        close(fd);
        return;
    }
    char *map = mmap(NULL, size, PROT_READ, MAP_PRIVATE, fd, 0);
    if (map != MAP_FAILED) {
        struct xkb_keymap *km = xkb_keymap_new_from_string(
            app->xkb_ctx, map, XKB_KEYMAP_FORMAT_TEXT_V1, XKB_KEYMAP_COMPILE_NO_FLAGS);
        if (km != NULL) {
            struct xkb_state *st = xkb_state_new(km);
            if (st != NULL) {
                if (app->xkb_state != NULL)
                    xkb_state_unref(app->xkb_state);
                if (app->xkb_keymap != NULL)
                    xkb_keymap_unref(app->xkb_keymap);
                app->xkb_keymap = km;
                app->xkb_state = st;
            } else {
                xkb_keymap_unref(km);
            }
        }
        munmap(map, size);
    }
    close(fd);
}

static void
kb_enter(void *data, struct wl_keyboard *kb, uint32_t serial, struct wl_surface *surface,
         struct wl_array *keys)
{
    (void)kb;
    (void)keys;
    WlApp *app = data;
    app->input_serial = serial;
    WlWin *w = wl_find_win(app, surface);
    if (w != NULL) {
        app->focus_win = w;
        wl_win_focus(w, 1);
    }
}

static void
kb_leave(void *data, struct wl_keyboard *kb, uint32_t serial, struct wl_surface *surface)
{
    (void)kb;
    (void)serial;
    (void)surface;
    WlApp *app = data;
    if (app->focus_win != NULL) {
        wl_win_focus(app->focus_win, 0);
        app->focus_win = NULL;
    }
    app->repeat_active = 0;
}

static void
kb_key(void *data, struct wl_keyboard *kb, uint32_t serial, uint32_t time, uint32_t key,
       uint32_t state)
{
    (void)kb;
    (void)time;
    WlApp *app = data;
    app->input_serial = serial;
    if (state == WL_KEYBOARD_KEY_STATE_RELEASED) {
        if (app->repeat_active && app->repeat_keycode == key)
            app->repeat_active = 0;
        return;
    }
    WlWin *w = app->focus_win;
    if (w == NULL || app->xkb_state == NULL)
        return;
    xkb_keycode_t kc = key + 8;
    KeySym ks = (KeySym)xkb_state_key_get_one_sym(app->xkb_state, kc);
    char buf[32];
    int ulen = xkb_state_key_get_utf8(app->xkb_state, kc, buf, (int)sizeof(buf) - 1);
    if (ulen < 0)
        ulen = 0;
    if (ulen > (int)sizeof(buf) - 1)
        ulen = (int)sizeof(buf) - 1;
    buf[ulen] = '\0';
    unsigned mods = xkb_mods(app);
    wl_win_key(w, ks, buf, ulen, (mods & TM_SHIFT) != 0, (mods & TM_CTRL) != 0,
               (mods & TM_ALT) != 0);
    if (app->repeat_rate > 0) {
        app->repeat_active = 1;
        app->repeat_keycode = key;
        app->repeat_sym = ks;
        app->repeat_len = ulen;
        memcpy(app->repeat_utf8, buf, (size_t)ulen + 1);
        app->repeat_mods = mods;
        app->repeat_next_ms = now_ms() + (uint64_t)(app->repeat_delay > 0 ? app->repeat_delay : 600);
    } else {
        app->repeat_active = 0;
    }
}

static void
kb_modifiers(void *data, struct wl_keyboard *kb, uint32_t serial, uint32_t depressed,
             uint32_t latched, uint32_t locked, uint32_t group)
{
    (void)kb;
    (void)serial;
    WlApp *app = data;
    if (app->xkb_state != NULL)
        xkb_state_update_mask(app->xkb_state, depressed, latched, locked, 0, 0, group);
}

static void
kb_repeat_info(void *data, struct wl_keyboard *kb, int32_t rate, int32_t delay)
{
    (void)kb;
    WlApp *app = data;
    app->repeat_rate = rate;
    app->repeat_delay = delay;
    if (rate <= 0)
        app->repeat_active = 0;
}

static const struct wl_keyboard_listener kb_listener = {
    .keymap = kb_keymap,
    .enter = kb_enter,
    .leave = kb_leave,
    .key = kb_key,
    .modifiers = kb_modifiers,
    .repeat_info = kb_repeat_info,
};

static void
ptr_enter(void *data, struct wl_pointer *ptr, uint32_t serial, struct wl_surface *surface,
          wl_fixed_t sx, wl_fixed_t sy)
{
    (void)ptr;
    WlApp *app = data;
    app->input_serial = serial;
    WlWin *w = wl_find_win(app, surface);
    app->pointer_win = w;
    app->px = wl_fixed_to_double(sx);
    app->py = wl_fixed_to_double(sy);
    if (w != NULL)
        wl_win_pointer_enter(w, app->px, app->py);
}

static void
ptr_leave(void *data, struct wl_pointer *ptr, uint32_t serial, struct wl_surface *surface)
{
    (void)ptr;
    (void)serial;
    (void)surface;
    WlApp *app = data;
    app->pointer_win = NULL;
}

static void
ptr_motion(void *data, struct wl_pointer *ptr, uint32_t time, wl_fixed_t sx, wl_fixed_t sy)
{
    (void)ptr;
    (void)time;
    WlApp *app = data;
    app->px = wl_fixed_to_double(sx);
    app->py = wl_fixed_to_double(sy);
    if (app->pointer_win != NULL)
        wl_win_pointer_motion(app->pointer_win, app->px, app->py, xkb_mods(app));
}

static void
ptr_button(void *data, struct wl_pointer *ptr, uint32_t serial, uint32_t time, uint32_t button,
           uint32_t state)
{
    (void)ptr;
    WlApp *app = data;
    app->input_serial = serial;
    WlWin *w = app->pointer_win;
    if (w == NULL)
        return;
    int b = 0;
    if (button == 0x110)
        b = 1;
    else if (button == 0x111)
        b = 3;
    else if (button == 0x112)
        b = 2;
    else
        return;
    wl_win_pointer_button(w, b, state == WL_POINTER_BUTTON_STATE_PRESSED, app->px, app->py,
                          xkb_mods(app), time);
}

static void
ptr_axis(void *data, struct wl_pointer *ptr, uint32_t time, uint32_t axis, wl_fixed_t value)
{
    (void)ptr;
    (void)time;
    WlApp *app = data;
    WlWin *w = app->pointer_win;
    if (w == NULL || axis != WL_POINTER_AXIS_VERTICAL_SCROLL)
        return;
    app->axis_acc += wl_fixed_to_double(value);
    int guard = 0;
    while (app->axis_acc >= 10.0 && guard < 32) {
        app->axis_acc -= 10.0;
        wl_win_pointer_axis(w, app->px, app->py, 1);
        guard++;
    }
    while (app->axis_acc <= -10.0 && guard < 64) {
        app->axis_acc += 10.0;
        wl_win_pointer_axis(w, app->px, app->py, -1);
        guard++;
    }
    if (guard >= 64)
        app->axis_acc = 0;
}

static const struct wl_pointer_listener ptr_listener = {
    .enter = ptr_enter,
    .leave = ptr_leave,
    .motion = ptr_motion,
    .button = ptr_button,
    .axis = ptr_axis,
};

static void
seat_capabilities(void *data, struct wl_seat *seat, uint32_t caps)
{
    WlApp *app = data;
    app->seat_caps = caps;
    if ((caps & WL_SEAT_CAPABILITY_KEYBOARD) != 0 && app->keyboard == NULL) {
        app->keyboard = wl_seat_get_keyboard(seat);
        wl_keyboard_add_listener(app->keyboard, &kb_listener, app);
    } else if ((caps & WL_SEAT_CAPABILITY_KEYBOARD) == 0 && app->keyboard != NULL) {
        wl_keyboard_release(app->keyboard);
        app->keyboard = NULL;
        if (app->focus_win != NULL) {
            wl_win_focus(app->focus_win, 0);
            app->focus_win = NULL;
        }
        app->repeat_active = 0;
    }
    if ((caps & WL_SEAT_CAPABILITY_POINTER) != 0 && app->pointer == NULL) {
        app->pointer = wl_seat_get_pointer(seat);
        wl_pointer_add_listener(app->pointer, &ptr_listener, app);
    } else if ((caps & WL_SEAT_CAPABILITY_POINTER) == 0 && app->pointer != NULL) {
        wl_pointer_release(app->pointer);
        app->pointer = NULL;
        app->pointer_win = NULL;
    }
}

static void
seat_name(void *data, struct wl_seat *seat, const char *name)
{
    (void)seat;
    WlApp *app = data;
    snprintf(app->seat_name, sizeof(app->seat_name), "%s", name != NULL ? name : "");
}

static const struct wl_seat_listener seat_listener = {
    .capabilities = seat_capabilities,
    .name = seat_name,
};

/* ------------------------------------------------------------------------- */
/* Globala protokoll                                                        */
/* ------------------------------------------------------------------------- */

static void
registry_global(void *data, struct wl_registry *reg, uint32_t name, const char *iface,
                uint32_t version)
{
    WlApp *app = data;
    if (strcmp(iface, wl_compositor_interface.name) == 0) {
        uint32_t v = version < 4 ? version : 4;
        app->compositor = wl_registry_bind(reg, name, &wl_compositor_interface, v);
    } else if (strcmp(iface, wl_shm_interface.name) == 0) {
        app->shm = wl_registry_bind(reg, name, &wl_shm_interface, 1);
    } else if (strcmp(iface, xdg_wm_base_interface.name) == 0) {
        uint32_t v = version < 2 ? version : 2;
        app->wm_base = wl_registry_bind(reg, name, &xdg_wm_base_interface, v);
        xdg_wm_base_add_listener(app->wm_base, &wm_base_listener, app);
    } else if (strcmp(iface, zxdg_decoration_manager_v1_interface.name) == 0) {
        app->deco_mgr = wl_registry_bind(reg, name, &zxdg_decoration_manager_v1_interface, 1);
    } else if (strcmp(iface, wl_seat_interface.name) == 0) {
        if (app->seat != NULL)
            return;
        uint32_t v = version < 4 ? version : 4;
        app->seat = wl_registry_bind(reg, name, &wl_seat_interface, v);
        wl_seat_add_listener(app->seat, &seat_listener, app);
    } else if (strcmp(iface, wl_data_device_manager_interface.name) == 0) {
        if (app->ddm == NULL)
            app->ddm = wl_registry_bind(reg, name, &wl_data_device_manager_interface, 1);
    } else if (strcmp(iface, zwp_text_input_manager_v3_interface.name) == 0) {
        if (app->ti_mgr == NULL)
            app->ti_mgr = wl_registry_bind(reg, name, &zwp_text_input_manager_v3_interface, 1);
    } else if (strcmp(iface, wp_viewporter_interface.name) == 0) {
        if (app->viewporter == NULL)
            app->viewporter = wl_registry_bind(reg, name, &wp_viewporter_interface, 1);
    } else if (strcmp(iface, wp_fractional_scale_manager_v1_interface.name) == 0) {
        if (app->frac_mgr == NULL)
            app->frac_mgr = wl_registry_bind(reg, name,
                                             &wp_fractional_scale_manager_v1_interface, 1);
    } else if (strcmp(iface, zwp_primary_selection_device_manager_v1_interface.name) == 0) {
        if (app->prim_mgr == NULL)
            app->prim_mgr = wl_registry_bind(reg, name,
                                             &zwp_primary_selection_device_manager_v1_interface, 1);
    }
}

static void
registry_remove(void *data, struct wl_registry *reg, uint32_t name)
{
    (void)data;
    (void)reg;
    (void)name;
}

static const struct wl_registry_listener registry_listener = {
    .global = registry_global,
    .global_remove = registry_remove,
};

WlWin *
wl_find_win(WlApp *app, struct wl_surface *surface)
{
    for (WlWin *w = app->windows; w != NULL; w = w->next) {
        if (w->surface == surface)
            return w;
    }
    return NULL;
}

/* ------------------------------------------------------------------------- */
/* Signalhantering och enskild instans                                       */
/* ------------------------------------------------------------------------- */

static void
on_signal(int sig)
{
    unsigned char b = (unsigned char)sig;
    if (g_sig_w >= 0) {
        ssize_t n = write(g_sig_w, &b, 1);
        (void)n;
    }
}

static void
setup_signals(WlApp *app)
{
    int p[2];
    if (pipe(p) == 0) {
        for (int i = 0; i < 2; i++) {
            int fl = fcntl(p[i], F_GETFL, 0);
            if (fl >= 0)
                fcntl(p[i], F_SETFL, fl | O_NONBLOCK);
            fcntl(p[i], F_SETFD, FD_CLOEXEC);
        }
        g_sig_r = p[0];
        g_sig_w = p[1];
    }
    app->sig_pipe[0] = g_sig_r;
    app->sig_pipe[1] = g_sig_w;
    signal(SIGPIPE, SIG_IGN);
    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = on_signal;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = 0;
    sigaction(SIGINT, &sa, NULL);
    sigaction(SIGTERM, &sa, NULL);
    sigaction(SIGCHLD, &sa, NULL);
}

static void
handle_sigpipe(WlApp *app)
{
    if (app->sig_pipe[0] < 0)
        return;
    unsigned char buf[64];
    for (;;) {
        ssize_t n = read(app->sig_pipe[0], buf, sizeof(buf));
        if (n <= 0)
            break;
        for (ssize_t i = 0; i < n; i++) {
            if (buf[i] == SIGINT || buf[i] == SIGTERM) {
                /* Behåll sessionen när fönstret stängs av en signal. */
                app->session_loading = 1;
                while (app->windows != NULL)
                    wl_win_close(app->windows);
                app->session_loading = 0;
                app->running = 0;
                return;
            }
        }
    }
}

static void
wl_socket_path(char *buf, size_t sz)
{
    const char *disp = getenv("WAYLAND_DISPLAY");
    if (disp == NULL || disp[0] == '\0')
        disp = "wayland-0";
    char clean[48];
    int n = 0;
    for (const char *p = disp; *p != '\0' && n < 47; p++) {
        unsigned char c = (unsigned char)*p;
        clean[n++] = (char)(isalnum(c) || c == '-' || c == '_' ? c : '_');
    }
    clean[n] = '\0';
    const char *rt = getenv("XDG_RUNTIME_DIR");
    if (rt != NULL && rt[0] != '\0')
        snprintf(buf, sz, "%s/" LIGHTTERM_CMD "-wayland-%s.sock", rt, clean);
    else
        snprintf(buf, sz, "/tmp/" LIGHTTERM_CMD "-wayland-%lu-%s.sock", (unsigned long)getuid(), clean);
}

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
    if (sa.sun_path[0] == '\0' || connect(fd, (struct sockaddr *)&sa, sizeof(sa)) != 0 ||
        !lt_peer_is_self(fd)) {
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
    len++;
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
    struct stat old;
    if (lstat(path, &old) == 0 && old.st_uid != getuid())
        return -1; /* en annan användares socket, t.ex. vid sudo */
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

static void
accept_clients(WlApp *app)
{
    if (app->listen_fd < 0)
        return;
    for (;;) {
        int cfd = accept(app->listen_fd, NULL, NULL);
        if (cfd < 0)
            break;
        fcntl(cfd, F_SETFD, FD_CLOEXEC);
        size_t len;
        char *msg = lt_ipc_read(cfd, &len);
        close(cfd);
        char **args = msg != NULL ? lt_ipc_args(msg, len) : NULL;
        if (args != NULL)
            wl_window_new(app, msg[0] != '\0' ? msg : NULL, args[0] != NULL ? args : NULL, 0, 0, 0);
        free(args);
        free(msg);
    }
}

/* ------------------------------------------------------------------------- */
/* Programstart                                                              */
/* ------------------------------------------------------------------------- */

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
    return 1;
}

static void
print_help(void)
{
    if (i18n_is_sv()) {
        printf("Användning:\n"
               "  %s [OPTION…] KOMMANDO [ARG...]\n"
               "\n"
               "En lättviktig terminal för Wayland med flikar, paneler och sökning.\n"
               "\n"
               "Alternativ:\n"
               "  -d, --directory=KATALOG     Starta i den här katalogen\n"
               "  -e, --execute               Kör ett kommando i stället för skalet; resten av argumenten blir kommandot\n"
               "      --no-restore            Återställ inte föregående session\n"
               "      --experimental-session  Starta i en beständig session\n"
               "      --no-session            Stäng av beständiga sessioner för den här starten\n"
               "  sessions                    Lista beständiga sessioner\n"
               "  attach NAMN                 Öppna ett fönster mot sessionen NAMN\n"
               "  detach NAMN                 Koppla loss fönstren från sessionen NAMN\n"
               "  kill NAMN                   Avsluta sessionen NAMN\n"
               "      --migrate-config        Visa hur konfigurationen skulle migreras (torrkörning)\n"
               "      --profile NAMN          Använd inställningsprofilen NAMN\n"
               "  -h, --help                  Visa den här hjälpen\n"
               "  -V, --version               Visa version och avsluta\n"
               "\n"
               "Exempel:\n"
               "  " LIGHTTERM_CMD "-wayland\n"
               "  " LIGHTTERM_CMD "-wayland -d ~/Projekt\n"
               "  " LIGHTTERM_CMD "-wayland -e htop\n"
               "  " LIGHTTERM_CMD "-wayland -e bash -c 'echo hej'\n",
               g_prog);
    } else {
        printf("Usage:\n"
               "  %s [OPTION…] COMMAND [ARG...]\n"
               "\n"
               "A lightweight terminal for Wayland with tabs, panes and search.\n"
               "\n"
               "Options:\n"
               "  -d, --directory=DIR         Start in this directory\n"
               "  -e, --execute               Run a command instead of the shell; the rest of the arguments become the command\n"
               "      --no-restore            Do not restore the previous session\n"
               "      --experimental-session  Start in a persistent session\n"
               "      --no-session            Disable persistent sessions for this start\n"
               "  sessions                    List persistent sessions\n"
               "  attach NAME                 Open a window on session NAME\n"
               "  detach NAME                 Detach windows from session NAME\n"
               "  kill NAME                   End session NAME\n"
               "      --migrate-config        Show how the configuration would be migrated (dry run)\n"
               "      --profile NAME          Use the settings profile NAME\n"
               "  -h, --help                  Show this help\n"
               "  -V, --version               Show version and exit\n"
               "\n"
               "Examples:\n"
               "  " LIGHTTERM_CMD "-wayland\n"
               "  " LIGHTTERM_CMD "-wayland -d ~/Projects\n"
               "  " LIGHTTERM_CMD "-wayland -e htop\n"
               "  " LIGHTTERM_CMD "-wayland -e bash -c 'echo hello'\n",
               g_prog);
    }
}

int
main(int argc, char **argv)
{
    setlocale(LC_ALL, "");
    g_prog = argc > 0 ? argv[0] : LIGHTTERM_CMD "-wayland";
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
    int no_restore = 0, session_flag = 0, no_session = 0;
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
        if (strcmp(a, "sessions") == 0)
            return session_list_cmd();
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
        if (strcmp(a, "-t") == 0 || strcmp(a, "--toggle") == 0) {
            /* Wayland saknar motsvarighet till att dölja/visa; behandlas som vanlig start. */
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

    const char *sess_name = attach_name;
    if (sess_name == NULL &&
        (session_flag || (!no_session && bootcfg.persistent_sessions && cmd == NULL)))
        sess_name = "default";
    char self_path[PATH_MAX];
    ssize_t self_len = readlink("/proc/self/exe", self_path, sizeof(self_path) - 1);
    if (self_len > 0)
        self_path[self_len] = '\0';
    else
        snprintf(self_path, sizeof(self_path), "%s", argv[0] != NULL ? argv[0] : LIGHTTERM_CMD "-wayland");
    static char **bargv;
    if (sess_name != NULL) {
        if (!session_name_valid(sess_name))
            return option_error("Invalid session name");
        if (session_ensure_server() != 0) {
            fprintf(stderr, "%s: could not start session server\n", LIGHTTERM_NAME);
            return 1;
        }
        if (!bootcfg.detach_on_close)
            setenv("LIGHTTERM_SESSION_KILL_ON_CLOSE", "1", 1);
        /* Används tills programmet avslutas. */
        cmd = bargv = session_bridge_argv(self_path, sess_name, cmd);
        if (bargv == NULL)
            return 1;
        dir = NULL;
        no_restore = 1;
    }

    char sock[256];
    wl_socket_path(sock, sizeof(sock));
    if (try_send(sock, workdir, cmd))
        return 0;

    WlApp app;
    memset(&app, 0, sizeof(app));
    snprintf(app.self_path, sizeof(app.self_path), "%s", self_path);
    app.config = bootcfg;
    app.cfg_mtime = config_file_mtime_ns();
    app.sig_pipe[0] = app.sig_pipe[1] = -1;
    app.listen_fd = -1;
    app.repeat_rate = 25;
    app.repeat_delay = 600;

    app.dpy = wl_display_connect(NULL);
    if (app.dpy == NULL) {
        fprintf(stderr, "%s: %s\n", LIGHTTERM_NAME,
                msg_err("Kunde inte ansluta till Wayland-skärmen. Kontrollera WAYLAND_DISPLAY.",
                        "Could not connect to the Wayland display. Check WAYLAND_DISPLAY."));
        return 1;
    }
    app.registry = wl_display_get_registry(app.dpy);
    wl_registry_add_listener(app.registry, &registry_listener, &app);
    wl_display_roundtrip(app.dpy);
    wl_display_roundtrip(app.dpy);
    if (app.compositor == NULL || app.shm == NULL || app.wm_base == NULL) {
        fprintf(stderr, "%s: %s\n", LIGHTTERM_NAME,
                msg_err("Wayland-kompositorn saknar wl_compositor, wl_shm eller xdg_wm_base.",
                        "The Wayland compositor lacks wl_compositor, wl_shm or xdg_wm_base."));
        wl_display_disconnect(app.dpy);
        return 1;
    }
    if (app.ddm != NULL && app.seat != NULL) {
        app.data_device = wl_data_device_manager_get_data_device(app.ddm, app.seat);
        wl_data_device_add_listener(app.data_device, &dd_listener, &app);
    }
    if (app.ti_mgr != NULL && app.seat != NULL) {
        app.text_input = zwp_text_input_manager_v3_get_text_input(app.ti_mgr, app.seat);
        if (app.text_input != NULL)
            zwp_text_input_v3_add_listener(app.text_input, &ti_listener, &app);
    }
    if (app.prim_mgr != NULL && app.seat != NULL) {
        app.prim_device = zwp_primary_selection_device_manager_v1_get_device(app.prim_mgr,
                                                                             app.seat);
        if (app.prim_device != NULL)
            zwp_primary_selection_device_v1_add_listener(app.prim_device, &psd_listener, &app);
    }
    app.xkb_ctx = xkb_context_new(XKB_CONTEXT_NO_FLAGS);
    wl_gfx_init(&app);
    app.theme = theme_get(app.config.theme);
    app.running = 1;
    app.start_cwd = workdir;
    app.start_cmd = cmd;

    setup_signals(&app);
    app.listen_fd = listen_socket(sock);
    if (app.listen_fd >= 0)
        snprintf(app.sock_path, sizeof(app.sock_path), "%s", sock);

    int restored = 0;
    if (!no_restore && app.config.restore_session && cmd == NULL && dir == NULL)
        restored = wl_session_restore(&app);
    if (restored == 0 || app.windows == NULL)
        wl_window_new(&app, workdir, cmd, 0, 0, 0);

    const char *dump = getenv("LIGHTTERM_WL_DUMP");
    int dump_exit = getenv("LIGHTTERM_WL_DUMP_EXIT") != NULL;
    uint64_t dump_at = now_ms();
    const char *dump_delay = getenv("LIGHTTERM_WL_DUMP_DELAY_MS");
    if (dump_delay != NULL && dump_delay[0] != '\0')
        dump_at += strtoull(dump_delay, NULL, 10);

    int next_term = 0;
    while (app.running) {
        /* Wayland-händelser (icke-blockerande). */
        while (wl_display_prepare_read(app.dpy) != 0) {
            if (wl_display_dispatch_pending(app.dpy) < 0) {
                app.running = 0;
                break;
            }
        }
        if (!app.running) {
            wl_display_cancel_read(app.dpy);
            break;
        }
        wl_display_flush(app.dpy);
        struct pollfd wfd = {wl_display_get_fd(app.dpy), POLLIN, 0};
        int wr = poll(&wfd, 1, 0);
        if (wr > 0 && (wfd.revents & POLLIN) != 0) {
            if (wl_display_read_events(app.dpy) < 0) {
                app.running = 0;
                break;
            }
            if (wl_display_dispatch_pending(app.dpy) < 0) {
                app.running = 0;
                break;
            }
        } else {
            wl_display_cancel_read(app.dpy);
        }
        if (!app.running)
            break;

        /* Läs terminaldata. */
        for (int iter = 0; iter < 4 && app.running; iter++) {
            WlTerm *terms[256];
            int nt = 0;
            wl_collect_terms(&app, terms, &nt, 256);
            WlTerm *ready = NULL;
            for (int k = 0; k < nt; k++) {
                /* Turas om, så att en pratsam panel inte tränger ut de andra. */
                int i = (next_term + k) % nt;
                int fd = terms[i]->term.fd;
                if (fd < 0)
                    continue;
                struct pollfd pf = {fd, POLLIN | POLLHUP, 0};
                if (poll(&pf, 1, 0) > 0 && (pf.revents & (POLLIN | POLLHUP | POLLERR)) != 0) {
                    ready = terms[i];
                    next_term = i + 1;
                    break;
                }
            }
            if (ready == NULL)
                break;
            wl_pty_read(&app, ready);
        }
        if (!app.running)
            break;
        {
            WlTerm *cterms[256];
            int cnt = 0;
            wl_collect_terms(&app, cterms, &cnt, 256);
            for (int i = 0; i < cnt; i++) {
                if (term_compact_wants(&cterms[i]->term))
                    (void)term_compact(&cterms[i]->term, 16);
            }
        }

        /* Skriv queued terminalutdata (tangentbord, fokusrapporter m.m.). */
        {
            WlTerm *fterms[256];
            int fnt = 0;
            wl_collect_terms(&app, fterms, &fnt, 256);
            for (int i = 0; i < fnt; i++) {
                if (!fterms[i]->term.closing)
                    term_flush(&fterms[i]->term);
            }
        }

        handle_sigpipe(&app);
        if (!app.running)
            break;
        accept_clients(&app);

        /* Tangentupprepning. */
        uint64_t now = now_ms();
        if (app.repeat_active && app.repeat_rate > 0 && app.focus_win != NULL &&
            now >= app.repeat_next_ms) {
            WlWin *fw = app.focus_win;
            wl_win_key(fw, app.repeat_sym, app.repeat_utf8, app.repeat_len,
                       (app.repeat_mods & TM_SHIFT) != 0, (app.repeat_mods & TM_CTRL) != 0,
                       (app.repeat_mods & TM_ALT) != 0);
            int interval = 1000 / app.repeat_rate;
            if (interval < 10)
                interval = 10;
            app.repeat_next_ms = now + (uint64_t)interval;
        }

        /* Live-omladdning av konfigurationen. */
        now = now_ms();
        if (now >= app.cfg_check_ms + 500) {
            app.cfg_check_ms = now;
            long long mt = config_file_mtime_ns();
            if (mt != app.cfg_mtime) {
                app.cfg_mtime = mt;
                char prof[64];
                snprintf(prof, sizeof(prof), "%s", config_active_profile());
                config_load_profile(&app.config, prof);
                i18n_init(app.config.language);
                wl_app_apply_settings(&app);
            }
        }

        /* Markörblinkning. */
        now = now_ms();
        int blink = !app.config.cursor_blink || ((now / 500) & 1) == 0;
        for (WlWin *w = app.windows; w != NULL; w = w->next) {
            wl_win_tick(w, blink);
            if (lt_bell_tick(&w->bell_until, (long long)now) == 2)
                w->dirty = 1;
        }

        /* Rita om fönster som behöver det. */
        {
            uint64_t nowp = now_ms();
            for (WlWin *w = app.windows; w != NULL;) {
                WlWin *next = w->next;
                int shot_due = dump != NULL && dump[0] != '\0' && !w->shot_taken &&
                               nowp >= dump_at;
                int sync_hold = w->active != NULL && term_sync_blocked(&w->active->term);
                if (shot_due) {
                    w->dirty = 1;
                    w->dmg_w = 0;
                }
                if ((shot_due || ((w->dirty || w->dmg_w > 0) && !sync_hold)) &&
                    w->configured && !w->closed) {
                    WlShmBuf *b = wl_platform_get_buffer(w);
                    if (b != NULL) {
                        wl_win_paint(w, b);
                        if (shot_due) {
                            cairo_surface_write_to_png(b->surf, dump);
                            w->shot_taken = 1;
                            if (dump_exit)
                                app.running = 0;
                        }
                        wl_surface_attach(w->surface, b->buffer, 0, 0);
                        wl_surface_damage(w->surface, w->last_lx, w->last_ly, w->last_lw,
                                          w->last_lh);
                        wl_surface_commit(w->surface);
                        b->busy = 1;
                    }
                }
                w = next;
            }
        }
        wl_display_flush(app.dpy);
        if (!app.running)
            break;

        /* Session sparas med kort fördröjning. */
        now = now_ms();
        if (app.session_dirty && !app.sess_pending) {
            app.sess_due_ms = now + 400;
            app.sess_pending = 1;
        }
        if (app.sess_pending && now >= app.sess_due_ms) {
            app.sess_pending = 0;
            wl_session_save(&app);
        }

        /* Vänta på händelser. */
        struct pollfd sp[3 + 256];
        int spn = 0;
        sp[spn].fd = wl_display_get_fd(app.dpy);
        sp[spn].events = POLLIN;
        sp[spn].revents = 0;
        spn++;
        if (app.sig_pipe[0] >= 0) {
            sp[spn].fd = app.sig_pipe[0];
            sp[spn].events = POLLIN;
            sp[spn].revents = 0;
            spn++;
        }
        if (app.listen_fd >= 0) {
            sp[spn].fd = app.listen_fd;
            sp[spn].events = POLLIN;
            sp[spn].revents = 0;
            spn++;
        }
        {
            WlTerm *pterms[256];
            int pnt = 0;
            wl_collect_terms(&app, pterms, &pnt, 256);
            for (int i = 0; i < pnt; i++) {
                Term *pt = &pterms[i]->term;
                if (pt->fd < 0 || pt->closing)
                    continue;
                sp[spn].fd = pt->fd;
                sp[spn].events = POLLIN | (term_has_output(pt) ? POLLOUT : 0);
                sp[spn].revents = 0;
                spn++;
            }
        }
        int timeout = 200;
        if (app.repeat_active && app.repeat_rate > 0) {
            int64_t d = (int64_t)app.repeat_next_ms - (int64_t)now;
            if (d < 1)
                d = 1;
            if (d < timeout)
                timeout = (int)d;
        }
        {
            uint64_t tb = (now / 500 + 1) * 500;
            int64_t d = (int64_t)tb - (int64_t)now;
            if (d > 0 && d < timeout)
                timeout = (int)d;
        }
        if (app.sess_pending) {
            int64_t d = (int64_t)app.sess_due_ms - (int64_t)now;
            if (d < 1)
                d = 1;
            if (d < timeout)
                timeout = (int)d;
        }
        for (WlWin *w = app.windows; w != NULL; w = w->next) {
            if (w->bell_until > (long long)now) {
                int64_t d = w->bell_until - (long long)now;
                if (d < 1)
                    d = 1;
                if (d < timeout)
                    timeout = (int)d;
            }
        }
        int pr = poll(sp, (nfds_t)spn, timeout);
        if (pr < 0 && errno != EINTR)
            app.running = 0;
    }

    /* Städa upp. */
    while (app.windows != NULL)
        wl_win_close(app.windows);
    if (app.listen_fd >= 0) {
        unlink(app.sock_path);
        close(app.listen_fd);
    }
    if (app.data_source != NULL) {
        wl_data_source_destroy(app.data_source);
        app.data_source = NULL;
    }
    if (app.offer != NULL) {
        wl_data_offer_destroy(app.offer->offer);
        free(app.offer);
        app.offer = NULL;
    }
    offer_free(app.pending_offer);
    offer_free(app.drag_offer);
    app.pending_offer = NULL;
    app.drag_offer = NULL;
    if (app.text_input != NULL) {
        zwp_text_input_v3_destroy(app.text_input);
        app.text_input = NULL;
    }
    if (app.prim_source != NULL) {
        zwp_primary_selection_source_v1_destroy(app.prim_source);
        app.prim_source = NULL;
    }
    ps_offer_free(app.prim_offer);
    app.prim_offer = NULL;
    if (app.prim_device != NULL)
        zwp_primary_selection_device_v1_destroy(app.prim_device);
    if (app.ti_mgr != NULL)
        zwp_text_input_manager_v3_destroy(app.ti_mgr);
    if (app.prim_mgr != NULL)
        zwp_primary_selection_device_manager_v1_destroy(app.prim_mgr);
    if (app.viewporter != NULL)
        wp_viewporter_destroy(app.viewporter);
    if (app.frac_mgr != NULL)
        wp_fractional_scale_manager_v1_destroy(app.frac_mgr);
    if (app.data_device != NULL)
        wl_data_device_destroy(app.data_device);
    if (app.keyboard != NULL)
        wl_keyboard_release(app.keyboard);
    if (app.pointer != NULL)
        wl_pointer_release(app.pointer);
    if (app.seat != NULL)
        wl_seat_destroy(app.seat);
    if (app.deco_mgr != NULL)
        zxdg_decoration_manager_v1_destroy(app.deco_mgr);
    if (app.wm_base != NULL)
        xdg_wm_base_destroy(app.wm_base);
    if (app.ddm != NULL)
        wl_data_device_manager_destroy(app.ddm);
    if (app.shm != NULL)
        wl_shm_destroy(app.shm);
    if (app.compositor != NULL)
        wl_compositor_destroy(app.compositor);
    if (app.registry != NULL)
        wl_registry_destroy(app.registry);
    wl_gfx_free(&app);
    if (app.xkb_state != NULL)
        xkb_state_unref(app.xkb_state);
    if (app.xkb_keymap != NULL)
        xkb_keymap_unref(app.xkb_keymap);
    if (app.xkb_ctx != NULL)
        xkb_context_unref(app.xkb_ctx);
    free(app.clip_text);
    app.clip_text = NULL;
    free(app.prim_text);
    app.prim_text = NULL;
    wl_display_flush(app.dpy);
    wl_display_disconnect(app.dpy);
    if (app.sig_pipe[0] >= 0)
        close(app.sig_pipe[0]);
    if (app.sig_pipe[1] >= 0)
        close(app.sig_pipe[1]);
    return 0;
}
