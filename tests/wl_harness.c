/* Liten testkompositor för LightTerms Wayland-version.
 *
 * Tar kommandon på stdin (en rad per kommando) och skickar mus- och
 * tangentbordshändelser till klienten:
 *   key <evdev> <0|1> <mods>     combo <mods> <evdev>
 *   type <text>                  move <x> <y>
 *   press/release <1-3> <x> <y>  click <1-3> <x> <y>
 *   scroll <steg>                resize <w> <h>
 *   clip <text>                  getclip
 *   title                        quit
 * SPDX-License-Identifier: MIT
 */
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>
#include <wayland-server.h>
#include <wayland-server-protocol.h>

#include "fractional-scale-server-protocol.h"
#include "primary-selection-server-protocol.h"
#include "text-input-server-protocol.h"
#include "viewporter-server-protocol.h"
#include "xdg-shell-server-protocol.h"

#define BTN_LEFT 0x110
#define BTN_RIGHT 0x111
#define BTN_MIDDLE 0x112

static struct wl_display *g_dpy;
static uint32_t g_serial = 1;
static uint32_t g_mods = 0;
static uint32_t g_time = 1;
static int g_width = 900, g_height = 600;
static int g_dmg_x, g_dmg_y, g_dmg_w, g_dmg_h;
static void flush_clients(void);
static int g_configured = 0;
static struct wl_resource *g_surface_res;
static struct wl_resource *g_xdg_surface_res;
static struct wl_resource *g_toplevel_res;
static struct wl_resource *g_kb_res;
static struct wl_resource *g_ptr_res;
static struct wl_resource *g_device_res;
static struct wl_resource *g_source_res;
static struct wl_resource *g_offer_res;
static char *g_ext_clip;
static char g_title[512];
static double g_px = 100.0, g_py = 100.0;
static int g_entered = 0;

/* Inmatningsmetod, primärval, viewporter och bråkdels-skalning */
static struct wl_resource *g_ti_res;
static int g_ti_enabled;
static struct wl_resource *g_frac_res;
static struct wl_resource *g_viewport_res;
static int g_viewport_w, g_viewport_h;
static struct wl_resource *g_prim_device_res;
static struct wl_resource *g_prim_source_res;
static struct wl_resource *g_prim_offer_res;
static char *g_ext_prim;
static char *g_drag_data;
static struct wl_resource *g_drag_offer_res;

static uint32_t
now_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint32_t)(ts.tv_sec * 1000u + ts.tv_nsec / 1000000u);
}

static uint32_t
next_serial(void)
{
    return g_serial++;
}

/* ------------------------------------------------------------------------- */
/* wl_surface / wl_region / wl_compositor                                    */
/* ------------------------------------------------------------------------- */

struct Surface {
    struct wl_resource *res;
    int configured;
    struct wl_resource *buffer;
    struct wl_resource *pending_release;
};

static void
send_initial_configure(struct Surface *s)
{
    if (s == NULL || s->configured || g_xdg_surface_res == NULL || g_toplevel_res == NULL)
        return;
    s->configured = 1;
    g_configured = 1;
    struct wl_array states;
    wl_array_init(&states);
    uint32_t *st = wl_array_add(&states, sizeof(uint32_t));
    if (st != NULL)
        *st = XDG_TOPLEVEL_STATE_ACTIVATED;
    xdg_toplevel_send_configure(g_toplevel_res, g_width, g_height, &states);
    wl_array_release(&states);
    xdg_surface_send_configure(g_xdg_surface_res, next_serial());
    if (g_kb_res != NULL) {
        struct wl_array keys;
        wl_array_init(&keys);
        wl_keyboard_send_enter(g_kb_res, next_serial(), s->res, &keys);
        wl_array_release(&keys);
    }
    if (g_ptr_res != NULL) {
        wl_pointer_send_enter(g_ptr_res, next_serial(), s->res, wl_fixed_from_double(g_px),
                              wl_fixed_from_double(g_py));
        g_entered = 1;
    }
    fflush(stdout);
}

static void
surface_destroy_cb(struct wl_resource *res)
{
    struct Surface *s = wl_resource_get_user_data(res);
    if (g_surface_res == res) {
        g_surface_res = NULL;
        g_entered = 0;
    }
    if (s != NULL && s->pending_release != NULL)
        wl_buffer_send_release(s->pending_release);
    free(s);
}

static void
surf_destroy(struct wl_client *client, struct wl_resource *res)
{
    (void)client;
    wl_resource_destroy(res);
}

static void
surf_attach(struct wl_client *client, struct wl_resource *res, struct wl_resource *buffer,
            int32_t x, int32_t y)
{
    (void)client;
    (void)x;
    (void)y;
    struct Surface *s = wl_resource_get_user_data(res);
    if (s != NULL)
        s->buffer = buffer;
}

static void
surf_rect_noop(struct wl_client *client, struct wl_resource *res, int32_t x, int32_t y,
               int32_t w, int32_t h)
{
    (void)client;
    (void)res;
    (void)x;
    (void)y;
    (void)w;
    (void)h;
}

static void
surf_frame(struct wl_client *client, struct wl_resource *res, uint32_t callback)
{
    (void)res;
    struct wl_resource *cb = wl_resource_create(client, &wl_callback_interface, 1, callback);
    if (cb != NULL) {
        wl_callback_send_done(cb, g_time);
        wl_resource_destroy(cb);
    }
}

static void
surf_region_noop(struct wl_client *client, struct wl_resource *res, struct wl_resource *region)
{
    (void)client;
    (void)res;
    (void)region;
}

static void
surf_commit(struct wl_client *client, struct wl_resource *res)
{
    (void)client;
    struct Surface *s = wl_resource_get_user_data(res);
    if (s != NULL && !s->configured)
        send_initial_configure(s);
    if (s != NULL) {
        if (s->pending_release != NULL) {
            wl_buffer_send_release(s->pending_release);
            s->pending_release = NULL;
        }
        if (s->buffer != NULL) {
            s->pending_release = s->buffer;
            s->buffer = NULL;
        }
        flush_clients();
    }
}

static void
surf_int_noop(struct wl_client *client, struct wl_resource *res, int32_t v)
{
    (void)client;
    (void)res;
    (void)v;
}

static void
surf_offset(struct wl_client *client, struct wl_resource *res, int32_t x, int32_t y)
{
    (void)client;
    (void)res;
    (void)x;
    (void)y;
}

static void
surf_damage(struct wl_client *client, struct wl_resource *res, int32_t x, int32_t y, int32_t w,
            int32_t h)
{
    (void)client;
    (void)res;
    g_dmg_x = x;
    g_dmg_y = y;
    g_dmg_w = w;
    g_dmg_h = h;
}

static const struct wl_surface_interface surface_impl = {
    .destroy = surf_destroy,
    .attach = surf_attach,
    .damage = surf_damage,
    .frame = surf_frame,
    .set_opaque_region = surf_region_noop,
    .set_input_region = surf_region_noop,
    .commit = surf_commit,
    .set_buffer_transform = surf_int_noop,
    .set_buffer_scale = surf_int_noop,
    .damage_buffer = surf_rect_noop,
    .offset = surf_offset,
};

