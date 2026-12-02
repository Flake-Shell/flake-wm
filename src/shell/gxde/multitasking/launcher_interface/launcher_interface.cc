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

#include "src/shell/gxde/multitasking/launcher_interface/launcher_interface.h"

#include <cstdint>

#include "absl/log/log.h"
#include "src/c_compact.h"

namespace flakewm {
namespace shell {
namespace {

constexpr char kService[] = "com.deepin.wm";
constexpr char kPath[] = "/com/deepin/wm";
constexpr char kInterface[] = "com.deepin.wm";

/// The actions of PerformAction(), as deepin-kwin numbers them.
enum Action : int32_t {
  kShowWorkspace = 1,
  kShowAllWindows = 2,
};

/// PerformAction(i): opens the multitask view or the Present Windows effect.
int PerformAction(sd_bus_message* message, void* /*userdata*/,
                  sd_bus_error* /*ret_error*/) {
  int32_t type = 0;
  const int ret = sd_bus_message_read(message, "i", &type);
  if (ret < 0) {
    return ret;
  }

  switch (type) {
    case kShowWorkspace:
      if (!multitask_view_toggle()) {
        return sd_bus_reply_method_errorf(
            message, SD_BUS_ERROR_FAILED,
            "(Multitask) Init: The multitask view is not initialized");
      }
      return sd_bus_reply_method_return(message, nullptr);
    case kShowAllWindows:
      if (!present_windows_toggle()) {
        return sd_bus_reply_method_errorf(
            message, SD_BUS_ERROR_FAILED,
            "(PresentWindows) Init: The present windows view is not "
            "initialized");
      }
      return sd_bus_reply_method_return(message, nullptr);
    default:
      return sd_bus_reply_method_errorf(
          message, SD_BUS_ERROR_NOT_SUPPORTED,
          "(Multitask) Init: Action %d is not supported", type);
  }
}

/// GetIsShowDesktop() -> b
int GetIsShowDesktop(sd_bus_message* message, void* /*userdata*/,
                     sd_bus_error* /*ret_error*/) {
  // sd-bus reads a D-Bus boolean as an int.
  const int shown = view_manager_get_show_desktop() ? 1 : 0;
  return sd_bus_reply_method_return(message, "b", shown);
}

/// SetShowDesktop(b)
int SetShowDesktop(sd_bus_message* message, void* /*userdata*/,
                   sd_bus_error* /*ret_error*/) {
  int enabled = 0;
  const int ret = sd_bus_message_read(message, "b", &enabled);
  if (ret < 0) {
    return ret;
  }
  view_manager_show_desktop(enabled != 0, true);
  return sd_bus_reply_method_return(message, nullptr);
}

constexpr sd_bus_vtable kVtable[] = {
    SD_BUS_VTABLE_START(0),
    SD_BUS_METHOD("PerformAction", "i", "", PerformAction, 0),
    SD_BUS_METHOD("GetIsShowDesktop", "", "b", GetIsShowDesktop, 0),
    SD_BUS_METHOD("SetShowDesktop", "b", "", SetShowDesktop, 0),
    SD_BUS_VTABLE_END,
};

/// See multitask_launcher_interface_create().
bool CreateLauncherInterface() {
  if (dbus_register_object(kService, kPath, kInterface, kVtable, nullptr) ==
      nullptr) {
    LOG(ERROR) << "(Multitask) DBus: Failed to register the " << kService
               << " multitask launcher interface";
    return false;
  }

  LOG(INFO) << "(Multitask) DBus: Registered multitask launcher interface "
            << kInterface << " at " << kPath;
  return true;
}

}  // namespace
}  // namespace shell
}  // namespace flakewm

// NOLINTNEXTLINE(readability-identifier-naming): the C name
bool multitask_launcher_interface_create(void) {
  return flakewm::shell::CreateLauncherInterface();
}
