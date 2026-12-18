// SPDX-FileCopyrightText: CharOfString <root@charofstring.cc>
//
// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * Client test for failed buffer uploads (wlroots 0.20.3, 9873a891).
 *
 * Since 9873a891 a failed upload leaves the surface mapped but with no client
 * buffer. The scene must drop the previous image and release every buffer.
 * The compositor runs with the Pixman renderer, which cannot import an RGB565
 * buffer whose rows are not a multiple of four bytes.
 *
 * The second part repeats failed uploads together with a viewport source
 * that only fits the new buffer (wlroots issue 4079), a subsurface, damage on
 * top of a failed upload, and NULL attaches while mapped.
 *
 * With --no-output the compositor has no output it can enable, so no frame
 * callback ever fires. The client then only maps and unmaps windows, which
 * must not crash the window placement code.
 */

#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <wayland-client.h>

#include "viewporter-client-protocol.h"
#include "xdg-shell-client-protocol.h"

static struct wl_compositor *compositor;
static struct wl_subcompositor *subcompositor;
static struct wl_shm *shm;
static struct xdg_wm_base *shell;
static struct wp_viewporter *viewporter;
static bool configured;
static bool ignore_configure;

/** Binds the globals the test needs. */
static void global(void *data, struct wl_registry *registry, uint32_t name,
                   const char *interface, uint32_t version)
{
    if (strcmp(interface, wl_compositor_interface.name) == 0) {
        compositor = wl_registry_bind(registry, name, &wl_compositor_interface, 4);
    } else if (strcmp(interface, wl_subcompositor_interface.name) == 0) {
        subcompositor = wl_registry_bind(registry, name, &wl_subcompositor_interface, 1);
    } else if (strcmp(interface, wl_shm_interface.name) == 0) {
        shm = wl_registry_bind(registry, name, &wl_shm_interface, 1);
    } else if (strcmp(interface, xdg_wm_base_interface.name) == 0) {
        shell = wl_registry_bind(registry, name, &xdg_wm_base_interface, 1);
    } else if (strcmp(interface, wp_viewporter_interface.name) == 0) {
        viewporter = wl_registry_bind(registry, name, &wp_viewporter_interface, 1);
    }
}

/** Ignores removed globals. */
static void global_remove(void *data, struct wl_registry *registry, uint32_t name)
{
}

/**
 * Acknowledges a configure. While ignore_configure is set, configures sent
 * before our own NULL attach are dropped, because xdg-shell forgets them on
 * unmap and acknowledging them is a protocol error.
 */
static void configure(void *data, struct xdg_surface *surface, uint32_t serial)
{
    if (ignore_configure) {
        return;
    }
    xdg_surface_ack_configure(surface, serial);
    configured = true;
}

/** Answers a ping. */
static void ping(void *data, struct xdg_wm_base *wm_base, uint32_t serial)
{
    xdg_wm_base_pong(wm_base, serial);
}

/** Marks a buffer as released by the compositor. */
static void released(void *data, struct wl_buffer *buffer)
{
    bool *seen = data;
    if (seen) {
        *seen = true;
    }
}

/**
 * Creates a wl_shm buffer filled with a grey value. seen_release, if not
 * NULL, is set when the compositor releases the buffer.
 */
static struct wl_buffer *make_buffer(int width, int height, int stride, uint32_t format,
                                     bool *seen_release)
{
    static const struct wl_buffer_listener listener = { .release = released };
    FILE *file = tmpfile();
    assert(file);
    int fd = fileno(file);
    assert(ftruncate(fd, (off_t)stride * height) == 0);
    struct wl_shm_pool *pool = wl_shm_create_pool(shm, fd, stride * height);
    fclose(file);
    struct wl_buffer *buffer = wl_shm_pool_create_buffer(pool, 0, width, height, stride, format);
    wl_buffer_add_listener(buffer, &listener, seen_release);
    wl_shm_pool_destroy(pool);
    return buffer;
}