static void
region_destroy(struct wl_client *client, struct wl_resource *res)
{
    (void)client;
    wl_resource_destroy(res);
}

static void
region_rect(struct wl_client *client, struct wl_resource *res, int32_t x, int32_t y, int32_t w,
            int32_t h)
{
    (void)client;
    (void)res;
    (void)x;
    (void)y;
    (void)w;
    (void)h;
}

static const struct wl_region_interface region_impl = {
    .destroy = region_destroy,
    .add = region_rect,
    .subtract = region_rect,
};

static void
comp_create_surface(struct wl_client *client, struct wl_resource *res, uint32_t id)
{
    int ver = wl_resource_get_version(res);
    if (ver > 4)
        ver = 4;
    struct wl_resource *sr = wl_resource_create(client, &wl_surface_interface, ver, id);
    if (sr == NULL) {
        wl_client_post_no_memory(client);
        return;
    }
    struct Surface *s = calloc(1, sizeof(*s));
    if (s == NULL) {
        wl_resource_destroy(sr);
        wl_client_post_no_memory(client);
        return;
    }
    s->res = sr;
    wl_resource_set_implementation(sr, &surface_impl, s, surface_destroy_cb);
    g_surface_res = sr;
}

static void
comp_create_region(struct wl_client *client, struct wl_resource *res, uint32_t id)
{
    int ver = wl_resource_get_version(res);
    struct wl_resource *rr = wl_resource_create(client, &wl_region_interface, ver, id);
    if (rr == NULL) {
        wl_client_post_no_memory(client);
        return;
    }
    wl_resource_set_implementation(rr, &region_impl, NULL, NULL);
}

static const struct wl_compositor_interface compositor_impl = {
    .create_surface = comp_create_surface,
    .create_region = comp_create_region,
};

static void
bind_compositor(struct wl_client *client, void *data, uint32_t version, uint32_t id)
{
    (void)data;
    struct wl_resource *res = wl_resource_create(client, &wl_compositor_interface,
                                                 version < 4 ? version : 4, id);
    if (res != NULL)
        wl_resource_set_implementation(res, &compositor_impl, NULL, NULL);
}

/* ------------------------------------------------------------------------- */
/* xdg-shell                                                                 */
/* ------------------------------------------------------------------------- */

struct Toplevel {
    struct wl_resource *res;
};

static const struct xdg_toplevel_interface toplevel_impl;

static void
toplevel_destroy_cb(struct wl_resource *res)
{
    struct Toplevel *t = wl_resource_get_user_data(res);
    if (g_toplevel_res == res)
        g_toplevel_res = NULL;
    free(t);
}

static void
xs_destroy_cb(struct wl_resource *res)
{
    if (g_xdg_surface_res == res)
        g_xdg_surface_res = NULL;
}

static void
xs_destroy(struct wl_client *client, struct wl_resource *res)
{
    (void)client;
    wl_resource_destroy(res);
}

static void
xs_get_toplevel(struct wl_client *client, struct wl_resource *res, uint32_t id)
{
    int ver = wl_resource_get_version(res);
    if (ver > 2)
        ver = 2;
    struct wl_resource *tr = wl_resource_create(client, &xdg_toplevel_interface, ver, id);
    if (tr == NULL) {
        wl_client_post_no_memory(client);
        return;
    }
    struct Toplevel *t = calloc(1, sizeof(*t));
    if (t == NULL) {
        wl_resource_destroy(tr);
        wl_client_post_no_memory(client);
        return;
    }
    t->res = tr;
    wl_resource_set_implementation(tr, &toplevel_impl, t, toplevel_destroy_cb);
    g_toplevel_res = tr;
}

static void
xs_get_popup(struct wl_client *client, struct wl_resource *res, uint32_t id,
             struct wl_resource *parent, struct wl_resource *positioner)
{
    (void)client;
    (void)res;
    (void)id;
    (void)parent;
    (void)positioner;
}

static void
xs_set_geometry(struct wl_client *client, struct wl_resource *res, int32_t x, int32_t y,
                int32_t w, int32_t h)
{
    (void)client;
    (void)res;
    (void)x;
    (void)y;
    (void)w;
    (void)h;
}

static void
xs_ack_configure(struct wl_client *client, struct wl_resource *res, uint32_t serial)
{
    (void)client;
    (void)res;
    (void)serial;
}

static const struct xdg_surface_interface xdg_surface_impl = {
    .destroy = xs_destroy,
    .get_toplevel = xs_get_toplevel,
    .get_popup = xs_get_popup,
    .set_window_geometry = xs_set_geometry,
    .ack_configure = xs_ack_configure,
};

static void
wm_get_xdg_surface(struct wl_client *client, struct wl_resource *res, uint32_t id,
                   struct wl_resource *surface)
{
    int ver = wl_resource_get_version(res);
    if (ver > 2)
        ver = 2;
    struct wl_resource *xsr = wl_resource_create(client, &xdg_surface_interface, ver, id);
    if (xsr == NULL) {
        wl_client_post_no_memory(client);
        return;
    }
    wl_resource_set_implementation(xsr, &xdg_surface_impl, NULL, xs_destroy_cb);
    g_xdg_surface_res = xsr;
    (void)surface;
}

static void
wm_destroy(struct wl_client *client, struct wl_resource *res)
{
    (void)client;
    wl_resource_destroy(res);
}

static void
wm_create_positioner(struct wl_client *client, struct wl_resource *res, uint32_t id)
{
    (void)client;
    (void)res;
    (void)id;
}

static const struct xdg_wm_base_interface wm_base_impl = {
    .destroy = wm_destroy,
    .create_positioner = wm_create_positioner,
    .get_xdg_surface = wm_get_xdg_surface,
};

static void
bind_wm_base(struct wl_client *client, void *data, uint32_t version, uint32_t id)
{
    (void)data;
    struct wl_resource *res = wl_resource_create(client, &xdg_wm_base_interface,
                                                 version < 2 ? version : 2, id);
    if (res != NULL)
        wl_resource_set_implementation(res, &wm_base_impl, NULL, NULL);
}

static void
toplevel_set_title(struct wl_client *client, struct wl_resource *res, const char *title)
{
    (void)client;
    (void)res;
    snprintf(g_title, sizeof(g_title), "%s", title != NULL ? title : "");
}

static void
toplevel_noop(struct wl_client *client, struct wl_resource *res)
{
    (void)client;
    (void)res;
}

static void
toplevel_set_parent(struct wl_client *client, struct wl_resource *res,
                    struct wl_resource *parent)
{
    (void)client;
    (void)res;
    (void)parent;
}

static void
toplevel_set_app_id(struct wl_client *client, struct wl_resource *res, const char *app_id)
{
    (void)client;
    (void)res;
    (void)app_id;
}

static void
toplevel_show_menu(struct wl_client *client, struct wl_resource *res,
                   struct wl_resource *seat, uint32_t serial, int32_t x, int32_t y)
{
    (void)client;
    (void)res;
    (void)seat;
    (void)serial;
    (void)x;
    (void)y;
}

static void
toplevel_move(struct wl_client *client, struct wl_resource *res, struct wl_resource *seat,
              uint32_t serial)
{
    (void)client;
    (void)res;
    (void)seat;
    (void)serial;
}

