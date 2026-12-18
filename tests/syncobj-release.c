// SPDX-FileCopyrightText: CharOfString <root@charofstring.cc>
//
// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * Explicit sync client test (wlroots 0.20.3, 5bf35375).
 *
 * The client commits two DMA-BUF buffers with wp_linux_drm_syncobj_v1
 * timeline points, then a NULL buffer. The release point of each replaced
 * buffer must be signalled. Before 5bf35375 a NULL commit was ignored, so
 * the release point of the last buffer was never signalled. flakewm also
 * holds buffers until GPU work on them completes, and that must not block
 * the release.
 *
 * Exits with 77 (skipped) if the compositor offers no explicit sync or no
 * DMA-BUF support.
 */

#define _POSIX_C_SOURCE 200809L
#include <assert.h>
#include <drm_fourcc.h>
#include <fcntl.h>
#include <gbm.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <wayland-client.h>
#include <xf86drm.h>

#include "linux-dmabuf-v1-client-protocol.h"
#include "linux-drm-syncobj-v1-client-protocol.h"
#include "xdg-shell-client-protocol.h"

static struct wl_compositor *compositor;
static struct xdg_wm_base *shell;
static struct zwp_linux_dmabuf_v1 *dmabuf;
static struct wp_linux_drm_syncobj_manager_v1 *syncobj_manager;
static bool configured;
static bool ignore_configure;
static int drm_fd = -1;
static struct gbm_device *gbm;

/** Binds the globals the test needs. */
static void global(void *data, struct wl_registry *registry, uint32_t name,
                   const char *interface, uint32_t version)
{
    if (strcmp(interface, wl_compositor_interface.name) == 0) {
        compositor = wl_registry_bind(registry, name, &wl_compositor_interface, 4);
    } else if (strcmp(interface, xdg_wm_base_interface.name) == 0) {
        shell = wl_registry_bind(registry, name, &xdg_wm_base_interface, 1);
    } else if (strcmp(interface, zwp_linux_dmabuf_v1_interface.name) == 0 && version >= 3) {
        dmabuf = wl_registry_bind(registry, name, &zwp_linux_dmabuf_v1_interface, 3);
    } else if (strcmp(interface, wp_linux_drm_syncobj_manager_v1_interface.name) == 0) {
        syncobj_manager =
            wl_registry_bind(registry, name, &wp_linux_drm_syncobj_manager_v1_interface, 1);
    }
}

/** Ignores removed globals. */
static void global_remove(void *data, struct wl_registry *registry, uint32_t name)
{
}

/** Acknowledges a configure, except the stale ones sent before an unmap. */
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

/** Marks a frame callback as done. */
static void frame_done(void *data, struct wl_callback *callback, uint32_t time)
{
    *(bool *)data = true;
    wl_callback_destroy(callback);
}

/** Creates a linear XRGB8888 DMA-BUF buffer through GBM. */
static struct wl_buffer *make_dmabuf(int width, int height)
{
    struct gbm_bo *bo = gbm_bo_create(gbm, width, height, GBM_FORMAT_XRGB8888,
                                      GBM_BO_USE_LINEAR | GBM_BO_USE_RENDERING);
    assert(bo);
    int fd = gbm_bo_get_fd(bo);
    assert(fd >= 0);
    uint64_t modifier = gbm_bo_get_modifier(bo);
    struct zwp_linux_buffer_params_v1 *params = zwp_linux_dmabuf_v1_create_params(dmabuf);
    zwp_linux_buffer_params_v1_add(params, fd, 0, gbm_bo_get_offset(bo, 0),
                                   gbm_bo_get_stride(bo), modifier >> 32,
                                   modifier & 0xffffffff);
    struct wl_buffer *buffer =
        zwp_linux_buffer_params_v1_create_immed(params, width, height, DRM_FORMAT_XRGB8888, 0);
    zwp_linux_buffer_params_v1_destroy(params);
    close(fd);
    /* The DMA-BUF keeps the memory alive after the GBM object is gone. */
    gbm_bo_destroy(bo);
    return buffer;
}

/** Returns true if the timeline point is signalled within timeout_ms. */
static bool point_signalled(uint32_t handle, uint64_t point, int timeout_ms)
{
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    int64_t deadline = (int64_t)now.tv_sec * 1000000000LL + now.tv_nsec +
                       (int64_t)timeout_ms * 1000000LL;
    return drmSyncobjTimelineWait(drm_fd, &handle, &point, 1, deadline,
                                  DRM_SYNCOBJ_WAIT_FLAGS_WAIT_FOR_SUBMIT, NULL) == 0;
}

/** Waits up to two seconds for a release point, dispatching Wayland events. */
static bool wait_release(struct wl_display *display, uint32_t handle, uint64_t point)
{
    for (int i = 0; i < 40; i++) {
        if (point_signalled(handle, point, 50)) {
            return true;
        }
        assert(wl_display_roundtrip(display) >= 0);
    }
    return false;
}

/**
 * Commits buffer with an acquire point that is already signalled and the
 * given release point, then waits until the compositor has drawn it.
 */