/** Marks a frame callback as done. */
static void frame_done(void *data, struct wl_callback *callback, uint32_t time)
{
    bool *done = data;
    *done = true;
    wl_callback_destroy(callback);
}

/** Attaches a buffer and damages all of it. */
static void attach(struct wl_surface *surface, struct wl_buffer *buffer)
{
    wl_surface_attach(surface, buffer, 0, 0);
    wl_surface_damage_buffer(surface, 0, 0, INT32_MAX, INT32_MAX);
}

/** Commits a buffer and waits until the compositor has drawn it. */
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

/** Commits without a buffer and waits for the configure of the next map. */
static void unmap_and_reconfigure(struct wl_display *display, struct wl_surface *surface)
{
    ignore_configure = true;
    wl_surface_attach(surface, NULL, 0, 0);
    wl_surface_commit(surface);
    assert(wl_display_roundtrip(display) >= 0);
    ignore_configure = false;

    configured = false;
    wl_surface_commit(surface);
    while (!configured) {
        assert(wl_display_dispatch(display) >= 0);
    }
}

/** Checks that a failed upload drops the previous image and releases buffers. */
static void test_single_failure(struct wl_display *display, struct wl_surface *surface)
{
    bool initial_released = false, failed_released = false, recovered_released = false;
    struct wl_buffer *initial =
        make_buffer(128, 64, 512, WL_SHM_FORMAT_XRGB8888, &initial_released);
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
    unmap_and_reconfigure(display, surface);
    assert(recovered_released);

    wl_buffer_destroy(recovered);
    wl_buffer_destroy(failed);
    wl_buffer_destroy(initial);
}

/** Repeats failed uploads with a viewport, a subsurface and NULL attaches. */
static void test_failure_stress(struct wl_display *display, struct wl_surface *surface,
                                int rounds)
{
    struct wp_viewport *viewport = wp_viewporter_get_viewport(viewporter, surface);
    struct wl_surface *child = wl_compositor_create_surface(compositor);
    struct wl_subsurface *subsurface =
        wl_subcompositor_get_subsurface(subcompositor, child, surface);
    wl_subsurface_set_position(subsurface, 20, 20);
    wl_subsurface_set_desync(subsurface);

    for (int i = 0; i < rounds; i++) {
        int width = 100 + i % 37, height = 60 + i % 13;
        struct wl_buffer *good =
            make_buffer(width, height, width * 4, WL_SHM_FORMAT_XRGB8888, NULL);
        struct wl_buffer *child_good = make_buffer(30, 30, 120, WL_SHM_FORMAT_ARGB8888, NULL);
        wait_for_frame(display, surface, good);
        attach(child, child_good);
        wl_surface_commit(child);

        /* A larger buffer that fails to import, with a viewport source that is
         * out of bounds for the previous buffer. */
        int bad_width = 201 + 2 * (i % 9);
        struct wl_buffer *bad =
            make_buffer(bad_width, 90, bad_width * 2, WL_SHM_FORMAT_RGB565, NULL);
        struct wl_buffer *child_bad = make_buffer(31, 31, 62, WL_SHM_FORMAT_RGB565, NULL);
        wp_viewport_set_source(viewport, wl_fixed_from_int(bad_width - 50),
                               wl_fixed_from_int(10), wl_fixed_from_int(40),
                               wl_fixed_from_int(40));
        wp_viewport_set_destination(viewport, 160, 120);
        attach(surface, bad);
        wl_surface_commit(surface);
        attach(child, child_bad);
        wl_surface_commit(child);
        /* The compositor must not touch these after the failed upload. */
        wl_buffer_destroy(bad);
        wl_buffer_destroy(child_bad);

        /* Damage on top of the failed upload. */
        wl_surface_damage_buffer(surface, 0, 0, 10, 10);
        wl_surface_commit(surface);
        assert(wl_display_roundtrip(display) >= 0);

        wp_viewport_set_source(viewport, wl_fixed_from_int(-1), wl_fixed_from_int(-1),
                               wl_fixed_from_int(-1), wl_fixed_from_int(-1));
        wp_viewport_set_destination(viewport, -1, -1);
        if (i % 5 == 0) {
            wl_surface_attach(child, NULL, 0, 0);
            wl_surface_commit(child);
            unmap_and_reconfigure(display, surface);
        } else {
            wait_for_frame(display, surface, good);
        }
        wl_buffer_destroy(good);
        wl_buffer_destroy(child_good);
    }

    wl_subsurface_destroy(subsurface);
    wl_surface_destroy(child);
    wp_viewport_destroy(viewport);
    assert(wl_display_roundtrip(display) >= 0);
}

