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
// This is NOT a vendored file, but a compositor-native adapter of GXDE KWin's
// Material Shell Present Windows (Win+A), adapted from Deepin KWin.
// Drag-and-drop portals use the original layout to avoid the portal panel.

#include <glib.h>
#include <linux/input-event-codes.h>
#include <wayland-server-core.h>
#include <wayland-util.h>
#include <xkbcommon/xkbcommon.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "absl/log/log.h"
#include "src/c_compact.h"
#include "src/shell/material/icons/icons.h"
#include "src/shell/material/present_windows/overview_grid.h"
#include "src/shell/material/theme/theme.h"
#include "src/shell/shell_ui.h"

namespace flakewm {
namespace shell {
namespace {

/// KWin presentwindows.cpp: m_fadeDuration = animationTime(150).
constexpr double kFadeDuration = 150.0;
/// WindowMotionManager settles in about this long.
constexpr double kMoveDuration = 200.0;
constexpr int kTickMs = 10;
/// calculateWindowTransformationsNatural: the 20's and 10's margins.
constexpr double kLayoutMargin = 20.0;
/// m_accuracy = PresentWindowsConfig::accuracy() * 20.
constexpr double kLayoutAccuracy = 20.0;
constexpr double kOverlapPad = 5.0;
constexpr double kOverviewOpacity = 0.85;
constexpr double kPanelDim = 0.60;
constexpr int kCardRadius = 16;
constexpr int kCardOutline = 2;
constexpr int kIconSize = 18;
constexpr int kCaptionHeight = 32;
constexpr int kCaptionInset = 8;
constexpr int kCaptionPadding = 10;
constexpr int kCaptionPointSize = 10;
constexpr int kCloseButtonSize = 32;
constexpr int kCloseButtonInset = 8;
constexpr int kFilterHeight = 44;
constexpr int kFilterWidth = 360;
constexpr int kSearchMargin = 16;
constexpr double kMinZoom = 1.05;
constexpr double kMaxScaleCap = 2.0;
/// The filter holds less than this many bytes.
constexpr size_t kFilterCap = 1024;
/// Windows larger than this in either direction are never enlarged.
constexpr double kLargeWindow = 300.0;
/// Steps that walk to the far end of a row or a column.
constexpr int kFarEnd = 1000;

constexpr float kTransparent[4] = {0.0f, 0.0f, 0.0f, 0.0f};
constexpr char kEllipsis[] = "…";

/// Drops a wlr_buffer reference.
struct BufferDrop {
  void operator()(wlr_buffer* buffer) const { wlr_buffer_drop(buffer); }
};
using Buffer = std::unique_ptr<wlr_buffer, BufferDrop>;

/// Frees memory that GLib allocated.
struct GFree {
  void operator()(char* chars) const { g_free(chars); }
};
using GChars = std::unique_ptr<char, GFree>;

using Box = material::OverviewBox;

double Clamp01(double value) { return std::clamp(value, 0.0, 1.0); }

double Smoothstep(double t) {
  t = Clamp01(t);
  return t * t * (3.0 - 2.0 * t);
}

/// Moves current towards target by at most step.
double Approach(double current, double target, double step) {
  if (current < target) {
    return std::min(target, current + step);
  }
  return std::max(target, current - step);
}

uint64_t NowMs() {
  return std::chrono::duration_cast<std::chrono::milliseconds>(
             std::chrono::steady_clock::now().time_since_epoch())
      .count();
}

int RoundToInt(double value) { return static_cast<int>(std::lround(value)); }

bool BoxOverlap(const Box& a, const Box& b, double pad) {
  return a.x - pad < b.x + b.w + pad && b.x - pad < a.x + a.w + pad &&
         a.y - pad < b.y + b.h + pad && b.y - pad < a.y + a.h + pad;
}

Box BoxUnion(Box a, const Box& b) {
  if (b.x < a.x) {
    a.w += a.x - b.x;
    a.x = b.x;
  }
  if (b.y < a.y) {
    a.h += a.y - b.y;
    a.y = b.y;
  }
  if (b.x + b.w > a.x + a.w) {
    a.w = b.x + b.w - a.x;
  }
  if (b.y + b.h > a.y + a.h) {
    a.h = b.y + b.h - a.y;
  }
  return a;
}

Box ToBox(const kywc_box& box) {
  return {static_cast<double>(box.x), static_cast<double>(box.y),
          static_cast<double>(box.width), static_cast<double>(box.height)};
}

bool PointInBox(double x, double y, const Box& box) {
  return x >= box.x && y >= box.y && x < box.x + box.w && y < box.y + box.h;
}

Box Lerp(const Box& from, const Box& to, double t) {
  return {from.x + (to.x - from.x) * t, from.y + (to.y - from.y) * t,
          from.w + (to.w - from.w) * t, from.h + (to.h - from.h) * t};
}

/// Upstream presentwindows.h: width / w->width() * w->height().
double HeightForWidth(const Box& original, double width) {
  if (original.w <= 0) {
    return 0;
  }
  return width * original.h / original.w;
}

/// Returns true if the candidate leaves inner, or overlaps another target.
bool LayoutBlocked(const Box& candidate, size_t self,
                   const std::vector<Box>& targets, const Box& inner) {
  if (candidate.x < inner.x || candidate.y < inner.y ||
      candidate.x + candidate.w > inner.x + inner.w ||
      candidate.y + candidate.h > inner.y + inner.h) {
    return true;
  }
  for (size_t i = 0; i < targets.size(); i++) {
    if (i != self && BoxOverlap(candidate, targets[i], kOverlapPad)) {
      return true;
    }
  }
  return false;
}

/// Pushes overlapping windows apart, slightly at a time, to brute-force the
/// best positions over many iterations. Returns their bounding box.
Box SpreadWindows(std::vector<Box>& targets, const kywc_box& area) {
  const size_t count = targets.size();
  Box bounds = ToBox(area);
  std::vector<int> direction(count);
  for (size_t i = 0; i < count; i++) {
    bounds = BoxUnion(bounds, targets[i]);
    direction[i] = static_cast<int>(i % 4);
  }

  bool overlap = false;
  do {
    overlap = false;
    for (size_t w = 0; w < count; w++) {
      Box& target_w = targets[w];
      for (size_t e = 0; e < count; e++) {
        if (w == e) {
          continue;
        }
        Box& target_e = targets[e];
        if (!BoxOverlap(target_w, target_e, kOverlapPad)) {
          continue;
        }
        overlap = true;

        // Determine the pushing direction.
        double dx = target_e.x + target_e.w / 2 - (target_w.x + target_w.w / 2);
        double dy = target_e.y + target_e.h / 2 - (target_w.y + target_w.h / 2);
        if (dx == 0 && dy == 0) {
          dx = 1;
        }
        // Approximate a vector of about m_accuracy magnitude.
        double manhattan = std::fabs(dx) + std::fabs(dy);
        dx *= kLayoutAccuracy / manhattan;
        dy *= kLayoutAccuracy / manhattan;
        target_w.x -= dx;
        target_w.y -= dy;
        target_e.x += dx;
        target_e.y += dy;

        // Split the screen into nine sections, and pull w towards the corner
        // of its section. Alternate the corners on the edge sections.
        auto x_section =
            static_cast<int>((target_w.x - bounds.x) / (bounds.w / 3.0));
        auto y_section =
            static_cast<int>((target_w.y - bounds.y) / (bounds.h / 3.0));
        if (x_section != 1 || y_section != 1) {
          if (x_section == 1) {
            x_section = direction[w] / 2 != 0 ? 2 : 0;
          }
          if (y_section == 1) {
            y_section = direction[w] % 2 != 0 ? 2 : 0;
          }
        }
        double px = 0;
        double py = 0;
        const double cx = target_w.x + target_w.w / 2;
        const double cy = target_w.y + target_w.h / 2;
        if (x_section == 0 && y_section == 0) {
          px = bounds.x - cx;
          py = bounds.y - cy;
        } else if (x_section == 2 && y_section == 0) {
          px = bounds.x + bounds.w - cx;
          py = bounds.y - cy;
        } else if (x_section == 2 && y_section == 2) {
          px = bounds.x + bounds.w - cx;
          py = bounds.y + bounds.h - cy;
        } else if (x_section == 0 && y_section == 2) {
          px = bounds.x - cx;
          py = bounds.y + bounds.h - cy;
        }
        if (px != 0 || py != 0) {
          manhattan = std::fabs(px) + std::fabs(py);
          px *= kLayoutAccuracy / manhattan;
          py *= kLayoutAccuracy / manhattan;
          target_w.x += px;
          target_w.y += py;
        }

        // Update the bounding box.
        bounds = BoxUnion(bounds, target_w);
        bounds = BoxUnion(bounds, target_e);
      }
    }
  } while (overlap);
  return bounds;
}

/// Enlarges the windows into the gaps where they have the space.
void FillGaps(std::vector<Box>& targets, const std::vector<Box>& original,
              const Box& inner) {
  bool moved = false;
  do {
    moved = false;
    for (size_t w = 0; w < targets.size(); w++) {
      // This may cause slight distortion if enlarged a large amount.
      const double width_diff = kLayoutAccuracy;
      double height_diff =
          HeightForWidth(original[w], targets[w].w + width_diff) - targets[w].h;
      // Also move in the direction of the enlargement, which lets the center
      // windows grow.
      const double x_diff = width_diff / 2;
      double y_diff = height_diff / 2;
      // height_diff and y_diff are computed again after each enlargement, to
      // keep the aspect ratio error low.
      for (int attempt = 0; attempt < 4; attempt++) {
        Box candidate = targets[w];
        switch (attempt) {
          case 0:  // top-right
            candidate.x += x_diff;
            candidate.y -= y_diff + height_diff;
            break;
          case 1:  // bottom-right
            candidate.x += x_diff;
            candidate.y += y_diff;
            break;
          case 2:  // bottom-left
            candidate.x -= x_diff + width_diff;
            candidate.y += y_diff;
            break;
          default:  // top-left
            candidate.x -= x_diff + width_diff;
            candidate.y -= y_diff + height_diff;
            break;
        }
        candidate.w += width_diff;
        candidate.h += height_diff;
        if (LayoutBlocked(candidate, w, targets, inner)) {
          continue;
        }
        targets[w] = candidate;
        moved = true;
        height_diff = HeightForWidth(original[w], targets[w].w + width_diff) -
                      targets[w].h;
        y_diff = height_diff / 2;
      }
    }
  } while (moved);
}

/// Port of PresentWindowsEffect::calculateWindowTransformationsNatural.
/// targets enters holding the original geometry of each window, and leaves
/// holding the layout targets. area is the usable area and full the whole
/// output, both output-local.
void Layout(std::vector<Box>& targets, const kywc_box& area,
            const kywc_box& full) {
  if (targets.empty()) {
    return;
  }
  const std::vector<Box> original = targets;

  if (targets.size() == 1) {
    // Just move the window to its original location, to save time.
    const Box& only = targets[0];
    if (only.x >= full.x && only.y >= full.y &&
        only.x + only.w <= full.x + full.width &&
        only.y + only.h <= full.y + full.height) {
      return;
    }
  }

  Box bounds = SpreadWindows(targets, area);

  // Work out the scaling. The margins keep the windows off the edge of the
  // screen.
  const auto area_width = static_cast<double>(area.width);
  const auto area_height = static_cast<double>(area.height);
  double scale = 1.0;
  if (bounds.x == area.x && bounds.y == area.y && bounds.w == area.width &&
      bounds.h == area.height) {
    scale = 1.0;  // Do not add borders to the screen.
  } else if (area_width / bounds.w < area_height / bounds.h) {
    scale = (area_width - kLayoutMargin) / bounds.w;
  } else {
    scale = (area_height - kLayoutMargin) / bounds.h;
  }
  // Make the bounding box fill the screen for the transform below.
  bounds = {
      (bounds.x * scale - (area_width - kLayoutMargin - bounds.w * scale) / 2 -
       10.0) /
          scale,
      (bounds.y * scale - (area_height - kLayoutMargin - bounds.h * scale) / 2 -
       10.0) /
          scale,
      area_width / scale,
      area_height / scale,
  };
  // Move all windows back onto the screen and set their scale.
  for (Box& target : targets) {
    target = {(target.x - bounds.x) * scale + area.x,
              (target.y - bounds.y) * scale + area.y, target.w * scale,
              target.h * scale};
  }

  const double border_inset = 10.0 / scale;
  const Box inner = {area.x + border_inset, area.y + border_inset,
                     area_width - 2 * border_inset,
                     area_height - 2 * border_inset};
  FillGaps(targets, original, inner);

  // The enlarging above can take windows over the 1.0 or 2.0 scale. That is
  // not wanted, but doing this in that loop would never end.
  for (size_t w = 0; w < targets.size(); w++) {
    const bool large =
        original[w].w > kLargeWindow || original[w].h > kLargeWindow;
    const double s = targets[w].w / original[w].w;
    if (s > kMaxScaleCap || (s > 1.0 && large)) {
      const double capped = large ? 1.0 : kMaxScaleCap;
      const double cx = targets[w].x + targets[w].w / 2;
      const double cy = targets[w].y + targets[w].h / 2;
      targets[w].w = original[w].w * capped;
      targets[w].h = original[w].h * capped;
      targets[w].x = cx - targets[w].w / 2;
      targets[w].y = cy - targets[w].h / 2;
    }
  }
}

/// Returns a copy of a client string as valid UTF-8. X11 clients may set any
/// bytes, and the GLib UTF-8 functions can read past the end of invalid input.
GChars ValidUtf8(const char* text) {
  return GChars(g_utf8_make_valid(text != nullptr ? text : "", -1));
}

/// Fits a window title within the caption while retaining both ends.
std::string ElideCaptionMiddle(const char* client_text, int max_width) {
  const GChars valid = ValidUtf8(client_text);
  const char* text = valid.get();
  if (*text == '\0') {
    return {};
  }
  auto fits = [max_width](const std::string& probe) {
    int width = 0;
    int height = 0;
    painter_get_text_size(probe.c_str(), nullptr, kCaptionPointSize, &width,
                          &height);
    return width <= max_width;
  };
  std::string whole(text);
  if (fits(whole)) {
    return whole;
  }

  const auto count = static_cast<int>(g_utf8_strlen(text, -1));
  // The byte offset of character index.
  auto offset = [text](int index) {
    return static_cast<size_t>(g_utf8_offset_to_pointer(text, index) - text);
  };
  // The largest head that still fits with the ellipsis.
  int low = 0;
  int high = count;
  while (low < high) {
    const int middle = (low + high + 1) / 2;
    if (fits(whole.substr(0, offset(middle)) + kEllipsis)) {
      low = middle;
    } else {
      high = middle - 1;
    }
  }
  if (low == 0) {
    return kEllipsis;
  }
  const std::string head = whole.substr(0, offset(low)) + kEllipsis;
  // The largest tail that still fits with this head.
  int tail_low = 0;
  int tail_high = count - low;
  while (tail_low < tail_high) {
    const int middle = (tail_low + tail_high + 1) / 2;
    if (fits(head + whole.substr(offset(count - middle)))) {
      tail_low = middle;
    } else {
      tail_high = middle - 1;
    }
  }
  return head + whole.substr(offset(count - tail_low));
}

bool ViewMatchesFilter(const view& window, const std::string& filter) {
  if (filter.empty()) {
    return true;
  }
  const GChars title(g_utf8_casefold(ValidUtf8(window.base.title).get(), -1));
  const GChars app_id(g_utf8_casefold(ValidUtf8(window.base.app_id).get(), -1));
  const GChars needle(g_utf8_casefold(filter.c_str(), -1));
  return std::strstr(title.get(), needle.get()) != nullptr ||
         std::strstr(app_id.get(), needle.get()) != nullptr;
}

/// A window belongs to the effect when its geometry intersects the area.
/// Comparing view->output fails when outputs overlap (clone or mirror).
bool ViewIntersectsArea(const view& window, const kywc_box& area) {
  const kywc_box& geometry = window.base.geometry;
  return geometry.x < area.x + area.width &&
         geometry.x + geometry.width > area.x &&
         geometry.y < area.y + area.height &&
         geometry.y + geometry.height > area.y;
}

/// What the view manager would show now: a mapped view whose tree is not
/// hidden by minimizing, see view_do_minimized(). Not the state from when the
/// effect was shown: activating an item unminimizes its view, and restoring
/// the old state would hide a view that is activated (issue #2).
bool ViewTreeShouldBeVisible(const view& window) {
  return window.base.mapped && !window.base.minimized;
}

/// Returns true if the workspace was not destroyed.
bool WorkspaceExists(const workspace* desktop) {
  const uint32_t count = workspace_manager_get_count();
  for (uint32_t i = 0; i < count; i++) {
    if (workspace_by_position(i) == desktop) {
      return true;
    }
  }
  return false;
}

/// A set of views that forgets a view when it is destroyed, so that it never
/// holds a dangling pointer.
class ViewSet {
 public:
  ViewSet() = default;
  ViewSet(const ViewSet&) = delete;
  ViewSet& operator=(const ViewSet&) = delete;
  ~ViewSet() { Clear(); }