static void commit_synced(struct wl_display *display, struct wl_surface *surface,
                          struct wp_linux_drm_syncobj_surface_v1 *sync_surface,
                          struct wp_linux_drm_syncobj_timeline_v1 *timeline, uint32_t handle,
                          struct wl_buffer *buffer, uint64_t acquire, uint64_t release)
{
    static const struct wl_callback_listener listener = { .done = frame_done };
    assert(drmSyncobjTimelineSignal(drm_fd, &handle, &acquire, 1) == 0);
    wp_linux_drm_syncobj_surface_v1_set_acquire_point(sync_surface, timeline, acquire >> 32,
                                                      acquire & 0xffffffff);
    wp_linux_drm_syncobj_surface_v1_set_release_point(sync_surface, timeline, release >> 32,
                                                      release & 0xffffffff);
    bool done = false;
    wl_callback_add_listener(wl_surface_frame(surface), &listener, &done);
    wl_surface_attach(surface, buffer, 0, 0);
    wl_surface_damage_buffer(surface, 0, 0, INT32_MAX, INT32_MAX);
    wl_surface_commit(surface);
    while (!done) {
        assert(wl_display_dispatch(display) >= 0);
    }
}

/** Opens the render node the compositor uses, or the first usable one. */
static int open_render_node(void)
{
    const char *node = getenv("WLR_RENDER_DRM_DEVICE");
    if (node) {
        return open(node, O_RDWR | O_CLOEXEC);
    }
    drmDevicePtr devices[16];
    int count = drmGetDevices2(0, devices, 16);
    int fd = -1;
    for (int i = 0; i < count && fd < 0; i++) {
        if (devices[i]->available_nodes & (1 << DRM_NODE_RENDER)) {
            fd = open(devices[i]->nodes[DRM_NODE_RENDER], O_RDWR | O_CLOEXEC);
        }
    }
    if (count > 0) {
        drmFreeDevices(devices, count);
    }
    return fd;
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
    assert(compositor && shell);
    if (!syncobj_manager || !dmabuf) {
        printf("SKIP: the compositor offers no explicit sync or DMA-BUF support\n");
        return 77;
    }
    drm_fd = open_render_node();
    if (drm_fd < 0) {
        printf("SKIP: no render node\n");
        return 77;
    }
    gbm = gbm_create_device(drm_fd);
    assert(gbm);
    /*
     * Software drivers such as kms_swrast need dumb buffers, which render
     * nodes refuse. Such a node cannot back this test.
     */
    struct gbm_bo *probe = gbm_bo_create(gbm, 16, 16, GBM_FORMAT_XRGB8888,
                                         GBM_BO_USE_LINEAR | GBM_BO_USE_RENDERING);
    if (!probe) {
        printf("SKIP: the render node cannot allocate buffers\n");
        return 77;
    }
    gbm_bo_destroy(probe);
    xdg_wm_base_add_listener(shell, &shell_listener, NULL);

    uint32_t handle;
    int timeline_fd;
    if (drmSyncobjCreate(drm_fd, 0, &handle) != 0) {
        printf("SKIP: the render node has no DRM syncobj support\n");
        return 77;
    }
    assert(drmSyncobjHandleToFD(drm_fd, handle, &timeline_fd) == 0);
    struct wp_linux_drm_syncobj_timeline_v1 *timeline =
        wp_linux_drm_syncobj_manager_v1_import_timeline(syncobj_manager, timeline_fd);
    close(timeline_fd);

    struct wl_surface *surface = wl_compositor_create_surface(compositor);
    struct wp_linux_drm_syncobj_surface_v1 *sync_surface =
        wp_linux_drm_syncobj_manager_v1_get_surface(syncobj_manager, surface);
    struct xdg_surface *xdg_surface = xdg_wm_base_get_xdg_surface(shell, surface);
    struct xdg_toplevel *toplevel = xdg_surface_get_toplevel(xdg_surface);
    xdg_surface_add_listener(xdg_surface, &surface_listener, NULL);

    struct wl_buffer *first = make_dmabuf(96, 64);
    struct wl_buffer *second = make_dmabuf(80, 48);
    int failures = 0;
    uint64_t point = 0;
    for (int i = 0; i < 20; i++) {
        configured = false;
        wl_surface_commit(surface);
        while (!configured) {
            assert(wl_display_dispatch(display) >= 0);
        }

        uint64_t first_release = point + 2, second_release = point + 4;
        commit_synced(display, surface, sync_surface, timeline, handle, first, point + 1,
                      first_release);
        commit_synced(display, surface, sync_surface, timeline, handle, second, point + 3,
                      second_release);
        if (!wait_release(display, handle, first_release)) {
            fprintf(stderr, "round %d: the replaced buffer was never released\n", i);
            failures++;
        }

        /* A commit without a new buffer must not release anything early. */
        wl_surface_damage_buffer(surface, 0, 0, 4, 4);
        wl_surface_commit(surface);

        /* The NULL commit unmaps the surface and must release the buffer. */
        ignore_configure = true;
        wl_surface_attach(surface, NULL, 0, 0);
        wl_surface_commit(surface);
        assert(wl_display_roundtrip(display) >= 0);
        ignore_configure = false;
        if (!wait_release(display, handle, second_release)) {
            fprintf(stderr, "round %d: no release after the NULL commit\n", i);
            failures++;
        }
        point += 4;
    }

    wl_buffer_destroy(first);
    wl_buffer_destroy(second);
    xdg_toplevel_destroy(toplevel);
    xdg_surface_destroy(xdg_surface);
    wp_linux_drm_syncobj_surface_v1_destroy(sync_surface);
    wl_surface_destroy(surface);
    wp_linux_drm_syncobj_timeline_v1_destroy(timeline);
    assert(wl_display_roundtrip(display) >= 0);
    wl_display_disconnect(display);
    drmSyncobjDestroy(drm_fd, handle);
    gbm_device_destroy(gbm);
    close(drm_fd);
    if (failures) {
        return 1;
    }
    printf("syncobj-release: ok\n");
    return 0;
}
