// SPDX-FileCopyrightText: CharOfString <root@charofstring.cc>
//
// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * Client test for reading capture images back into shm buffers.
 *
 * The client maps a window with a known pattern, then copies it through
 * ext-image-copy-capture twice: into a buffer whose rows are exactly as wide
 * as the image, and into one with padding at the end of every row. The
 * OpenGL renderer reads the first with one glReadPixels() call and the second
 * with GL_PACK_ROW_LENGTH. Both copies must hold the pattern in the right
 * rows, and the padding must stay untouched.
 */

#include <errno.h>
#include <poll.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>
#include <wayland-client.h>

#include "ext-foreign-toplevel-list-v1-client-protocol.h"
#include "ext-image-capture-source-v1-client-protocol.h"
#include "ext-image-copy-capture-v1-client-protocol.h"
#include "xdg-shell-client-protocol.h"

/* Odd sizes, so that rows are not a multiple of any alignment. */
#define WIDTH 301
#define HEIGHT 203
/* Rounded corners and borders may change pixels near the window edges. */
#define MARGIN 16
#define PADDING_BYTES 44
#define SENTINEL 0xa5
#define APP_ID "flakewm-capture-readback"

static struct wl_display *display;
static struct wl_compositor *compositor;
static struct wl_shm *shm;
static struct xdg_wm_base *shell;
static struct ext_foreign_toplevel_list_v1 *toplevel_list;
static struct ext_foreign_toplevel_image_capture_source_manager_v1 *source_manager;
static struct ext_image_copy_capture_manager_v1 *copy_manager;

static struct wl_surface *surface;
static struct wl_buffer *window_buffer;
static bool configured;

static struct ext_foreign_toplevel_handle_v1 *target;
static bool target_done;

static uint32_t capture_width, capture_height;
static bool has_argb8888;
static bool constraints_done;
static bool session_stopped;

enum frame_state { FRAME_PENDING, FRAME_READY, FRAME_FAILED };
static enum frame_state frame_state;
static uint32_t frame_failure;

/** Returns the pattern pixel at x, y: every row and column differs. */
static uint32_t pattern(int x, int y)
{
    uint32_t r = 0x40 + (uint32_t)((x + y) % 128);
    return 0xff000000u | r << 16 | (uint32_t)(y & 0xff) << 8 | (uint32_t)(x & 0xff);
}

/** Creates a shm buffer of the given size and maps it into data. */
static struct wl_buffer *create_buffer(int width, int height, int stride, uint8_t **data)
{
    size_t size = (size_t)stride * height;
    int fd = memfd_create("capture-readback", MFD_CLOEXEC);
    if (fd < 0 || ftruncate(fd, (off_t)size) < 0) {
        perror("memfd");
        exit(1);
    }
    *data = mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (*data == MAP_FAILED) {
        perror("mmap");
        exit(1);
    }
    struct wl_shm_pool *pool = wl_shm_create_pool(shm, fd, (int32_t)size);
    struct wl_buffer *buffer =
        wl_shm_pool_create_buffer(pool, 0, width, height, stride, WL_SHM_FORMAT_ARGB8888);
    wl_shm_pool_destroy(pool);
    close(fd);
    return buffer;
}

/** Binds the globals the test needs. */
static void global(void *data, struct wl_registry *registry, uint32_t name,
                   const char *interface, uint32_t version)
{
    if (strcmp(interface, wl_compositor_interface.name) == 0) {
        compositor = wl_registry_bind(registry, name, &wl_compositor_interface, 4);
    } else if (strcmp(interface, wl_shm_interface.name) == 0) {
        shm = wl_registry_bind(registry, name, &wl_shm_interface, 1);
    } else if (strcmp(interface, xdg_wm_base_interface.name) == 0) {
        shell = wl_registry_bind(registry, name, &xdg_wm_base_interface, 1);
    } else if (strcmp(interface, ext_foreign_toplevel_list_v1_interface.name) == 0) {
        toplevel_list =
            wl_registry_bind(registry, name, &ext_foreign_toplevel_list_v1_interface, 1);
    } else if (strcmp(interface,
                      ext_foreign_toplevel_image_capture_source_manager_v1_interface.name) == 0) {
        source_manager = wl_registry_bind(
            registry, name, &ext_foreign_toplevel_image_capture_source_manager_v1_interface, 1);
    } else if (strcmp(interface, ext_image_copy_capture_manager_v1_interface.name) == 0) {
        copy_manager =
            wl_registry_bind(registry, name, &ext_image_copy_capture_manager_v1_interface, 1);
    }
}

