// SPDX-FileCopyrightText: 2026 GXDE OS Team
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include <linux/input-event-codes.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <wayland-client.h>

#include "ext-session-lock-v1-client-protocol.h"
#include "gxde-ai-input-use-v1-client-protocol.h"
#include "wlr-virtual-pointer-unstable-v1-client-protocol.h"
#include "xdg-shell-client-protocol.h"

#define CHECK(condition)                                                                           \
    do {                                                                                           \
        if (!(condition)) {                                                                        \
            fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition);                          \
            exit(EXIT_FAILURE);                                                                    \
        }                                                                                          \
    } while (0)

struct connection {
    struct wl_display *display;
    struct wl_registry *registry;
    struct gxde_ai_input_use_manager_v1 *manager;
    struct ext_session_lock_manager_v1 *lock_manager;
    struct wl_compositor *compositor;
    struct zwlr_virtual_pointer_manager_v1 *virtual_pointer;
    struct wl_shm *shm;
    struct xdg_wm_base *shell;
    uint32_t default_seat, latest_seat, removed;
};

struct session_state {
    uint32_t seat;
    wl_fixed_t x, y;
    int reason;
};

struct target {
    bool configured, pointer_entered, keyboard_entered;
    unsigned buttons, keys, scrolls;
};

static void registry_global(void *data, struct wl_registry *registry, uint32_t name,
                            const char *interface, uint32_t version)
{
    struct connection *connection = data;
    if (!strcmp(interface, gxde_ai_input_use_manager_v1_interface.name)) {
        connection->manager =
            wl_registry_bind(registry, name, &gxde_ai_input_use_manager_v1_interface, 1);
    } else if (!strcmp(interface, ext_session_lock_manager_v1_interface.name)) {
        connection->lock_manager =
            wl_registry_bind(registry, name, &ext_session_lock_manager_v1_interface, 1);
    } else if (!strcmp(interface, wl_compositor_interface.name)) {
        connection->compositor = wl_registry_bind(registry, name, &wl_compositor_interface, 1);
    } else if (!strcmp(interface, zwlr_virtual_pointer_manager_v1_interface.name)) {
        connection->virtual_pointer =
            wl_registry_bind(registry, name, &zwlr_virtual_pointer_manager_v1_interface, 1);
    } else if (!strcmp(interface, wl_shm_interface.name)) {
        connection->shm = wl_registry_bind(registry, name, &wl_shm_interface, 1);
    } else if (!strcmp(interface, xdg_wm_base_interface.name)) {
        connection->shell = wl_registry_bind(registry, name, &xdg_wm_base_interface, 1);
    } else if (!strcmp(interface, wl_seat_interface.name)) {
        if (!connection->default_seat) {
            connection->default_seat = name;
        }
        connection->latest_seat = name;
    }
}

static void registry_remove(void *data, struct wl_registry *registry, uint32_t name)
{
    struct connection *connection = data;
    connection->removed = name;
}

static const struct wl_registry_listener registry_listener = {
    .global = registry_global,
    .global_remove = registry_remove,
};

static void connect_to_compositor(struct connection *connection, const char *socket)
{
    connection->display = wl_display_connect(socket);
    CHECK(connection->display);
    connection->registry = wl_display_get_registry(connection->display);
    wl_registry_add_listener(connection->registry, &registry_listener, connection);
    CHECK(wl_display_roundtrip(connection->display) >= 0);
}

static void disconnect_from_compositor(struct connection *connection)
{
    if (connection->manager) {
        gxde_ai_input_use_manager_v1_destroy(connection->manager);
    }
    ext_session_lock_manager_v1_destroy(connection->lock_manager);
    xdg_wm_base_destroy(connection->shell);
    zwlr_virtual_pointer_manager_v1_destroy(connection->virtual_pointer);
    wl_shm_destroy(connection->shm);
    wl_compositor_destroy(connection->compositor);
    wl_registry_destroy(connection->registry);
    wl_display_disconnect(connection->display);
}

static void session_ready(void *data, struct gxde_ai_input_use_session_v1 *session, uint32_t seat)
{
    struct session_state *state = data;
    state->seat = seat;
}

static void session_position(void *data, struct gxde_ai_input_use_session_v1 *session,
                             wl_fixed_t x, wl_fixed_t y)
{
    struct session_state *state = data;
    state->x = x;
    state->y = y;
}

