// SPDX-FileCopyrightText: 2023 KylinSoft Co., Ltd.
//
// SPDX-License-Identifier: GPL-1.0-or-later

#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <pango/pangocairo.h>
#include <fontconfig/fontconfig.h>

#include <wlr/backend.h>
#include <wlr/backend/headless.h>
#include <wlr/backend/multi.h>
#include <wlr/backend/session.h>
#include <wlr/render/allocator.h>
#include <wlr/render/wlr_renderer.h>
#include <wlr/types/wlr_alpha_modifier_v1.h>
#include <wlr/types/wlr_color_management_v1.h>
#include <wlr/types/wlr_content_type_v1.h>
#include <wlr/types/wlr_linux_drm_syncobj_v1.h>
#include <wlr/types/wlr_compositor.h>
#include <wlr/types/wlr_export_dmabuf_v1.h>
#include <wlr/types/wlr_fractional_scale_v1.h>
#include <wlr/types/wlr_output_layout.h>
#include <wlr/types/wlr_presentation_time.h>
#include <wlr/types/wlr_screencopy_v1.h>
#include <wlr/types/wlr_single_pixel_buffer_v1.h>
#include <wlr/types/wlr_subcompositor.h>
#include <wlr/types/wlr_viewporter.h>
#include <wlr/util/log.h>

#include <kywc/log.h>

#include "backend/backend.h"
#include "config.h"
#include "effect/effect.h"
#include "app_id_resolver.h"
#include "input/input.h"
#include "src/input/ai_input_use/ai_input_use.h"
#include "output.h"
#include "plugin.h"
#include "render/renderer.h"
#include "scene/surface.h"
#include "security.h"
#include "server.h"
#include "src/misc/gxde_identifier.h"
#include "theme.h"
#include "util/dbus.h"
#include "util/sysfs.h"
#include "util/time.h"
#include "view/view.h"
#include "xwayland.h"

static int prepare_for_sleep(sd_bus_message *msg, void *userdata, sd_bus_error *ret_error)
{
    struct server *server = userdata;

    /* "b" apparently reads into an int, not a bool */
    int going_down = 1;
    int ret = sd_bus_message_read(msg, "b", &going_down);
    if (ret < 0) {
        kywc_log(KYWC_WARN, "Failed to parse D-Bus response for Inhibit: %s", strerror(-ret));
        return 0;
    }
    if (!going_down) {
        wl_signal_emit_mutable(&server->events.resume, NULL);
    } else {
        wl_signal_emit_mutable(&server->events.suspend, NULL);
    }
    return 0;
}

void server_add_destroy_listener(struct server *server, struct wl_listener *listener)
{
    struct wl_signal *signal = &server->events.destroy;
    wl_list_insert(&signal->listener_list, &listener->link);
}

static void kywc_log_callback(enum wlr_log_importance verbosity, const char *fmt, va_list args)
{
    /* switch wlr_log_importance to kywc_log_level */
    enum kywc_log_level level = KYWC_WARN;
    switch (verbosity) {
    case WLR_SILENT:
        level = KYWC_SILENT;
        break;
    case WLR_ERROR:
        level = KYWC_ERROR;
        break;
    case WLR_INFO:
        level = KYWC_INFO;
        break;
    case WLR_DEBUG:
        level = KYWC_DEBUG;
        break;
    default:
        break;
    }
    kywc_vlog(level, fmt, args);
}

static void server_get_active_vt(struct server *server)
{
    char buf[64] = { 0 };
    size_t len = sysfs_read_data("/sys/class/tty/tty0/active", buf, 63);
    if (len > 0) {
        sscanf(buf, "tty%u", &server->vtnr);
        kywc_log(KYWC_INFO, "Current VT is %u", server->vtnr);
    } else {
        server->vtnr = 0;
    }
}