  bool Contains(const view* window) const {
    return std::ranges::any_of(entries_, [window](const auto& entry) {
      return entry->window == window;
    });
  }

  void Add(view* window) {
    if (Contains(window)) {
      return;
    }
    auto entry = std::make_unique<Entry>();
    entry->owner = this;
    entry->window = window;
    entry->destroy.notify = HandleDestroy;
    wl_signal_add(&window->base.events.destroy, &entry->destroy);
    entries_.push_back(std::move(entry));
  }

  void Remove(const view* window) {
    const auto it = std::ranges::find_if(entries_, [window](const auto& entry) {
      return entry->window == window;
    });
    if (it != entries_.end()) {
      wl_list_remove(&(*it)->destroy.link);
      entries_.erase(it);
    }
  }

  void Clear() {
    for (const auto& entry : entries_) {
      wl_list_remove(&entry->destroy.link);
    }
    entries_.clear();
  }

  /// Returns the views, in no particular order.
  std::vector<view*> Views() const {
    std::vector<view*> views;
    views.reserve(entries_.size());
    for (const auto& entry : entries_) {
      views.push_back(entry->window);
    }
    return views;
  }

 private:
  /// Standard layout, so that wl_container_of() can get back to it.
  struct Entry {
    ViewSet* owner = nullptr;
    view* window = nullptr;
    wl_listener destroy = {};
  };

  static void HandleDestroy(wl_listener* listener, void* /*data*/) {
    auto* entry =
        wl_container_of(listener, static_cast<Entry*>(nullptr), destroy);
    // Unlinks the listener and frees the entry. wl_signal_emit_mutable()
    // copes with that.
    entry->owner->Remove(entry->window);
  }

