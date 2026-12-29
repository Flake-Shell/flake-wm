// SPDX-FileCopyrightText: CharOfString <root@charofstring.cc>
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "src/backend/primary_gpu/primary_gpu.h"

#include <libudev.h>
#include <wayland-server-core.h>
#include <xf86drm.h>
#include <xf86drmMode.h>

#include <cstdlib>
#include <memory>
#include <new>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "absl/log/log.h"
#include "absl/strings/match.h"
#include "src/backend/primary_gpu/selection.h"
#include "src/c_compact.h"

namespace flakewm {
namespace backend {
namespace {

constexpr char kDevicesEnv[] = "WLR_DRM_DEVICES";
constexpr char kPrimaryEnv[] = "FLAKEWM_PRIMARY_GPU";

struct UdevDeleter {
  void operator()(udev* context) const { udev_unref(context); }
  void operator()(udev_device* device) const { udev_device_unref(device); }
  void operator()(udev_enumerate* list) const { udev_enumerate_unref(list); }
};

struct FreeDeleter {
  void operator()(char* text) const { std::free(text); }
};

using UdevPtr = std::unique_ptr<udev, UdevDeleter>;
using UdevDevicePtr = std::unique_ptr<udev_device, UdevDeleter>;
using UdevEnumeratePtr = std::unique_ptr<udev_enumerate, UdevDeleter>;

std::string ToString(const char* text) { return text == nullptr ? "" : text; }

std::vector<UdevDevicePtr> ListDrmDevices(udev* context, const char* sysname) {
  std::vector<UdevDevicePtr> devices;
  const UdevEnumeratePtr enumerate(udev_enumerate_new(context));
  if (enumerate == nullptr) {
    return devices;
  }
  udev_enumerate_add_match_subsystem(enumerate.get(), "drm");
  udev_enumerate_add_match_sysname(enumerate.get(), sysname);
  if (udev_enumerate_scan_devices(enumerate.get()) != 0) {
    return devices;
  }
  for (udev_list_entry* entry = udev_enumerate_get_list_entry(enumerate.get());
       entry != nullptr; entry = udev_list_entry_get_next(entry)) {
    UdevDevicePtr device(
        udev_device_new_from_syspath(context, udev_list_entry_get_name(entry)));
    // Connectors, such as card1-DP-1, also match but have no device node.
    if (device != nullptr && udev_device_get_devnode(device.get()) != nullptr) {
      devices.push_back(std::move(device));
    }
  }
  return devices;
}

// The syspath of the hardware behind a card or render node.
std::string ParentPath(udev_device* device) {
  udev_device* parent = udev_device_get_parent(device);
  return parent == nullptr ? "" : ToString(udev_device_get_syspath(parent));
}

bool IsOnSessionSeat(udev_device* device) {
  const char* seat = udev_device_get_property_value(device, "ID_SEAT");
  const char* session_seat = std::getenv("XDG_SEAT");
  return std::string_view(seat == nullptr ? "seat0" : seat) ==
         std::string_view(session_seat == nullptr ? "seat0" : session_seat);
}

// Same rule as wlr_session_find_gpus().
bool IsBootDisplay(udev_device* card, udev_device* pci) {
  if (ToString(udev_device_get_sysattr_value(card, "boot_display")) == "1") {
    return true;
  }
  return pci != nullptr &&
         ToString(udev_device_get_sysattr_value(pci, "boot_vga")) == "1";
}

std::vector<GpuCard> ListCards() {
  std::vector<GpuCard> cards;
  const UdevPtr context(udev_new());
  if (context == nullptr) {
    return cards;
  }
  const std::vector<UdevDevicePtr> render_nodes =
      ListDrmDevices(context.get(), "renderD[0-9]*");
  for (const UdevDevicePtr& device :
       ListDrmDevices(context.get(), "card[0-9]*")) {
    if (!IsOnSessionSeat(device.get())) {
      continue;
    }
    GpuCard card;
    card.card_node = udev_device_get_devnode(device.get());
    const std::string parent_path = ParentPath(device.get());
    for (const UdevDevicePtr& render_node : render_nodes) {
      if (!parent_path.empty() &&
          ParentPath(render_node.get()) == parent_path) {
        card.render_node = udev_device_get_devnode(render_node.get());
      }
    }
    udev_device* pci = udev_device_get_parent_with_subsystem_devtype(
        device.get(), "pci", nullptr);
    if (pci != nullptr) {
      card.pci_address = ToString(udev_device_get_sysname(pci));
    }
    udev_device* parent = udev_device_get_parent(device.get());
    if (parent != nullptr) {
      card.driver = ToString(udev_device_get_driver(parent));
    }
    card.is_boot_display = IsBootDisplay(device.get(), pci);
    cards.push_back(std::move(card));
  }
  SortByDefaultOrder(&cards);
  return cards;
}

// The environment, then the user config, then the system config.
std::string ReadSelector() {
  if (const char* env = std::getenv(kPrimaryEnv); env != nullptr) {
    return env;
  }
  const config* gpu_config = config_manager_add_config("gpu");
  if (gpu_config == nullptr) {
    return "";
  }
  json_object* primary = nullptr;
  if (!json_object_object_get_ex(gpu_config->json, "primary", &primary) &&
      !json_object_object_get_ex(gpu_config->sys_json, "primary", &primary)) {
    return "";
  }
  return ToString(json_object_get_string(primary));
}

// Follows links such as /dev/dri/by-path/pci-0000:03:00.0-card.
std::string ResolvePath(const std::string& selector) {
  if (!absl::StartsWith(selector, "/")) {
    return selector;
  }
  const std::unique_ptr<char, FreeDeleter> path(
      realpath(selector.c_str(), nullptr));
  return path == nullptr ? selector : std::string(path.get());
}

bool Prepare() {
  if (std::getenv(kDevicesEnv) != nullptr) {
    return false;
  }
  const std::string selector = ReadSelector();
  if (selector.empty()) {
    return false;
  }
  std::vector<GpuCard> cards = ListCards();
  if (!MoveSelectedToFront(ResolvePath(selector), &cards)) {
    LOG(WARNING) << "No GPU matches " << selector
                 << ", using the default primary GPU";
    for (const GpuCard& card : cards) {
      LOG(INFO) << "Available GPU: " << card.card_node << " "
                << card.pci_address << " " << card.driver;
    }
    return false;
  }
  LOG(INFO) << "Primary GPU: " << cards.front().card_node << " "
            << cards.front().pci_address << " " << cards.front().driver;
  return setenv(kDevicesEnv, JoinCardNodes(cards).c_str(), 1) == 0;
}

// Adds GPUs that are plugged in later. Deletes itself when the session, the
// multi backend or the primary GPU goes away. Standard layout, so that
// wl_container_of() can get from a listener back to it.
struct HotplugMonitor {
  wlr_backend* multi = nullptr;
  wlr_backend* primary = nullptr;
  wlr_session* session = nullptr;
  wl_listener add_card = {};
  wl_listener session_destroy = {};
  wl_listener multi_destroy = {};
  wl_listener primary_destroy = {};
};

void DestroyMonitor(HotplugMonitor* monitor) {
  wl_list_remove(&monitor->add_card.link);
  wl_list_remove(&monitor->session_destroy.link);
  wl_list_remove(&monitor->multi_destroy.link);
  wl_list_remove(&monitor->primary_destroy.link);
  delete monitor;
}

void HandleSessionDestroy(wl_listener* listener, void* /*data*/) {
  DestroyMonitor(wl_container_of(
      listener, static_cast<HotplugMonitor*>(nullptr), session_destroy));
}

void HandleMultiDestroy(wl_listener* listener, void* /*data*/) {
  DestroyMonitor(wl_container_of(
      listener, static_cast<HotplugMonitor*>(nullptr), multi_destroy));
}

void HandlePrimaryDestroy(wl_listener* listener, void* /*data*/) {
  DestroyMonitor(wl_container_of(
      listener, static_cast<HotplugMonitor*>(nullptr), primary_destroy));
}

void HandleAddCard(wl_listener* listener, void* data) {
  const HotplugMonitor* monitor = wl_container_of(
      listener, static_cast<HotplugMonitor*>(nullptr), add_card);
  const auto* event = static_cast<const wlr_session_add_event*>(data);
  wlr_device* device = wlr_session_open_file(monitor->session, event->path);
  if (device == nullptr) {
    LOG(ERROR) << "Cannot open the new GPU " << event->path;
    return;
  }
  if (drmIsKMS(device->fd) == 0) {
    wlr_session_close_file(monitor->session, device);
    return;
  }
  wlr_backend* drm =
      wlr_drm_backend_create(monitor->session, device, monitor->primary);
  if (drm == nullptr) {
    LOG(ERROR) << "Cannot create a backend for the new GPU " << event->path;
    return;
  }
  if (!wlr_multi_backend_add(monitor->multi, drm) || !wlr_backend_start(drm)) {
    LOG(ERROR) << "Cannot start the new GPU " << event->path;
    wlr_backend_destroy(drm);
    return;
  }
  LOG(INFO) << "Added GPU " << event->path;
}

void FindPrimary(wlr_backend* backend, void* data) {
  if (wlr_backend_is_drm(backend) &&
      wlr_drm_backend_get_parent(backend) == nullptr) {
    *static_cast<wlr_backend**>(data) = backend;
  }
}

void Finish(wlr_backend* multi, wlr_session* session) {
  unsetenv(kDevicesEnv);
  if (multi == nullptr || session == nullptr) {
    return;
  }
  wlr_backend* primary = nullptr;
  wlr_multi_for_each_backend(multi, FindPrimary, static_cast<void*>(&primary));
  if (primary == nullptr) {
    return;
  }
  auto* monitor = new (std::nothrow) HotplugMonitor();
  if (monitor == nullptr) {
    LOG(ERROR) << "Cannot allocate the GPU hotplug monitor";
    return;
  }
  monitor->multi = multi;
  monitor->primary = primary;
  monitor->session = session;
  monitor->add_card.notify = HandleAddCard;
  wl_signal_add(&session->events.add_drm_card, &monitor->add_card);
  monitor->session_destroy.notify = HandleSessionDestroy;
  wl_signal_add(&session->events.destroy, &monitor->session_destroy);
  monitor->multi_destroy.notify = HandleMultiDestroy;
  wl_signal_add(&multi->events.destroy, &monitor->multi_destroy);
  monitor->primary_destroy.notify = HandlePrimaryDestroy;
  wl_signal_add(&primary->events.destroy, &monitor->primary_destroy);
}

}  // namespace
}  // namespace backend
}  // namespace flakewm

bool primary_gpu_prepare() { return flakewm::backend::Prepare(); }

void primary_gpu_finish(wlr_backend* multi, wlr_session* session) {
  flakewm::backend::Finish(multi, session);
}