static void handle_session_active(struct wl_listener *listener, void *data)
{
    struct server *server = wl_container_of(listener, server, session_active);
    struct wlr_session *session = server->session;
    kywc_log(KYWC_INFO, "session becomes %sactive", session->active ? "" : "in");
    if (!session->active) {
        ai_input_use_revoke();
    }
    server->active = session->active;
    wl_signal_emit_mutable(&server->events.active, NULL);
}

static void handle_session_destroy(struct wl_listener *listener, void *data)
{
    struct server *server = wl_container_of(listener, server, session_destroy);
    wl_list_remove(&server->session_active.link);
    wl_list_remove(&server->session_destroy.link);
    server->session = NULL;
    if (!server->terminate) {
        wl_display_terminate(server->display);
    }
}

static void handle_renderer_lost(struct wl_listener *listener, void *data)
{
    struct server *server = wl_container_of(listener, server, renderer_lost);
    kywc_log(KYWC_ERROR, "Renderer lost; terminating the compositor safely");
    wl_display_terminate(server->display);
}

static void handle_renderer_destroy(struct wl_listener *listener, void *data)
{
    struct server *server = wl_container_of(listener, server, renderer_destroy);
    wl_list_remove(&server->renderer_lost.link);
    wl_list_remove(&server->renderer_destroy.link);
    server->renderer = NULL;
    if (!server->terminate) {
        wl_display_terminate(server->display);
    }
}

/**
 * The scene renders every buffer as sRGB and has no color pipeline, so only
 * advertise what is honored: parametric gamma 2.2 with sRGB primaries and
 * the perceptual intent. The output image description defaults to sRGB too.
 * Clients asking for anything else (PQ, BT.2020 ...) are refused by wlroots.
 */
static void color_manager_create(struct server *server)
{
    static const enum wp_color_manager_v1_render_intent render_intents[] = {
        WP_COLOR_MANAGER_V1_RENDER_INTENT_PERCEPTUAL,
    };
    static const enum wp_color_manager_v1_transfer_function transfer_functions[] = {
        /* the "srgb" named TF is deprecated, wlroots asserts it is not listed */
        WP_COLOR_MANAGER_V1_TRANSFER_FUNCTION_GAMMA22,
    };
    static const enum wp_color_manager_v1_primaries primaries[] = {
        WP_COLOR_MANAGER_V1_PRIMARIES_SRGB,
    };
    const struct wlr_color_manager_v1_options options = {
        .features = {
            .parametric = true,
        },
        .render_intents = render_intents,
        .render_intents_len = sizeof(render_intents) / sizeof(render_intents[0]),
        .transfer_functions = transfer_functions,
        .transfer_functions_len = sizeof(transfer_functions) / sizeof(transfer_functions[0]),
        .primaries = primaries,
        .primaries_len = sizeof(primaries) / sizeof(primaries[0]),
    };

    if (!wlr_color_manager_v1_create(server->display, 2, &options)) {
        kywc_log(KYWC_WARN, "unable to create color manager");
    }
}