static void
toplevel_resize(struct wl_client *client, struct wl_resource *res, struct wl_resource *seat,
                uint32_t serial, uint32_t edges)
{
    (void)client;
    (void)res;
    (void)seat;
    (void)serial;
    (void)edges;
}

static void
toplevel_set_size(struct wl_client *client, struct wl_resource *res, int32_t w, int32_t h)
{
    (void)client;
    (void)res;
    (void)w;
    (void)h;
}

static void
toplevel_set_fullscreen(struct wl_client *client, struct wl_resource *res,
                        struct wl_resource *output)
{
    (void)client;
    (void)res;
    (void)output;
}

static const struct xdg_toplevel_interface toplevel_impl = {
    .destroy = toplevel_noop,
    .set_parent = toplevel_set_parent,
    .set_title = toplevel_set_title,
    .set_app_id = toplevel_set_app_id,
    .show_window_menu = toplevel_show_menu,
    .move = toplevel_move,
    .resize = toplevel_resize,
    .set_max_size = toplevel_set_size,
    .set_min_size = toplevel_set_size,
    .set_maximized = toplevel_noop,
    .unset_maximized = toplevel_noop,
    .set_fullscreen = toplevel_set_fullscreen,
    .unset_fullscreen = toplevel_noop,
    .set_minimized = toplevel_noop,
};

/* ------------------------------------------------------------------------- */
/* wl_seat, wl_keyboard, wl_pointer                                          */
/* ------------------------------------------------------------------------- */

static void
kb_release(struct wl_client *client, struct wl_resource *res)
{
    (void)client;
    wl_resource_destroy(res);
}

static void
kb_destroy_cb(struct wl_resource *res)
{
    if (g_kb_res == res)
        g_kb_res = NULL;
}

static const struct wl_keyboard_interface keyboard_impl = {
    .release = kb_release,
};

static void
ptr_release(struct wl_client *client, struct wl_resource *res)
{
    (void)client;
    wl_resource_destroy(res);
}

static void
ptr_destroy_cb(struct wl_resource *res)
{
    if (g_ptr_res == res) {
        g_ptr_res = NULL;
        g_entered = 0;
    }
}

static const struct wl_pointer_interface pointer_impl = {
    .release = ptr_release,
};

static void
send_keymap(struct wl_resource *kb)
{
    static const char map[] =
        "xkb_keymap {\n"
        "  xkb_keycodes { include \"evdev+aliases(qwerty)\" };\n"
        "  xkb_types { include \"complete\" };\n"
        "  xkb_compat { include \"complete\" };\n"
        "  xkb_symbols { include \"pc+us+inet(evdev)\" };\n"
        "};\n";
    size_t len = sizeof(map) - 1;
    int fd = memfd_create("wl-keymap", MFD_CLOEXEC);
    if (fd < 0)
        return;
    if (ftruncate(fd, (off_t)len) == 0) {
        ssize_t n = write(fd, map, len);
        (void)n;
        lseek(fd, 0, SEEK_SET);
        wl_keyboard_send_keymap(kb, WL_KEYBOARD_KEYMAP_FORMAT_XKB_V1, fd, (uint32_t)len);
    }
    close(fd);
}

static void
seat_get_pointer(struct wl_client *client, struct wl_resource *res, uint32_t id)
{
    int ver = wl_resource_get_version(res);
    if (ver > 4)
        ver = 4;
    struct wl_resource *pr = wl_resource_create(client, &wl_pointer_interface, ver, id);
    if (pr == NULL) {
        wl_client_post_no_memory(client);
        return;
    }
    wl_resource_set_implementation(pr, &pointer_impl, NULL, ptr_destroy_cb);
    g_ptr_res = pr;
}

static void
seat_get_keyboard(struct wl_client *client, struct wl_resource *res, uint32_t id)
{
    int ver = wl_resource_get_version(res);
    if (ver > 4)
        ver = 4;
    struct wl_resource *kr = wl_resource_create(client, &wl_keyboard_interface, ver, id);
    if (kr == NULL) {
        wl_client_post_no_memory(client);
        return;
    }
    wl_resource_set_implementation(kr, &keyboard_impl, NULL, kb_destroy_cb);
    g_kb_res = kr;
    send_keymap(kr);
}

static void
seat_release(struct wl_client *client, struct wl_resource *res)
{
    (void)client;
    wl_resource_destroy(res);
}

static const struct wl_seat_interface seat_impl = {
    .get_pointer = seat_get_pointer,
    .get_keyboard = seat_get_keyboard,
    .release = seat_release,
};

static void
bind_seat(struct wl_client *client, void *data, uint32_t version, uint32_t id)
{
    (void)data;
    uint32_t ver = version < 4 ? version : 4;
    struct wl_resource *res = wl_resource_create(client, &wl_seat_interface, ver, id);
    if (res == NULL) {
        wl_client_post_no_memory(client);
        return;
    }
    wl_resource_set_implementation(res, &seat_impl, NULL, NULL);
    wl_seat_send_capabilities(res, WL_SEAT_CAPABILITY_POINTER | WL_SEAT_CAPABILITY_KEYBOARD);
    if (ver >= 2)
        wl_seat_send_name(res, "test-seat");
}

/* ------------------------------------------------------------------------- */
/* wl_data_device_manager (urklipp)                                          */
/* ------------------------------------------------------------------------- */

static void
offer_destroy_cb(struct wl_resource *res)
{
    if (g_offer_res == res)
        g_offer_res = NULL;
    if (g_drag_offer_res == res)
        g_drag_offer_res = NULL;
}

static void
offer_accept(struct wl_client *client, struct wl_resource *res, uint32_t serial,
             const char *mime)
{
    (void)client;
    (void)res;
    (void)serial;
    (void)mime;
}

/* Som en riktig kompositor: en ny markering skickas även till klienten som äger
 * den, och läses det erbjudandet går frågan tillbaka till ägaren. */
static struct wl_resource *g_own_offer;
static struct wl_resource *g_own_prim_offer;

static void
own_offer_destroy_cb(struct wl_resource *res)
{
    if (g_own_offer == res)
        g_own_offer = NULL;
    if (g_own_prim_offer == res)
        g_own_prim_offer = NULL;
}

static void
offer_receive(struct wl_client *client, struct wl_resource *res, const char *mime, int32_t fd)
{
    (void)client;
    if (res == g_own_offer) {
        if (g_source_res != NULL)
            wl_data_source_send_send(g_source_res, mime, fd);
        close(fd);
        return;
    }
    const char *t = res == g_drag_offer_res ? (g_drag_data != NULL ? g_drag_data : "") :
                                              (g_ext_clip != NULL ? g_ext_clip : "");
    size_t len = strlen(t), off = 0;
    while (off < len) {
        ssize_t n = write(fd, t + off, len - off);
        if (n > 0) {
            off += (size_t)n;
            continue;
        }
        if (n < 0 && errno == EINTR)
            continue;
        break;
    }
    close(fd);
}

static void
offer_destroy(struct wl_client *client, struct wl_resource *res)
{
    (void)client;
    wl_resource_destroy(res);
}

static void
offer_finish(struct wl_client *client, struct wl_resource *res)
{
    (void)client;
    (void)res;
}

