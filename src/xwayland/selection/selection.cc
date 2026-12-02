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

#include "src/xwayland/selection/selection.h"

#include <string.h>
#include <sys/types.h>
#include <unistd.h>
#include <wayland-server-core.h>
#include <wayland-util.h>
#include <xcb/xcb.h>
#include <xcb/xfixes.h>
#include <xcb/xproto.h>

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <new>
#include <type_traits>

#include "absl/log/check.h"
#include "absl/log/log.h"
#include "src/c_compact.h"

namespace flakewm {
namespace xwayland {
namespace {

/// The XdndAware version of the drag catcher window.
constexpr uint32_t kXdndVersion = 5;

/// Clears the bit that marks an event sent with SendEvent.
constexpr uint8_t kResponseTypeMask = 0x7f;

/// xcb_send_event() always copies this many bytes of the event.
constexpr size_t kSendEventSize = 32;

/// Returns an xcb window configuration flag as unsigned. The flags are a
/// signed enum, and bitwise operators want unsigned operands.
constexpr uint32_t ConfigFlag(xcb_config_window_t flag) {
  return static_cast<uint32_t>(flag);
}

/// Returns the parts of a window's configuration that MapSelectionWindow()
/// sets.
constexpr uint16_t GeometryMask() {
  return static_cast<uint16_t>(ConfigFlag(XCB_CONFIG_WINDOW_X) |
                               ConfigFlag(XCB_CONFIG_WINDOW_Y) |
                               ConfigFlag(XCB_CONFIG_WINDOW_WIDTH) |
                               ConfigFlag(XCB_CONFIG_WINDOW_HEIGHT));
}

/// Returns a copy of a generic event as its real type. xcb allocates every
/// event, core or extension, with at least the size of a generic event.
/// Copying avoids reading one type through a reference to another.
template <typename Event>
Event EventAs(const xcb_generic_event_t& event) {
  static_assert(std::is_trivially_copyable_v<Event>);
  static_assert(sizeof(Event) <= sizeof(xcb_generic_event_t));
  Event typed;
  std::memcpy(&typed, &event, sizeof(typed));
  return typed;
}

/// One X11 selection, CLIPBOARD or PRIMARY, as XWM proxies it.
///
/// XWM owns the X11 selection with a window on our X connection while a
/// Wayland source is the seat selection. This remembers whether that is the
/// case, and which seat source was there when XWM took ownership.
class ProxiedSelection {
 public:
  /// Which seat selection mirrors this X11 selection.
  enum class Kind { kClipboard, kPrimary };

  explicit ProxiedSelection(Kind kind);
  ProxiedSelection(const ProxiedSelection&) = delete;
  ProxiedSelection& operator=(const ProxiedSelection&) = delete;
  ~ProxiedSelection();

  /// Returns true while one of our windows owns the X11 selection.
  bool IsOwned() const { return owned_; }

  /// Records the new X11 owner. Called before XWM sees the same event, so the
  /// seat source is the one XWM took ownership for, or a stale Xwayland source
  /// that got onto the seat just before.
  void UpdateOwner(bool owned, wlr_seat* seat);

  /// Clears the seat selection if it is still the recorded source. Only a
  /// stale Xwayland source can still be there when XWM asks itself for the
  /// selection. Dropping it also makes XWM release the X11 selection.
  void DropStaleSource(wlr_seat* seat, wl_display* display);

  /// Forgets the owner and the recorded source.
  void Reset();

 private:
  /// Standard layout, so that wl_container_of() can get back from the
  /// listener to it.
  struct SourceListener {
    wl_listener listener = {};
    ProxiedSelection* selection = nullptr;
  };

  static void HandleSourceDestroy(wl_listener* listener, void* data);

  /// Returns the seat source of this kind, or nullptr.
  const void* SeatSource(const wlr_seat* seat) const;

  void SetSource(const void* source, wl_signal* destroy);

