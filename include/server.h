// SPDX-FileCopyrightText: 2023 KylinSoft Co., Ltd.
//
// SPDX-License-Identifier: GPL-1.0-or-later

#ifndef _SERVER_H_
#define _SERVER_H_

#include <wayland-server-core.h>

#include "scene/scene.h"
#include "util/queue.h"

struct server {
    struct wl_display *display;
    struct wl_event_loop *event_loop;
    bool ready, start, terminate, active;

    struct {
        bool enable_xwayland;
        bool log_to_file;
        bool log_in_realtime;
        /* Mutual binding, living and dying together */
        bool binding_session;
        /* --no-default-keybind: register no key bindings at startup */
        bool no_default_keybind;
        /** Select the Material Shell interfaces at startup. */
        bool use_material_shell;
        /* --emergency-term-keybind: Win+q opens a terminal */
        bool emergency_term_keybind;
        /* --hypr-unix-socket-sim-enable: Hyprland-compatible IPC sockets */
        bool enable_hypr_unix_socket_sim;
        /* --gxde-lsg-immersive: no shortcut fires, implies no_default_keybind */
        bool lsg_immersive;
        /* --lsg-immersive-client: nested in a --gxde-lsg-immersive host, ask it through
         * dde_shell to undecorate the host windows and make them fullscreen */
        bool lsg_immersive_client;
    } options;

    struct {
        struct wl_signal ready;
        struct wl_signal start;
        struct wl_signal terminate;
        /* must use server_add_destroy_listener */
        struct wl_signal destroy;
        struct wl_signal suspend;
        struct wl_signal resume;
        struct wl_signal active;
    } events;

    struct {
        /* exit signal sources */
        struct wl_event_source *sighup;
        struct wl_event_source *sigterm;
    } sources;

    struct wlr_session *session;
    struct wl_listener session_active;
    struct wl_listener session_destroy;

    struct wlr_renderer *renderer;
    struct wl_listener renderer_lost;
    struct wl_listener renderer_destroy;
    struct wlr_allocator *allocator;
    struct wlr_backend *backend;
    struct wlr_linux_dmabuf_v1 *linux_dmabuf_v1;
    /* create for the virtual output */
    struct wlr_backend *headless_backend;
    struct wlr_compositor *compositor;
    struct wlr_content_type_manager_v1 *content_type_manager;

    struct ky_scene *scene;
    struct ky_scene_output_layout *scene_layout;
    struct wlr_output_layout *layout;

    struct queue *queue;

    const char *session_process;
    pid_t session_pid;

    unsigned vtnr;
};

bool server_init(struct server *server);

bool server_start(struct server *server);

void server_run(struct server *server);

void server_finish(struct server *server);

/**
 * first-in last-out signal for server finish
 */
void server_add_destroy_listener(struct server *server, struct wl_listener *listener);

#endif /* _SERVER_H_ */