static bool wlroots_server_init(struct server *server)
{
    /* verbosity is not used when we replaced log_callback */
    wlr_log_init(WLR_DEBUG, kywc_log_callback);

    server->backend = ky_backend_autocreate(server->display, &server->session);
    if (!server->backend) {
        kywc_log(KYWC_FATAL, "unable to create backend");
        return false;
    }

    if (server->session) {
        server->active = server->session->active;
        server->session_active.notify = handle_session_active;
        wl_signal_add(&server->session->events.active, &server->session_active);
        server->session_destroy.notify = handle_session_destroy;
        wl_signal_add(&server->session->events.destroy, &server->session_destroy);
        server_get_active_vt(server);
    } else {
        // mark active if in nested backend
        server->active = true;
    }

    server->headless_backend = wlr_headless_backend_create(server->event_loop);
    if (!server->headless_backend) {
        kywc_log(KYWC_FATAL, "unable to create headless backend");
        return false;
    }
    wlr_multi_backend_add(server->backend, server->headless_backend);

    server->renderer = ky_renderer_autocreate(server->backend);
    if (!server->renderer) {
        kywc_log(KYWC_FATAL, "unable to create renderer");
        return false;
    }

    server->renderer_lost.notify = handle_renderer_lost;
    wl_signal_add(&server->renderer->events.lost, &server->renderer_lost);
    server->renderer_destroy.notify = handle_renderer_destroy;
    wl_signal_add(&server->renderer->events.destroy, &server->renderer_destroy);

    server->allocator = wlr_allocator_autocreate(server->backend, server->renderer);
    if (!server->allocator) {
        kywc_log(KYWC_FATAL, "unable to create allocator");
        return false;
    }

    // TODO: set renderer to NULL, drop wlr_client_buffer
    server->compositor = wlr_compositor_create(server->display, 6, server->renderer);
    wlr_subcompositor_create(server->display);

    if (!ky_renderer_init_wl_display(server->renderer, server->backend, server->display,
                                     &server->linux_dmabuf_v1)) {
        kywc_log(KYWC_FATAL, "unable to initialize renderer buffer protocols");
        return false;
    }

    /**
     * Explicit sync (backported from wp_linux_drm_syncobj_v1) ->
     * GPU clients like Chromium/Firefox provide acquire/release fences so
     * that the compositor waits for their render to finish before sampling.
     *
     * Without it those clients fall back to implicit sync. That is unreliable
     * on NVIDIA and across a hybrid GPU split, so we sample buffers the client
     * has not finished rendering into and they show up transparent or fully
     * black -- the flicker seen while scrolling in Chromium or animating in
     * Flutter apps.
     *
     * Migration status (not yet a fully validated handshake):
     *   - acquire: waited GPU-side via eglWaitSync in the render pass, see
     *     scene_buffer_wait_acquire() in scene/buffer.c.
     *   - release: OpenGL sample fences, Vulkan queue completion and KMS release
     *     points are wired; client/hardware validation remains incomplete.
     *     Buffer lifetime alone is not a GPU completion guarantee. See WLR_UPGRADE.md.
     *
     * So this is ENABLED BY DEFAULT. Set KYWC_SYNCOBJ=0 to fall back to
     * implicit sync when debugging.
     * ------------------------------------------------------------------------
     * 显式同步 (从wp_linux_drm_syncobj_v1 backport) ->
     * 像是Chromium/Firefox这样的GPU客户端会提供acquire/release fences，
     * 以便合成器在采样前等待其渲染完成。
     *
     * 如果没有它，这些客户端会退回到隐式同步。而隐式同步在NVIDIA上以及跨双显卡
     * 场景下并不可靠，于是我们会采样到客户端尚未渲染完成的buffer，它们看起来就是
     * 透明或全黑 —— 也就是在Chromium里滚动、或Flutter程序播放动画时看到的闪烁。
     *
     * 迁移仍在进行，尚未完整验证：
     *   - acquire：在渲染通道中通过eglWaitSync于GPU端等待，参见
     *     scene/buffer.c中的scene_buffer_wait_acquire()。
     *   - release：已接 OpenGL 采样 fence、Vulkan 队列完成点和 KMS 完成点；
     *     客户端/硬件验证尚未完成。buffer 生命周期不能代替 GPU 完成保证，见 WLR_UPGRADE.md。
     *
     * 因此默认启用。调试时可设置KYWC_SYNCOBJ=0以退回隐式同步。
     */
    const char *syncobj_env = getenv("KYWC_SYNCOBJ");
    const char *no_explicit_sync = getenv("WLR_RENDER_NO_EXPLICIT_SYNC");
    if ((!syncobj_env || strcmp(syncobj_env, "0") != 0) &&
        (!no_explicit_sync || strcmp(no_explicit_sync, "1") != 0) &&
        server->backend->features.timeline &&
        ky_renderer_supports_explicit_sync(server->renderer)) {
        int syncobj_drm_fd = wlr_backend_get_drm_fd(server->backend);
        if (syncobj_drm_fd < 0) {
            syncobj_drm_fd = wlr_renderer_get_drm_fd(server->renderer);
        }
        if (syncobj_drm_fd >= 0) {
            if (wlr_linux_drm_syncobj_manager_v1_create(server->display, 1, syncobj_drm_fd)) {
                kywc_log(KYWC_INFO, "Enabled linux-drm-syncobj-v1 (explicit sync)");
            }
        }
    }

    server->layout = wlr_output_layout_create(server->display);
    server->scene = ky_scene_create();
    if (!server->scene) {
        return false;
    }
    server->scene->display = server->display;
    server->scene_layout = ky_scene_attach_output_layout(server->scene, server->layout);
    if (server->linux_dmabuf_v1) {
        ky_scene_set_linux_dmabuf_v1(server->scene, server->linux_dmabuf_v1);
    }

    struct wlr_tearing_control_manager_v1 *tearing_control_v1 =
        wlr_tearing_control_manager_v1_create(server->display, 1);
    if (tearing_control_v1) {
        ky_scene_set_tearing_control_v1(server->scene, tearing_control_v1);
    }

    struct wlr_presentation *presentation =
        wlr_presentation_create(server->display, server->backend, 2);
    if (presentation) {
        ky_scene_set_presentation(server->scene, presentation);
    }

    wlr_screencopy_manager_v1_create(server->display);
    wlr_export_dmabuf_manager_v1_create(server->display);
    wlr_viewporter_create(server->display);
    wlr_fractional_scale_manager_v1_create(server->display, 1);

    /* wl_buffers of a single solid color, sampled through the data_ptr texture path */
    wlr_single_pixel_buffer_manager_v1_create(server->display);
    /* content hints, reported by the Hyprland IPC */
    server->content_type_manager = wlr_content_type_manager_v1_create(server->display, 1);
    /* the multiplier is applied to the scene buffer in scene/surface.c */
    wlr_alpha_modifier_v1_create(server->display);
    color_manager_create(server);

    /* readiness constraints, see scene/fifo.c and scene/commit_timing.c */
    fifo_manager_create(server->display);
    commit_timing_manager_create(server->display);
    hyprland_surface_manager_create(server->display);

    return true;
}

