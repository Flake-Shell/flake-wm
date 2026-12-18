// SPDX-FileCopyrightText: CharOfString <root@charofstring.cc>
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <wayland-client.h>

#include "xdg-shell-client-protocol.h"

static struct wl_compositor *compositor;
static struct wl_shm *shm;
static struct xdg_wm_base *shell;
static bool configured;

static void global(void *data, struct wl_registry *registry, uint32_t name,
                   const char *interface, uint32_t version)
{
    if (strcmp(interface, wl_compositor_interface.name) == 0) {
        compositor = wl_registry_bind(registry, name, &wl_compositor_interface, 4);
    } else if (strcmp(interface, wl_shm_interface.name) == 0) {
        shm = wl_registry_bind(registry, name, &wl_shm_interface, 1);
    } else if (strcmp(interface, xdg_wm_base_interface.name) == 0) {
        shell = wl_registry_bind(registry, name, &xdg_wm_base_interface, 1);
    }
}

static void global_remove(void *data, struct wl_registry *registry, uint32_t name)
{
}

static void configure(void *data, struct xdg_surface *surface, uint32_t serial)
{
    xdg_surface_ack_configure(surface, serial);
    configured = true;
}

static void ping(void *data, struct xdg_wm_base *wm_base, uint32_t serial)
{
    xdg_wm_base_pong(wm_base, serial);
}

static void released(void *data, struct wl_buffer *buffer)
{
    bool *seen = data;
    *seen = true;
}

static struct wl_buffer *make_buffer(int width, int height, int stride, uint32_t format,
                                      bool *seen_release)
{
    static const struct wl_buffer_listener listener = { .release = released };
    FILE *file = tmpfile();
    assert(file);
    int fd = fileno(file);
    assert(ftruncate(fd, stride * height) == 0);
    struct wl_shm_pool *pool = wl_shm_create_pool(shm, fd, stride * height);
    fclose(file);
    struct wl_buffer *buffer = wl_shm_pool_create_buffer(pool, 0, width, height, stride, format);
    wl_buffer_add_listener(buffer, &listener, seen_release);
    wl_shm_pool_destroy(pool);
    return buffer;
}

static void frame_done(void *data, struct wl_callback *callback, uint32_t time)
{
    bool *done = data;
    *done = true;
    wl_callback_destroy(callback);
}

static void attach(struct wl_surface *surface, struct wl_buffer *buffer)
{
    wl_surface_attach(surface, buffer, 0, 0);
    wl_surface_damage_buffer(surface, 0, 0, INT32_MAX, INT32_MAX);
}

static void wait_for_frame(struct wl_display *display, struct wl_surface *surface,
                           struct wl_buffer *buffer)
{
    static const struct wl_callback_listener listener = { .done = frame_done };
    bool done = false;
    wl_callback_add_listener(wl_surface_frame(surface), &listener, &done);
    attach(surface, buffer);
    wl_surface_commit(surface);
    while (!done) {
        assert(wl_display_dispatch(display) >= 0);
    }
}

int main(void)
{
    static const struct wl_registry_listener registry_listener = {
        .global = global, .global_remove = global_remove,
    };
    static const struct xdg_surface_listener surface_listener = { .configure = configure };
    static const struct xdg_wm_base_listener shell_listener = { .ping = ping };
    struct wl_display *display = wl_display_connect(NULL);
    assert(display);
    struct wl_registry *registry = wl_display_get_registry(display);
    wl_registry_add_listener(registry, &registry_listener, NULL);
    assert(wl_display_roundtrip(display) >= 0);
    assert(compositor && shm && shell);
    xdg_wm_base_add_listener(shell, &shell_listener, NULL);

    struct wl_surface *surface = wl_compositor_create_surface(compositor);
    struct xdg_surface *xdg_surface = xdg_wm_base_get_xdg_surface(shell, surface);
    struct xdg_toplevel *toplevel = xdg_surface_get_toplevel(xdg_surface);
    xdg_surface_add_listener(xdg_surface, &surface_listener, NULL);
    wl_surface_commit(surface);
    while (!configured) {
        assert(wl_display_dispatch(display) >= 0);
    }

    bool initial_released = false, failed_released = false, recovered_released = false;
    struct wl_buffer *initial = make_buffer(128, 64, 512, WL_SHM_FORMAT_XRGB8888, &initial_released);
    /* Valid wl_shm row stride for RGB565, but Pixman requires four-byte rows. */
    struct wl_buffer *failed = make_buffer(129, 64, 258, WL_SHM_FORMAT_RGB565, &failed_released);
    struct wl_buffer *recovered =
        make_buffer(129, 64, 516, WL_SHM_FORMAT_XRGB8888, &recovered_released);

    wait_for_frame(display, surface, initial);
    attach(surface, failed);
    wl_surface_commit(surface);
    assert(wl_display_roundtrip(display) >= 0);
    assert(initial_released && failed_released);

    wait_for_frame(display, surface, recovered);
    wl_surface_attach(surface, NULL, 0, 0);
    wl_surface_commit(surface);
    assert(wl_display_roundtrip(display) >= 0);
    assert(recovered_released);

    wl_buffer_destroy(recovered);
    wl_buffer_destroy(failed);
    wl_buffer_destroy(initial);
    xdg_toplevel_destroy(toplevel);
    xdg_surface_destroy(xdg_surface);
    wl_surface_destroy(surface);
    xdg_wm_base_destroy(shell);
    wl_shm_destroy(shm);
    wl_compositor_destroy(compositor);
    wl_registry_destroy(registry);
    wl_display_disconnect(display);
    return 0;
}