  const Kind kind_;
  bool owned_ = false;
  // Only compared with, never dereferenced. Reset when the source dies.
  const void* source_ = nullptr;
  SourceListener source_destroy_;
};

ProxiedSelection::ProxiedSelection(Kind kind) : kind_(kind) {
  source_destroy_.listener.notify = HandleSourceDestroy;
  source_destroy_.selection = this;
  wl_list_init(&source_destroy_.listener.link);
}

ProxiedSelection::~ProxiedSelection() {
  wl_list_remove(&source_destroy_.listener.link);
}

void ProxiedSelection::UpdateOwner(bool owned, wlr_seat* seat) {
  owned_ = owned;
  if (!owned_) {
    SetSource(nullptr, nullptr);
    return;
  }

  if (kind_ == Kind::kClipboard) {
    wlr_data_source* source = seat->selection_source;
    SetSource(source, source != nullptr ? &source->events.destroy : nullptr);
  } else {
    wlr_primary_selection_source* source = seat->primary_selection_source;
    SetSource(source, source != nullptr ? &source->events.destroy : nullptr);
  }
}

void ProxiedSelection::DropStaleSource(wlr_seat* seat, wl_display* display) {
  const void* current = SeatSource(seat);
  if (current == nullptr || current != source_) {
    return;
  }

  const uint32_t serial = wl_display_next_serial(display);
  if (kind_ == Kind::kClipboard) {
    LOG(INFO) << "Dropping stale Xwayland clipboard source";
    wlr_seat_request_set_selection(seat, nullptr, nullptr, serial);
  } else {
    LOG(INFO) << "Dropping stale Xwayland primary selection source";
    wlr_seat_request_set_primary_selection(seat, nullptr, nullptr, serial);
  }
}

void ProxiedSelection::Reset() {
  owned_ = false;
  SetSource(nullptr, nullptr);
}

void ProxiedSelection::HandleSourceDestroy(wl_listener* listener,
                                           void* /*data*/) {
  auto* source_destroy = wl_container_of(
      listener, static_cast<SourceListener*>(nullptr), listener);
  source_destroy->selection->SetSource(nullptr, nullptr);
}

const void* ProxiedSelection::SeatSource(const wlr_seat* seat) const {
  if (kind_ == Kind::kClipboard) {
    return seat->selection_source;
  }
  return seat->primary_selection_source;
}

void ProxiedSelection::SetSource(const void* source, wl_signal* destroy) {
  wl_list_remove(&source_destroy_.listener.link);
  wl_list_init(&source_destroy_.listener.link);
  source_ = source;
  if (source != nullptr) {
    wl_signal_add(destroy, &source_destroy_.listener);
  }
}

/// Keeps XWM from converting CLIPBOARD or PRIMARY back to itself.
///
/// XWM proxies both selections with windows on our X connection. A TARGETS
/// reply from an X11 client that already lost the selection to us puts a
/// stale Xwayland source on the seat. Reading that source makes XWM request
/// the selection from itself, forever, leaking a pipe and a window per round
/// trip and freezing the compositor. This sees every selection event before
/// XWM and stops both steps.
class SelectionGuard {
 public:
  explicit SelectionGuard(xwayland_server* xwayland) : xwayland_(xwayland) {}
  SelectionGuard(const SelectionGuard&) = delete;
  SelectionGuard& operator=(const SelectionGuard&) = delete;
  ~SelectionGuard() = default;

  /// Tracks an XFixes owner change. XWM still needs the event.
  /// Returns false if the selection is not one that XWM proxies.
  bool TrackOwner(const xcb_xfixes_selection_notify_event_t& event);

  /// Returns true for a TARGETS reply that came in after XWM took the
  /// selection over. XWM must not see it.
  bool IsStaleTargetsReply(const xcb_selection_notify_event_t& event);

  /// Refuses a request that XWM sent to itself, and drops the stale source
  /// that caused it. Returns true if the request was refused, then XWM must
  /// not see it.
  bool RefuseSelfRequest(const xcb_selection_request_event_t& request);

  /// Forgets everything learned from the X connection.
  void Reset();

 private:
  /// Returns true for windows that XWM or we created: their IDs fall into
  /// the resource ID range of our X connection.
  bool IsOurWindow(xcb_window_t window) const;

