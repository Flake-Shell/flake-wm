// SPDX-FileCopyrightText: 2026 GXDE OS Team
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <wayland-client.h>

#include "gxde-ai-input-use-v1-client-protocol.h"
#include "nls.h"

enum result {
    APPROVED = 0,
    CONNECTION_ERROR = 1,
    UNAVAILABLE = 2,
    DENIED = 3,
    TIMED_OUT = 4,
    BUSY = 5,
    INACTIVE = 6,
    REVOKED = 7,
};

struct request {
    struct gxde_ai_input_use_manager_v1 *manager;
    bool finished;
    bool wait;
    enum result result;
};

static void print_status(const char *status, const char *message)
{
    printf("[%s] %s\n", status, message);
    fflush(stdout);
}

static enum result report(enum result result, const char *status, const char *message)
{
    print_status(status, message);
    return result;
}

static void registry_global(void *data, struct wl_registry *registry, uint32_t name,
                            const char *interface, uint32_t version)
{
    struct request *request = data;
    if (strcmp(interface, gxde_ai_input_use_manager_v1_interface.name) == 0) {
        request->manager =
            wl_registry_bind(registry, name, &gxde_ai_input_use_manager_v1_interface, 1);
    }
}

static void registry_global_remove(void *data, struct wl_registry *registry, uint32_t name)
{
}

static void session_ready(void *data, struct gxde_ai_input_use_session_v1 *session, uint32_t seat)
{
    struct request *request = data;
    request->finished = !request->wait;
    request->result = report(APPROVED, "APPROVED", tr("The user allowed this AI control session."));
}

static void session_position(void *data, struct gxde_ai_input_use_session_v1 *session,
                             wl_fixed_t x, wl_fixed_t y)
{
}

static void session_closed(void *data, struct gxde_ai_input_use_session_v1 *session, uint32_t reason)
{
    struct request *request = data;
    request->finished = true;

    switch (reason) {
    case GXDE_AI_INPUT_USE_SESSION_V1_CLOSE_REASON_DENIED:
        request->result = report(DENIED, "DENIED", tr("The user denied the AI control request."));
        break;
    case GXDE_AI_INPUT_USE_SESSION_V1_CLOSE_REASON_TIMED_OUT:
        request->result = report(TIMED_OUT, "TIMED_OUT", tr("The request expired without a response."));
        break;
    case GXDE_AI_INPUT_USE_SESSION_V1_CLOSE_REASON_BUSY:
        request->result = report(BUSY, "BUSY",
                                 tr("Another AI control request or session is in progress."));
        break;
    case GXDE_AI_INPUT_USE_SESSION_V1_CLOSE_REASON_INACTIVE:
        request->result = report(INACTIVE, "INACTIVE",
                                 tr("The desktop is locked or inactive."));
        break;
    case GXDE_AI_INPUT_USE_SESSION_V1_CLOSE_REASON_REVOKED:
        request->result = report(REVOKED, "REVOKED",
                                 tr("The user ended the AI control session."));
        break;
    case GXDE_AI_INPUT_USE_SESSION_V1_CLOSE_REASON_UNAVAILABLE:
        request->result = report(UNAVAILABLE, "UNAVAILABLE",
                                 tr("AI control is unavailable on this desktop."));
        break;
    default:
        request->result = report(CONNECTION_ERROR, "UNKNOWN_REASON",
                                 tr("The compositor returned an unknown result."));
        break;
    }
}

int main(int argc, char **argv)
{
#if HAVE_NLS
    setlocale(LC_ALL, "");
    bindtextdomain(GETTEXT_PACKAGE, LOCALEDIR);
    textdomain(GETTEXT_PACKAGE);
#endif
    const bool wait = argc == 2 && strcmp(argv[1], "--wait") == 0;
    if (argc != 1 && !wait) {
        fprintf(stderr, "%s [--wait]\n", argv[0]);
        return CONNECTION_ERROR;
    }

    struct wl_display *display = wl_display_connect(NULL);
    if (!display) {
        return report(CONNECTION_ERROR, "CONNECTION_ERROR",
                      tr("Cannot connect to the Wayland desktop."));
    }

    struct request request = { .wait = wait };
    enum result result;
    struct wl_registry *registry = wl_display_get_registry(display);
    const struct wl_registry_listener registry_listener = {
        .global = registry_global,
        .global_remove = registry_global_remove,
    };
    wl_registry_add_listener(registry, &registry_listener, &request);

    if (wl_display_roundtrip(display) < 0) {
        result = report(CONNECTION_ERROR, "CONNECTION_ERROR", tr("The Wayland connection closed."));
    } else if (!request.manager) {
        result = report(UNAVAILABLE, "UNAVAILABLE",
                                 tr("AI control is unavailable on this desktop."));
    } else {
        const struct gxde_ai_input_use_session_v1_listener session_listener = {
            .ready = session_ready,
            .position = session_position,
            .closed = session_closed,
        };
        struct gxde_ai_input_use_session_v1 *session =
            gxde_ai_input_use_manager_v1_create_session(request.manager);
        if (!session) {
            result = report(CONNECTION_ERROR, "CONNECTION_ERROR",
                            tr("Could not send the AI control request."));
        } else {
            gxde_ai_input_use_session_v1_add_listener(session, &session_listener, &request);
            print_status("PENDING", tr("Waiting for your permission to use AI control."));
            while (!request.finished && wl_display_dispatch(display) >= 0) {
            }
            result = request.finished
                         ? request.result
                         : report(CONNECTION_ERROR, "CONNECTION_ERROR",
                                  tr("The Wayland connection closed."));
            gxde_ai_input_use_session_v1_destroy(session);
        }
    }

    if (request.manager) {
        gxde_ai_input_use_manager_v1_destroy(request.manager);
    }
    wl_registry_destroy(registry);
    wl_display_flush(display);
    wl_display_disconnect(display);
    return result;
}
