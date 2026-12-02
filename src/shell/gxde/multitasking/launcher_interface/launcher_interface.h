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
// The com.deepin.wm D-Bus interface that the dock and the launcher use to open
// the multitask view and the Present Windows effect. Implemented in C++,
// called from the C view manager, hence the C linkage and the C name.

#ifndef SRC_SHELL_GXDE_MULTITASKING_LAUNCHER_INTERFACE_LAUNCHER_INTERFACE_H_
#define SRC_SHELL_GXDE_MULTITASKING_LAUNCHER_INTERFACE_LAUNCHER_INTERFACE_H_

#ifdef __cplusplus
extern "C" {
#else
#include <stdbool.h>
#endif

/// Registers com.deepin.wm on the session bus. Returns false if it could not.
// NOLINTNEXTLINE(readability-identifier-naming): the C name
bool multitask_launcher_interface_create(void);

#ifdef __cplusplus
}  // extern "C"
#endif

#endif  // SRC_SHELL_GXDE_MULTITASKING_LAUNCHER_INTERFACE_LAUNCHER_INTERFACE_H_