  /// Returns the selection for an X11 selection atom, or nullptr if XWM does
  /// not proxy it.
  ProxiedSelection* Find(xcb_atom_t atom);

  void SendRefusal(const xcb_selection_request_event_t& request);

  xwayland_server* const xwayland_;
  ProxiedSelection clipboard_{ProxiedSelection::Kind::kClipboard};
  ProxiedSelection primary_{ProxiedSelection::Kind::kPrimary};
};

bool SelectionGuard::TrackOwner(
    const xcb_xfixes_selection_notify_event_t& event) {
  ProxiedSelection* selection = Find(event.selection);
  if (selection == nullptr) {
    return false;
  }
  selection->UpdateOwner(IsOurWindow(event.owner),
                         xwayland_->wlr_xwayland->seat);
  return true;
}

bool SelectionGuard::IsStaleTargetsReply(
    const xcb_selection_notify_event_t& event) {
  const ProxiedSelection* selection = Find(event.selection);
  return selection != nullptr && selection->IsOwned() &&
         event.target == xwayland_->atoms[TARGETS] &&
         IsOurWindow(event.requestor);
}

bool SelectionGuard::RefuseSelfRequest(
    const xcb_selection_request_event_t& request) {
  ProxiedSelection* selection = Find(request.selection);
  // XWM already refuses requests from the owner window itself.
  if (selection == nullptr || request.requestor == request.owner ||
      !IsOurWindow(request.owner) || !IsOurWindow(request.requestor)) {
    return false;
  }

  // The requestor is one of the windows that XWM reads a selection into: the
  // seat holds an Xwayland source while XWM owns the X11 selection.
  // Forwarding the request would read that source, convert the selection
  // again and land right back here.
  LOG(ERROR) << "Refusing selection request from our own incoming transfer "
                "window "
             << request.requestor;
  SendRefusal(request);
  selection->DropStaleSource(xwayland_->wlr_xwayland->seat,
                             xwayland_->wlr_xwayland->wl_display);
  return true;
}

void SelectionGuard::Reset() {
  clipboard_.Reset();
  primary_.Reset();
}

bool SelectionGuard::IsOurWindow(xcb_window_t window) const {
  if (window == XCB_WINDOW_NONE || xwayland_->xcb_conn == nullptr) {
    return false;
  }
  const xcb_setup_t* setup = xcb_get_setup(xwayland_->xcb_conn);
  return (window & ~setup->resource_id_mask) == setup->resource_id_base;
}

ProxiedSelection* SelectionGuard::Find(xcb_atom_t atom) {
  if (atom == xwayland_->atoms[CLIPBOARD]) {
    return &clipboard_;
  }
  if (atom == XCB_ATOM_PRIMARY) {
    return &primary_;
  }
  return nullptr;
}

void SelectionGuard::SendRefusal(const xcb_selection_request_event_t& request) {
  xcb_selection_notify_event_t notify = {};
  notify.response_type = XCB_SELECTION_NOTIFY;
  notify.time = request.time;
  notify.requestor = request.requestor;
  notify.selection = request.selection;
  notify.target = request.target;
  notify.property = XCB_ATOM_NONE;

  static_assert(sizeof(notify) <= kSendEventSize);
  char event[kSendEventSize] = {};
  std::memcpy(event, &notify, sizeof(notify));
  xcb_send_event(xwayland_->xcb_conn, 0, request.requestor,
                 XCB_EVENT_MASK_NO_EVENT, event);
  xcb_flush(xwayland_->xcb_conn);
}

void DestroyTransfer(xwayland_data_transfer* transfer);

/// Writes what is left of the transfer's property to the Wayland client. An
/// fd event source callback: returns 1 while there is more to write, else 0.
/// Destroys the transfer once it is done or failed.
int WriteSelectionPropertyToClient(int fd, uint32_t /*mask*/, void* data) {
  auto* transfer = static_cast<xwayland_data_transfer*>(data);

  const char* property = static_cast<const char*>(
      xcb_get_property_value(transfer->property_reply));
  const int length = xcb_get_property_value_length(transfer->property_reply);
  const int remainder = length - transfer->property_start;

  const ssize_t written =
      write(fd, property + transfer->property_start, remainder);
  if (written == -1) {
    LOG(ERROR) << "Write error to target fd " << fd;
    DestroyTransfer(transfer);
    return 0;
  }

  VLOG(1) << "Wrote " << written << " (total "
          << transfer->property_start + written << ", remaining " << remainder
          << ") of " << length << " bytes to fd " << fd;

  if (written < remainder) {
    transfer->property_start += static_cast<int>(written);
    return 1;
  }

  DestroyTransfer(transfer);
  return 0;
}

xwayland_data_transfer* FindTransfer(xwayland_drag_x11* drag_x11,
                                     const char* mime_type) {
  wl_list* head = &drag_x11->transfers;
  for (wl_list* link = head->next; link != head; link = link->next) {
    auto* transfer = wl_container_of(
        link, static_cast<xwayland_data_transfer*>(nullptr), link);
    if (std::strcmp(mime_type, transfer->mime_type) == 0) {
      return transfer;
    }
  }
  return nullptr;
}

/// Handles the data that an X11 drag source converted into our drag catcher
/// window. Returns true if the event was for such a transfer.
bool HandleDragSelectionNotify(xwayland_server* xwayland,
                               const xcb_selection_notify_event_t& event) {
  if (!xwayland_is_dragging_x11(xwayland) ||
      event.requestor != xwayland->window_catcher) {
    return false;
  }

  if (event.property == XCB_ATOM_NONE) {
    LOG(ERROR) << "Convert selection failed";
    return false;
  }

  // nullptr when the X server does not know the atom.
  char* mime_type = xwayland_mime_type_from_atom(event.target);
  if (mime_type == nullptr) {
    LOG(ERROR) << "Cannot get the name of target atom " << event.target;
    return false;
  }
  xwayland_data_transfer* transfer =
      FindTransfer(xwayland->drag_x11, mime_type);
  std::free(mime_type);
  if (transfer == nullptr) {
    VLOG(1) << "Cannot find mime_type transfer";
    return false;
  }

  // Any X client can send this event. A second one for a transfer that is
  // already writing would leak the first property and leave a second fd
  // source in the event loop, which would fire after the transfer is freed.
  if (transfer->property_reply != nullptr) {
    LOG(WARNING) << "Ignoring a repeated SelectionNotify for a transfer";
    return true;
  }

  const xcb_get_property_cookie_t cookie =
      xcb_get_property(xwayland->xcb_conn, 1, xwayland->window_catcher,
                       xwayland->atoms[WL_SELECTION], XCB_GET_PROPERTY_TYPE_ANY,
                       /*long_offset=*/0, /*long_length=*/0x1fffffff);

  transfer->property_start = 0;
  transfer->property_reply =
      xcb_get_property_reply(xwayland->xcb_conn, cookie, nullptr);
  if (transfer->property_reply == nullptr) {
    LOG(ERROR) << "Cannot get selection property";
    return false;
  }

  if (transfer->property_reply->type == xwayland->atoms[INCR]) {
    // TODO(CharOfString): handle INCR transfers.
    LOG(INFO) << "INCR transfers are not supported";
    DestroyTransfer(transfer);
    return false;
  }

  if (WriteSelectionPropertyToClient(transfer->wl_client_fd, WL_EVENT_WRITABLE,
                                     transfer) != 0) {
    VLOG(1) << "Continue writing in the event loop";
    wl_event_loop* loop =
        wl_display_get_event_loop(xwayland->wlr_xwayland->wl_display);
    transfer->event_source =
        wl_event_loop_add_fd(loop, transfer->wl_client_fd, WL_EVENT_WRITABLE,
                             WriteSelectionPropertyToClient, transfer);
  }

  return true;
}

/// Starts or ends an X11 to Wayland drag when XdndSelection changes owner.
/// Returns true if XWM must not see the event.
bool HandleDragOwner(xwayland_server* xwayland,
                     const xcb_xfixes_selection_notify_event_t& event) {
  if (event.selection != xwayland->atoms[DND_SELECTION]) {
    return false;
  }
  if (event.owner != XCB_WINDOW_NONE) {
    return xwayland_start_drag_x11(xwayland, event.owner);
  }
  xwayland_end_drag_x11(xwayland);
  return true;
}

/// Handles a selection related X event before XWM does. Returns true if XWM
/// must not see the event.
bool HandleSelectionEvent(xwayland_server* xwayland, SelectionGuard* guard,
                          const xcb_generic_event_t& event) {
  if (xwayland->wlr_xwayland->seat == nullptr) {
    LOG(ERROR) << "Not handling selection events: no seat assigned to "
                  "xwayland";
    return false;
  }

  const uint8_t response_type = event.response_type & kResponseTypeMask;
  if (response_type == XCB_SELECTION_NOTIFY) {
    const auto notify = EventAs<xcb_selection_notify_event_t>(event);
    if (guard->IsStaleTargetsReply(notify)) {
      VLOG(1) << "Ignoring stale TARGETS reply: we own the selection";
      return true;
    }
    return HandleDragSelectionNotify(xwayland, notify);
  }
  if (response_type == XCB_SELECTION_REQUEST) {
    return guard->RefuseSelfRequest(
        EventAs<xcb_selection_request_event_t>(event));
  }
  if (xwayland->xfixes != nullptr &&
      response_type ==
          xwayland->xfixes->first_event + XCB_XFIXES_SELECTION_NOTIFY) {
    const auto notify = EventAs<xcb_xfixes_selection_notify_event_t>(event);
    if (guard->TrackOwner(notify)) {
      return false;
    }
    return HandleDragOwner(xwayland, notify);
  }
  return false;
}

/// Creates an unmapped, input-only, XDND aware window that catches X11 drags.
xcb_window_t CreateSelectionWindow(xwayland_server* xwayland, int16_t x,
                                   int16_t y, uint16_t width, uint16_t height) {
  xcb_connection_t* conn = xwayland->xcb_conn;
  const xcb_window_t window = xcb_generate_id(conn);
  const uint32_t event_mask[] = {XCB_EVENT_MASK_SUBSTRUCTURE_NOTIFY |
                                 XCB_EVENT_MASK_PROPERTY_CHANGE};
  xcb_create_window(conn, XCB_COPY_FROM_PARENT, window, xwayland->screen->root,
                    x, y, width, height, 0, XCB_WINDOW_CLASS_INPUT_ONLY,
                    xwayland->screen->root_visual, XCB_CW_EVENT_MASK,
                    event_mask);
  xcb_change_property(conn, XCB_PROP_MODE_REPLACE, window,
                      xwayland->atoms[DND_AWARE], XCB_ATOM_ATOM,
                      /*format=*/32, 1, &kXdndVersion);
  xcb_unmap_window(conn, window);
  const uint32_t stack_mode[] = {XCB_STACK_MODE_ABOVE};
  xcb_configure_window(conn, window, XCB_CONFIG_WINDOW_STACK_MODE, stack_mode);
  xcb_flush(conn);
  return window;
}

/// Maps the window over box and raises it, or unmaps it. Callers pass a null
/// box when they unmap.
void MapSelectionWindow(xwayland_server* xwayland, xcb_window_t window,
                        const kywc_box* box, bool map) {
  xcb_connection_t* conn = xwayland->xcb_conn;
  if (map) {
    CHECK(box != nullptr) << "Mapping the selection window needs a box";
    xcb_map_window(conn, window);
    const uint32_t geometry[] = {
        static_cast<uint32_t>(box->x), static_cast<uint32_t>(box->y),
        static_cast<uint32_t>(box->width), static_cast<uint32_t>(box->height)};
    xcb_configure_window(conn, window, GeometryMask(), geometry);
    const uint32_t stack_mode[] = {XCB_STACK_MODE_ABOVE};
    xcb_configure_window(conn, window, XCB_CONFIG_WINDOW_STACK_MODE,
                         stack_mode);
  } else {
    xcb_unmap_window(conn, window);
  }
  xcb_flush(conn);
}

/// Starts a transfer of mime_type from the X11 drag source into fd. Returns
/// nullptr if it could not be allocated.
xwayland_data_transfer* CreateTransfer(xwayland_drag_x11* drag_x11,
                                       const char* mime_type, int fd) {
  // nothrow keeps the C contract: report allocation failure, do not throw
  // through the C caller.
  auto* transfer = new (std::nothrow) xwayland_data_transfer();
  if (transfer == nullptr) {
    return nullptr;
  }

  transfer->wl_client_fd = fd;
  transfer->mime_type = strdup(mime_type);
  if (transfer->mime_type == nullptr) {
    delete transfer;
    return nullptr;
  }

  wl_list_insert(&drag_x11->transfers, &transfer->link);
  return transfer;
}

/// Ends the transfer and closes its fd.
void DestroyTransfer(xwayland_data_transfer* transfer) {
  if (transfer->event_source != nullptr) {
    wl_event_source_remove(transfer->event_source);
  }
  wl_list_remove(&transfer->link);
  close(transfer->wl_client_fd);
  // Both come from C allocators: xcb and strdup().
  std::free(transfer->property_reply);
  std::free(transfer->mime_type);
  delete transfer;
}

}  // namespace
}  // namespace xwayland
}  // namespace flakewm