static const struct wl_data_offer_interface offer_impl = {
    .accept = offer_accept,
    .receive = offer_receive,
    .destroy = offer_destroy,
    .finish = offer_finish,
};

static void
source_destroy_cb(struct wl_resource *res)
{
    if (g_source_res == res)
        g_source_res = NULL;
}

static void
source_offer(struct wl_client *client, struct wl_resource *res, const char *mime)
{
    (void)client;
    (void)res;
    (void)mime;
}

static void
source_destroy(struct wl_client *client, struct wl_resource *res)
{
    (void)client;
    wl_resource_destroy(res);
}

static const struct wl_data_source_interface source_impl = {
    .offer = source_offer,
    .destroy = source_destroy,
};

static void
device_destroy_cb(struct wl_resource *res)
{
    if (g_device_res == res)
        g_device_res = NULL;
}

static void
device_start_drag(struct wl_client *client, struct wl_resource *res, struct wl_resource *source,
                  struct wl_resource *origin, struct wl_resource *icon, uint32_t serial)
{
    (void)client;
    (void)res;
    (void)source;
    (void)origin;
    (void)icon;
    (void)serial;
}

static void
device_set_selection(struct wl_client *client, struct wl_resource *res,
                     struct wl_resource *source, uint32_t serial)
{
    (void)client;
    (void)res;
    (void)serial;
    g_source_res = source;
    if (source == NULL || g_device_res == NULL)
        return;
    struct wl_resource *offer = wl_resource_create(client, &wl_data_offer_interface, 3, 0);
    if (offer == NULL)
        return;
    wl_resource_set_implementation(offer, &offer_impl, NULL, own_offer_destroy_cb);
    g_own_offer = offer;
    wl_data_device_send_data_offer(g_device_res, offer);
    wl_data_offer_send_offer(offer, "text/plain;charset=utf-8");
    wl_data_device_send_selection(g_device_res, offer);
}

static void
device_release(struct wl_client *client, struct wl_resource *res)
{
    (void)client;
    wl_resource_destroy(res);
}

static const struct wl_data_device_interface device_impl = {
    .start_drag = device_start_drag,
    .set_selection = device_set_selection,
    .release = device_release,
};

static void
ddm_create_source(struct wl_client *client, struct wl_resource *res, uint32_t id)
{
    (void)res;
    struct wl_resource *src = wl_resource_create(client, &wl_data_source_interface, 1, id);
    if (src == NULL) {
        wl_client_post_no_memory(client);
        return;
    }
    wl_resource_set_implementation(src, &source_impl, NULL, source_destroy_cb);
    g_source_res = src;
}

static void
ddm_get_device(struct wl_client *client, struct wl_resource *res, uint32_t id,
               struct wl_resource *seat)
{
    (void)seat;
    struct wl_resource *dev = wl_resource_create(client, &wl_data_device_interface, 1, id);
    if (dev == NULL) {
        wl_client_post_no_memory(client);
        return;
    }
    wl_resource_set_implementation(dev, &device_impl, NULL, device_destroy_cb);
    g_device_res = dev;
    (void)res;
}

static const struct wl_data_device_manager_interface ddm_impl = {
    .create_data_source = ddm_create_source,
    .get_data_device = ddm_get_device,
};

static void
bind_ddm(struct wl_client *client, void *data, uint32_t version, uint32_t id)
{
    (void)data;
    (void)version;
    struct wl_resource *res = wl_resource_create(client, &wl_data_device_manager_interface, 1,
                                                 id);
    if (res != NULL)
        wl_resource_set_implementation(res, &ddm_impl, NULL, NULL);
}

/* ------------------------------------------------------------------------- */
/* text-input-v3, primärval, viewporter och bråkdels-skalning                   */
/* ------------------------------------------------------------------------- */

static void
generic_destroy(struct wl_client *client, struct wl_resource *res)
{
    (void)client;
    wl_resource_destroy(res);
}

static void
ti_destroy_cb(struct wl_resource *res)
{
    if (g_ti_res == res) {
        g_ti_res = NULL;
        g_ti_enabled = 0;
    }
}

static void
ti_enable(struct wl_client *c, struct wl_resource *r)
{
    (void)c;
    (void)r;
    g_ti_enabled = 1;
}

static void
ti_disable(struct wl_client *c, struct wl_resource *r)
{
    (void)c;
    (void)r;
    g_ti_enabled = 0;
}

static void
ti_noop2(struct wl_client *c, struct wl_resource *r, uint32_t a)
{
    (void)c;
    (void)r;
    (void)a;
}

static void
ti_noop_hint(struct wl_client *c, struct wl_resource *r, uint32_t a, uint32_t b)
{
    (void)c;
    (void)r;
    (void)a;
    (void)b;
}

static void
ti_noop4(struct wl_client *c, struct wl_resource *r, int32_t a, int32_t b, int32_t d, int32_t e)
{
    (void)c;
    (void)r;
    (void)a;
    (void)b;
    (void)d;
    (void)e;
}

static void
ti_set_surrounding(struct wl_client *c, struct wl_resource *r, const char *text,
                     int32_t cursor, int32_t anchor)
{
    (void)c;
    (void)r;
    (void)text;
    (void)cursor;
    (void)anchor;
}

static void
ti_commit(struct wl_client *c, struct wl_resource *r)
{
    (void)c;
    (void)r;
}

static const struct zwp_text_input_v3_interface ti_impl = {
    .destroy = generic_destroy,
    .enable = ti_enable,
    .disable = ti_disable,
    .set_surrounding_text = ti_set_surrounding,
    .set_text_change_cause = ti_noop2,
    .set_content_type = ti_noop_hint,
    .set_cursor_rectangle = ti_noop4,
    .commit = ti_commit,
};

static void
ti_mgr_get(struct wl_client *client, struct wl_resource *res, uint32_t id,
            struct wl_resource *seat)
{
    (void)res;
    (void)seat;
    struct wl_resource *r = wl_resource_create(client, &zwp_text_input_v3_interface, 1, id);
    if (r == NULL) {
        wl_client_post_no_memory(client);
        return;
    }
    wl_resource_set_implementation(r, &ti_impl, NULL, ti_destroy_cb);
    g_ti_res = r;
}

static const struct zwp_text_input_manager_v3_interface ti_mgr_impl = {
    .destroy = generic_destroy,
    .get_text_input = ti_mgr_get,
};

static void
bind_ti_mgr(struct wl_client *client, void *data, uint32_t version, uint32_t id)
{
    (void)data;
    (void)version;
    struct wl_resource *res = wl_resource_create(client, &zwp_text_input_manager_v3_interface,
                                                 1, id);
    if (res != NULL)
        wl_resource_set_implementation(res, &ti_mgr_impl, NULL, NULL);
}

static void
fscale_destroy_cb(struct wl_resource *res)
{
    if (g_frac_res == res)
        g_frac_res = NULL;
}

static const struct wp_fractional_scale_v1_interface fscale_impl = {
    .destroy = generic_destroy,
};

