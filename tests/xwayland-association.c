// SPDX-FileCopyrightText: CharOfString <root@charofstring.cc>
//
// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * X11 client test for the XWM association changes in wlroots 0.20.3.
 *
 * ee497c4c: Xwayland may commit a buffer before XWM associates the window
 * with its wl_surface. XWM now maps such a surface right after association,
 * and flakewm must have its map listener installed by then. XWM lists a
 * window in _NET_CLIENT_LIST from the same map signal that reaches flakewm,
 * so every window must appear there after it is mapped, and leave it after
 * it is unmapped. A window that stays unmapped makes the test fail.
 *
 * afaddba1: XWM reads _NET_WM_WINDOW_OPACITY during association, so the
 * windows set it before they are mapped and change it while mapped.
 *
 * The last part converts windows between managed and override-redirect and
 * destroys them while mapped, then checks that a new window still maps.
 */

#define _POSIX_C_SOURCE 200809L
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <xcb/xcb.h>

static xcb_connection_t *connection;
static xcb_screen_t *screen;
static xcb_atom_t client_list_atom;
static xcb_atom_t active_window_atom;
static xcb_atom_t opacity_atom;

/** Returns the atom for name, or XCB_ATOM_NONE. */
static xcb_atom_t intern_atom(const char *name)
{
    xcb_intern_atom_reply_t *reply = xcb_intern_atom_reply(
        connection, xcb_intern_atom(connection, 0, strlen(name), name), NULL);
    xcb_atom_t atom = reply ? reply->atom : XCB_ATOM_NONE;
    free(reply);
    return atom;
}

/** Sets _NET_WM_WINDOW_OPACITY, where opacity is between 0 and 1. */
static void set_opacity(xcb_window_t window, double opacity)
{
    uint32_t value = (uint32_t)(opacity * UINT32_MAX);
    xcb_change_property(connection, XCB_PROP_MODE_REPLACE, window, opacity_atom,
                        XCB_ATOM_CARDINAL, 32, 1, &value);
}

/**
 * Creates an unmapped window. A negative opacity leaves the property unset.
 * The background pixel is needed, or Xwayland never commits a buffer.
 */
static xcb_window_t create_window(int16_t x, int16_t y, bool override_redirect,
                                  double opacity)
{
    xcb_window_t window = xcb_generate_id(connection);
    uint32_t values[] = { screen->white_pixel, override_redirect ? 1 : 0,
                          XCB_EVENT_MASK_STRUCTURE_NOTIFY };
    xcb_create_window(connection, XCB_COPY_FROM_PARENT, window, screen->root, x, y, 160, 100,
                      0, XCB_WINDOW_CLASS_INPUT_OUTPUT, screen->root_visual,
                      XCB_CW_BACK_PIXEL | XCB_CW_OVERRIDE_REDIRECT | XCB_CW_EVENT_MASK,
                      values);
    if (opacity >= 0) {
        set_opacity(window, opacity);
    }
    return window;
}

/** Returns true if window is in the _NET_CLIENT_LIST of the root window. */
static bool in_client_list(xcb_window_t window)
{
    xcb_get_property_reply_t *reply = xcb_get_property_reply(
        connection,
        xcb_get_property(connection, 0, screen->root, client_list_atom, XCB_ATOM_WINDOW, 0,
                         4096),
        NULL);
    if (!reply) {
        return false;
    }
    bool found = false;
    const xcb_window_t *windows = xcb_get_property_value(reply);
    int count = xcb_get_property_value_length(reply) / (int)sizeof(xcb_window_t);
    for (int i = 0; i < count; i++) {
        if (windows[i] == window) {
            found = true;
            break;
        }
    }
    free(reply);
    return found;
}

/** Returns the _NET_ACTIVE_WINDOW of the root window, or XCB_WINDOW_NONE. */
static xcb_window_t active_window(void)
{
    xcb_get_property_reply_t *reply = xcb_get_property_reply(
        connection,
        xcb_get_property(connection, 0, screen->root, active_window_atom, XCB_ATOM_ANY, 0, 1),
        NULL);
    xcb_window_t window = XCB_WINDOW_NONE;
    if (reply && xcb_get_property_value_length(reply) == (int)sizeof(xcb_window_t)) {
        window = *(const xcb_window_t *)xcb_get_property_value(reply);
    }
    free(reply);
    return window;
}

/** Drops queued X events. The test only polls properties. */
static void drain_events(void)
{
    xcb_generic_event_t *event;
    while ((event = xcb_poll_for_event(connection))) {
        free(event);
    }
}

/** Waits up to five seconds until the listed state of window is listed. */
static bool wait_listed(xcb_window_t window, bool listed)
{
    for (int i = 0; i < 1000; i++) {
        if (in_client_list(window) == listed) {
            return true;
        }
        drain_events();
        const struct timespec delay = { .tv_sec = 0, .tv_nsec = 5000000 };
        nanosleep(&delay, NULL);
    }
    return false;
}

/**
 * Waits up to five seconds until window is the active window. flakewm
 * activates a managed window from its own map handler, so this fails if the
 * map signal reached XWM but not flakewm.
 */