/// The C side only keeps a pointer to it, in struct xwayland_server.
// NOLINTNEXTLINE(readability-identifier-naming): the C name
struct xwayland_selection {
  explicit xwayland_selection(xwayland_server* xwayland) : guard(xwayland) {}

  flakewm::xwayland::SelectionGuard guard;
};

// The C entry points declared in the header.

// NOLINTNEXTLINE(readability-identifier-naming)
bool xwayland_selection_create(xwayland_server* xwayland) {
  // nothrow keeps the C contract: report allocation failure, do not throw
  // through the C caller.
  xwayland->selection = new (std::nothrow) xwayland_selection(xwayland);
  return xwayland->selection != nullptr;
}

// NOLINTNEXTLINE(readability-identifier-naming)
void xwayland_selection_destroy(xwayland_server* xwayland) {
  delete xwayland->selection;
  xwayland->selection = nullptr;
}

// NOLINTNEXTLINE(readability-identifier-naming)
void xwayland_selection_reset(xwayland_server* xwayland) {
  xwayland->selection->guard.Reset();
}

// NOLINTNEXTLINE(readability-identifier-naming)
int xwayland_handle_selection_event(xwayland_server* xwayland,
                                    xcb_generic_event_t* event) {
  return flakewm::xwayland::HandleSelectionEvent(
             xwayland, &xwayland->selection->guard, *event)
             ? 1
             : 0;
}

// NOLINTNEXTLINE(readability-identifier-naming)
void xwayland_create_seletion_window(xwayland_server* xwayland,
                                     xcb_window_t* window, int16_t x, int16_t y,
                                     uint16_t width, uint16_t height) {
  *window =
      flakewm::xwayland::CreateSelectionWindow(xwayland, x, y, width, height);
}

// NOLINTNEXTLINE(readability-identifier-naming)
void xwayland_map_selection_window(xwayland_server* xwayland,
                                   xcb_window_t window, kywc_box* box,
                                   bool map) {
  flakewm::xwayland::MapSelectionWindow(xwayland, window, box, map);
}

// NOLINTNEXTLINE(readability-identifier-naming)
xwayland_data_transfer* xwayland_data_transfer_create(
    xwayland_drag_x11* drag_x11, const char* mime_type, int fd) {
  return flakewm::xwayland::CreateTransfer(drag_x11, mime_type, fd);
}

// NOLINTNEXTLINE(readability-identifier-naming)
void xwayland_data_transfer_destroy(xwayland_data_transfer* transfer) {
  flakewm::xwayland::DestroyTransfer(transfer);
}