static void
fscale_mgr_get(struct wl_client *client, struct wl_resource *res, uint32_t id,
               struct wl_resource *surface)
{
    (void)res;
    (void)surface;
    struct wl_resource *r = wl_resource_create(client, &wp_fractional_scale_v1_interface, 1, id);
    if (r == NULL) {
        wl_client_post_no_memory(client);
        return;
    }
    wl_resource_set_implementation(r, &fscale_impl, NULL, fscale_destroy_cb);
    g_frac_res = r;
}

static const struct wp_fractional_scale_manager_v1_interface fscale_mgr_impl = {
    .destroy = generic_destroy,
    .get_fractional_scale = fscale_mgr_get,
};

static void
bind_frac_mgr(struct wl_client *client, void *data, uint32_t version, uint32_t id)
{
    (void)data;
    (void)version;
    struct wl_resource *res = wl_resource_create(client,
                                                 &wp_fractional_scale_manager_v1_interface, 1, id);
    if (res != NULL)
        wl_resource_set_implementation(res, &fscale_mgr_impl, NULL, NULL);
}

static void
vp_destroy_cb(struct wl_resource *res)
{
    if (g_viewport_res == res)
        g_viewport_res = NULL;
}

static void
vp_set_destination(struct wl_client *c, struct wl_resource *r, int32_t w, int32_t h)
{
    (void)c;
    (void)r;
    g_viewport_w = w;
    g_viewport_h = h;
}

static void
vp_set_source(struct wl_client *c, struct wl_resource *r, wl_fixed_t x, wl_fixed_t y,
              wl_fixed_t w, wl_fixed_t h)
{
    (void)c;
    (void)r;
    (void)x;
    (void)y;
    (void)w;
    (void)h;
}

static const struct wp_viewport_interface vp_impl = {
    .destroy = generic_destroy,
    .set_source = vp_set_source,
    .set_destination = vp_set_destination,
};

static void
vp_get_viewport(struct wl_client *client, struct wl_resource *res, uint32_t id,
                struct wl_resource *surface)
{
    (void)res;
    (void)surface;
    struct wl_resource *r = wl_resource_create(client, &wp_viewport_interface, 1, id);
    if (r == NULL) {
        wl_client_post_no_memory(client);
        return;
    }
    wl_resource_set_implementation(r, &vp_impl, NULL, vp_destroy_cb);
    g_viewport_res = r;
}

static const struct wp_viewporter_interface viewporter_impl = {
    .destroy = generic_destroy,
    .get_viewport = vp_get_viewport,
};

static void
bind_viewporter(struct wl_client *client, void *data, uint32_t version, uint32_t id)
{
    (void)data;
    (void)version;
    struct wl_resource *res = wl_resource_create(client, &wp_viewporter_interface, 1, id);
    if (res != NULL)
        wl_resource_set_implementation(res, &viewporter_impl, NULL, NULL);
}

static void
ps_offer_destroy_cb(struct wl_resource *res)
{
    if (g_prim_offer_res == res)
        g_prim_offer_res = NULL;
}

static void
ps_offer_receive(struct wl_client *c, struct wl_resource *r, const char *mime, int32_t fd)
{
    (void)c;
    if (r == g_own_prim_offer) {
        if (g_prim_source_res != NULL)
            zwp_primary_selection_source_v1_send_send(g_prim_source_res, mime, fd);
        close(fd);
        return;
    }
    const char *t = g_ext_prim != NULL ? g_ext_prim : "";
    size_t len = strlen(t), off = 0;
    while (off < len) {
        ssize_t n = write(fd, t + off, len - off);
        if (n > 0) {
            off += (size_t)n;
            continue;
        }
        if (n < 0 && errno == EINTR)
            continue;
        break;
    }
    close(fd);
}

static const struct zwp_primary_selection_offer_v1_interface ps_offer_impl = {
    .receive = ps_offer_receive,
    .destroy = generic_destroy,
};

static const struct zwp_primary_selection_device_v1_interface ps_device_impl;
static void ps_mgr_create_source(struct wl_client *client, struct wl_resource *res, uint32_t id);

static void
ps_source_destroy_cb(struct wl_resource *res)
{
    if (g_prim_source_res == res)
        g_prim_source_res = NULL;
}

static void
ps_device_set_selection(struct wl_client *c, struct wl_resource *r, struct wl_resource *source,
                        uint32_t serial)
{
    (void)r;
    (void)serial;
    g_prim_source_res = source;
    if (source == NULL || g_prim_device_res == NULL)
        return;
    struct wl_resource *offer =
        wl_resource_create(c, &zwp_primary_selection_offer_v1_interface, 1, 0);
    if (offer == NULL)
        return;
    wl_resource_set_implementation(offer, &ps_offer_impl, NULL, own_offer_destroy_cb);
    g_own_prim_offer = offer;
    zwp_primary_selection_device_v1_send_data_offer(g_prim_device_res, offer);
    zwp_primary_selection_offer_v1_send_offer(offer, "text/plain;charset=utf-8");
    zwp_primary_selection_device_v1_send_selection(g_prim_device_res, offer);
}

static const struct zwp_primary_selection_device_v1_interface ps_device_impl = {
    .set_selection = ps_device_set_selection,
    .destroy = generic_destroy,
};

static void
ps_mgr_get_device(struct wl_client *client, struct wl_resource *res, uint32_t id,
                  struct wl_resource *seat)
{
    (void)res;
    (void)seat;
    struct wl_resource *r = wl_resource_create(client, &zwp_primary_selection_device_v1_interface,
                                                1, id);
    if (r == NULL) {
        wl_client_post_no_memory(client);
        return;
    }
    wl_resource_set_implementation(r, &ps_device_impl, NULL, NULL);
    g_prim_device_res = r;
}

static const struct zwp_primary_selection_device_manager_v1_interface ps_mgr_impl = {
    .destroy = generic_destroy,
    .create_source = ps_mgr_create_source,
    .get_device = ps_mgr_get_device,
};

static void
ps_source_destroy(struct wl_client *client, struct wl_resource *res)
{
    (void)client;
    wl_resource_destroy(res);
}

static void
ps_source_offer(struct wl_client *client, struct wl_resource *res, const char *mime)
{
    (void)client;
    (void)res;
    (void)mime;
}

static const struct zwp_primary_selection_source_v1_interface ps_source_impl = {
    .offer = ps_source_offer,
    .destroy = ps_source_destroy,
};

static void
ps_mgr_create_source(struct wl_client *client, struct wl_resource *res, uint32_t id)
{
    (void)res;
    struct wl_resource *r = wl_resource_create(client, &zwp_primary_selection_source_v1_interface,
                                                1, id);
    if (r == NULL) {
        wl_client_post_no_memory(client);
        return;
    }
    wl_resource_set_implementation(r, &ps_source_impl, NULL, ps_source_destroy_cb);
    g_prim_source_res = r;
}

static void
bind_prim_mgr(struct wl_client *client, void *data, uint32_t version, uint32_t id)
{
    (void)data;
    (void)version;
    struct wl_resource *res = wl_resource_create(
        client, &zwp_primary_selection_device_manager_v1_interface, 1, id);
    if (res != NULL)
        wl_resource_set_implementation(res, &ps_mgr_impl, NULL, NULL);
}