/** Ignores removed globals. */
static void global_remove(void *data, struct wl_registry *registry, uint32_t name)
{
}

static const struct wl_registry_listener registry_listener = {
    .global = global,
    .global_remove = global_remove,
};

/** Answers pings so that the window is not marked as unresponsive. */
static void wm_base_ping(void *data, struct xdg_wm_base *wm_base, uint32_t serial)
{
    xdg_wm_base_pong(wm_base, serial);
}

static const struct xdg_wm_base_listener wm_base_listener = {
    .ping = wm_base_ping,
};

/** Acknowledges a configure. */
static void xdg_surface_configure(void *data, struct xdg_surface *xdg_surface, uint32_t serial)
{
    xdg_surface_ack_configure(xdg_surface, serial);
    configured = true;
}

static const struct xdg_surface_listener xdg_surface_listener = {
    .configure = xdg_surface_configure,
};

/** Ignores the suggested size: the window keeps its own size. */
static void toplevel_configure(void *data, struct xdg_toplevel *toplevel, int32_t width,
                               int32_t height, struct wl_array *states)
{
}

/** Ignores close requests. */
static void toplevel_close(void *data, struct xdg_toplevel *toplevel)
{
}

static const struct xdg_toplevel_listener toplevel_listener = {
    .configure = toplevel_configure,
    .close = toplevel_close,
};

/** Ignores the title of other windows. */
static void handle_title(void *data, struct ext_foreign_toplevel_handle_v1 *handle,
                         const char *title)
{
}

/** Picks the test window by its app id. */
static void handle_app_id(void *data, struct ext_foreign_toplevel_handle_v1 *handle,
                          const char *app_id)
{
    if (strcmp(app_id, APP_ID) == 0) {
        target = handle;
    }
}

/** Ignores identifiers. */
static void handle_identifier(void *data, struct ext_foreign_toplevel_handle_v1 *handle,
                              const char *identifier)
{
}

/** Notes that the details of the test window are complete. */
static void handle_done(void *data, struct ext_foreign_toplevel_handle_v1 *handle)
{
    if (handle == target) {
        target_done = true;
    }
}

/** Fails if the test window goes away. */
static void handle_closed(void *data, struct ext_foreign_toplevel_handle_v1 *handle)
{
    if (handle == target) {
        fprintf(stderr, "test window closed\n");
        exit(1);
    }
}

static const struct ext_foreign_toplevel_handle_v1_listener handle_listener = {
    .closed = handle_closed,
    .done = handle_done,
    .title = handle_title,
    .app_id = handle_app_id,
    .identifier = handle_identifier,
};

/** Listens to every new window. */
static void list_toplevel(void *data, struct ext_foreign_toplevel_list_v1 *list,
                          struct ext_foreign_toplevel_handle_v1 *handle)
{
    ext_foreign_toplevel_handle_v1_add_listener(handle, &handle_listener, NULL);
}

/** Ignores the end of the list. */
static void list_finished(void *data, struct ext_foreign_toplevel_list_v1 *list)
{
}

static const struct ext_foreign_toplevel_list_v1_listener list_listener = {
    .toplevel = list_toplevel,
    .finished = list_finished,
};

/** Stores the size of the capture image. */
static void session_buffer_size(void *data, struct ext_image_copy_capture_session_v1 *session,
                                uint32_t width, uint32_t height)
{
    capture_width = width;
    capture_height = height;
}

