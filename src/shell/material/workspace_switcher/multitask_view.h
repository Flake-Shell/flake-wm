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
// The multitask view (Win+Tab, Win+S): a compositor-native port of Deepin
// KWin's multitask view, with the workspaces on top and the windows of the
// current workspace below. Implemented in C++, called from the C view
// manager, hence the C linkage and the C names.

#ifndef SRC_SHELL_GXDE_MULTITASKING_MULTITASK_VIEW_MULTITASK_VIEW_H_
#define SRC_SHELL_GXDE_MULTITASKING_MULTITASK_VIEW_MULTITASK_VIEW_H_

#ifdef __cplusplus
extern "C" {
#else
#include <stdbool.h>
#endif

// NOLINTNEXTLINE(readability-identifier-naming): the C type
struct view_manager;

/// Creates the multitask view and binds its shortcuts. It is destroyed when
/// the server terminates. Returns false if it could not be created.
// NOLINTNEXTLINE(readability-identifier-naming): the C name
bool multitask_view_create(struct view_manager* view_manager);

/// Shows the multitask view, or hides it if it is shown. Returns false if it
/// was not created.
// NOLINTNEXTLINE(readability-identifier-naming): the C name
bool multitask_view_toggle(void);

#ifdef __cplusplus
}  // extern "C"
#endif

#endif  // SRC_SHELL_GXDE_MULTITASKING_MULTITASK_VIEW_MULTITASK_VIEW_H_