/* Kommandon för nya protokoll */
static void
do_imesend(const char *text)
{
    if (g_ti_res == NULL || !g_ti_enabled) {
        printf("im:inactive\n");
        fflush(stdout);
        return;
    }
    zwp_text_input_v3_send_commit_string(g_ti_res, text);
    zwp_text_input_v3_send_done(g_ti_res, next_serial());
    flush_clients();
    printf("im:sent\n");
    fflush(stdout);
}

static void
do_scale(int pct)
{
    if (pct < 100)
        pct = 100;
    if (pct > 400)
        pct = 400;
    if (g_frac_res == NULL) {
        printf("scale:none\n");
        fflush(stdout);
        return;
    }
    wp_fractional_scale_v1_send_preferred_scale(g_frac_res, (uint32_t)(pct * 120 / 100));
    flush_clients();
    printf("scale:sent\n");
    fflush(stdout);
}

static void
do_pclip(const char *text)
{
    free(g_ext_prim);
    size_t tl = text != NULL ? strlen(text) : 0;
    g_ext_prim = malloc(tl + 1);
    if (g_ext_prim == NULL)
        return;
    size_t o = 0;
    for (size_t i = 0; i < tl; i++) {
        if (text[i] == '\\' && i + 1 < tl && text[i + 1] == 'n') {
            g_ext_prim[o++] = '\n';
            i++;
        } else {
            g_ext_prim[o++] = text[i];
        }
    }
    g_ext_prim[o] = '\0';
    if (g_prim_device_res == NULL) {
        printf("pclip-ready\n");
        fflush(stdout);
        return;
    }
    if (g_prim_offer_res != NULL) {
        wl_resource_destroy(g_prim_offer_res);
        g_prim_offer_res = NULL;
    }
    if (g_prim_source_res != NULL)
        zwp_primary_selection_source_v1_send_cancelled(g_prim_source_res);
    struct wl_client *client = wl_resource_get_client(g_prim_device_res);
    struct wl_resource *offer = wl_resource_create(client,
                                                   &zwp_primary_selection_offer_v1_interface,
                                                   1, 0);
    if (offer == NULL) {
        printf("pclip-error\n");
        fflush(stdout);
        return;
    }
    wl_resource_set_implementation(offer, &ps_offer_impl, NULL, ps_offer_destroy_cb);
    g_prim_offer_res = offer;
    zwp_primary_selection_device_v1_send_data_offer(g_prim_device_res, offer);
    zwp_primary_selection_offer_v1_send_offer(offer, "text/plain;charset=utf-8");
    zwp_primary_selection_device_v1_send_selection(g_prim_device_res, offer);
    flush_clients();
    printf("pclip-ready\n");
    fflush(stdout);
}

static void
do_getprim(void)
{
    if (g_prim_source_res == NULL) {
        printf("prim:none\n");
        fflush(stdout);
        return;
    }
    int p[2];
    if (pipe(p) != 0) {
        printf("prim:error\n");
        fflush(stdout);
        return;
    }
    /* Källans send skickar på fd; läs från röret efter sändning. */
    zwp_primary_selection_source_v1_send_send(g_prim_source_res,
                                              "text/plain;charset=utf-8", p[1]);
    flush_clients();
    close(p[1]);
    char buf[4096];
    size_t len = 0;
    uint32_t deadline = now_ms() + 1500;
    for (;;) {
        uint32_t now = now_ms();
        if (now >= deadline)
            break;
        struct pollfd pf = {p[0], POLLIN, 0};
        int pr = poll(&pf, 1, (int)(deadline - now));
        if (pr <= 0)
            break;
        ssize_t n = read(p[0], buf + len, sizeof(buf) - len);
        if (n > 0) {
            len += (size_t)n;
            if (len >= sizeof(buf) - 1)
                break;
            continue;
        }
        if (n < 0 && errno == EINTR)
            continue;
        break;
    }
    close(p[0]);
    buf[len] = '\0';
    printf("prim:");
    for (size_t i = 0; i < len; i++) {
        if (buf[i] == '\n')
            printf("\\n");
        else
            putchar(buf[i]);
    }
    printf("\n");
    fflush(stdout);
}

static void
do_drop(const char *text)
{
    free(g_drag_data);
    g_drag_data = strdup(text != NULL ? text : "");
    if (g_drag_data == NULL)
        return;
    for (char *p = g_drag_data; *p != '\0'; p++) {
        if (p[0] == '\\' && p[1] == 'n') {
            p[0] = '\n';
            memmove(p + 1, p + 2, strlen(p + 2) + 1);
        }
    }
    if (g_device_res == NULL || g_surface_res == NULL) {
        printf("drop:error\n");
        fflush(stdout);
        return;
    }
    if (g_drag_offer_res != NULL) {
        wl_resource_destroy(g_drag_offer_res);
        g_drag_offer_res = NULL;
    }
    struct wl_client *client = wl_resource_get_client(g_device_res);
    struct wl_resource *offer = wl_resource_create(client, &wl_data_offer_interface, 3, 0);
    if (offer == NULL) {
        printf("drop:error\n");
        fflush(stdout);
        return;
    }
    wl_resource_set_implementation(offer, &offer_impl, NULL, offer_destroy_cb);
    g_drag_offer_res = offer;
    wl_data_device_send_data_offer(g_device_res, offer);
    wl_data_offer_send_offer(offer, "text/uri-list");
    wl_data_offer_send_offer(offer, "text/plain;charset=utf-8");
    wl_data_device_send_enter(g_device_res, next_serial(), g_surface_res,
                              wl_fixed_from_double(g_px), wl_fixed_from_double(g_py), offer);
    wl_data_device_send_drop(g_device_res);
    flush_clients();
    printf("drop:sent\n");
    fflush(stdout);
}

static void
do_info(void)
{
    printf("info:%dx%d ti=%d\n", g_viewport_w, g_viewport_h, g_ti_enabled);
    fflush(stdout);
}

/* ------------------------------------------------------------------------- */
/* Kommandon                                                                 */
/* ------------------------------------------------------------------------- */

static void
send_mods(uint32_t mods)
{
    if (g_kb_res == NULL)
        return;
    g_mods = mods;
    wl_keyboard_send_modifiers(g_kb_res, next_serial(), mods, 0, 0, 0);
}

static void
send_key(uint32_t code, int pressed)
{
    if (g_kb_res == NULL)
        return;
    g_time = now_ms();
    wl_keyboard_send_key(g_kb_res, next_serial(), g_time, code,
                         pressed ? WL_KEYBOARD_KEY_STATE_PRESSED : WL_KEYBOARD_KEY_STATE_RELEASED);
}

static void
send_pointer_move(double x, double y)
{
    g_px = x;
    g_py = y;
    if (g_ptr_res == NULL || g_surface_res == NULL)
        return;
    if (!g_entered) {
        wl_pointer_send_enter(g_ptr_res, next_serial(), g_surface_res, wl_fixed_from_double(x),
                              wl_fixed_from_double(y));
        g_entered = 1;
    }
    wl_pointer_send_motion(g_ptr_res, now_ms(), wl_fixed_from_double(x), wl_fixed_from_double(y));
}

static uint32_t
evdev_button(int logical)
{
    if (logical == 1)
        return BTN_LEFT;
    if (logical == 2)
        return BTN_MIDDLE;
    return BTN_RIGHT;
}