  std::vector<std::unique_ptr<Entry>> entries_;
};

/// A window that the effect shows. Standard layout, so that
/// wl_container_of() can get back from a listener to it.
struct PresentItem {
  view* window = nullptr;
  workspace* desktop = nullptr;
  thumbnail* window_thumbnail = nullptr;
  ky_scene_tree* tree = nullptr;
  ky_scene_tree* close_tree = nullptr;
  ky_scene_buffer* thumb = nullptr;
  ky_scene_rect* frame = nullptr;
  ky_scene_buffer* icon = nullptr;
  ky_scene_buffer* caption = nullptr;
  ky_scene_buffer* close_button = nullptr;
  int caption_width = 0;
  int caption_icon_x = 0;
  Box original;  ///< The window geometry.
  Box target;    ///< Where the layout puts it.
  Box from;      ///< Where the animation starts.
  Box to;        ///< Where the animation ends.
  Box current;   ///< Where the animation is.
  Box close_box;
  double opacity = 0.0;
  double highlight = 1.0;
  /// False once the view is being destroyed.
  bool view_alive = false;
  wl_listener thumbnail_update = {};
  wl_listener thumbnail_destroy = {};
  wl_listener view_destroy = {};
};

void HandleThumbnailUpdate(wl_listener* listener, void* data) {
  auto* item = wl_container_of(listener, static_cast<PresentItem*>(nullptr),
                               thumbnail_update);
  const auto* event = static_cast<thumbnail_update_event*>(data);
  if (event->buffer_changed && item->thumb->buffer != event->buffer) {
    ky_scene_buffer_set_buffer(item->thumb, event->buffer);
  } else {
    ky_scene_node_push_damage(&item->thumb->node, KY_SCENE_DAMAGE_HARMLESS,
                              nullptr);
  }
}

void HandleThumbnailDestroy(wl_listener* listener, void* /*data*/) {
  auto* item = wl_container_of(listener, static_cast<PresentItem*>(nullptr),
                               thumbnail_destroy);
  wl_list_remove(&item->thumbnail_update.link);
  wl_list_remove(&item->thumbnail_destroy.link);
  item->window_thumbnail = nullptr;
  ky_scene_buffer_set_buffer(item->thumb, nullptr);
}

/// Where the portal panel is, in layout coordinates.
kywc_box portal_reserved = {};

class PresentWindows;

/// The effect, while the server runs.
PresentWindows* instance = nullptr;

/// The Present Windows effect. There is one, made by
/// present_windows_create().
class PresentWindows {
 public:
  explicit PresentWindows(view_manager* manager);
  PresentWindows(const PresentWindows&) = delete;
  PresentWindows& operator=(const PresentWindows&) = delete;
  ~PresentWindows();

  /// Makes the timer and binds the shortcut. Returns false if it fails.
  bool Init();

  /// See present_windows_toggle().
  void Toggle();
  /// See present_windows_show_uuids().
  bool ShowUuids(const char* const* uuids, size_t count);
  /// See present_windows_portal_begin().
  bool PortalBegin();
  /// See present_windows_portal_end().
  void PortalEnd();
  /// See present_windows_portal_active().
  bool PortalActive() const { return portal_ && enabled_; }
  /// See present_windows_portal_in_area().
  bool PortalInArea(int x, int y) const;
  /// See present_windows_portal_view_at().
  view* PortalViewAt(double lx, double ly, double* sx, double* sy) const;
  /// See present_windows_portal_item_count().
  size_t PortalItemCount() const { return enabled_ ? items_.size() : 0; }
  /// See present_windows_portal_item().
  view* PortalItem(size_t index, kywc_box* box) const;

 private:
  static void HandleOutputDestroy(wl_listener* listener, void* data);
  static void HandleThemeUpdate(wl_listener* listener, void* data);
  static void HandleServerDestroy(wl_listener* listener, void* data);
  static void HandleItemViewDestroy(wl_listener* listener, void* data);
  static int HandleTick(void* data);
  static void HandleShortcut(key_binding* binding, void* data);

  static bool HandlePointerMotion(seat_pointer_grab* grab, uint32_t time,
                                  double lx, double ly);
  static bool HandlePointerButton(seat_pointer_grab* grab, uint32_t time,
                                  uint32_t button, bool pressed);
  static bool HandlePointerAxis(seat_pointer_grab* grab, uint32_t time,
                                bool vertical, double value);
  static void HandlePointerCancel(seat_pointer_grab* grab);
  static bool HandleKey(seat_keyboard_grab* grab, keyboard* source,
                        uint32_t time, uint32_t key, bool pressed,
                        uint32_t modifiers);
  static void HandleKeyboardCancel(seat_keyboard_grab* grab);
  static bool HandleTouch(seat_touch_grab* grab, uint32_t time, bool down);
  static bool HandleTouchMotion(seat_touch_grab* grab, uint32_t time, double lx,
                                double ly);
  static void HandleTouchCancel(seat_touch_grab* grab);

  static constexpr seat_pointer_grab_interface kPointerImpl = {
      .motion = HandlePointerMotion,
      .button = HandlePointerButton,
      .axis = HandlePointerAxis,
      .cancel = HandlePointerCancel,
  };
  static constexpr seat_keyboard_grab_interface kKeyboardImpl = {
      .key = HandleKey,
      .cancel = HandleKeyboardCancel,
  };
  static constexpr seat_touch_grab_interface kTouchImpl = {
      .touch = HandleTouch,
      .motion = HandleTouchMotion,
      .cancel = HandleTouchCancel,
  };

  // The window group. Empty means every window, like the Win+A shortcut.
  bool SetGroup(const char* const* uuids, size_t count);
  bool GroupEquals(const char* const* uuids, size_t count) const;
  bool ViewInGroup(const view& window) const;

  /// Returns the views to show, each with the first workspace it is on,
  /// sorted like upstream's std::sort on the window list. exclude is a view
  /// that is being destroyed: it may still be mapped and linked.
  std::vector<std::pair<view*, workspace*>> CollectViews(
      const view* exclude) const;
  bool CreateItems(const view* exclude);
  std::unique_ptr<PresentItem> CreateItem(view* window, workspace* desktop,
                                          const Box& original,
                                          const Box& target);
  void DestroyContents(bool restore);
  /// Repaints chrome at the active output's fractional scale.
  void PaintItemChrome(PresentItem& item);
  void RefreshChrome();
  void UpdateOutputGeometry();
  void UpdateFilterFrame();
  void Rebuild(const view* exclude);

  void SetOutput(output* screen);
  bool Show();
  void Teardown();
  void SetEnabled(bool enabled);

  /// Returns the cursor position, output-local.
  std::pair<double, double> CursorLocal() const;
  int ItemAt(double x, double y) const;
  double ZoomCapFor(const PresentItem& item) const;
  void ApplyItemVisuals(size_t index);
  int Tick();
  void UpdateHover();
  void ActivateItem(int index);
  int RelativeItem(int index, int xdiff, int ydiff, bool wrap) const;
  void CloseItem(int index);
  bool PointerButton(uint32_t button, bool pressed);
  bool Key(keyboard* source, uint32_t key, bool pressed, uint32_t modifiers);
  void Highlight(int index);