/** Notes whether ARGB8888 is offered. */
static void session_shm_format(void *data, struct ext_image_copy_capture_session_v1 *session,
                               uint32_t format)
{
    if (format == WL_SHM_FORMAT_ARGB8888) {
        has_argb8888 = true;
    }
}

/** Ignores the DMA-BUF device. */
static void session_dmabuf_device(void *data, struct ext_image_copy_capture_session_v1 *session,
                                  struct wl_array *device)
{
}

/** Ignores DMA-BUF formats. */
static void session_dmabuf_format(void *data, struct ext_image_copy_capture_session_v1 *session,
                                  uint32_t format, struct wl_array *modifiers)
{
}

/** Notes that the buffer constraints are complete. */
static void session_done(void *data, struct ext_image_copy_capture_session_v1 *session)
{
    constraints_done = true;
}

/** Notes that the session has stopped. */
static void session_stopped_event(void *data, struct ext_image_copy_capture_session_v1 *session)
{
    session_stopped = true;
}

static const struct ext_image_copy_capture_session_v1_listener session_listener = {
    .buffer_size = session_buffer_size,
    .shm_format = session_shm_format,
    .dmabuf_device = session_dmabuf_device,
    .dmabuf_format = session_dmabuf_format,
    .done = session_done,
    .stopped = session_stopped_event,
};

/** Ignores the transform. */
static void frame_transform(void *data, struct ext_image_copy_capture_frame_v1 *frame,
                            uint32_t transform)
{
}

/** Ignores damage. */
static void frame_damage(void *data, struct ext_image_copy_capture_frame_v1 *frame, int32_t x,
                         int32_t y, int32_t width, int32_t height)
{
}

/** Ignores the presentation time. */
static void frame_presentation_time(void *data, struct ext_image_copy_capture_frame_v1 *frame,
                                    uint32_t tv_sec_hi, uint32_t tv_sec_lo, uint32_t tv_nsec)
{
}

/** Notes that the copy is complete. */
static void frame_ready(void *data, struct ext_image_copy_capture_frame_v1 *frame)
{
    frame_state = FRAME_READY;
}

/** Notes that the copy failed. */
static void frame_failed(void *data, struct ext_image_copy_capture_frame_v1 *frame,
                         uint32_t reason)
{
    frame_state = FRAME_FAILED;
    frame_failure = reason;
}

static const struct ext_image_copy_capture_frame_v1_listener frame_listener = {
    .transform = frame_transform,
    .damage = frame_damage,
    .presentation_time = frame_presentation_time,
    .ready = frame_ready,
    .failed = frame_failed,
};

/** Returns the monotonic time in milliseconds. */
static int64_t now_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (int64_t)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

/** Dispatches events for up to timeout_ms, or until done is true. */
static bool dispatch_until(const bool *done, int timeout_ms)
{
    int64_t deadline = now_ms() + timeout_ms;
    while (!*done) {
        int64_t left = deadline - now_ms();
        if (left <= 0) {
            return false;
        }
        while (wl_display_prepare_read(display) != 0) {
            wl_display_dispatch_pending(display);
        }
        if (*done) {
            wl_display_cancel_read(display);
            break;
        }
        wl_display_flush(display);
        struct pollfd pfd = { .fd = wl_display_get_fd(display), .events = POLLIN };
        int ret = poll(&pfd, 1, (int)(left < 100 ? left : 100));
        if (ret < 0 && errno != EINTR) {
            wl_display_cancel_read(display);
            perror("poll");
            exit(1);
        }
        if (ret > 0) {
            if (wl_display_read_events(display) < 0) {
                fprintf(stderr, "lost the connection to the compositor\n");
                exit(1);
            }
        } else {
            wl_display_cancel_read(display);
        }
        if (wl_display_dispatch_pending(display) < 0) {
            fprintf(stderr, "protocol error\n");
            exit(1);
        }
    }
    return true;
}