/**
 * Maps and unmaps the toplevel and a child toplevel without waiting for
 * frames. The child is placed relative to its parent's output.
 */
static void test_map_without_output(struct wl_display *display, struct wl_surface *surface,
                                    struct xdg_toplevel *parent, int rounds)
{
    static const struct xdg_surface_listener child_listener = { .configure = configure };
    struct wl_buffer *buffer = make_buffer(128, 64, 512, WL_SHM_FORMAT_XRGB8888, NULL);
    struct wl_buffer *child_buffer = make_buffer(64, 32, 256, WL_SHM_FORMAT_XRGB8888, NULL);
    assert(wl_display_roundtrip(display) >= 0);

    for (int i = 0; i < rounds; i++) {
        attach(surface, buffer);
        wl_surface_commit(surface);
        assert(wl_display_roundtrip(display) >= 0);

        struct wl_surface *child = wl_compositor_create_surface(compositor);
        struct xdg_surface *child_xdg = xdg_wm_base_get_xdg_surface(shell, child);
        struct xdg_toplevel *child_toplevel = xdg_surface_get_toplevel(child_xdg);
        xdg_surface_add_listener(child_xdg, &child_listener, NULL);
        xdg_toplevel_set_parent(child_toplevel, parent);
        configured = false;
        wl_surface_commit(child);
        while (!configured) {
            assert(wl_display_dispatch(display) >= 0);
        }
        attach(child, child_buffer);
        wl_surface_commit(child);
        assert(wl_display_roundtrip(display) >= 0);

        xdg_toplevel_destroy(child_toplevel);
        xdg_surface_destroy(child_xdg);
        wl_surface_destroy(child);
        unmap_and_reconfigure(display, surface);
    }

    wl_buffer_destroy(child_buffer);
    wl_buffer_destroy(buffer);
}

int main(int argc, char **argv)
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
    assert(compositor && subcompositor && shm && shell && viewporter);
    xdg_wm_base_add_listener(shell, &shell_listener, NULL);

    struct wl_surface *surface = wl_compositor_create_surface(compositor);
    struct xdg_surface *xdg_surface = xdg_wm_base_get_xdg_surface(shell, surface);
    struct xdg_toplevel *toplevel = xdg_surface_get_toplevel(xdg_surface);
    xdg_surface_add_listener(xdg_surface, &surface_listener, NULL);
    wl_surface_commit(surface);
    while (!configured) {
        assert(wl_display_dispatch(display) >= 0);
    }

    if (argc > 1 && strcmp(argv[1], "--no-output") == 0) {
        test_map_without_output(display, surface, toplevel, 30);
    } else {
        test_single_failure(display, surface);
        test_failure_stress(display, surface, 60);
    }

    xdg_toplevel_destroy(toplevel);
    xdg_surface_destroy(xdg_surface);
    wl_surface_destroy(surface);
    wp_viewporter_destroy(viewporter);
    xdg_wm_base_destroy(shell);
    wl_shm_destroy(shm);
    wl_subcompositor_destroy(subcompositor);
    wl_compositor_destroy(compositor);
    wl_registry_destroy(registry);
    wl_display_disconnect(display);
    printf("scene-buffer-import: ok\n");
    return 0;
}