  view_manager* const manager_;
  ky_scene_tree* tree_ = nullptr;
  ky_scene_rect* backdrop_ = nullptr;
  ky_scene_rect* panel_dim_ = nullptr;
  ky_scene_tree* filter_tree_ = nullptr;
  output* output_ = nullptr;
  kywc_box area_ = {};  ///< The usable area, output-local.
  kywc_box full_ = {};  ///< The whole output, output-local.
  // Each item owns listeners, so their addresses must not move.
  std::vector<std::unique_ptr<PresentItem>> items_;
  int highlighted_ = -1;
  /// The views whose real tree may have been hidden while the effect is
  /// shown.
  ViewSet restore_;
  /// The views closed through the effect, on their way out.
  ViewSet pending_;
  wl_event_source* timer_ = nullptr;
  uint64_t last_ms_ = 0;
  double elapsed_ms_ = 0.0;
  double chrome_opacity_ = 0.0;
  float painted_scale_ = 0.0f;
  double backdrop_alpha_ = 0.0;
  double panel_alpha_ = 0.0;
  std::string filter_;
  /// When set, only the views with these uuids are laid out. The dock uses
  /// it to present the windows of one application.
  std::vector<std::string> group_;
  uint32_t last_key_ = 0;
  bool key_released_ = false;
  bool enabled_ = false;
  bool closing_ = false;
  bool portal_ = false;
  bool cursor_locked_ = false;
  seat_pointer_grab pointer_grab_ = {};
  seat_keyboard_grab keyboard_grab_ = {};
  seat_touch_grab touch_grab_ = {};
  wl_listener output_destroy_ = {};
  wl_listener theme_update_ = {};
  wl_listener server_destroy_ = {};
};

PresentWindows::PresentWindows(view_manager* manager) : manager_(manager) {
  theme_update_.notify = HandleThemeUpdate;
  wl_list_init(&theme_update_.link);
  output_destroy_.notify = HandleOutputDestroy;
  wl_list_init(&output_destroy_.link);
  server_destroy_.notify = HandleServerDestroy;
  wl_list_init(&server_destroy_.link);
  pointer_grab_.interface = &kPointerImpl;
  pointer_grab_.data = this;
  keyboard_grab_.interface = &kKeyboardImpl;
  keyboard_grab_.data = this;
  touch_grab_.interface = &kTouchImpl;
  touch_grab_.data = this;

  view_layer* layer = view_manager_get_layer(LAYER_ON_SCREEN_DISPLAY, false);
  tree_ = ky_scene_tree_create(layer->tree);
  ky_scene_node_set_enabled(&tree_->node, false);
  backdrop_ = ky_scene_rect_create(tree_, 0, 0, kTransparent);
  panel_dim_ = ky_scene_rect_create(tree_, 0, 0, kTransparent);
}

PresentWindows::~PresentWindows() {
  if (enabled_ || closing_) {
    Teardown();
  }
  wl_list_remove(&theme_update_.link);
  wl_list_remove(&server_destroy_.link);
  wl_list_remove(&output_destroy_.link);
  if (timer_ != nullptr) {
    wl_event_source_remove(timer_);
  }
  ky_scene_node_destroy(&tree_->node);
}

bool PresentWindows::Init() {
  timer_ =
      wl_event_loop_add_timer(manager_->server->event_loop, HandleTick, this);
  if (timer_ == nullptr) {
    return false;
  }
  // The timer and the grabs must be released before the display and the
  // event loop go away.
  wl_signal_add(&manager_->server->events.terminate, &server_destroy_);
  material_theme_add_update_listener(&theme_update_);

  // Without default key bindings the effect is still reachable by other
  // means.
  if (kywc_key_binding_defaults_disabled()) {
    return true;
  }
  key_binding* binding = kywc_key_binding_create(
      "Win+a:no", "toggle present windows (all desktops)");
  if (binding != nullptr &&
      kywc_key_binding_register(binding, KEY_BINDING_TYPE_TOGGLE_SHOW_WINDOWS,
                                HandleShortcut, this)) {
    return true;
  }
  if (binding != nullptr) {
    kywc_key_binding_destroy(binding);
  }
  LOG(ERROR) << "(PresentWindows) Failed to register the Win+a shortcut";
  return false;
}

bool PresentWindows::SetGroup(const char* const* uuids, size_t count) {
  group_.clear();
  if (uuids == nullptr) {
    return false;
  }
  for (size_t i = 0; i < count; i++) {
    if (uuids[i] != nullptr && *uuids[i] != '\0') {
      group_.emplace_back(uuids[i]);
    }
  }
  return !group_.empty();
}

bool PresentWindows::GroupEquals(const char* const* uuids, size_t count) const {
  if (group_.empty() || group_.size() != count) {
    return false;
  }
  for (size_t i = 0; i < count; i++) {
    if (uuids[i] == nullptr ||
        std::ranges::find(group_, uuids[i]) == group_.end()) {
      return false;
    }
  }
  return true;
}

bool PresentWindows::ViewInGroup(const view& window) const {
  if (group_.empty()) {
    return true;
  }
  return window.base.uuid != nullptr &&
         std::ranges::find(group_, window.base.uuid) != group_.end();
}

std::vector<std::pair<view*, workspace*>> PresentWindows::CollectViews(
    const view* exclude) const {
  std::vector<std::pair<view*, workspace*>> entries;
  const uint32_t count = workspace_manager_get_count();
  for (uint32_t i = 0; i < count; i++) {
    workspace* desktop = workspace_by_position(i);
    if (desktop == nullptr) {
      continue;
    }
    wl_list* head = &desktop->view_proxies;
    for (wl_list* link = head->next; link != head; link = link->next) {
      auto* proxy = wl_container_of(link, static_cast<view_proxy*>(nullptr),
                                    workspace_link);
      view* window = proxy->view;
      if (window == exclude || !window->base.mapped ||
          window->base.role != KYWC_VIEW_ROLE_NORMAL ||
          window->base.skip_switcher || !view_is_activatable(window) ||
          !ViewIntersectsArea(*window, output_->geometry) ||
          pending_.Contains(window) || !ViewInGroup(*window) ||
          !ViewMatchesFilter(*window, filter_)) {
        continue;
      }
      const bool seen = std::ranges::any_of(
          entries,
          [window](const auto& entry) { return entry.first == window; });
      if (!seen) {
        entries.emplace_back(window, desktop);
      }
    }
  }
  // A deterministic order like upstream's std::sort on the window list: by
  // row, then by column. Windows at the same position end up in reverse
  // order, as they always have, since the layout depends on the order.
  auto before = [](const view* a, const view* b) {
    const kywc_box& first = a->base.geometry;
    const kywc_box& second = b->base.geometry;
    return first.y < second.y || (first.y == second.y && first.x < second.x);
  };
  for (size_t i = 1; i < entries.size(); i++) {
    const std::pair<view*, workspace*> entry = entries[i];
    size_t j = i;
    while (j > 0 && !before(entries[j - 1].first, entry.first)) {
      entries[j] = entries[j - 1];
      j--;
    }
    entries[j] = entry;
  }
  return entries;
}

std::unique_ptr<PresentItem> PresentWindows::CreateItem(view* window,
                                                        workspace* desktop,
                                                        const Box& original,
                                                        const Box& target) {
  auto item = std::make_unique<PresentItem>();
  item->window = window;
  item->desktop = desktop;
  item->original = original;
  item->target = target;
  item->from = original;
  item->to = target;
  item->current = original;
  item->highlight = 1.0;
  item->opacity =
      window->base.minimized || desktop != workspace_manager_get_current()
          ? 0.0
          : 1.0;
  item->tree = ky_scene_tree_create(tree_);
  if (item->tree == nullptr) {
    return nullptr;
  }
  ky_scene_node_set_position(&item->tree->node, RoundToInt(original.x),
                             RoundToInt(original.y));

  item->frame = ky_scene_rect_create(item->tree, 0, 0, kTransparent);
  item->thumb = ky_scene_buffer_create(item->tree, nullptr);
  item->caption = ky_scene_buffer_create(item->tree, nullptr);
  item->icon = ky_scene_buffer_create(item->tree, nullptr);
  item->close_tree = ky_scene_tree_create(item->tree);
  if (item->frame == nullptr || item->thumb == nullptr ||
      item->caption == nullptr || item->icon == nullptr ||
      item->close_tree == nullptr) {
    ky_scene_node_destroy(&item->tree->node);
    return nullptr;
  }
  item->close_button = ky_scene_buffer_create(item->close_tree, nullptr);
  if (item->close_button == nullptr) {
    ky_scene_node_destroy(&item->tree->node);
    return nullptr;
  }
  constexpr int kThumbnailCorners[4] = {kCardRadius, kCardRadius, kCardRadius,
                                        kCardRadius};
  constexpr int kFrameCorners[4] = {
      kCardRadius + kCardOutline, kCardRadius + kCardOutline,
      kCardRadius + kCardOutline, kCardRadius + kCardOutline};
  ky_scene_node_set_radius(&item->thumb->node, kThumbnailCorners);
  ky_scene_node_set_radius(&item->frame->node, kFrameCorners);
  ky_scene_node_set_enabled(&item->close_tree->node, false);
  ky_scene_buffer_set_dest_size(item->thumb, RoundToInt(original.w),
                                RoundToInt(original.h));
  PaintItemChrome(*item);

  item->window_thumbnail = thumbnail_create_from_view(
      window,
      static_cast<uint32_t>(THUMBNAIL_DISABLE_SHADOW) |
          static_cast<uint32_t>(THUMBNAIL_ENABLE_SECURITY) |
          static_cast<uint32_t>(THUMBNAIL_FILTER_PREVIEW),
      1.0f);
  if (item->window_thumbnail == nullptr) {
    ky_scene_node_destroy(&item->tree->node);
    return nullptr;
  }
  // The live thumbnail stands in for the real tree while the overview is open.
  ky_scene_node_set_enabled(&window->tree->node, false);
  item->view_alive = true;
  item->view_destroy.notify = HandleItemViewDestroy;
  wl_signal_add(&window->base.events.destroy, &item->view_destroy);
  item->thumbnail_update.notify = HandleThumbnailUpdate;
  thumbnail_add_update_listener(item->window_thumbnail,
                                &item->thumbnail_update);
  item->thumbnail_destroy.notify = HandleThumbnailDestroy;
  thumbnail_add_destroy_listener(item->window_thumbnail,
                                 &item->thumbnail_destroy);
  thumbnail_mark_wants_update(item->window_thumbnail, true);
  thumbnail_update(item->window_thumbnail);
  return item;
}

bool PresentWindows::CreateItems(const view* exclude) {
  const std::vector<std::pair<view*, workspace*>> entries =
      CollectViews(exclude);
  if (entries.empty()) {
    return false;
  }

  std::vector<Box> original;
  original.reserve(entries.size());
  for (const auto& [window, desktop] : entries) {
    const kywc_box& geometry = window->base.geometry;
    original.push_back({static_cast<double>(geometry.x - output_->geometry.x),
                        static_cast<double>(geometry.y - output_->geometry.y),
                        static_cast<double>(geometry.width),
                        static_cast<double>(geometry.height)});
    restore_.Add(window);
  }
  kywc_box area = area_;
  if (portal_ && portal_reserved.width > 0) {
    // Keep the portal panel column free, so that its thumbnails stay usable.
    const int px = portal_reserved.x - output_->geometry.x;
    const int py = portal_reserved.y - output_->geometry.y;
    if (px > area.x + area.width / 2) {
      const int width = px - area.x - 24;
      if (width > area.width / 2) {
        area.width = width;
      }
    } else if (py > area.y + area.height / 2 && portal_reserved.height > 0) {
      const int height = py - area.y - 24;
      if (height > area.height / 2) {
        area.height = height;
      }
    }
  }
  VLOG(1) << "(Portal) layout area " << area.x << "," << area.y << " "
          << area.width << "x" << area.height << " full " << full_.width << "x"
          << full_.height;
  std::vector<Box> targets = original;
  if (portal_) {
    Layout(targets, area, full_);
  } else {
    const int search_space =
        std::min(kFilterHeight + 2 * kSearchMargin, area.height / 3);
    material::LayoutOverview(targets,
                             {static_cast<double>(area.x),
                              static_cast<double>(area.y + search_space),
                              static_cast<double>(area.width),
                              static_cast<double>(area.height - search_space)});
  }

  for (size_t i = 0; i < entries.size(); i++) {
    std::unique_ptr<PresentItem> item = CreateItem(
        entries[i].first, entries[i].second, original[i], targets[i]);
    if (item != nullptr) {
      items_.push_back(std::move(item));
    }
  }
  return !items_.empty();
}

void PresentWindows::DestroyContents(bool restore) {
  for (const auto& item : items_) {
    if (item->view_alive) {
      wl_list_remove(&item->view_destroy.link);
    }
    if (item->window_thumbnail != nullptr) {
      // Its destroy listener unlinks the item.
      thumbnail_destroy(item->window_thumbnail);
    }
    ky_scene_node_destroy(&item->tree->node);
  }
  items_.clear();
  highlighted_ = -1;
  if (filter_tree_ != nullptr) {
    ky_scene_node_destroy(&filter_tree_->node);
    filter_tree_ = nullptr;
  }
  if (restore) {
    for (view* window : restore_.Views()) {
      // Windows closed through the effect are on their way out: showing
      // their tree again would flicker it back before the destroy lands.
      if (!pending_.Contains(window)) {
        ky_scene_node_set_enabled(&window->tree->node,
                                  ViewTreeShouldBeVisible(*window));
      }
    }
    restore_.Clear();
  }
}

void PresentWindows::PaintItemChrome(PresentItem& item) {
  const float scale = output_->base.state.scale;
  const material_palette& palette = *material_theme_palette();
  float surface[4];
  float foreground[4];
  float outline[4];
  material_color_rgba(palette.surface_container, surface);
  material_color_rgba(palette.on_surface, foreground);
  material_color_rgba(palette.outline_variant, outline);

  item.caption_width = 0;
  ky_scene_buffer_set_buffer(item.caption, nullptr);
  ky_scene_buffer_set_buffer(item.icon, nullptr);
  const int max_width = RoundToInt(item.target.w) - 2 * kCaptionInset;
  if (max_width >= kCaptionHeight && item.target.h >= 2 * kCaptionHeight) {
    // The theme icon cache owns this buffer. The scene takes its own lock.
    wlr_buffer* icon =
        view_get_icon_buffer_by_size(item.window, kIconSize, scale);
    const int icon_space = icon != nullptr ? kIconSize + 8 : 0;
    const int padding = 2 * kCaptionPadding + icon_space;
    const std::string title =
        ElideCaptionMiddle(item.window->base.title, max_width - padding);
    int title_width = 0;
    int title_height = 0;
    painter_get_text_size(title.c_str(), nullptr, kCaptionPointSize,
                          &title_width, &title_height);
    if (!title.empty() || icon != nullptr) {
      draw_info info = {};
      info.width =
          std::min(max_width, std::max(kCaptionHeight, title_width + padding));
      info.height = kCaptionHeight;
      info.scale = scale;
      info.corner_mask = CORNER_MASK_ALL;
      info.corner_radius = kCaptionHeight / 2.0f;
      info.solid_rgba = surface;
      info.border_rgba = outline;
      info.border_mask = BORDER_MASK_ALL;
      info.border_width = 1;
      info.text = title.c_str();
      info.font_size = kCaptionPointSize;
      info.font_rgba = foreground;
      info.text_padding_left = kCaptionPadding + icon_space;
      const Buffer caption(painter_draw_buffer(&info));
      if (caption != nullptr) {
        item.caption_width = info.width;
        item.caption_icon_x =
            title.empty() ? (info.width - kIconSize) / 2 : kCaptionPadding;
        ky_scene_buffer_set_buffer(item.caption, caption.get());
        ky_scene_buffer_set_dest_size(item.caption, info.width, info.height);
        ky_scene_buffer_set_buffer(item.icon, icon);
        ky_scene_buffer_set_dest_size(item.icon, kIconSize, kIconSize);
      }
    }
  }

  material_color_rgba(palette.secondary_container, surface);
  material_color_rgba(palette.on_secondary_container, foreground);
  draw_info close = {};
  close.width = kCloseButtonSize;
  close.height = kCloseButtonSize;
  close.scale = scale;
  close.solid_rgba = surface;
  close.corner_mask = CORNER_MASK_ALL;
  close.corner_radius = kCloseButtonSize / 2.0f;
  close.symbol_svg = material_symbol_svg(MATERIAL_SYMBOL_CLOSE);
  close.symbol_rgba = foreground;
  close.symbol_size = 18;
  close.symbol_inset = -1;
  const Buffer close_buffer(painter_draw_buffer(&close));
  ky_scene_buffer_set_buffer(item.close_button, close_buffer.get());
  ky_scene_buffer_set_dest_size(item.close_button, close.width, close.height);
}

void PresentWindows::RefreshChrome() {
  painted_scale_ = output_->base.state.scale;
  for (const auto& item : items_) {
    // A card outlives its view while the overview closes.
    if (item->view_alive) {
      PaintItemChrome(*item);
    }
  }
  UpdateFilterFrame();
}

void PresentWindows::UpdateFilterFrame() {
  if (filter_tree_ != nullptr) {
    ky_scene_node_destroy(&filter_tree_->node);
    filter_tree_ = nullptr;
  }
  if (filter_.empty() || area_.width < 80 ||
      area_.height < 3 * (kFilterHeight + kSearchMargin)) {
    return;
  }
  const material_palette& palette = *material_theme_palette();
  float surface[4];
  float foreground[4];
  float outline[4];
  material_color_rgba(palette.surface_container, surface);
  material_color_rgba(
      items_.empty() ? palette.on_surface_variant : palette.on_surface,
      foreground);
  material_color_rgba(palette.secondary, outline);
  draw_info info = {};
  info.width = std::min(kFilterWidth, area_.width - 32);
  info.height = kFilterHeight;
  info.scale = output_->base.state.scale;
  info.solid_rgba = surface;
  info.border_rgba = outline;
  info.border_mask = BORDER_MASK_ALL;
  info.border_width = 2;
  info.corner_mask = CORNER_MASK_ALL;
  info.corner_radius = kFilterHeight / 2.0f;
  info.text = filter_.c_str();
  info.font_size = 12;
  info.font_rgba = foreground;
  info.text_padding_left = 18;
  const Buffer buffer(painter_draw_buffer(&info));
  if (buffer == nullptr) {
    return;
  }
  filter_tree_ = ky_scene_tree_create(tree_);
  if (filter_tree_ == nullptr) {
    return;
  }
  ky_scene_buffer* field = ky_scene_buffer_create(filter_tree_, buffer.get());
  if (field == nullptr) {
    ky_scene_node_destroy(&filter_tree_->node);
    filter_tree_ = nullptr;
    return;
  }
  ky_scene_node_set_position(&filter_tree_->node,
                             area_.x + (area_.width - info.width) / 2,
                             area_.y + kSearchMargin);
  ky_scene_buffer_set_dest_size(field, info.width, info.height);
}

void PresentWindows::SetOutput(output* screen) {
  wl_list_remove(&output_destroy_.link);
  wl_list_init(&output_destroy_.link);
  output_ = screen;
  if (screen != nullptr) {
    wl_signal_add(&screen->base.events.destroy, &output_destroy_);
  }
}

void PresentWindows::UpdateOutputGeometry() {
  const kywc_box& geometry = output_->geometry;
  const kywc_box& usable = output_->usable_area;
  area_ = {usable.x - geometry.x, usable.y - geometry.y, usable.width,
           usable.height};
  full_ = {0, 0, geometry.width, geometry.height};
  ky_scene_node_set_position(&tree_->node, geometry.x, geometry.y);
  ky_scene_rect_set_size(backdrop_, area_.width, area_.height);
  ky_scene_node_set_position(&backdrop_->node, area_.x, area_.y);

  // Dim the panel strips outside the usable area, like upstream darkens the
  // dock windows with multiplyBrightness(interpolate(0.40, 1.0, highlight)).
  std::vector<Box> strips;
  if (area_.y > 0) {
    strips.push_back(ToBox({0, 0, geometry.width, area_.y}));
  }
  if (area_.y + area_.height < geometry.height) {
    strips.push_back(ToBox({0, area_.y + area_.height, geometry.width,
                            geometry.height - area_.y - area_.height}));
  }
  if (area_.x > 0) {
    strips.push_back(ToBox({0, 0, area_.x, geometry.height}));
  }
  if (area_.x + area_.width < geometry.width) {
    strips.push_back(
        ToBox({area_.x + area_.width, 0, geometry.width - area_.x - area_.width,
               geometry.height}));
  }
  if (!strips.empty()) {
    Box panel = strips[0];
    for (const Box& strip : strips) {
      panel = BoxUnion(panel, strip);
    }
    ky_scene_rect_set_size(panel_dim_, static_cast<int>(panel.w),
                           static_cast<int>(panel.h));
    ky_scene_node_set_position(&panel_dim_->node, static_cast<int>(panel.x),
                               static_cast<int>(panel.y));
    ky_scene_node_set_enabled(&panel_dim_->node, true);
  } else {
    ky_scene_node_set_enabled(&panel_dim_->node, false);
  }
}

bool PresentWindows::Show() {
  SetOutput(input_current_output(input_manager_get_default_seat()));
  if (output_ == nullptr) {
    return false;
  }

  UpdateOutputGeometry();
  painted_scale_ = output_->base.state.scale;

  if (!CreateItems(nullptr)) {
    DestroyContents(true);
    SetOutput(nullptr);
    return false;
  }
  UpdateFilterFrame();

  // Like upstream's m_needInitialSelection: highlight the window under the
  // cursor, if any, else nothing.
  const auto [x, y] = CursorLocal();
  highlighted_ = ItemAt(x, y);

  elapsed_ms_ = 0;
  chrome_opacity_ = 0.0;
  backdrop_alpha_ = 0.0;
  panel_alpha_ = 0.0;
  ky_scene_node_set_enabled(&tree_->node, true);
  view_manager_show_desktop(false, true);
  return true;
}

void PresentWindows::Teardown() {
  wl_event_source_timer_update(timer_, 0);
  seat* default_seat = input_manager_get_default_seat();
  // The grabs stay through the closing animation, so that input stays
  // swallowed, like upstream keeps the effect active until it ends. Ending a
  // grab that is not the active one does nothing.
  seat_end_pointer_grab(default_seat, &pointer_grab_);
  seat_end_keyboard_grab(default_seat, &keyboard_grab_);
  seat_end_touch_grab(default_seat, &touch_grab_);
  if (cursor_locked_) {
    cursor_lock_image(default_seat->cursor, false);
    cursor_locked_ = false;
  }
  cursor_rebase(default_seat->cursor);
  ky_scene_node_set_enabled(&tree_->node, false);
  DestroyContents(true);
  pending_.Clear();
  // Like upstream: the filter does not survive deactivation.
  filter_.clear();
  group_.clear();
  SetOutput(nullptr);
  enabled_ = false;
  closing_ = false;
  portal_ = false;
}

void PresentWindows::SetEnabled(bool enabled) {
  if (enabled_ == enabled) {
    return;
  }
  seat* default_seat = input_manager_get_default_seat();
  if (enabled) {
    if (closing_) {
      // Shown again while closing: animate back from where it is.
      enabled_ = true;
      closing_ = false;
      elapsed_ms_ = 0;
      for (const auto& item : items_) {
        item->from = item->current;
        item->to = item->target;
      }
      output_schedule_frame(output_->wlr_output);
      return;
    }
    if (!Show()) {
      return;
    }
    enabled_ = true;
    closing_ = false;
    // A portal keeps the grabs of the ongoing drag: no grabs and no cursor
    // lock, the drag owns the pointer and the keyboard.
    if (!portal_) {
      cursor_set_image(default_seat->cursor, CURSOR_DEFAULT);
      cursor_lock_image(default_seat->cursor, true);
      cursor_locked_ = true;
      seat_start_pointer_grab(default_seat, &pointer_grab_);
      seat_start_keyboard_grab(default_seat, &keyboard_grab_);
      seat_start_touch_grab(default_seat, &touch_grab_);
    }
    last_ms_ = 0;
    wl_event_source_timer_update(timer_, kTickMs);
  } else {
    enabled_ = false;
    closing_ = true;
    elapsed_ms_ = 0;
    for (const auto& item : items_) {
      item->from = item->current;
      item->to = item->original;
    }
    output_schedule_frame(output_->wlr_output);
  }
}

void PresentWindows::Toggle() {
  if (!enabled_) {
    // The global shortcut presents every window, not a dock group.
    if (closing_) {
      Teardown();
    }
    group_.clear();
  }
  SetEnabled(!enabled_);
}

bool PresentWindows::ShowUuids(const char* const* uuids, size_t count) {
  if (uuids == nullptr || count == 0) {
    return false;
  }
  if (closing_) {
    // The old grid would animate out while the new group is laid out. Tear
    // it down at once, so that the request starts from a clean state.
    Teardown();
  }
  if (enabled_) {
    if (GroupEquals(uuids, count)) {
      return true;
    }
    if (!SetGroup(uuids, count)) {
      return false;
    }
    Rebuild(nullptr);
    return enabled_;
  }
  if (!SetGroup(uuids, count)) {
    return false;
  }
  SetEnabled(true);
  return enabled_;
}

bool PresentWindows::PortalBegin() {
  if (enabled_ || closing_) {
    return false;
  }
  group_.clear();
  portal_ = true;
  SetEnabled(true);
  if (!enabled_) {
    portal_ = false;
    return false;
  }
  return true;
}

void PresentWindows::PortalEnd() {
  if (portal_) {
    SetEnabled(false);
  }
}

bool PresentWindows::PortalInArea(int x, int y) const {
  if (!enabled_ || !portal_ || items_.empty()) {
    return false;
  }
  Box bounds = items_[0]->current;
  for (const auto& item : items_) {
    bounds = BoxUnion(bounds, item->current);
  }
  // Keep a margin, so that moving between thumbnails is not leaving.
  const kywc_box area = {
      static_cast<int>(bounds.x - 40), static_cast<int>(bounds.y - 40),
      static_cast<int>(bounds.w + 80), static_cast<int>(bounds.h + 80)};
  return kywc_box_contains_point(&area, x, y);
}

view* PresentWindows::PortalItem(size_t index, kywc_box* box) const {
  if (!enabled_ || index >= items_.size() || output_ == nullptr) {
    return nullptr;
  }
  const PresentItem& item = *items_[index];
  if (box != nullptr) {
    box->x = output_->geometry.x + static_cast<int>(item.current.x);
    box->y = output_->geometry.y + static_cast<int>(item.current.y);
    box->width = static_cast<int>(item.current.w);
    box->height = static_cast<int>(item.current.h);
  }
  return item.view_alive ? item.window : nullptr;
}

view* PresentWindows::PortalViewAt(double lx, double ly, double* sx,
                                   double* sy) const {
  if (!enabled_ || closing_ || output_ == nullptr) {
    return nullptr;
  }
  const double x = lx - output_->geometry.x;
  const double y = ly - output_->geometry.y;
  for (const auto& item : items_) {
    if (!item->view_alive || item->current.w <= 0 || item->current.h <= 0 ||
        !PointInBox(x, y, item->current)) {
      continue;
    }
    if (sx != nullptr) {
      *sx = (x - item->current.x) / item->current.w * item->original.w;
    }
    if (sy != nullptr) {
      *sy = (y - item->current.y) / item->current.h * item->original.h;
    }
    return item->window;
  }
  return nullptr;
}

std::pair<double, double> PresentWindows::CursorLocal() const {
  const seat* default_seat = input_manager_get_default_seat();
  return {default_seat->cursor->lx - output_->geometry.x,
          default_seat->cursor->ly - output_->geometry.y};
}

int PresentWindows::ItemAt(double x, double y) const {
  for (size_t i = 0; i < items_.size(); i++) {
    if (PointInBox(x, y, items_[i]->current)) {
      return static_cast<int>(i);
    }
  }
  return -1;
}

double PresentWindows::ZoomCapFor(const PresentItem& item) const {
  // paintWindow: scale the highlighted window to at least 105%, or to cover
  // 1/16 of the screen, yet keep it in the screen.
  const double width = item.current.w;
  const double height = item.current.h;
  if (width < 1 || height < 1) {
    return 1.0;
  }
  const double xr = full_.width / width;
  const double yr = full_.height / height;
  double t_scale =
      xr < yr ? std::max(xr / 4.0, yr / 32.0) : std::max(xr / 32.0, yr / 4.0);
  t_scale = std::max(t_scale, kMinZoom);
  if (width * t_scale > full_.width) {
    t_scale = full_.width / width;
  }
  if (height * t_scale > full_.height) {
    t_scale = full_.height / height;
  }
  return t_scale;
}

void PresentWindows::ApplyItemVisuals(size_t index) {
  PresentItem& item = *items_[index];
  const Box& current = item.current;
  ky_scene_node_set_position(&item.tree->node, RoundToInt(current.x),
                             RoundToInt(current.y));

  // Port of the paintWindow zoom: interpolate(1.0, tScale, highlight),
  // clamped into the screen like upstream's tRect adjustment.
  double zoomed_w = current.w;
  double zoomed_h = current.h;
  double tx = current.x;
  double ty = current.y;
  if (portal_ && !closing_ && item.highlight > 0.001) {
    const double t_scale = ZoomCapFor(item);
    const double growth_w = (t_scale - 1.0) * current.w * item.highlight;
    const double growth_h = (t_scale - 1.0) * current.h * item.highlight;
    zoomed_w = current.w + growth_w;
    zoomed_h = current.h + growth_h;
    tx = current.x - growth_w / 2;
    ty = current.y - growth_h / 2;
    const double clamped_x =
        std::max<double>(tx, full_.x) +
        std::min(0.0, full_.x + full_.width - (tx + zoomed_w));
    const double clamped_y =
        std::max<double>(ty, full_.y) +
        std::min(0.0, full_.y + full_.height - (ty + zoomed_h));
    tx += (clamped_x - tx) * item.highlight;
    ty += (clamped_y - ty) * item.highlight;
  }
  const int offset_x = RoundToInt(tx - current.x);
  const int offset_y = RoundToInt(ty - current.y);
  const int width = RoundToInt(zoomed_w);
  const int height = RoundToInt(zoomed_h);
  ky_scene_node_set_position(&item.thumb->node, offset_x, offset_y);
  ky_scene_buffer_set_dest_size(item.thumb, width, height);

  const material_palette& palette = *material_theme_palette();
  float frame[4];
  const bool selected = !closing_ && std::cmp_equal(highlighted_, index);
  material_color_rgba(selected ? palette.secondary : palette.outline_variant,
                      frame);
  const auto opacity = static_cast<float>(item.opacity * chrome_opacity_);
  for (float& channel : frame) {
    channel *= opacity;
  }
  ky_scene_rect_set_color(item.frame, frame);
  ky_scene_rect_set_size(item.frame, width + 2 * kCardOutline,
                         height + 2 * kCardOutline);
  ky_scene_node_set_position(&item.frame->node, offset_x - kCardOutline,
                             offset_y - kCardOutline);
  ky_scene_buffer_set_opacity(item.thumb, static_cast<float>(item.opacity));

  const bool show_caption = item.caption_width > 0 &&
                            width >= item.caption_width + 2 * kCaptionInset &&
                            height >= kCaptionHeight + 2 * kCaptionInset;
  ky_scene_node_set_enabled(&item.caption->node, show_caption);
  ky_scene_node_set_enabled(&item.icon->node, show_caption);
  if (show_caption) {
    const int caption_x = offset_x + (width - item.caption_width) / 2;
    const int caption_y = offset_y + height - kCaptionHeight - kCaptionInset;
    ky_scene_buffer_set_opacity(item.caption, opacity);
    ky_scene_buffer_set_opacity(item.icon, opacity);
    ky_scene_node_set_position(&item.caption->node, caption_x, caption_y);
    ky_scene_node_set_position(&item.icon->node,
                               caption_x + item.caption_icon_x,
                               caption_y + (kCaptionHeight - kIconSize) / 2);
  }

  // Show the close button only on a card that is selected and pointed at.
  item.close_box = {tx + zoomed_w - kCloseButtonSize - kCloseButtonInset,
                    ty + kCloseButtonInset, kCloseButtonSize, kCloseButtonSize};
  bool show_close = false;
  if (selected && !portal_ && item.close_button->buffer != nullptr) {
    const auto [x, y] = CursorLocal();
    const bool tiny = kCloseButtonSize + 2 * kCloseButtonInset > width ||
                      kCloseButtonSize + 2 * kCloseButtonInset > height;
    show_close = !tiny && PointInBox(x, y, item.target);
  }
  ky_scene_node_set_enabled(&item.close_tree->node, show_close);
  ky_scene_node_set_position(
      &item.close_tree->node,
      offset_x + RoundToInt(zoomed_w) - kCloseButtonSize - kCloseButtonInset,
      offset_y + kCloseButtonInset);
}

int PresentWindows::Tick() {
  if (!enabled_ && !closing_) {
    return 0;
  }
  const bool scale_changed = painted_scale_ != output_->base.state.scale;
  const kywc_box& geometry = output_->geometry;
  const kywc_box& usable = output_->usable_area;
  const bool geometry_changed =
      tree_->node.x != geometry.x || tree_->node.y != geometry.y ||
      full_.width != geometry.width || full_.height != geometry.height ||
      area_.x != usable.x - geometry.x || area_.y != usable.y - geometry.y ||
      area_.width != usable.width || area_.height != usable.height;
  if (geometry_changed) {
    UpdateOutputGeometry();
  }
  if (geometry_changed && !closing_) {
    painted_scale_ = output_->base.state.scale;
    Rebuild(nullptr);
  } else if (scale_changed) {
    RefreshChrome();
  }
  // A portal has no pointer grab: track the hovered window here.
  if (portal_ && !closing_) {
    UpdateHover();
  }
  const uint64_t now = NowMs();
  double dt = last_ms_ != 0 ? static_cast<double>(now - last_ms_) : kTickMs;
  last_ms_ = now;
  dt = std::min(dt, 100.0);
  elapsed_ms_ += dt;

  const double ease = Smoothstep(elapsed_ms_ / kMoveDuration);
  const double global = closing_ ? 0.0 : 1.0;
  chrome_opacity_ = Approach(chrome_opacity_, global, dt / kFadeDuration);
  backdrop_alpha_ =
      Approach(backdrop_alpha_, global * kOverviewOpacity, dt / kFadeDuration);
  panel_alpha_ = Approach(panel_alpha_, global * kPanelDim, dt / kFadeDuration);
  float backdrop[4];
  material_color_rgba(material_theme_palette()->surface_container_low,
                      backdrop);
  for (float& channel : backdrop) {
    channel *= static_cast<float>(backdrop_alpha_);
  }
  ky_scene_rect_set_color(backdrop_, backdrop);
  const float panel[4] = {0.0f, 0.0f, 0.0f, static_cast<float>(panel_alpha_)};
  ky_scene_rect_set_color(panel_dim_, panel);

  for (size_t i = 0; i < items_.size(); i++) {
    PresentItem& item = *items_[i];
    item.current = Lerp(item.from, item.to, ease);
    item.opacity = Approach(item.opacity, 1.0, dt / kFadeDuration);
    const double highlight_target =
        !closing_ && std::cmp_equal(i, highlighted_) ? 1.0 : 0.0;
    item.highlight =
        Approach(item.highlight, highlight_target, dt / kFadeDuration);
    ApplyItemVisuals(i);
  }

  if (closing_ && elapsed_ms_ >= kMoveDuration + kTickMs) {
    Teardown();
    return 0;
  }
  output_schedule_frame(output_->wlr_output);
  wl_event_source_timer_update(timer_, kTickMs);
  return 0;
}

void PresentWindows::Highlight(int index) {
  highlighted_ = index;
  output_schedule_frame(output_->wlr_output);
}

void PresentWindows::UpdateHover() {
  if (!filter_.empty()) {
    // Hovering does not change the highlight while filtering.
    return;
  }
  // Like upstream: hovering a window highlights it, and leaving all windows
  // removes the highlight.
  const auto [x, y] = CursorLocal();
  const int index = ItemAt(x, y);
  if (index != highlighted_) {
    Highlight(index);
  }
}

void PresentWindows::ActivateItem(int index) {
  if (index < 0 || static_cast<size_t>(index) >= items_.size()) {
    return;
  }
  const PresentItem& item = *items_[index];
  view* window = item.window;
  if (window->base.minimized) {
    kywc_view_set_minimized(&window->base, false);
  }
  // The workspace may have been destroyed while the effect is shown.
  if (item.desktop != nullptr &&
      item.desktop != workspace_manager_get_current() &&
      WorkspaceExists(item.desktop)) {
    workspace_activate(item.desktop);
  }
  kywc_view_activate(&window->base);
  view_set_focus(window, input_manager_get_default_seat());
}

int PresentWindows::RelativeItem(int index, int xdiff, int ydiff,
                                 bool wrap) const {
  // Port of PresentWindowsEffect::relativeWindow: step one window at a time.
  // A step of kFarEnd walks to the far end.
  if (items_.empty()) {
    return -1;
  }
  const auto count = static_cast<int>(items_.size());
  if (index < 0 || index >= count) {
    index = 0;
  }
  int current = index;
  const int steps = xdiff != 0 ? std::abs(xdiff) : std::abs(ydiff);
  for (int i = 0; i < steps; i++) {
    const Box& w = items_[current]->current;
    int next = -1;
    for (int e = 0; e < count; e++) {
      if (e == current) {
        continue;
      }
      const Box& ea = items_[e]->current;
      bool candidate = false;
      if (xdiff > 0) {
        // Detect right: a band across the desktop at the row of w.
        const Box band = {0, w.y, static_cast<double>(full_.width), w.h};
        candidate = BoxOverlap(band, ea, 0) && ea.x > w.x;
      } else if (xdiff < 0) {
        // Detect left.
        const Box band = {0, w.y, static_cast<double>(full_.width), w.h};
        candidate = BoxOverlap(band, ea, 0) && ea.x + ea.w < w.x + w.w;
      } else if (ydiff > 0) {
        // Detect down: a band down the desktop at the column of w.
        const Box band = {w.x, 0, w.w, static_cast<double>(full_.height)};
        candidate = BoxOverlap(band, ea, 0) && ea.y > w.y;
      } else {
        // Detect up.
        const Box band = {w.x, 0, w.w, static_cast<double>(full_.height)};
        candidate = BoxOverlap(band, ea, 0) && ea.y + ea.h < w.y + w.h;
      }
      if (!candidate) {
        continue;
      }
      if (next < 0) {
        next = e;
        continue;
      }
      const Box& na = items_[next]->current;
      bool better = false;
      if (xdiff > 0) {
        better = ea.x < na.x;
      } else if (xdiff < 0) {
        better = ea.x + ea.w > na.x + na.w;
      } else if (ydiff > 0) {
        better = ea.y < na.y;
      } else {
        better = ea.y + ea.h > na.y + na.h;
      }
      if (better) {
        next = e;
      }
    }
    if (next < 0) {
      if (wrap) {
        // At the far end: wrap to the opposite end.
        if (xdiff != 0) {
          return RelativeItem(current, xdiff > 0 ? -kFarEnd : kFarEnd, 0,
                              false);
        }
        return RelativeItem(current, 0, ydiff > 0 ? -kFarEnd : kFarEnd, false);
      }
      break;  // No more windows in this direction.
    }
    current = next;
  }
  return current;
}

void PresentWindows::CloseItem(int index) {
  if (index < 0 || static_cast<size_t>(index) >= items_.size()) {
    return;
  }
  view* window = items_[index]->window;
  pending_.Add(window);
  kywc_view_close(&window->base);
  if (highlighted_ == index) {
    highlighted_ = -1;
  }
  Rebuild(nullptr);
}

bool PresentWindows::PointerButton(uint32_t button, bool pressed) {
  if (pressed || (button != BTN_LEFT && button != BTN_RIGHT) || closing_) {
    return true;
  }
  const auto [x, y] = CursorLocal();
  const int hovered = ItemAt(x, y);
  if (hovered >= 0) {
    const PresentItem& item = *items_[hovered];
    const bool close_hit =
        item.close_tree->node.enabled && PointInBox(x, y, item.close_box);
    if (button == BTN_LEFT && !close_hit) {
      ActivateItem(hovered);
      SetEnabled(false);
    } else {
      // The close button and right click leave the overview open.
      CloseItem(hovered);
    }
  } else if (button == BTN_LEFT) {
    // A click on the desktop ends the effect.
    SetEnabled(false);
  }
  return true;
}

bool PresentWindows::Key(keyboard* source, uint32_t key, bool pressed,
                         uint32_t modifiers) {
  if (!pressed) {
    if (last_key_ == key) {
      key_released_ = true;
    }
    return true;
  }
  const bool repeat = last_key_ == key && !key_released_;
  last_key_ = key;
  key_released_ = false;
  if (closing_) {
    return true;
  }

  switch (key) {
    case KEY_ESC:
      SetEnabled(false);
      return true;
    case KEY_ENTER:
    case KEY_KPENTER:
      if (highlighted_ >= 0) {
        ActivateItem(highlighted_);
      }
      SetEnabled(false);
      return true;
    case KEY_LEFT:
      Highlight(RelativeItem(highlighted_, -1, 0, !repeat));
      return true;
    case KEY_RIGHT:
      Highlight(RelativeItem(highlighted_, 1, 0, !repeat));
      return true;
    case KEY_UP:
      Highlight(RelativeItem(highlighted_, 0, -1, !repeat));
      return true;
    case KEY_DOWN:
      Highlight(RelativeItem(highlighted_, 0, 1, !repeat));
      return true;
    case KEY_HOME:
      Highlight(RelativeItem(highlighted_, -kFarEnd, 0, false));
      return true;
    case KEY_END:
      Highlight(RelativeItem(highlighted_, kFarEnd, 0, false));
      return true;
    case KEY_PAGEUP:
      Highlight(RelativeItem(highlighted_, 0, -kFarEnd, false));
      return true;
    case KEY_PAGEDOWN:
      Highlight(RelativeItem(highlighted_, 0, kFarEnd, false));
      return true;
    case KEY_BACKSPACE:
      if (!filter_.empty()) {
        // Drop the last character, which may take several bytes.
        const char* start = filter_.c_str();
        const char* last = g_utf8_find_prev_char(start, start + filter_.size());
        filter_.resize(last != nullptr ? static_cast<size_t>(last - start) : 0);
        highlighted_ = -1;
        Rebuild(nullptr);
      }
      return true;
    case KEY_DELETE:
      if (!filter_.empty()) {
        filter_.clear();
        highlighted_ = -1;
        Rebuild(nullptr);
      }
      return true;
    case KEY_TAB:
      return true;  // Nothing at the moment.
    default:
      break;
  }

  constexpr auto kLogo = static_cast<uint32_t>(WLR_MODIFIER_LOGO);
  constexpr auto kShortcutModifiers = static_cast<uint32_t>(WLR_MODIFIER_CTRL) |
                                      static_cast<uint32_t>(WLR_MODIFIER_ALT) |
                                      kLogo;
  if (key == KEY_A && (modifiers & kLogo) != 0) {
    SetEnabled(false);
    return true;
  }
  if ((modifiers & kShortcutModifiers) != 0) {
    return true;
  }
  char text[8] = {};
  const int size = xkb_state_key_get_utf8(source->wlr_keyboard->xkb_state,
                                          key + 8, text, sizeof(text));
  // xkb_state_key_get_utf8() returns the full size even when it truncates.
  if (size > 0 && static_cast<size_t>(size) < sizeof(text) &&
      filter_.size() + size < kFilterCap - 1) {
    // Like upstream: clearing the highlight makes rearrangeWindows select
    // the first window of the filtered set again.
    highlighted_ = -1;
    filter_.append(text, size);
    Rebuild(nullptr);
  }
  return true;
}

void PresentWindows::Rebuild(const view* exclude) {
  if (!enabled_ || closing_) {
    return;
  }
  // Remember where the windows are and which is highlighted, so that they
  // animate from there and the highlight stays if the window still shows.
  view* highlighted_view = nullptr;
  if (highlighted_ >= 0 && static_cast<size_t>(highlighted_) < items_.size()) {
    highlighted_view = items_[highlighted_]->window;
  }
  std::vector<std::pair<const view*, Box>> boxes;
  boxes.reserve(items_.size());
  for (const auto& item : items_) {
    boxes.emplace_back(item->window, item->current);
  }

  DestroyContents(false);
  if (!CreateItems(exclude) && filter_.empty()) {
    SetEnabled(false);
    return;
  }
  for (const auto& item : items_) {
    for (const auto& [window, box] : boxes) {
      if (window == item->window) {
        item->from = box;
        item->current = box;
        break;
      }
    }
  }

  // While filtering, highlight the first (top left) window, like
  // findFirstWindow. Else keep the highlighted window.
  highlighted_ = items_.empty() ? -1 : 0;
  if (filter_.empty() && highlighted_view != nullptr) {
    for (size_t i = 0; i < items_.size(); i++) {
      if (items_[i]->window == highlighted_view) {
        highlighted_ = static_cast<int>(i);
        break;
      }
    }
  }
  elapsed_ms_ = 0;
  UpdateFilterFrame();
  output_schedule_frame(output_->wlr_output);
}

void PresentWindows::HandleOutputDestroy(wl_listener* /*listener*/,
                                         void* /*data*/) {
  instance->SetOutput(nullptr);
  if (instance->enabled_ || instance->closing_) {
    instance->Teardown();
  }
}

void PresentWindows::HandleThemeUpdate(wl_listener* /*listener*/,
                                       void* /*data*/) {
  if (instance->output_ != nullptr) {
    instance->RefreshChrome();
  }
}

void PresentWindows::HandleServerDestroy(wl_listener* /*listener*/,
                                         void* /*data*/) {
  delete instance;
  instance = nullptr;
}

void PresentWindows::HandleItemViewDestroy(wl_listener* listener,
                                           void* /*data*/) {
  auto* item = wl_container_of(listener, static_cast<PresentItem*>(nullptr),
                               view_destroy);
  // Unlink first: Rebuild() frees the item, and wl_signal_emit_mutable()
  // unlinks its cursor from the listener it called last, which writes into
  // that listener.
  wl_list_remove(&item->view_destroy.link);
  wl_list_init(&item->view_destroy.link);
  item->view_alive = false;
  // Not when the view was closed through the effect: the grid already leaves
  // it out.
  if (!instance->pending_.Contains(item->window) && instance->enabled_ &&
      !instance->closing_) {
    // Closed from outside: lay the grid out again without the dying window.
    instance->Rebuild(item->window);
  }
}

int PresentWindows::HandleTick(void* data) {
  return static_cast<PresentWindows*>(data)->Tick();
}

void PresentWindows::HandleShortcut(key_binding* /*binding*/, void* data) {
  static_cast<PresentWindows*>(data)->Toggle();
}

bool PresentWindows::HandlePointerMotion(seat_pointer_grab* grab,
                                         uint32_t /*time*/, double /*lx*/,
                                         double /*ly*/) {
  static_cast<PresentWindows*>(grab->data)->UpdateHover();
  return true;
}

bool PresentWindows::HandlePointerButton(seat_pointer_grab* grab,
                                         uint32_t /*time*/, uint32_t button,
                                         bool pressed) {
  return static_cast<PresentWindows*>(grab->data)
      ->PointerButton(button, pressed);
}

bool PresentWindows::HandlePointerAxis(seat_pointer_grab* /*grab*/,
                                       uint32_t /*time*/, bool /*vertical*/,
                                       double /*value*/) {
  return true;
}

void PresentWindows::HandlePointerCancel(seat_pointer_grab* grab) {
  static_cast<PresentWindows*>(grab->data)->SetEnabled(false);
}

bool PresentWindows::HandleKey(seat_keyboard_grab* grab, keyboard* source,
                               uint32_t /*time*/, uint32_t key, bool pressed,
                               uint32_t modifiers) {
  return static_cast<PresentWindows*>(grab->data)
      ->Key(source, key, pressed, modifiers);
}

void PresentWindows::HandleKeyboardCancel(seat_keyboard_grab* grab) {
  static_cast<PresentWindows*>(grab->data)->SetEnabled(false);
}

bool PresentWindows::HandleTouch(seat_touch_grab* grab, uint32_t /*time*/,
                                 bool down) {
  return static_cast<PresentWindows*>(grab->data)
      ->PointerButton(BTN_LEFT, down);
}

bool PresentWindows::HandleTouchMotion(seat_touch_grab* grab, uint32_t /*time*/,
                                       double /*lx*/, double /*ly*/) {
  static_cast<PresentWindows*>(grab->data)->UpdateHover();
  return true;
}

void PresentWindows::HandleTouchCancel(seat_touch_grab* grab) {
  static_cast<PresentWindows*>(grab->data)->SetEnabled(false);
}

/// See present_windows_create().
bool CreatePresentWindows(view_manager* manager) {
  auto effect = std::make_unique<PresentWindows>(manager);
  if (!effect->Init()) {
    return false;
  }
  instance = effect.release();
  return true;
}

}  // namespace
}  // namespace shell
}  // namespace flakewm