static bool wait_active(xcb_window_t window)
{
    for (int i = 0; i < 1000; i++) {
        if (active_window() == window) {
            return true;
        }
        drain_events();
        const struct timespec delay = { .tv_sec = 0, .tv_nsec = 5000000 };
        nanosleep(&delay, NULL);
    }
    return false;
}

/** Maps, remaps and unmaps managed and override-redirect windows. */
static bool test_map_cycles(int rounds)
{
    for (int i = 0; i < rounds; i++) {
        xcb_window_t managed = create_window((int16_t)(10 + i % 50), 10, false, (i % 5) / 4.0);
        xcb_window_t popup = create_window(300, (int16_t)(40 + i % 30), true, 0.5);
        xcb_map_window(connection, managed);
        xcb_map_window(connection, popup);
        if (i % 2 == 0) {
            /* Quick unmap and remap, before the first map is processed. */
            xcb_unmap_window(connection, managed);
            xcb_unmap_window(connection, popup);
            xcb_map_window(connection, managed);
            xcb_map_window(connection, popup);
        }
        xcb_flush(connection);

        if (!wait_listed(managed, true) || !wait_listed(popup, true)) {
            fprintf(stderr, "round %d: a window was never mapped\n", i);
            return false;
        }
        if (!wait_active(managed)) {
            fprintf(stderr, "round %d: flakewm never activated the mapped window\n", i);
            return false;
        }

        /* Opacity changes and deletion while mapped. */
        set_opacity(managed, 0.25);
        set_opacity(popup, 0.0);
        xcb_delete_property(connection, managed, opacity_atom);

        xcb_unmap_window(connection, managed);
        xcb_unmap_window(connection, popup);
        xcb_flush(connection);
        if (!wait_listed(managed, false) || !wait_listed(popup, false)) {
            fprintf(stderr, "round %d: a window was never unmapped\n", i);
            return false;
        }
        xcb_destroy_window(connection, managed);
        xcb_destroy_window(connection, popup);
        xcb_flush(connection);
    }
    return true;
}

/** Converts windows between managed and override-redirect, destroys them mapped. */
static bool test_conversions(int rounds)
{
    const uint32_t on = 1;
    const uint32_t off = 0;
    for (int i = 0; i < rounds; i++) {
        xcb_window_t a = create_window(20, 20, false, 0.8);
        xcb_window_t b = create_window(200, 60, true, 0.3);
        xcb_map_window(connection, a);
        xcb_map_window(connection, b);
        xcb_flush(connection);

        xcb_unmap_window(connection, a);
        xcb_unmap_window(connection, b);
        xcb_change_window_attributes(connection, a, XCB_CW_OVERRIDE_REDIRECT, &on);
        xcb_change_window_attributes(connection, b, XCB_CW_OVERRIDE_REDIRECT, &off);
        set_opacity(a, 0.75);
        set_opacity(b, 0.1);
        xcb_map_window(connection, a);
        xcb_map_window(connection, b);
        /* X allows changing the attribute while mapped. */
        xcb_change_window_attributes(connection, a, XCB_CW_OVERRIDE_REDIRECT, &off);
        const uint32_t geometry[] = { 50, 50, 180 + i % 40, 120 };
        xcb_configure_window(connection, b,
                             XCB_CONFIG_WINDOW_X | XCB_CONFIG_WINDOW_Y |
                                 XCB_CONFIG_WINDOW_WIDTH | XCB_CONFIG_WINDOW_HEIGHT,
                             geometry);
        if (i % 2 == 0) {
            xcb_flush(connection);
            const struct timespec delay = { .tv_sec = 0, .tv_nsec = 3000000 };
            nanosleep(&delay, NULL);
        }
        xcb_destroy_window(connection, a);
        xcb_destroy_window(connection, b);
        xcb_flush(connection);
        drain_events();
        if (xcb_connection_has_error(connection)) {
            fprintf(stderr, "round %d: X connection error\n", i);
            return false;
        }
    }

    /* The compositor must still map new windows. */
    xcb_window_t last = create_window(100, 100, false, 0.6);
    xcb_map_window(connection, last);
    xcb_flush(connection);
    if (!wait_listed(last, true) || !wait_active(last)) {
        fprintf(stderr, "a window created after the conversions was never mapped\n");
        return false;
    }
    xcb_destroy_window(connection, last);
    return true;
}

int main(void)
{
    if (!getenv("DISPLAY")) {
        fprintf(stderr, "DISPLAY is not set by the compositor\n");
        return 1;
    }
    connection = xcb_connect(NULL, NULL);
    if (xcb_connection_has_error(connection)) {
        fprintf(stderr, "cannot connect to %s\n", getenv("DISPLAY"));
        return 1;
    }
    screen = xcb_setup_roots_iterator(xcb_get_setup(connection)).data;
    client_list_atom = intern_atom("_NET_CLIENT_LIST");
    active_window_atom = intern_atom("_NET_ACTIVE_WINDOW");
    opacity_atom = intern_atom("_NET_WM_WINDOW_OPACITY");

    bool ok = test_map_cycles(80) && test_conversions(60);
    xcb_disconnect(connection);
    if (!ok) {
        return 1;
    }
    printf("xwayland-association: ok\n");
    return 0;
}