static void session_closed(void *data, struct gxde_ai_input_use_session_v1 *session, uint32_t reason)
{
    struct session_state *state = data;
    state->reason = reason;
}

static const struct gxde_ai_input_use_session_v1_listener session_listener = {
    .ready = session_ready,
    .position = session_position,
    .closed = session_closed,
};

static struct gxde_ai_input_use_session_v1 *create_session(struct connection *connection,
                                                          struct session_state *state)
{
    *state = (struct session_state){ .reason = -1 };
    struct gxde_ai_input_use_session_v1 *session =
        gxde_ai_input_use_manager_v1_create_session(connection->manager);
    gxde_ai_input_use_session_v1_add_listener(session, &session_listener, state);
    CHECK(wl_display_roundtrip(connection->display) >= 0);
    return session;
}

static void surface_configure(void *data, struct xdg_surface *surface, uint32_t serial)
{
    struct target *target = data;
    xdg_surface_ack_configure(surface, serial);
    target->configured = true;
}

static const struct xdg_surface_listener surface_listener = {
    .configure = surface_configure,
};

static void pointer_enter(void *data, struct wl_pointer *pointer, uint32_t serial,
                          struct wl_surface *surface, wl_fixed_t x, wl_fixed_t y)
{
    struct target *target = data;
    target->pointer_entered = true;
}

static void pointer_button(void *data, struct wl_pointer *pointer, uint32_t serial,
                           uint32_t time, uint32_t button, uint32_t state)
{
    struct target *target = data;
    CHECK(button == BTN_LEFT);
    CHECK(state == (target->buttons == 0 ? WL_POINTER_BUTTON_STATE_PRESSED
                                        : WL_POINTER_BUTTON_STATE_RELEASED));
    ++target->buttons;
}

static void pointer_axis(void *data, struct wl_pointer *pointer, uint32_t time, uint32_t axis,
                         wl_fixed_t value)
{
    struct target *target = data;
    CHECK(axis == WL_POINTER_AXIS_VERTICAL_SCROLL && value == wl_fixed_from_int(10));
    ++target->scrolls;
}

static void pointer_leave(void *data, struct wl_pointer *pointer, uint32_t serial,
                          struct wl_surface *surface)
{
}

static void pointer_motion(void *data, struct wl_pointer *pointer, uint32_t time,
                           wl_fixed_t x, wl_fixed_t y)
{
}

static const struct wl_pointer_listener pointer_listener = {
    .enter = pointer_enter,
    .leave = pointer_leave,
    .motion = pointer_motion,
    .button = pointer_button,
    .axis = pointer_axis,
};

static void keyboard_keymap(void *data, struct wl_keyboard *keyboard, uint32_t format,
                            int32_t fd, uint32_t size)
{
    CHECK(format == WL_KEYBOARD_KEYMAP_FORMAT_XKB_V1 && size > 0);
    close(fd);
}

static void keyboard_enter(void *data, struct wl_keyboard *keyboard, uint32_t serial,
                           struct wl_surface *surface, struct wl_array *keys)
{
    struct target *target = data;
    target->keyboard_entered = true;
}

static void keyboard_key(void *data, struct wl_keyboard *keyboard, uint32_t serial, uint32_t time,
                         uint32_t key, uint32_t state)
{
    struct target *target = data;
    CHECK(key == KEY_A);
    CHECK(state == (target->keys == 0 ? WL_KEYBOARD_KEY_STATE_PRESSED
                                      : WL_KEYBOARD_KEY_STATE_RELEASED));
    ++target->keys;
}

static void keyboard_leave(void *data, struct wl_keyboard *keyboard, uint32_t serial,
                           struct wl_surface *surface)
{
}

static void keyboard_modifiers(void *data, struct wl_keyboard *keyboard, uint32_t serial,
                               uint32_t depressed, uint32_t latched, uint32_t locked, uint32_t group)
{
}

static const struct wl_keyboard_listener keyboard_listener = {
    .keymap = keyboard_keymap,
    .enter = keyboard_enter,
    .leave = keyboard_leave,
    .modifiers = keyboard_modifiers,
    .key = keyboard_key,
};

static void move_pointer(struct zwlr_virtual_pointer_v1 *pointer, unsigned x, unsigned y,
                         unsigned time)
{
    zwlr_virtual_pointer_v1_motion_absolute(pointer, time, x, y, 1280, 720);
    zwlr_virtual_pointer_v1_frame(pointer);
}