static int
us_key(unsigned char c, uint32_t *code, int *shift)
{
    static const char lower[] = "qwertyuiopasdfghjklzxcvbnm";
    static const uint32_t lower_code[] = {16, 17, 18, 19, 20, 21, 22, 23, 24, 25, 30, 31, 32,
                                          33, 34, 35, 36, 37, 38, 44, 45, 46, 47, 48, 49, 50};
    static const char upper[] = "QWERTYUIOPASDFGHJKLZXCVBNM";
    static const char digits[] = "1234567890";
    static const uint32_t digit_code[] = {2, 3, 4, 5, 6, 7, 8, 9, 10, 11};
    static const char syms[] = " .,-/'=[]\\`";
    static const uint32_t sym_code[] = {57, 52, 51, 12, 53, 39, 13, 26, 27, 43, 41};
    static const char shifted[] = "!@#$%^&*()_+{}|:\"<>?~";
    static const uint32_t shifted_code[] = {2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 26,
                                            27, 43, 39, 40, 51, 52, 53, 41};
    *shift = 0;
    if (c == '\n') {
        *code = 28;
        return 0;
    }
    if (c == '\t') {
        *code = 15;
        return 0;
    }
    const char *p = strchr(lower, (int)c);
    if (p != NULL) {
        *code = lower_code[p - lower];
        return 0;
    }
    p = strchr(upper, (int)c);
    if (p != NULL) {
        *code = lower_code[p - upper];
        *shift = 1;
        return 0;
    }
    p = strchr(digits, (int)c);
    if (p != NULL) {
        *code = digit_code[p - digits];
        return 0;
    }
    p = strchr(syms, (int)c);
    if (p != NULL) {
        *code = sym_code[p - syms];
        return 0;
    }
    p = strchr(shifted, (int)c);
    if (p != NULL) {
        *code = shifted_code[p - shifted];
        *shift = 1;
        return 0;
    }
    return -1;
}

static void
type_text(const char *text)
{
    for (const unsigned char *p = (const unsigned char *)text; *p != '\0'; p++) {
        uint32_t code = 0;
        int shift = 0;
        if (us_key(*p, &code, &shift) != 0)
            continue;
        send_mods(shift ? 1u : 0u);
        send_key(code, 1);
        send_key(code, 0);
    }
    send_mods(0);
}

static void
flush_clients(void)
{
    if (g_dpy != NULL)
        wl_display_flush_clients(g_dpy);
}

static void
do_getclip(void)
{
    if (g_source_res == NULL) {
        printf("clip:none\n");
        fflush(stdout);
        return;
    }
    int p[2];
    if (pipe(p) != 0) {
        printf("clip:error\n");
        fflush(stdout);
        return;
    }
    wl_data_source_send_send(g_source_res, "text/plain;charset=utf-8", p[1]);
    flush_clients();
    close(p[1]);
    char buf[4096];
    size_t len = 0;
    uint32_t deadline = now_ms() + 1500;
    for (;;) {
        uint32_t now = now_ms();
        if (now >= deadline)
            break;
        struct pollfd pf = {p[0], POLLIN, 0};
        int pr = poll(&pf, 1, (int)(deadline - now));
        if (pr <= 0)
            break;
        ssize_t n = read(p[0], buf + len, sizeof(buf) - len);
        if (n > 0) {
            len += (size_t)n;
            if (len >= sizeof(buf) - 1)
                break;
            continue;
        }
        if (n < 0 && errno == EINTR)
            continue;
        break;
    }
    close(p[0]);
    buf[len] = '\0';
    printf("clip:");
    for (size_t i = 0; i < len; i++) {
        if (buf[i] == '\n')
            printf("\\n");
        else
            putchar(buf[i]);
    }
    printf("\n");
    fflush(stdout);
}

static void
do_clip(const char *text)
{
    free(g_ext_clip);
    size_t tl = text != NULL ? strlen(text) : 0;
    g_ext_clip = malloc(tl + 1);
    size_t o = 0;
    for (size_t i = 0; i < tl; i++) {
        if (text[i] == '\\' && i + 1 < tl && text[i + 1] == 'n') {
            g_ext_clip[o++] = '\n';
            i++;
        } else {
            g_ext_clip[o++] = text[i];
        }
    }
    g_ext_clip[o] = '\0';
    if (g_device_res == NULL) {
        printf("clip-ready\n");
        fflush(stdout);
        return;
    }
    if (g_offer_res != NULL) {
        wl_resource_destroy(g_offer_res);
        g_offer_res = NULL;
    }
    if (g_source_res != NULL)
        wl_data_source_send_cancelled(g_source_res);
    struct wl_client *client = wl_resource_get_client(g_device_res);
    struct wl_resource *offer = wl_resource_create(client, &wl_data_offer_interface, 3, 0);
    if (offer == NULL) {
        printf("clip-error\n");
        fflush(stdout);
        return;
    }
    wl_resource_set_implementation(offer, &offer_impl, NULL, offer_destroy_cb);
    g_offer_res = offer;
    wl_data_device_send_data_offer(g_device_res, offer);
    wl_data_offer_send_offer(offer, "text/plain;charset=utf-8");
    wl_data_offer_send_offer(offer, "UTF8_STRING");
    wl_data_device_send_selection(g_device_res, offer);
    flush_clients();
    printf("clip-ready\n");
    fflush(stdout);
}