/** Commits the window again, so that the compositor updates the capture. */
static void damage_window(void)
{
    wl_surface_attach(surface, window_buffer, 0, 0);
    wl_surface_damage_buffer(surface, 0, 0, WIDTH, HEIGHT);
    wl_surface_commit(surface);
    wl_display_flush(display);
}

/** Copies the window into a buffer with the given stride. */
static uint8_t *capture(struct ext_image_copy_capture_session_v1 *session, int stride)
{
    uint8_t *data = NULL;
    struct wl_buffer *buffer =
        create_buffer((int)capture_width, (int)capture_height, stride, &data);
    memset(data, SENTINEL, (size_t)stride * capture_height);

    struct ext_image_copy_capture_frame_v1 *frame =
        ext_image_copy_capture_session_v1_create_frame(session);
    ext_image_copy_capture_frame_v1_add_listener(frame, &frame_listener, NULL);
    ext_image_copy_capture_frame_v1_attach_buffer(frame, buffer);
    ext_image_copy_capture_frame_v1_damage_buffer(frame, 0, 0, (int32_t)capture_width,
                                                  (int32_t)capture_height);
    frame_state = FRAME_PENDING;
    ext_image_copy_capture_frame_v1_capture(frame);

    /* A frame only completes once the window has new damage. */
    bool done = false;
    for (int i = 0; i < 50 && !done; i++) {
        damage_window();
        bool pending = false;
        dispatch_until(&pending, 100);
        done = frame_state != FRAME_PENDING;
    }
    if (frame_state != FRAME_READY) {
        fprintf(stderr, "capture with stride %d did not complete (state %d, reason %u)\n",
                stride, frame_state, frame_failure);
        exit(1);
    }
    ext_image_copy_capture_frame_v1_destroy(frame);
    wl_buffer_destroy(buffer);
    return data;
}

/** Returns the capture pixel at x, y. */
static uint32_t pixel(const uint8_t *data, int stride, int x, int y)
{
    uint32_t value;
    memcpy(&value, data + (size_t)y * stride + (size_t)x * 4, sizeof(value));
    return value;
}

/** Returns true if the window interior sits at ox, oy in the capture. */
static bool matches_at(const uint8_t *data, int stride, int ox, int oy)
{
    for (int y = MARGIN; y < HEIGHT - MARGIN; y++) {
        for (int x = MARGIN; x < WIDTH - MARGIN; x++) {
            if ((pixel(data, stride, ox + x, oy + y) | 0xff000000u) != pattern(x, y)) {
                return false;
            }
        }
    }
    return true;
}

/** Checks that the capture holds the pattern and that padding is untouched. */
static void verify(const uint8_t *data, int stride, const char *name)
{
    int row_bytes = (int)capture_width * 4;
    for (uint32_t y = 0; y < capture_height; y++) {
        for (int x = row_bytes; x < stride; x++) {
            if (data[(size_t)y * stride + x] != SENTINEL) {
                fprintf(stderr, "%s: padding of row %u was overwritten\n", name, y);
                exit(1);
            }
        }
    }

    /* The capture may hold decorations around the window. */
    for (int oy = 0; oy + HEIGHT <= (int)capture_height; oy++) {
        for (int ox = 0; ox + WIDTH <= (int)capture_width; ox++) {
            if ((pixel(data, stride, ox + MARGIN, oy + MARGIN) | 0xff000000u) ==
                    pattern(MARGIN, MARGIN) &&
                matches_at(data, stride, ox, oy)) {
                printf("%s: window found at %d,%d in a %ux%u capture\n", name, ox, oy,
                       capture_width, capture_height);
                return;
            }
        }
    }
    fprintf(stderr, "%s: the window pattern is not in the capture\n", name);
    exit(1);
}