static void send_click_button(struct zwlr_virtual_pointer_v1 *pointer, bool pressed, unsigned time)
{
    zwlr_virtual_pointer_v1_button(pointer, time, BTN_LEFT, pressed ? WL_POINTER_BUTTON_STATE_PRESSED
                                                                : WL_POINTER_BUTTON_STATE_RELEASED);
    zwlr_virtual_pointer_v1_frame(pointer);
}

static void sync_parent(struct connection *parent, struct connection *nested)
{
    CHECK(wl_display_roundtrip(parent->display) >= 0);
    /* The parent and nested compositor dispatch their display sockets independently. */
    nanosleep(&(struct timespec){ .tv_nsec = 50000000 }, NULL);
    CHECK(wl_display_roundtrip(nested->display) >= 0);
}

static struct wl_buffer *create_buffer(struct wl_shm *shm, int width, int height)
{
    FILE *file = tmpfile();
    CHECK(file);
    int fd = fileno(file);
    const int stride = width * 4;
    const int size = stride * height;
    CHECK(ftruncate(fd, size) == 0);
    struct wl_shm_pool *pool = wl_shm_create_pool(shm, fd, size);
    struct wl_buffer *buffer =
        wl_shm_pool_create_buffer(pool, 0, width, height, stride, WL_SHM_FORMAT_XRGB8888);
    wl_shm_pool_destroy(pool);
    fclose(file);
    return buffer;
}

static void test_input(struct connection *connection,
                       struct gxde_ai_input_use_session_v1 *session, struct session_state *state,
                       struct zwlr_virtual_pointer_v1 *local, struct connection *parent)
{
    if (local) {
        gxde_ai_input_use_session_v1_move(session, wl_fixed_from_int(1200), wl_fixed_from_int(32));
        gxde_ai_input_use_session_v1_button(session, BTN_LEFT,
                                            GXDE_AI_INPUT_USE_SESSION_V1_STATE_PRESSED);
        gxde_ai_input_use_session_v1_button(session, BTN_LEFT,
                                            GXDE_AI_INPUT_USE_SESSION_V1_STATE_RELEASED);
        CHECK(wl_display_roundtrip(connection->display) >= 0);
        CHECK(state->reason == -1);
    }
    struct target target = { 0 };
    struct wl_surface *surface = wl_compositor_create_surface(connection->compositor);
    struct xdg_surface *xdg_surface = xdg_wm_base_get_xdg_surface(connection->shell, surface);
    xdg_surface_add_listener(xdg_surface, &surface_listener, &target);
    struct xdg_toplevel *toplevel = xdg_surface_get_toplevel(xdg_surface);
    xdg_toplevel_set_fullscreen(toplevel, NULL);
    wl_surface_commit(surface);
    while (!target.configured) {
        CHECK(wl_display_dispatch(connection->display) >= 0);
    }
    struct wl_buffer *buffer = create_buffer(connection->shm, 1280, 720);
    wl_surface_attach(surface, buffer, 0, 0);
    wl_surface_damage(surface, 0, 0, 1280, 720);
    wl_surface_commit(surface);

    struct wl_seat *seat = wl_registry_bind(connection->registry, state->seat, &wl_seat_interface, 1);
    CHECK(wl_display_roundtrip(connection->display) >= 0);
    struct wl_pointer *pointer = wl_seat_get_pointer(seat);
    struct wl_keyboard *keyboard = wl_seat_get_keyboard(seat);
    wl_pointer_add_listener(pointer, &pointer_listener, &target);
    wl_keyboard_add_listener(keyboard, &keyboard_listener, &target);

    const wl_fixed_t x = wl_fixed_from_int(400), y = wl_fixed_from_int(300);
    gxde_ai_input_use_session_v1_move(session, x, y);
    gxde_ai_input_use_session_v1_button(session, BTN_LEFT, GXDE_AI_INPUT_USE_SESSION_V1_STATE_PRESSED);
    if (!local) {
        gxde_ai_input_use_session_v1_button(session, BTN_LEFT,
                                            GXDE_AI_INPUT_USE_SESSION_V1_STATE_RELEASED);
    }
    gxde_ai_input_use_session_v1_scroll(session, GXDE_AI_INPUT_USE_SESSION_V1_AXIS_VERTICAL,
                                      wl_fixed_from_int(10));
    gxde_ai_input_use_session_v1_key(session, KEY_A, GXDE_AI_INPUT_USE_SESSION_V1_STATE_PRESSED);
    gxde_ai_input_use_session_v1_key(session, KEY_A, GXDE_AI_INPUT_USE_SESSION_V1_STATE_PRESSED);
    CHECK(wl_display_roundtrip(connection->display) >= 0);
    CHECK(state->x == x && state->y == y);
    CHECK(target.pointer_entered && target.keyboard_entered);
    CHECK(target.buttons == (local ? 1 : 2) && target.scrolls == 1 && target.keys == 1);

