// SPDX-FileCopyrightText: 2026 GXDE OS Team
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "src/input/ai_input_use/ai_input_use.h"

#include <linux/input-event-codes.h>
#include <wayland-server-core.h>

#include <algorithm>
#include <bitset>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <memory>
#include <new>
#include <span>

#include "protocols/gxde-ai-input-use-v1-protocol.h"
#include "src/c_compact.h"
#include "src/shell/ai_input_ui.h"

extern "C" {
#include "include/kywc/log.h"
}

// Keep the nested namespace form used by the compositor.
namespace flakewm {  // NOLINT(modernize-concat-nested-namespaces)
namespace input {
namespace {

constexpr int kVersion = 1;
constexpr int kConsentTimeoutMs = 45000;
constexpr uint32_t kButtonCount = BTN_TASK - BTN_LEFT + 1;

struct Manager {
  server* compositor;
  input_manager* inputs;
  wl_global* global = nullptr;
  wl_listener display_destroy = {};
  unsigned next_seat = 0;
};

struct Session {
  wl_resource* resource;
  seat* input_seat;
  wl_listener seat_destroy = {};
  wl_listener layout_change = {};
  std::unique_ptr<shell::AiInputControlStatus> status;
  std::bitset<kButtonCount> buttons;
};

using ConsentArea = shell::AiInputConsentDialog::Area;

struct PendingRequest {
  Manager* manager;
  wl_resource* resource;
  std::unique_ptr<shell::AiInputConsentDialog> dialog;
  wl_event_source* timer = nullptr;
  wl_listener layout_change = {};
  wl_listener pointer_destroy = {};
  ::input* pressed_pointer = nullptr;
  ConsentArea pressed_area = ConsentArea::kOutside;
};

Session* active_session = nullptr;
PendingRequest* pending_request = nullptr;

// A swallowed press must still swallow its release if the session ends.
struct StopPress {
  wl_listener pointer_destroy = {};
  ::input* pointer = nullptr;
  bool can_revoke = false;
} stop_press;

wl_fixed_t ToFixed(double value) {
  const double min =
      wl_fixed_to_double(std::numeric_limits<wl_fixed_t>::lowest());
  const double max = wl_fixed_to_double(std::numeric_limits<wl_fixed_t>::max());
  return wl_fixed_from_double(std::clamp(value, min, max));
}

void SendPosition(const Session& session) {
  const cursor* pointer = session.input_seat->cursor;
  gxde_ai_input_use_session_v1_send_position(
      session.resource, ToFixed(pointer->lx), ToFixed(pointer->ly));
}

/** Detach the protocol object and remove its visible overlays. */
void DetachSession(Session* session) {
  active_session = nullptr;
  stop_press.can_revoke = false;
  wl_resource_set_user_data(session->resource, nullptr);
  wl_list_remove(&session->seat_destroy.link);
  wl_list_remove(&session->layout_change.link);
  session->status.reset();
  auto* pointer = session->input_seat->cursor;
  auto* label = pointer->ai_label;
  pointer->ai_label = nullptr;
  ky_scene_node_destroy(&label->node);
}

void DestroySession(Session* session) {
  DetachSession(session);
  auto* input_seat = session->input_seat;
  for (uint32_t i = 0; i < kButtonCount; ++i) {
    if (session->buttons.test(i)) {
      seat_feed_pointer_button(input_seat, BTN_LEFT + i, false);
    }
  }
  auto* keyboard = input_seat->keyboard->wlr_keyboard;
  while (keyboard->num_keycodes > 0) {
    seat_feed_keyboard_key(input_seat, keyboard->keycodes[0], false);
  }
  seat_destroy(input_seat);
  delete session;
}

void CloseSession(Session* session, uint32_t reason) {
  gxde_ai_input_use_session_v1_send_closed(session->resource, reason);
  DestroySession(session);
}

void HandleLayoutChange(wl_listener* /*listener*/, void* /*data*/) {
  auto* session = active_session;
  stop_press.can_revoke = false;
  if (!session->status->Reposition(session->input_seat->layout)) {
    CloseSession(session,
                 GXDE_AI_INPUT_USE_SESSION_V1_CLOSE_REASON_UNAVAILABLE);
  }
}

void HandleSeatDestroy(wl_listener* /*listener*/, void* /*data*/) {
  auto* session = active_session;
  gxde_ai_input_use_session_v1_send_closed(
      session->resource, GXDE_AI_INPUT_USE_SESSION_V1_CLOSE_REASON_UNAVAILABLE);
  DetachSession(session);
  delete session;
}

void ClearPendingPress(PendingRequest& request) {
  if (request.pressed_pointer != nullptr) {
    wl_list_remove(&request.pointer_destroy.link);
    request.pressed_pointer = nullptr;
  }
  request.pressed_area = ConsentArea::kOutside;
}

void DestroyPending(PendingRequest* request) {
  pending_request = nullptr;
  ClearPendingPress(*request);
  wl_list_remove(&request->layout_change.link);
  wl_event_source_remove(request->timer);
  delete request;
}

void ClosePending(uint32_t reason) {
  auto* resource = pending_request->resource;
  DestroyPending(pending_request);
  gxde_ai_input_use_session_v1_send_closed(resource, reason);
}

int HandleConsentTimeout(void* /*data*/) {
  ClosePending(GXDE_AI_INPUT_USE_SESSION_V1_CLOSE_REASON_TIMED_OUT);
  return 0;
}

void HandleConsentLayoutChange(wl_listener* /*listener*/, void* /*data*/) {
  auto* request = pending_request;
  ClearPendingPress(*request);
  request->dialog->SetPointer(ConsentArea::kOutside, ConsentArea::kOutside);
  if (!request->dialog->Reposition(request->manager->compositor->layout)) {
    ClosePending(GXDE_AI_INPUT_USE_SESSION_V1_CLOSE_REASON_UNAVAILABLE);
  }
}

void HandleConsentDeviceDestroyed(wl_listener* /*listener*/, void* /*data*/) {
  ClearPendingPress(*pending_request);
  pending_request->dialog->SetPointer(ConsentArea::kOutside,
                                      ConsentArea::kOutside);
}

void HandleResourceDestroy(wl_resource* resource) {
  auto* session = static_cast<Session*>(wl_resource_get_user_data(resource));
  if (session != nullptr) {
    DestroySession(session);
  } else if (pending_request != nullptr &&
             pending_request->resource == resource) {
    DestroyPending(pending_request);
  }
}

void HandleDestroy(wl_client* /*client*/, wl_resource* resource) {
  wl_resource_destroy(resource);
}

void HandleMove(wl_client* /*client*/, wl_resource* resource, wl_fixed_t x,
                wl_fixed_t y) {
  auto* session = static_cast<Session*>(wl_resource_get_user_data(resource));
  if (session == nullptr) {
    return;
  }

  seat_feed_pointer_motion(session->input_seat, wl_fixed_to_double(x),
                           wl_fixed_to_double(y), true);
  SendPosition(*session);
}

void HandleButton(wl_client* /*client*/, wl_resource* resource, uint32_t button,
                  uint32_t state) {
  auto* session = static_cast<Session*>(wl_resource_get_user_data(resource));
  if (session == nullptr) {
    return;
  }

  if (button < BTN_LEFT || button > BTN_TASK ||
      state > GXDE_AI_INPUT_USE_SESSION_V1_STATE_PRESSED) {
    wl_resource_post_error(resource,
                           GXDE_AI_INPUT_USE_SESSION_V1_ERROR_INVALID_INPUT,
                           "invalid button or state");
    return;
  }

  const uint32_t index = button - BTN_LEFT;
  const bool pressed = state == GXDE_AI_INPUT_USE_SESSION_V1_STATE_PRESSED;
  if (session->buttons.test(index) != pressed) {
    session->buttons.set(index, pressed);
    seat_feed_pointer_button(session->input_seat, button, pressed);
  }
}

void HandleScroll(wl_client* /*client*/, wl_resource* resource, uint32_t axis,
                  wl_fixed_t distance) {
  auto* session = static_cast<Session*>(wl_resource_get_user_data(resource));
  if (session == nullptr) {
    return;
  }

  if (axis > GXDE_AI_INPUT_USE_SESSION_V1_AXIS_HORIZONTAL) {
    wl_resource_post_error(resource,
                           GXDE_AI_INPUT_USE_SESSION_V1_ERROR_INVALID_INPUT,
                           "invalid scroll axis");
    return;
  }

  if (distance != 0) {
    seat_feed_pointer_axis(session->input_seat, axis,
                           wl_fixed_to_double(distance));
  }
}

void HandleKey(wl_client* /*client*/, wl_resource* resource, uint32_t key,
               uint32_t state) {
  auto* session = static_cast<Session*>(wl_resource_get_user_data(resource));
  if (session == nullptr) {
    return;
  }

  if (key == KEY_RESERVED || key > KEY_MAX ||
      state > GXDE_AI_INPUT_USE_SESSION_V1_STATE_PRESSED) {
    wl_resource_post_error(resource,
                           GXDE_AI_INPUT_USE_SESSION_V1_ERROR_INVALID_INPUT,
                           "invalid key or state");
    return;
  }

  const auto* keyboard = session->input_seat->keyboard->wlr_keyboard;
  const auto keys = std::span(keyboard->keycodes).first(keyboard->num_keycodes);
  const bool is_down = std::ranges::find(keys, key) != keys.end();
  const bool pressed = state == GXDE_AI_INPUT_USE_SESSION_V1_STATE_PRESSED;
  if (pressed != is_down && (!pressed || keys.size() < WLR_KEYBOARD_KEYS_CAP)) {
    seat_feed_keyboard_key(session->input_seat, key, pressed);
  }
}

constexpr struct gxde_ai_input_use_session_v1_interface kSessionImpl = {
    .destroy = HandleDestroy,
    .move = HandleMove,
    .button = HandleButton,
    .scroll = HandleScroll,
    .key = HandleKey,
};

/** Start input only after the user accepts the compositor prompt. */
void StartSession(Manager* manager, wl_resource* resource) {
  auto* compositor = manager->compositor;
  if (!compositor->active || session_lock_is_active()) {
    gxde_ai_input_use_session_v1_send_closed(
        resource, GXDE_AI_INPUT_USE_SESSION_V1_CLOSE_REASON_INACTIVE);
    return;
  }

  auto* output = wlr_output_layout_get_center_output(compositor->layout);
  if (output == nullptr) {
    gxde_ai_input_use_session_v1_send_closed(
        resource, GXDE_AI_INPUT_USE_SESSION_V1_CLOSE_REASON_UNAVAILABLE);
    return;
  }

  auto* session = new (std::nothrow) Session{
      .resource = resource, .input_seat = nullptr, .status = {}, .buttons = {}};
  if (session == nullptr) {
    wl_resource_post_no_memory(resource);
    return;
  }
  char name[32];
  std::snprintf(name, sizeof(name), "gxde-ai-%u", manager->next_seat++);
  auto* input_seat = seat_create_for_ai(manager->inputs, name);
  if (input_seat == nullptr) {
    delete session;
    gxde_ai_input_use_session_v1_send_closed(
        resource, GXDE_AI_INPUT_USE_SESSION_V1_CLOSE_REASON_UNAVAILABLE);
    return;
  }
  auto* label = shell::CreateAiInputCursorLabel(&compositor->scene->tree);
  if (label == nullptr) {
    seat_destroy(input_seat);
    delete session;
    wl_resource_post_no_memory(resource);
    return;
  }

  session->input_seat = input_seat;
  session->status = shell::CreateAiInputControlStatus(&compositor->scene->tree,
                                                      compositor->layout);
  if (session->status == nullptr) {
    ky_scene_node_destroy(&label->node);
    seat_destroy(input_seat);
    delete session;
    gxde_ai_input_use_session_v1_send_closed(
        resource, GXDE_AI_INPUT_USE_SESSION_V1_CLOSE_REASON_UNAVAILABLE);
    return;
  }

  session->layout_change.notify = HandleLayoutChange;
  wl_signal_add(&compositor->layout->events.change, &session->layout_change);
  session->seat_destroy.notify = HandleSeatDestroy;
  wl_signal_add(&input_seat->events.destroy, &session->seat_destroy);
  wl_resource_set_user_data(resource, session);
  active_session = session;
  input_seat->cursor->ai_label = label;

  wlr_box box = {};
  wlr_output_layout_get_box(compositor->layout, output, &box);
  cursor_move(input_seat->cursor, nullptr, box.x + box.width / 2.0,
              box.y + box.height / 2.0, false, false);
  cursor_rebase(input_seat->cursor);
  gxde_ai_input_use_session_v1_send_ready(
      resource, wl_global_get_name(input_seat->wlr_seat->global,
                                   wl_resource_get_client(resource)));
  SendPosition(*session);
}

void HandleCreateSession(wl_client* client, wl_resource* manager_resource,
                         uint32_t id) {
  auto* resource = wl_resource_create(
      client, &gxde_ai_input_use_session_v1_interface, kVersion, id);
  if (resource == nullptr) {
    wl_client_post_no_memory(client);
    return;
  }
  wl_resource_set_implementation(resource, &kSessionImpl, nullptr,
                                 HandleResourceDestroy);

  auto* manager =
      static_cast<Manager*>(wl_resource_get_user_data(manager_resource));
  auto* compositor = manager->compositor;
  if (!compositor->active || session_lock_is_active()) {
    gxde_ai_input_use_session_v1_send_closed(
        resource, GXDE_AI_INPUT_USE_SESSION_V1_CLOSE_REASON_INACTIVE);
    return;
  }
  if (active_session != nullptr || pending_request != nullptr) {
    gxde_ai_input_use_session_v1_send_closed(
        resource, GXDE_AI_INPUT_USE_SESSION_V1_CLOSE_REASON_BUSY);
    return;
  }

  auto* request = new (std::nothrow)
      PendingRequest{.manager = manager, .resource = resource, .dialog = {}};
  if (request == nullptr) {
    wl_resource_post_no_memory(resource);
    return;
  }
  request->dialog = shell::CreateAiInputConsentDialog(&compositor->scene->tree,
                                                      compositor->layout);
  if (request->dialog == nullptr) {
    delete request;
    gxde_ai_input_use_session_v1_send_closed(
        resource, GXDE_AI_INPUT_USE_SESSION_V1_CLOSE_REASON_UNAVAILABLE);
    return;
  }
  request->timer = wl_event_loop_add_timer(compositor->event_loop,
                                           HandleConsentTimeout, nullptr);
  if (request->timer == nullptr ||
      wl_event_source_timer_update(request->timer, kConsentTimeoutMs) < 0) {
    if (request->timer != nullptr) {
      wl_event_source_remove(request->timer);
    }
    delete request;
    gxde_ai_input_use_session_v1_send_closed(
        resource, GXDE_AI_INPUT_USE_SESSION_V1_CLOSE_REASON_UNAVAILABLE);
    return;
  }

  request->pointer_destroy.notify = HandleConsentDeviceDestroyed;
  request->layout_change.notify = HandleConsentLayoutChange;
  wl_signal_add(&compositor->layout->events.change, &request->layout_change);
  pending_request = request;
}

/** Confirm only with a complete click from a non-virtual input device. */
bool HandleConsentClick(::input* device, double x, double y, uint32_t button,
                        bool pressed) {
  auto* request = pending_request;
  if (request == nullptr) {
    return false;
  }
  const auto area = request->dialog->HitTest(x, y);
  const bool inside = area != ConsentArea::kOutside;
  if (device == nullptr || device->prop.is_virtual || device->seat->is_ai ||
      device->seat->cursor->hidden || button != BTN_LEFT) {
    return inside;
  }

  const bool on_device_position = device->seat->cursor->position_from_device;
  if (pressed) {
    if (request->pressed_pointer == nullptr && inside && on_device_position) {
      request->pressed_pointer = device;
      request->pressed_area = area;
      wl_signal_add(&device->events.destroy, &request->pointer_destroy);
      request->dialog->SetPointer(area, request->pressed_area);
    }
    return inside;
  }

  if (request->pressed_pointer != device) {
    return false;
  }
  const bool confirmed = area == request->pressed_area && on_device_position;
  ClearPendingPress(*request);
  if (confirmed && area == ConsentArea::kDeny) {
    ClosePending(GXDE_AI_INPUT_USE_SESSION_V1_CLOSE_REASON_DENIED);
  } else if (confirmed && area == ConsentArea::kAllow) {
    auto* manager = request->manager;
    auto* resource = request->resource;
    DestroyPending(request);
    StartSession(manager, resource);
  } else {
    request->dialog->SetPointer(area, ConsentArea::kOutside);
  }
  return true;
}

void HandleConsentMotion(const cursor* pointer) {
  auto* request = pending_request;
  if (request == nullptr || pointer->seat->is_ai) {
    return;
  }
  const auto area = pointer->position_from_device && !pointer->hidden
                        ? request->dialog->HitTest(pointer->lx, pointer->ly)
                        : ConsentArea::kOutside;
  request->dialog->SetPointer(area, request->pressed_area);
}

void ClearStopPress() {
  wl_list_remove(&stop_press.pointer_destroy.link);
  stop_press.pointer = nullptr;
  stop_press.can_revoke = false;
}

void HandleStopDeviceDestroyed(wl_listener* /*listener*/, void* /*data*/) {
  if (stop_press.can_revoke) {
    active_session->status->SetStopPressed(0, 0, false);
  }
  ClearStopPress();
}

/** Require the same local pointer to press and release the stop button. */
bool HandleStopClick(::input* device, double x, double y, uint32_t button,
                     bool pressed) {
  if (button != BTN_LEFT || device == nullptr || device->prop.is_virtual ||
      device->seat->is_ai) {
    return false;
  }

  const auto* pointer = device->seat->cursor;
  const bool local_position = pointer->position_from_device && !pointer->hidden;
  if (stop_press.pointer == device) {
    if (!pressed) {
      const bool revoke = stop_press.can_revoke && local_position &&
                          active_session->status->HitTestStop(x, y);
      if (stop_press.can_revoke) {
        active_session->status->SetStopPressed(x, y, false);
      }
      ClearStopPress();
      if (revoke) {
        CloseSession(active_session,
                     GXDE_AI_INPUT_USE_SESSION_V1_CLOSE_REASON_REVOKED);
      }
    }
    return true;
  }

  if (!pressed || stop_press.pointer != nullptr || active_session == nullptr ||
      !local_position || !active_session->status->HitTestStop(x, y)) {
    return false;
  }
  stop_press.pointer = device;
  stop_press.can_revoke = true;
  stop_press.pointer_destroy.notify = HandleStopDeviceDestroyed;
  wl_signal_add(&device->events.destroy, &stop_press.pointer_destroy);
  active_session->status->SetStopPressed(x, y, true);
  return true;
}

void HandlePointerMotion(const cursor* pointer) {
  HandleConsentMotion(pointer);
  if (stop_press.can_revoke && stop_press.pointer->seat == pointer->seat) {
    active_session->status->SetStopPressed(
        pointer->lx, pointer->ly,
        pointer->position_from_device && !pointer->hidden);
  }
}

constexpr struct gxde_ai_input_use_manager_v1_interface kManagerImpl = {
    .destroy = HandleDestroy,
    .create_session = HandleCreateSession,
};

void HandleBind(wl_client* client, void* data, uint32_t version, uint32_t id) {
  auto* resource =
      wl_resource_create(client, &gxde_ai_input_use_manager_v1_interface,
                         static_cast<int>(version), id);
  if (resource == nullptr) {
    wl_client_post_no_memory(client);
    return;
  }

  wl_resource_set_implementation(resource, &kManagerImpl, data, nullptr);
}

void HandleDisplayDestroy(wl_listener* listener, void* /*data*/) {
  auto* manager = wl_container_of(listener, static_cast<Manager*>(nullptr),
                                  display_destroy);
  wl_list_remove(&manager->display_destroy.link);
  wl_global_destroy(manager->global);
  delete manager;
}

bool CreateManager(server* compositor, input_manager* inputs) {
  const char* enabled = std::getenv("FLAKEWM_AI_INPUT_USE");
  if (enabled == nullptr || std::strcmp(enabled, "1") != 0) {
    return true;
  }

  auto* manager =
      new (std::nothrow) Manager{.compositor = compositor, .inputs = inputs};
  if (manager == nullptr) {
    return false;
  }

  manager->global = wl_global_create(compositor->display,
                                     &gxde_ai_input_use_manager_v1_interface,
                                     kVersion, manager, HandleBind);
  if (manager->global == nullptr) {
    delete manager;
    kywc_log(KYWC_WARN, "Failed to create gxde_ai_input_use_manager_v1");
    return false;
  }

  manager->display_destroy.notify = HandleDisplayDestroy;
  wl_display_add_destroy_listener(compositor->display,
                                  &manager->display_destroy);
  return true;
}

void RevokeSession() {
  if (pending_request != nullptr) {
    ClosePending(GXDE_AI_INPUT_USE_SESSION_V1_CLOSE_REASON_INACTIVE);
  }
  if (active_session != nullptr) {
    CloseSession(active_session,
                 GXDE_AI_INPUT_USE_SESSION_V1_CLOSE_REASON_INACTIVE);
  }
}

}  // namespace
}  // namespace input
}  // namespace flakewm

// NOLINTNEXTLINE(readability-identifier-naming)
bool ai_input_use_create(struct server* server, struct input_manager* input) {
  return flakewm::input::CreateManager(server, input);
}

// NOLINTNEXTLINE(readability-identifier-naming)
void ai_input_use_revoke() { flakewm::input::RevokeSession(); }

// NOLINTNEXTLINE(readability-identifier-naming)
bool ai_input_use_pointer_button(struct input* device, double x, double y,
                                 uint32_t button, bool pressed) {
  return flakewm::input::HandleStopClick(device, x, y, button, pressed) ||
         flakewm::input::HandleConsentClick(device, x, y, button, pressed);
}

// NOLINTNEXTLINE(readability-identifier-naming)
void ai_input_use_pointer_motion(const struct cursor* cursor) {
  flakewm::input::HandlePointerMotion(cursor);
}
