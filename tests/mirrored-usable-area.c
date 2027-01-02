// SPDX-FileCopyrightText: CharOfString <root@charofstring.cc>
//
// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * Client test for panels on mirrored outputs.
 *
 * Two outputs at the same place show the same picture, but a panel reserves
 * its space on one of them only. A maximized window must leave that space free
 * whichever of the two it belongs to, and get it back once the panel is gone
 * or the outputs are no longer mirrored.
 *
 * Which output the window belongs to is up to the compositor, so every case
 * runs with the panel on each output in turn.
 */

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>
#include <wayland-client.h>

#include "wlr-layer-shell-unstable-v1-client-protocol.h"
#include "wlr-output-management-unstable-v1-client-protocol.h"
#include "xdg-shell-client-protocol.h"

#define PANEL_HEIGHT 43
#define OUTPUTS 2

/** Exits even when asserts are compiled out. */
#define CHECK(condition)                                                                           \
    do {                                                                                           \
        if (!(condition)) {                                                                        \
            fprintf(stderr, "line %d: %s\n", __LINE__, #condition);                                \
            exit(1);                                                                               \
        }                                                                                          \
    } while (0)

struct head {
    struct zwlr_output_head_v1 *head;
    char name[64];
    int x;
};

struct panel {
    struct wl_surface *surface;
    struct zwlr_layer_surface_v1 *layer;
};

static struct wl_display *display;
static struct wl_compositor *compositor;
static struct wl_shm *shm;
static struct xdg_wm_base *shell;
static struct zwlr_layer_shell_v1 *layer_shell;
static struct zwlr_output_manager_v1 *output_manager;
static uint32_t config_serial;
static int config_result;

static struct wl_output *outputs[OUTPUTS];
static char output_names[OUTPUTS][64];
static int output_count;
static struct head heads[OUTPUTS];
static int head_count;

static struct wl_surface *window;
static int pending_width, pending_height;
static int window_height;

/* The listeners below ignore every event the test does not need. */
static void output_geometry(void *data, struct wl_output *output, int32_t x, int32_t y, int32_t w,
                            int32_t h, int32_t subpixel, const char *make, const char *model,
                            int32_t transform)
{
}

static void output_mode(void *data, struct wl_output *output, uint32_t flags, int32_t w, int32_t h,
                        int32_t refresh)
{
}

static void output_done(void *data, struct wl_output *output)
{
}

static void output_scale(void *data, struct wl_output *output, int32_t scale)
{
}

static void output_name(void *data, struct wl_output *output, const char *name)
{
    snprintf(data, sizeof(output_names[0]), "%s", name);
}

static void output_description(void *data, struct wl_output *output, const char *description)
{
}

static const struct wl_output_listener output_listener = {
    .geometry = output_geometry,
    .mode = output_mode,
    .done = output_done,
    .scale = output_scale,
    .name = output_name,
    .description = output_description,
};

static void head_name(void *data, struct zwlr_output_head_v1 *head, const char *name)
{
    struct head *h = data;
    snprintf(h->name, sizeof(h->name), "%s", name);
}

static void head_string(void *data, struct zwlr_output_head_v1 *head, const char *value)
{
}

static void head_size(void *data, struct zwlr_output_head_v1 *head, int32_t w, int32_t h)
{
}

static void head_mode(void *data, struct zwlr_output_head_v1 *head,
                      struct zwlr_output_mode_v1 *mode)
{
}

static void head_int(void *data, struct zwlr_output_head_v1 *head, int32_t value)
{
}

static void head_position(void *data, struct zwlr_output_head_v1 *head, int32_t x, int32_t y)
{
    ((struct head *)data)->x = x;
}

static void head_scale(void *data, struct zwlr_output_head_v1 *head, wl_fixed_t scale)
{
}

static void head_finished(void *data, struct zwlr_output_head_v1 *head)
{
}

static const struct zwlr_output_head_v1_listener head_listener = {
    .name = head_name,
    .description = head_string,
    .physical_size = head_size,
    .mode = head_mode,
    .enabled = head_int,
    .current_mode = head_mode,
    .position = head_position,
    .transform = head_int,
    .scale = head_scale,
    .finished = head_finished,
};

static void manager_head(void *data, struct zwlr_output_manager_v1 *manager,
                         struct zwlr_output_head_v1 *head)
{
    CHECK(head_count < OUTPUTS);
    heads[head_count].head = head;
    zwlr_output_head_v1_add_listener(head, &head_listener, &heads[head_count++]);
}

static void manager_done(void *data, struct zwlr_output_manager_v1 *manager, uint32_t serial)
{
    config_serial = serial;
}

static void manager_finished(void *data, struct zwlr_output_manager_v1 *manager)
{
}

static const struct zwlr_output_manager_v1_listener manager_listener = {
    .head = manager_head,
    .done = manager_done,
    .finished = manager_finished,
};

static void config_succeeded(void *data, struct zwlr_output_configuration_v1 *config)
{
    config_result = 1;
}

static void config_failed(void *data, struct zwlr_output_configuration_v1 *config)
{
    config_result = -1;
}

static const struct zwlr_output_configuration_v1_listener config_listener = {
    .succeeded = config_succeeded,
    .failed = config_failed,
    .cancelled = config_failed,
};

static void ping(void *data, struct xdg_wm_base *wm_base, uint32_t serial)
{
    xdg_wm_base_pong(wm_base, serial);
}

static const struct xdg_wm_base_listener shell_listener = { .ping = ping };

/** Binds the globals the test needs. */
static void global(void *data, struct wl_registry *registry, uint32_t name, const char *interface,
                   uint32_t version)
{
    if (strcmp(interface, wl_compositor_interface.name) == 0) {
        compositor = wl_registry_bind(registry, name, &wl_compositor_interface, 4);
    } else if (strcmp(interface, wl_shm_interface.name) == 0) {
        shm = wl_registry_bind(registry, name, &wl_shm_interface, 1);
    } else if (strcmp(interface, xdg_wm_base_interface.name) == 0) {
        shell = wl_registry_bind(registry, name, &xdg_wm_base_interface, 1);
        xdg_wm_base_add_listener(shell, &shell_listener, NULL);
    } else if (strcmp(interface, zwlr_layer_shell_v1_interface.name) == 0) {
        layer_shell = wl_registry_bind(registry, name, &zwlr_layer_shell_v1_interface, 1);
    } else if (strcmp(interface, zwlr_output_manager_v1_interface.name) == 0) {
        output_manager = wl_registry_bind(registry, name, &zwlr_output_manager_v1_interface, 1);
        zwlr_output_manager_v1_add_listener(output_manager, &manager_listener, NULL);
    } else if (strcmp(interface, wl_output_interface.name) == 0 && output_count < OUTPUTS) {
        outputs[output_count] = wl_registry_bind(registry, name, &wl_output_interface, 4);
        wl_output_add_listener(outputs[output_count], &output_listener, output_names[output_count]);
        output_count++;
    }
}

static void global_remove(void *data, struct wl_registry *registry, uint32_t name)
{
}

static const struct wl_registry_listener registry_listener = { global, global_remove };

/** Attaches a new buffer of the given size and commits. */
static void draw(struct wl_surface *surface, int width, int height)
{
    int size = width * height * 4;
    int fd = memfd_create("mirrored-usable-area", MFD_CLOEXEC);
    CHECK(fd >= 0 && ftruncate(fd, size) == 0);
    struct wl_shm_pool *pool = wl_shm_create_pool(shm, fd, size);
    struct wl_buffer *buffer =
        wl_shm_pool_create_buffer(pool, 0, width, height, width * 4, WL_SHM_FORMAT_XRGB8888);
    wl_shm_pool_destroy(pool);
    close(fd);
    wl_surface_attach(surface, buffer, 0, 0);
    wl_surface_damage(surface, 0, 0, width, height);
    wl_surface_commit(surface);
}

static void toplevel_configure(void *data, struct xdg_toplevel *toplevel, int32_t width,
                               int32_t height, struct wl_array *states)
{
    pending_width = width;
    pending_height = height;
}

static void toplevel_close(void *data, struct xdg_toplevel *toplevel)
{
}

static const struct xdg_toplevel_listener toplevel_listener = { .configure = toplevel_configure,
                                                                .close = toplevel_close };

static void window_configure(void *data, struct xdg_surface *surface, uint32_t serial)
{
    xdg_surface_ack_configure(surface, serial);
    window_height = pending_height;
    draw(window, pending_width ? pending_width : 300, pending_height ? pending_height : 200);
}

static const struct xdg_surface_listener window_listener = { window_configure };

static void panel_configure(void *data, struct zwlr_layer_surface_v1 *layer, uint32_t serial,
                            uint32_t width, uint32_t height)
{
    zwlr_layer_surface_v1_ack_configure(layer, serial);
    draw(((struct panel *)data)->surface, (int)width, (int)height);
}

static void panel_closed(void *data, struct zwlr_layer_surface_v1 *layer)
{
}

static const struct zwlr_layer_surface_v1_listener panel_listener = { panel_configure,
                                                                      panel_closed };

/** Lets the compositor settle. */
static void settle(void)
{
    for (int i = 0; i < 30; i++) {
        CHECK(wl_display_roundtrip(display) >= 0);
        usleep(10000);
    }
}

/** Shows a panel at the bottom of an output. */
static void show_panel(struct panel *panel, int output)
{
    panel->surface = wl_compositor_create_surface(compositor);
    panel->layer = zwlr_layer_shell_v1_get_layer_surface(
        layer_shell, panel->surface, outputs[output], ZWLR_LAYER_SHELL_V1_LAYER_TOP, "dock");
    zwlr_layer_surface_v1_add_listener(panel->layer, &panel_listener, panel);
    zwlr_layer_surface_v1_set_size(panel->layer, 0, PANEL_HEIGHT);
    zwlr_layer_surface_v1_set_anchor(panel->layer, ZWLR_LAYER_SURFACE_V1_ANCHOR_BOTTOM |
                                                       ZWLR_LAYER_SURFACE_V1_ANCHOR_LEFT |
                                                       ZWLR_LAYER_SURFACE_V1_ANCHOR_RIGHT);
    zwlr_layer_surface_v1_set_exclusive_zone(panel->layer, PANEL_HEIGHT);
    wl_surface_commit(panel->surface);
    settle();
}

static void hide_panel(struct panel *panel)
{
    zwlr_layer_surface_v1_destroy(panel->layer);
    wl_surface_destroy(panel->surface);
    settle();
}

/** Places the outputs at x[], or disables one of them if off is not -1. */
static void configure_outputs(const int x[OUTPUTS], int off)
{
    settle();
    struct zwlr_output_configuration_v1 *config =
        zwlr_output_manager_v1_create_configuration(output_manager, config_serial);
    zwlr_output_configuration_v1_add_listener(config, &config_listener, NULL);
    for (int i = 0; i < OUTPUTS; i++) {
        /* heads and outputs need not come in the same order */
        int output = strcmp(heads[i].name, output_names[0]) == 0 ? 0 : 1;
        if (output == off) {
            zwlr_output_configuration_v1_disable_head(config, heads[i].head);
            continue;
        }
        struct zwlr_output_configuration_head_v1 *head =
            zwlr_output_configuration_v1_enable_head(config, heads[i].head);
        zwlr_output_configuration_head_v1_set_position(head, x[output], 0);
    }
    config_result = 0;
    zwlr_output_configuration_v1_apply(config);
    settle();
    CHECK(config_result == 1);
    zwlr_output_configuration_v1_destroy(config);
}

int main(void)
{
    display = wl_display_connect(NULL);
    CHECK(display);
    struct wl_registry *registry = wl_display_get_registry(display);
    wl_registry_add_listener(registry, &registry_listener, NULL);
    settle();
    CHECK(compositor && shm && shell && layer_shell && output_manager);
    CHECK(output_count == OUTPUTS && head_count == OUTPUTS);

    const int mirrored[OUTPUTS] = { 0, 0 };
    const int extended[OUTPUTS] = { 0, 4000 };
    configure_outputs(extended, -1);

    window = wl_compositor_create_surface(compositor);
    struct xdg_surface *xdg_surface = xdg_wm_base_get_xdg_surface(shell, window);
    xdg_surface_add_listener(xdg_surface, &window_listener, NULL);
    struct xdg_toplevel *toplevel = xdg_surface_get_toplevel(xdg_surface);
    xdg_toplevel_add_listener(toplevel, &toplevel_listener, NULL);
    wl_surface_commit(window);
    settle();
    xdg_toplevel_set_maximized(toplevel);
    settle();
    const int full = window_height;
    const int reserved = full - PANEL_HEIGHT;
    CHECK(reserved > 0);

    struct panel panel;

    /* Side by side, only the output with the panel gives up space. */
    int affected = 0;
    for (int i = 0; i < OUTPUTS; i++) {
        show_panel(&panel, i);
        CHECK(window_height == full || window_height == reserved);
        affected += window_height == reserved;
        hide_panel(&panel);
        CHECK(window_height == full);
    }
    CHECK(affected == 1);

    /* Mirrored, the panel counts wherever it is, until it goes away. */
    configure_outputs(mirrored, -1);
    CHECK(window_height == full);
    for (int i = 0; i < OUTPUTS; i++) {
        show_panel(&panel, i);
        printf("mirrored, panel on %s: %d of %d\n", output_names[i], window_height, full);
        CHECK(window_height == reserved);
        hide_panel(&panel);
        CHECK(window_height == full);
    }

    /* The reservation is shared and dropped as the layout changes. */
    affected = 0;
    for (int i = 0; i < OUTPUTS; i++) {
        show_panel(&panel, i);
        configure_outputs(extended, -1);
        CHECK(window_height == full || window_height == reserved);
        affected += window_height == reserved;
        configure_outputs(mirrored, -1);
        CHECK(window_height == reserved);
        hide_panel(&panel);
        CHECK(window_height == full);
    }
    CHECK(affected == 1);

    /* Turning off the mirror that has the panel frees its space. */
    for (int i = 0; i < OUTPUTS; i++) {
        show_panel(&panel, i);
        CHECK(window_height == reserved);
        configure_outputs(mirrored, i);
        CHECK(window_height == full);
        hide_panel(&panel);
        configure_outputs(mirrored, -1);
        CHECK(window_height == full);
    }

    wl_display_disconnect(display);
    return 0;
}