    if (local) {
        /* Try the stop button from an untrusted virtual pointer on the nested seat. */
        struct zwlr_virtual_pointer_v1 *virtual =
            zwlr_virtual_pointer_manager_v1_create_virtual_pointer(connection->virtual_pointer,
                                                                  NULL);
        move_pointer(virtual, 1200, 32, 100);
        send_click_button(virtual, true, 101);
        send_click_button(virtual, false, 102);
        zwlr_virtual_pointer_v1_destroy(virtual);
        CHECK(wl_display_roundtrip(connection->display) >= 0);
        CHECK(state->reason == -1);

        /* The parent pointer arrives by the nested compositor's Wayland backend. */
        move_pointer(local, 1200, 70, 200);
        send_click_button(local, true, 201);
        move_pointer(local, 1100, 100, 202);
        send_click_button(local, false, 203);
        sync_parent(parent, connection);
        CHECK(state->reason == -1);

        move_pointer(local, 1200, 70, 210);
        send_click_button(local, true, 211);
        send_click_button(local, false, 212);
        sync_parent(parent, connection);
        CHECK(state->reason == GXDE_AI_INPUT_USE_SESSION_V1_CLOSE_REASON_REVOKED);
        CHECK(connection->removed == state->seat);

        gxde_ai_input_use_session_v1_move(session, wl_fixed_from_int(200), wl_fixed_from_int(150));
        gxde_ai_input_use_session_v1_key(session, KEY_A, GXDE_AI_INPUT_USE_SESSION_V1_STATE_PRESSED);
        CHECK(wl_display_roundtrip(connection->display) >= 0);
        CHECK(state->x == x && state->y == y);

        struct session_state next;
        struct gxde_ai_input_use_session_v1 *fresh = create_session(connection, &next);
        CHECK(next.reason == -1 && !next.seat);
        gxde_ai_input_use_session_v1_destroy(fresh);
    }

    gxde_ai_input_use_session_v1_destroy(session);
    CHECK(wl_display_roundtrip(connection->display) >= 0);
    CHECK(connection->removed == state->seat);
    CHECK(target.keys == 2 && target.buttons == 2);
    wl_pointer_destroy(pointer);
    wl_keyboard_destroy(keyboard);
    wl_seat_destroy(seat);
    xdg_toplevel_destroy(toplevel);
    xdg_surface_destroy(xdg_surface);
    wl_surface_destroy(surface);
    wl_buffer_destroy(buffer);
}

static void check_pending(struct connection *connection,
                          struct gxde_ai_input_use_session_v1 *session,
                          struct session_state *state)
{
    CHECK(state->reason == -1 && !state->seat);
    CHECK(connection->latest_seat == connection->default_seat);

    /* The English prompt centers its Allow button near (780, 460) at 1280x720. */
    gxde_ai_input_use_session_v1_move(session, wl_fixed_from_int(780), wl_fixed_from_int(460));
    gxde_ai_input_use_session_v1_button(session, BTN_LEFT, GXDE_AI_INPUT_USE_SESSION_V1_STATE_PRESSED);
    gxde_ai_input_use_session_v1_key(session, KEY_ENTER, GXDE_AI_INPUT_USE_SESSION_V1_STATE_PRESSED);

    struct zwlr_virtual_pointer_v1 *pointer =
        zwlr_virtual_pointer_manager_v1_create_virtual_pointer(connection->virtual_pointer, NULL);
    zwlr_virtual_pointer_v1_motion_absolute(pointer, 10, 780, 460, 1280, 720);
    zwlr_virtual_pointer_v1_frame(pointer);
    zwlr_virtual_pointer_v1_button(pointer, 20, BTN_LEFT, WL_POINTER_BUTTON_STATE_PRESSED);
    zwlr_virtual_pointer_v1_frame(pointer);
    zwlr_virtual_pointer_v1_button(pointer, 30, BTN_LEFT, WL_POINTER_BUTTON_STATE_RELEASED);
    zwlr_virtual_pointer_v1_frame(pointer);
    zwlr_virtual_pointer_v1_destroy(pointer);