static void
handle_line(char *line)
{
    while (*line == ' ' || *line == '\t')
        line++;
    size_t l = strlen(line);
    while (l > 0 && (line[l - 1] == '\n' || line[l - 1] == '\r' || line[l - 1] == ' '))
        line[--l] = '\0';
    if (line[0] == '\0' || line[0] == '#')
        return;
    if (strcmp(line, "quit") == 0) {
        wl_display_terminate(g_dpy);
        return;
    }
    if (strcmp(line, "title") == 0) {
        printf("title:%s\n", g_title);
        fflush(stdout);
        return;
    }
    if (strcmp(line, "close") == 0) {
        if (g_toplevel_res != NULL) {
            xdg_toplevel_send_close(g_toplevel_res);
            flush_clients();
            printf("close:sent\n");
        } else {
            printf("close:none\n");
        }
        fflush(stdout);
        return;
    }
    if (strcmp(line, "getclip") == 0) {
        do_getclip();
        return;
    }
    if (strncmp(line, "clip ", 5) == 0) {
        do_clip(line + 5);
        return;
    }
    if (strncmp(line, "type ", 5) == 0) {
        type_text(line + 5);
        flush_clients();
        return;
    }
    if (strncmp(line, "key ", 4) == 0) {
        unsigned code = 0;
        int down = 0;
        unsigned mods = 0;
        if (sscanf(line + 4, "%u %d %u", &code, &down, &mods) == 3) {
            send_mods(mods);
            send_key(code, down);
            flush_clients();
        }
        return;
    }
    if (strncmp(line, "combo ", 6) == 0) {
        unsigned mods = 0, code = 0;
        if (sscanf(line + 6, "%u %u", &mods, &code) == 2) {
            send_mods(mods);
            send_key(code, 1);
            flush_clients();
            send_key(code, 0);
            flush_clients();
            send_mods(0);
            flush_clients();
        }
        return;
    }
    if (strncmp(line, "move ", 5) == 0) {
        double x = 0, y = 0;
        if (sscanf(line + 5, "%lf %lf", &x, &y) == 2) {
            send_pointer_move(x, y);
            flush_clients();
        }
        return;
    }
    if (strncmp(line, "press ", 6) == 0) {
        int b = 1;
        double x = 0, y = 0;
        if (sscanf(line + 6, "%d %lf %lf", &b, &x, &y) == 3) {
            send_pointer_move(x, y);
            g_time = now_ms();
            wl_pointer_send_button(g_ptr_res, next_serial(), g_time, evdev_button(b),
                                   WL_POINTER_BUTTON_STATE_PRESSED);
            flush_clients();
        }
        return;
    }
    if (strncmp(line, "release ", 8) == 0) {
        int b = 1;
        double x = 0, y = 0;
        if (sscanf(line + 8, "%d %lf %lf", &b, &x, &y) == 3) {
            send_pointer_move(x, y);
            g_time = now_ms();
            wl_pointer_send_button(g_ptr_res, next_serial(), g_time, evdev_button(b),
                                   WL_POINTER_BUTTON_STATE_RELEASED);
            flush_clients();
        }
        return;
    }
    if (strncmp(line, "click ", 6) == 0) {
        int b = 1;
        double x = 0, y = 0;
        if (sscanf(line + 6, "%d %lf %lf", &b, &x, &y) == 3) {
            send_pointer_move(x, y);
            g_time = now_ms();
            wl_pointer_send_button(g_ptr_res, next_serial(), g_time, evdev_button(b),
                                   WL_POINTER_BUTTON_STATE_PRESSED);
            g_time += 10;
            wl_pointer_send_button(g_ptr_res, next_serial(), g_time, evdev_button(b),
                                   WL_POINTER_BUTTON_STATE_RELEASED);
            flush_clients();
        }
        return;
    }
    if (strncmp(line, "scroll ", 7) == 0) {
        double steps = 0;
        if (sscanf(line + 7, "%lf", &steps) == 1 && g_ptr_res != NULL) {
            wl_pointer_send_axis(g_ptr_res, now_ms(), WL_POINTER_AXIS_VERTICAL_SCROLL,
                                 wl_fixed_from_double(steps * 10.0));
            flush_clients();
        }
        return;
    }
    if (strncmp(line, "resize ", 7) == 0) {
        int w = 0, h = 0;
        if (sscanf(line + 7, "%d %d", &w, &h) == 2 && w > 0 && h > 0) {
            g_width = w;
            g_height = h;
            if (g_toplevel_res != NULL && g_xdg_surface_res != NULL) {
                struct wl_array states;
                wl_array_init(&states);
                xdg_toplevel_send_configure(g_toplevel_res, w, h, &states);
                wl_array_release(&states);
                xdg_surface_send_configure(g_xdg_surface_res, next_serial());
                flush_clients();
            }
        }
        return;
    }
    if (strncmp(line, "imesend ", 8) == 0) {
        do_imesend(line + 8);
        return;
    }
    if (strncmp(line, "scale ", 6) == 0) {
        int pct = 0;
        if (sscanf(line + 6, "%d", &pct) == 1)
            do_scale(pct);
        return;
    }
    if (strncmp(line, "pclip ", 6) == 0) {
        do_pclip(line + 6);
        return;
    }
    if (strcmp(line, "getprim") == 0) {
        do_getprim();
        return;
    }
    if (strncmp(line, "drop ", 5) == 0) {
        do_drop(line + 5);
        return;
    }
    if (strcmp(line, "info") == 0) {
        do_info();
        return;
    }
    if (strcmp(line, "dmg") == 0) {
        printf("dmg:%d,%d,%d,%d\n", g_dmg_x, g_dmg_y, g_dmg_w, g_dmg_h);
        fflush(stdout);
        return;
    }
    printf("unknown:%s\n", line);
    fflush(stdout);
}

struct CmdCtx {
    char buf[16384];
    size_t len;
    struct wl_event_source *src;
};

static int
stdin_cb(int fd, uint32_t mask, void *data)
{
    (void)mask;
    struct CmdCtx *ctx = data;
    if (ctx->len >= sizeof(ctx->buf) - 1) {
        ctx->len = 0;
        return 0;
    }
    ssize_t n = read(fd, ctx->buf + ctx->len, sizeof(ctx->buf) - 1 - ctx->len);
    if (n <= 0) {
        if (n == 0 && ctx->src != NULL) {
            wl_event_source_remove(ctx->src);
            ctx->src = NULL;
        }
        return 0;
    }
    ctx->len += (size_t)n;
    ctx->buf[ctx->len] = '\0';
    char *start = ctx->buf;
    for (;;) {
        char *nl = strchr(start, '\n');
        if (nl == NULL)
            break;
        *nl = '\0';
        handle_line(start);
        start = nl + 1;
    }
    size_t rem = (size_t)(ctx->buf + ctx->len - start);
    if (rem > 0)
        memmove(ctx->buf, start, rem);
    ctx->len = rem;
    return 0;
}

int
main(int argc, char **argv)
{
    setvbuf(stdout, NULL, _IOLBF, 0);
    const char *name = argc > 1 ? argv[1] : "wltest";
    g_dpy = wl_display_create();
    if (g_dpy == NULL) {
        fprintf(stderr, "wl_display_create failed\n");
        return 1;
    }
    if (wl_display_add_socket(g_dpy, name) != 0) {
        fprintf(stderr, "wl_display_add_socket(%s) failed\n", name);
        wl_display_destroy(g_dpy);
        return 1;
    }
    wl_display_init_shm(g_dpy);
    wl_global_create(g_dpy, &wl_compositor_interface, 4, NULL, bind_compositor);
    wl_global_create(g_dpy, &xdg_wm_base_interface, 2, NULL, bind_wm_base);
    wl_global_create(g_dpy, &wl_seat_interface, 4, NULL, bind_seat);
    wl_global_create(g_dpy, &wl_data_device_manager_interface, 1, NULL, bind_ddm);
    wl_global_create(g_dpy, &zwp_text_input_manager_v3_interface, 1, NULL, bind_ti_mgr);
    wl_global_create(g_dpy, &wp_viewporter_interface, 1, NULL, bind_viewporter);
    wl_global_create(g_dpy, &wp_fractional_scale_manager_v1_interface, 1, NULL, bind_frac_mgr);
    wl_global_create(g_dpy, &zwp_primary_selection_device_manager_v1_interface, 1, NULL,
                     bind_prim_mgr);

    struct CmdCtx ctx;
    memset(&ctx, 0, sizeof(ctx));
    struct wl_event_loop *loop = wl_display_get_event_loop(g_dpy);
    ctx.src = wl_event_loop_add_fd(loop, STDIN_FILENO, WL_EVENT_READABLE, stdin_cb, &ctx);
    printf("READY %s\n", name);
    fflush(stdout);
    wl_display_run(g_dpy);
    wl_display_destroy(g_dpy);
    free(g_ext_clip);
    free(g_ext_prim);
    free(g_drag_data);
    return 0;
}
