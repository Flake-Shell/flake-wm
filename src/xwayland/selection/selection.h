// Copyright (C) 2026 CharOfString <root@charofstring.cc>
// Original C source copyright (C) 2025 KylinSoft Co., Ltd.
//
// This program is free software: you can redistribute it and/or modify it under
// the terms of the GNU General Public License as published by the Free Software
// Foundation, either version 3 of the License, or (at your option) any later
// version.
//
// This program is distributed in the hope that it will be useful, but WITHOUT
// ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS
// FOR A PARTICULAR PURPOSE. See the GNU General Public License for more
// details.
//
// You should have received a copy of the GNU General Public License along with
// this program. If not, see <https://www.gnu.org/licenses/>.
// -----------------------------------------------------------------------------
// X11 selection handling that runs before XWM sees an event: the guards that
// keep XWM from converting a selection back to itself, and the X11 to Wayland
// drag transfers. Implemented in C++, called from the C Xwayland code, hence
// the C linkage and the C names.

#ifndef SRC_XWAYLAND_SELECTION_SELECTION_H_
#define SRC_XWAYLAND_SELECTION_SELECTION_H_

#include <xcb/xcb.h>

#ifdef __cplusplus
extern "C" {
#else
#include <stdbool.h>
#endif

// The C compositor's types and names, hence the NOLINTs.

// NOLINTNEXTLINE(readability-identifier-naming)
struct kywc_box;
// NOLINTNEXTLINE(readability-identifier-naming)
struct xwayland_data_transfer;
// NOLINTNEXTLINE(readability-identifier-naming)
struct xwayland_drag_x11;
// NOLINTNEXTLINE(readability-identifier-naming)
struct xwayland_server;

/// Creates the selection state of xwayland, kept in xwayland->selection.
/// Returns false if it could not be allocated.
// NOLINTNEXTLINE(readability-identifier-naming)
bool xwayland_selection_create(struct xwayland_server* xwayland);

/// Destroys the state made by xwayland_selection_create().
// NOLINTNEXTLINE(readability-identifier-naming)
void xwayland_selection_destroy(struct xwayland_server* xwayland);

/// Forgets what was learned from the X connection, which has gone away.
// NOLINTNEXTLINE(readability-identifier-naming)
void xwayland_selection_reset(struct xwayland_server* xwayland);

/// Handles a selection related X event before XWM does. Returns 1 if XWM must
/// not see the event, 0 otherwise.
// NOLINTNEXTLINE(readability-identifier-naming)
int xwayland_handle_selection_event(struct xwayland_server* xwayland,
                                    xcb_generic_event_t* event);

/// Creates an unmapped, input-only, XDND aware window that catches X11 drags.
// NOLINTNEXTLINE(readability-identifier-naming)
void xwayland_create_seletion_window(struct xwayland_server* xwayland,
                                     xcb_window_t* window, int16_t x, int16_t y,
                                     uint16_t width, uint16_t height);

/// Maps the window over box and raises it, or unmaps it. box may be NULL
/// when unmapping.
// NOLINTNEXTLINE(readability-identifier-naming)
void xwayland_map_selection_window(struct xwayland_server* xwayland,
                                   xcb_window_t window, struct kywc_box* box,
                                   bool map);

/// Starts a transfer of mime_type from the X11 drag source into fd. The
/// transfer owns fd. Returns NULL if it could not be allocated.
// NOLINTNEXTLINE(readability-identifier-naming)
struct xwayland_data_transfer* xwayland_data_transfer_create(
    struct xwayland_drag_x11* drag_x11, const char* mime_type, int fd);

/// Ends the transfer and closes its fd.
// NOLINTNEXTLINE(readability-identifier-naming)
void xwayland_data_transfer_destroy(struct xwayland_data_transfer* transfer);

#ifdef __cplusplus
}  // extern "C"
#endif

#endif  // SRC_XWAYLAND_SELECTION_SELECTION_H_