static int handle_exit(int signal, void *data)
{
    kywc_log(KYWC_SILENT, "Received signal %s(%u), exit...", strsignal(signal), signal);
    struct server *server = data;
    wl_display_terminate(server->display);
    return 0;
}

bool server_init(struct server *server)
{
    server->display = wl_display_create();
    server->event_loop = wl_display_get_event_loop(server->display);

    wl_signal_init(&server->events.ready);
    wl_signal_init(&server->events.start);
    wl_signal_init(&server->events.terminate);
    wl_signal_init(&server->events.destroy);
    wl_signal_init(&server->events.suspend);
    wl_signal_init(&server->events.resume);
    wl_signal_init(&server->events.active);

    /* use wl event source to sync these signals in multi-thread */
    server->sources.sighup =
        wl_event_loop_add_signal(server->event_loop, SIGHUP, handle_exit, server);
    server->sources.sigterm =
        wl_event_loop_add_signal(server->event_loop, SIGTERM, handle_exit, server);

    dbus_context_create(server);
    dbus_match_system_signal("org.freedesktop.login1", "/org/freedesktop/login1",
                             "org.freedesktop.login1.Manager", "PrepareForSleep", prepare_for_sleep,
                             server);

    server->queue = queue_create(64, 4, server);

    config_manager_create(server);
    security_manager_create(server);
    theme_manager_create(server);
    gxde_identifier_create(server);
    app_id_resolver_manager_create(server);

    if (!wlroots_server_init(server)) {
        return false;
    }

    output_manager_create(server);
    struct input_manager *input = input_manager_create(server);
    view_manager_create(server);
    if (input) {
        ai_input_use_create(server, input);
    }
    xwayland_server_create(server);

    effect_manager_create(server);
    plugin_manager_create(server);

    server->ready = true;
    wl_signal_emit_mutable(&server->events.ready, NULL);

    return true;
}

