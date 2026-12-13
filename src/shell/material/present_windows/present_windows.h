// Copyright (C) 2026 CharOfString <root@charofstring.cc>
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
// The Present Windows effect (ExposeAll, Win+A): a compositor-native adapter
// of GXDE KWin's effect. Implemented in C++, called from the C view manager
// and the GXDE portal, hence the C linkage and the C names.

#ifndef SRC_SHELL_GXDE_MULTITASKING_PRESENT_WINDOWS_PRESENT_WINDOWS_H_
#define SRC_SHELL_GXDE_MULTITASKING_PRESENT_WINDOWS_PRESENT_WINDOWS_H_

#ifdef __cplusplus
#include <cstddef>
extern "C" {
#else
#include <stdbool.h>
#include <stddef.h>
#endif

// NOLINTNEXTLINE(readability-identifier-naming): the C type
struct kywc_box;
// NOLINTNEXTLINE(readability-identifier-naming): the C type
struct view;
// NOLINTNEXTLINE(readability-identifier-naming): the C type
struct view_manager;

/// Creates the effect and binds its shortcut. It is destroyed when the server
/// terminates. Returns false if it could not be created.
// NOLINTNEXTLINE(readability-identifier-naming): the C name
bool present_windows_create(struct view_manager* view_manager);

/// Presents every window, or ends the effect if it is shown. Returns false if
/// the effect was not created.
// NOLINTNEXTLINE(readability-identifier-naming): the C name
bool present_windows_toggle(void);

/// Presents only the views with the given uuids, used by the dock when the
/// user scrolls on an application icon. Repeating the same request keeps the
/// current grid, so that a wheel event does not restart the animation. A
/// different group replaces the grid in place. An empty list is invalid, use
/// present_windows_toggle() to present every window.
// NOLINTNEXTLINE(readability-identifier-naming): the C name
bool present_windows_show_uuids(const char* const* uuids, size_t count);

/// Shows the effect for a drag and drop "portal". It looks the same, but it
/// takes no grabs, so the drag keeps the pointer, and the caller drives the
/// drag focus. Returns false if the effect could not be shown.
// NOLINTNEXTLINE(readability-identifier-naming): the C name
bool present_windows_portal_begin(void);

/// Ends the effect if it was shown by present_windows_portal_begin().
// NOLINTNEXTLINE(readability-identifier-naming): the C name
void present_windows_portal_end(void);

/// Returns true while the effect is shown as a portal.
// NOLINTNEXTLINE(readability-identifier-naming): the C name
bool present_windows_portal_active(void);

/// Returns true if the output-local point is in the windows of the portal,
/// with a margin.
// NOLINTNEXTLINE(readability-identifier-naming): the C name
bool present_windows_portal_in_area(int x, int y);

/// Keeps the given box, in layout coordinates, free of windows when the
/// effect is shown as a portal, so that the portal panel stays usable.
// NOLINTNEXTLINE(readability-identifier-naming): the C name
void present_windows_portal_set_reserved(int x, int y, int w, int h);

/// Returns the view under the layout point, and the point in view-local
/// coordinates through sx and sy, which may be NULL. Returns NULL if there is
/// none.
// NOLINTNEXTLINE(readability-identifier-naming): the C name
struct view* present_windows_portal_view_at(double lx, double ly, double* sx,
                                            double* sy);

/// Returns the number of windows that the effect shows.
// NOLINTNEXTLINE(readability-identifier-naming): the C name
size_t present_windows_portal_item_count(void);

/// Returns the view of window index, and its box in layout coordinates
/// through box, which may be NULL. Returns NULL if there is none, or if it is
/// being destroyed.
// NOLINTNEXTLINE(readability-identifier-naming): the C name
struct view* present_windows_portal_item(size_t index, struct kywc_box* box);

#ifdef __cplusplus
}  // extern "C"
#endif

#endif  // SRC_SHELL_GXDE_MULTITASKING_PRESENT_WINDOWS_PRESENT_WINDOWS_H_