int main(void)
{
    display = wl_display_connect(NULL);
    if (!display) {
        fprintf(stderr, "cannot connect to the compositor\n");
        return 1;
    }
    struct wl_registry *registry = wl_display_get_registry(display);
    wl_registry_add_listener(registry, &registry_listener, NULL);
    wl_display_roundtrip(display);
    if (!compositor || !shm || !shell || !toplevel_list || !source_manager || !copy_manager) {
        printf("SKIP: capture globals are not available\n");
        return 77;
    }
    xdg_wm_base_add_listener(shell, &wm_base_listener, NULL);
    ext_foreign_toplevel_list_v1_add_listener(toplevel_list, &list_listener, NULL);

    surface = wl_compositor_create_surface(compositor);
    struct xdg_surface *xdg_surface = xdg_wm_base_get_xdg_surface(shell, surface);
    xdg_surface_add_listener(xdg_surface, &xdg_surface_listener, NULL);
    struct xdg_toplevel *toplevel = xdg_surface_get_toplevel(xdg_surface);
    xdg_toplevel_add_listener(toplevel, &toplevel_listener, NULL);
    xdg_toplevel_set_app_id(toplevel, APP_ID);
    xdg_toplevel_set_title(toplevel, "capture readback");
    wl_surface_commit(surface);
    if (!dispatch_until(&configured, 5000)) {
        fprintf(stderr, "no configure\n");
        return 1;
    }

    uint8_t *pixels = NULL;
    window_buffer = create_buffer(WIDTH, HEIGHT, WIDTH * 4, &pixels);
    for (int y = 0; y < HEIGHT; y++) {
        for (int x = 0; x < WIDTH; x++) {
            uint32_t value = pattern(x, y);
            memcpy(pixels + (size_t)y * WIDTH * 4 + (size_t)x * 4, &value, sizeof(value));
        }
    }
    damage_window();

    if (!dispatch_until(&target_done, 5000)) {
        fprintf(stderr, "the test window is not in the toplevel list\n");
        return 1;
    }

    struct ext_image_capture_source_v1 *source =
        ext_foreign_toplevel_image_capture_source_manager_v1_create_source(source_manager,
                                                                           target);
    struct ext_image_copy_capture_session_v1 *session =
        ext_image_copy_capture_manager_v1_create_session(copy_manager, source, 0);
    ext_image_copy_capture_session_v1_add_listener(session, &session_listener, NULL);
    if (!dispatch_until(&constraints_done, 5000) || session_stopped) {
        fprintf(stderr, "no buffer constraints\n");
        return 1;
    }
    if (!has_argb8888 || capture_width < WIDTH || capture_height < HEIGHT) {
        fprintf(stderr, "unexpected constraints: %ux%u, ARGB8888 %d\n", capture_width,
                capture_height, has_argb8888);
        return 1;
    }

    int tight_stride = (int)capture_width * 4;
    int padded_stride = tight_stride + PADDING_BYTES;
    uint8_t *tight = capture(session, tight_stride);
    verify(tight, tight_stride, "tight rows");
    uint8_t *padded = capture(session, padded_stride);
    verify(padded, padded_stride, "padded rows");

    munmap(tight, (size_t)tight_stride * capture_height);
    munmap(padded, (size_t)padded_stride * capture_height);
    munmap(pixels, (size_t)WIDTH * 4 * HEIGHT);
    ext_image_copy_capture_session_v1_destroy(session);
    ext_image_capture_source_v1_destroy(source);
    /* The window closes on purpose from here on. */
    ext_foreign_toplevel_handle_v1_destroy(target);
    target = NULL;
    wl_buffer_destroy(window_buffer);
    xdg_toplevel_destroy(toplevel);
    xdg_surface_destroy(xdg_surface);
    wl_surface_destroy(surface);
    wl_display_roundtrip(display);
    ext_image_copy_capture_manager_v1_destroy(copy_manager);
    ext_foreign_toplevel_image_capture_source_manager_v1_destroy(source_manager);
    ext_foreign_toplevel_list_v1_destroy(toplevel_list);
    xdg_wm_base_destroy(shell);
    wl_shm_destroy(shm);
    wl_compositor_destroy(compositor);
    wl_registry_destroy(registry);
    wl_display_disconnect(display);
    return 0;
}