bool server_start(struct server *server)
{
    /* Add a Unix socket to the Wayland display. */
    const char *socket = wl_display_add_socket_auto(server->display);
    if (!socket) {
        kywc_log_errno(KYWC_FATAL, "unable to open wayland socket");
        return false;
    }

    if (setenv("WAYLAND_DISPLAY", socket, true) < 0) {
        kywc_log_errno(KYWC_ERROR, "unable to set WAYLAND_DISPLAY");
    } else {
        kywc_log(KYWC_DEBUG, "WAYLAND_DISPLAY=%s", socket);
    }

    if (setenv("DDE_CURRENT_COMPOSITOR", "flakewm", true) < 0) {
        kywc_log_errno(KYWC_ERROR, "unable to set DDE_CURRENT_COMPOSITOR");
    } else {
        kywc_log(KYWC_DEBUG, "DDE_CURRENT_COMPOSITOR=flakewm");
    }

    if (!wlr_backend_start(server->backend)) {
        kywc_log(KYWC_FATAL, "unable to start the wlroots backend");
        return false;
    }

    server->start = true;
    wl_signal_emit_mutable(&server->events.start, NULL);

    return true;
}

void server_run(struct server *server)
{
    kywc_log(KYWC_INFO, "Running wayland compositor on wayland display '%s'",
             getenv("WAYLAND_DISPLAY"));
    wl_display_run(server->display);
}

void server_finish(struct server *server)
{
    uint32_t start = current_time_msec();
    server->terminate = true;
    kywc_log(KYWC_SILENT, "Shutdown: notifying subsystems");

    wl_event_source_remove(server->sources.sighup);
    wl_event_source_remove(server->sources.sigterm);

    wl_signal_emit_mutable(&server->events.terminate, NULL);

    kywc_log(KYWC_SILENT, "Shutdown +%u ms: joining workers", current_time_msec() - start);
    queue_destroy(server->queue);

    /* Stop the Xwayland server before disconnecting clients. Otherwise its
     * client-destroy handler interprets logout as a crash and can restart it. */
    kywc_log(KYWC_SILENT, "Shutdown +%u ms: stopping Xwayland", current_time_msec() - start);
    xwayland_server_destroy();
    kywc_log(KYWC_SILENT, "Shutdown +%u ms: disconnecting clients", current_time_msec() - start);
    wl_display_destroy_clients(server->display);

    /* Output removal can schedule delayed global destruction. Do it before
     * display.destroy is emitted, not from event_loop.destroy after that signal,
     * otherwise these newly registered cleanup listeners can never run. */
    kywc_log(KYWC_SILENT, "Shutdown +%u ms: destroying backends", current_time_msec() - start);
    wlr_backend_destroy(server->backend);
    server->backend = NULL;
    server->headless_backend = NULL;

    kywc_log(KYWC_SILENT, "Shutdown +%u ms: destroying display/session", current_time_msec() - start);
    wl_display_destroy(server->display);

    /* call all server_destroy listeners */
    kywc_log(KYWC_SILENT, "Shutdown +%u ms: destroying services", current_time_msec() - start);
    wl_signal_emit_mutable(&server->events.destroy, NULL);

    /* scene may be NULL when server_init failed */
    kywc_log(KYWC_SILENT, "Shutdown +%u ms: destroying scene/renderer", current_time_msec() - start);
    if (server->scene) {
        ky_scene_node_destroy(&server->scene->tree.node);
    }
    /* The display owns the output layout since wlroots 0.18. */
    wlr_allocator_destroy(server->allocator);
    wlr_renderer_destroy(server->renderer);
    /* free memory in fontconfig */
    pango_cairo_font_map_set_default(NULL);
    FcFini();

    kywc_log(KYWC_SILENT, "flakewm finished in %u ms...\n", current_time_msec() - start);
}