    CHECK(wl_display_roundtrip(connection->display) >= 0);
    CHECK(state->reason == -1 && !state->seat && !state->x && !state->y);
    CHECK(connection->latest_seat == connection->default_seat);

    struct session_state busy;
    struct gxde_ai_input_use_session_v1 *other = create_session(connection, &busy);
    CHECK(busy.reason == GXDE_AI_INPUT_USE_SESSION_V1_CLOSE_REASON_BUSY);
    gxde_ai_input_use_session_v1_destroy(other);
}

static void check_lock(struct connection *connection,
                       struct gxde_ai_input_use_session_v1 *session, struct session_state *state)
{
    struct ext_session_lock_v1 *lock = ext_session_lock_manager_v1_lock(connection->lock_manager);
    CHECK(wl_display_roundtrip(connection->display) >= 0);
    CHECK(state->reason == GXDE_AI_INPUT_USE_SESSION_V1_CLOSE_REASON_INACTIVE);
    CHECK(!state->seat || connection->removed == state->seat);
    gxde_ai_input_use_session_v1_destroy(session);

    struct gxde_ai_input_use_session_v1 *other = create_session(connection, state);
    CHECK(state->reason == GXDE_AI_INPUT_USE_SESSION_V1_CLOSE_REASON_INACTIVE);
    gxde_ai_input_use_session_v1_destroy(other);
    wl_proxy_destroy((struct wl_proxy *)lock);
}

int main(int argc, char **argv)
{
    struct connection connection = { 0 };
    connect_to_compositor(&connection, NULL);
    if (argc == 2 && !strcmp(argv[1], "--disabled")) {
        CHECK(!connection.manager);
        disconnect_from_compositor(&connection);
        return EXIT_SUCCESS;
    }

    CHECK(connection.manager && connection.default_seat);
    struct session_state state;
    struct gxde_ai_input_use_session_v1 *session = create_session(&connection, &state);
    if (argc == 3 && !strcmp(argv[1], "--revoked")) {
        struct connection parent = { 0 };
        connect_to_compositor(&parent, argv[2]);
        struct zwlr_virtual_pointer_v1 *local =
            zwlr_virtual_pointer_manager_v1_create_virtual_pointer(parent.virtual_pointer, NULL);
        /* Enter the nested window before clicking its English Allow button. */
        move_pointer(local, 758, 502, 10);
        sync_parent(&parent, &connection);
        for (unsigned y = 472; y <= 532 && state.reason == -1 && !state.seat; y += 10) {
            move_pointer(local, 760, y, y);
            send_click_button(local, true, y + 1);
            send_click_button(local, false, y + 2);
            sync_parent(&parent, &connection);
        }
        CHECK(state.reason == -1 && state.seat && state.seat != connection.default_seat);
        test_input(&connection, session, &state, local, &parent);
        zwlr_virtual_pointer_v1_destroy(local);
        disconnect_from_compositor(&parent);
        disconnect_from_compositor(&connection);
        return EXIT_SUCCESS;
    }
    if (argc == 2) {
        /* For running with a parent compositor that can supply the trusted click. */
        while (state.reason == -1 && !state.seat) {
            CHECK(wl_display_dispatch(connection.display) >= 0);
        }

        if (!strcmp(argv[1], "--denied")) {
            CHECK(state.reason == GXDE_AI_INPUT_USE_SESSION_V1_CLOSE_REASON_DENIED && !state.seat);
            gxde_ai_input_use_session_v1_destroy(session);
        } else {
            CHECK(!strcmp(argv[1], "--approved"));
            CHECK(state.reason == -1 && state.seat && state.seat != connection.default_seat);
            CHECK(state.seat == connection.latest_seat && state.x > 0 && state.y > 0);
            test_input(&connection, session, &state, NULL, NULL);
        }
        disconnect_from_compositor(&connection);
        return EXIT_SUCCESS;
    }

    check_pending(&connection, session, &state);
    gxde_ai_input_use_session_v1_destroy(session);

    session = create_session(&connection, &state);
    CHECK(state.reason == -1 && !state.seat);
    check_lock(&connection, session, &state);
    disconnect_from_compositor(&connection);
    return EXIT_SUCCESS;
}