namespace {

bool Create(view_manager* view_manager) {
  return flakewm::shell::CreatePresentWindows(view_manager);
}

bool Toggle(void) {
  if (flakewm::shell::instance == nullptr) {
    return false;
  }
  flakewm::shell::instance->Toggle();
  return true;
}

bool ShowUuids(const char* const* uuids, size_t count) {
  return flakewm::shell::instance != nullptr &&
         flakewm::shell::instance->ShowUuids(uuids, count);
}

bool PortalBegin(void) {
  return flakewm::shell::instance != nullptr &&
         flakewm::shell::instance->PortalBegin();
}

void PortalEnd(void) {
  if (flakewm::shell::instance != nullptr) {
    flakewm::shell::instance->PortalEnd();
  }
}

bool PortalActive(void) {
  return flakewm::shell::instance != nullptr &&
         flakewm::shell::instance->PortalActive();
}

bool PortalInArea(int x, int y) {
  return flakewm::shell::instance != nullptr &&
         flakewm::shell::instance->PortalInArea(x, y);
}

void PortalSetReserved(int x, int y, int w, int h) {
  flakewm::shell::portal_reserved = {x, y, w, h};
  LOG(INFO) << "(Portal) reserved panel " << x << "," << y << " " << w << "x"
            << h;
}

view* PortalViewAt(double lx, double ly, double* sx,
                                     double* sy) {
  return flakewm::shell::instance != nullptr
             ? flakewm::shell::instance->PortalViewAt(lx, ly, sx, sy)
             : nullptr;
}

size_t PortalItemCount(void) {
  return flakewm::shell::instance != nullptr
             ? flakewm::shell::instance->PortalItemCount()
             : 0;
}

view* PortalItem(size_t index, kywc_box* box) {
  return flakewm::shell::instance != nullptr
             ? flakewm::shell::instance->PortalItem(index, box)
             : nullptr;
}
}  // namespace

const present_windows_impl material_present_windows = {
    .create = Create,
    .toggle = Toggle,
    .show_uuids = ShowUuids,
    .portal_begin = PortalBegin,
    .portal_end = PortalEnd,
    .portal_active = PortalActive,
    .portal_in_area = PortalInArea,
    .portal_set_reserved = PortalSetReserved,
    .portal_view_at = PortalViewAt,
    .portal_item_count = PortalItemCount,
    .portal_item = PortalItem,
};
