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
// The one place where C++ sources include the compositor's C headers. Those
// headers have no extern "C" guards of their own, so their declarations get C
// linkage here. Add a header to this list when C++ code starts using it, and
// remove it once the C code behind it has been ported.

#ifndef SRC_C_COMPACT_H_
#define SRC_C_COMPACT_H_

// The renderer headers, and <wlr/render/color.h> that they include, declare
// array parameters as float m[static 9], a C99 form that C++ does not know.
// The word static is dropped while they are read. They use static nowhere
// else, and the system headers that they include come first, so that those
// never see that macro.
#include <epoxy/egl.h>
#include <epoxy/gl.h>
#include <pixman.h>
#include <stddef.h>
#include <time.h>
#include <wayland-server-core.h>
#include <wayland-server-protocol.h>
#include <xkbcommon/xkbcommon.h>

#if defined(HAVE_XWAYLAND) && HAVE_XWAYLAND
// <wlr/xwayland.h> has a struct member named class, which is renamed below
// while it is read. The system headers that it includes come first, so that
// they and the C++ library headers they pull in never see that macro.
#include <xcb/xcb.h>
#endif

#ifdef __cplusplus
extern "C" {
#endif
// IWYU pragma: begin_exports
#include <wlr/types/wlr_data_device.h>
#include <wlr/types/wlr_primary_selection.h>
#include <wlr/types/wlr_seat.h>

#define static  // NOLINT
#include "include/render/opengl.h"
#include "include/render/pixel_format.h"
#undef static

#include <wlr/backend/drm.h>
#include <wlr/backend/multi.h>
#include <wlr/backend/session.h>
#include <wlr/types/wlr_output_layout.h>
#include <wlr/util/box.h>

#include "include/config.h"
#include "include/input/cursor.h"
#include "include/input/input.h"
#include "include/input/keyboard.h"
#include "include/input/seat.h"
#include "include/kywc/binding.h"
#include "include/output.h"
#include "include/painter.h"
#include "include/scene/thumbnail.h"
#include "include/server.h"
#include "include/util/dbus.h"
#include "include/util/debug.h"
#include "include/util/file.h"
#include "include/util/limit.h"
#include "include/util/logger.h"
#include "include/util/spawn.h"
#include "include/view/session_lock.h"
#include "include/view/workspace.h"
#include "include/xwayland.h"
#include "src/view/view_p.h"
#if defined(HAVE_XWAYLAND) && HAVE_XWAYLAND
#define class class_  // NOLINT(readability-identifier-naming)
#include <wlr/xwayland.h>
#undef class

#include "src/xwayland/xwayland_p.h"
#endif
// IWYU pragma: end_exports
#ifdef __cplusplus
}  // extern "C"
#endif

#endif  // SRC_C_COMPACT_H_
