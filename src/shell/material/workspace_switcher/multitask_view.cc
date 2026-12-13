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
// The native Material Shell workspace switcher.

#include <cairo.h>
#include <drm_fourcc.h>
#include <gio/gio.h>
#include <glib.h>
#include <linux/input-event-codes.h>
#include <wayland-server-core.h>
#include <wayland-util.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <new>
#include <numbers>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

#include "src/c_compact.h"
#include "src/shell/material/icons/icons.h"
#include "src/shell/material/theme/theme.h"
#include "src/shell/shell_ui.h"

namespace flakewm {
namespace shell {
namespace {

constexpr float kFirstWindowScale = 720.0f / 1080.0f;
constexpr float kSpacingHeightScale = 20.0f / 1080.0f;
constexpr float kSpacingWidthScale = 20.0f / 1920.0f;
constexpr uint32_t kMaxDesktopCount = 6;
constexpr int kWindowBorderWidth = 3;
constexpr int kAddButtonSize = 48;
constexpr int kButtonSize = 40;
constexpr int kWorkspaceCornerRadius = 16;
constexpr int kWorkspaceContentInset = 6;
constexpr int kWorkspaceLabelHeight = 26;
constexpr int kWorkspaceMaxWidth = 232;
constexpr int kTrayRadius = 28;
constexpr int kInnerRadius = kWorkspaceCornerRadius - kWorkspaceContentInset;
constexpr double kAnimationDurationMs = 300.0;
constexpr int kAnimationTickMs = 10;
/// A press turns into a drag once the pointer moved this far, squared.
constexpr double kDragThresholdSquared = 100.0;

constexpr float kTransparent[4] = {0.0f, 0.0f, 0.0f, 0.0f};
constexpr int kItemRadius[4] = {16, 16, 16, 16};
constexpr int kWindowContentRadius[4] = {13, 13, 13, 13};
constexpr char kAddGlyph[] =
    "<svg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 24 24'>"
    "<path d='M6 12h12M12 6v12' stroke='black' stroke-width='2'"
    " stroke-linecap='round'/></svg>";
constexpr const char* kShortcuts[] = {"Win+Tab:no", "Win+s:no"};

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

/// Reads or writes the pixels of a buffer while it lives.
class DataPtrAccess {
 public:
  DataPtrAccess(wlr_buffer* buffer, uint32_t flags) : buffer_(buffer) {
    ok_ = buffer != nullptr && wlr_buffer_begin_data_ptr_access(
                                   buffer, flags, &data_, &format_, &stride_);
  }
  DataPtrAccess(const DataPtrAccess&) = delete;
  DataPtrAccess& operator=(const DataPtrAccess&) = delete;
  ~DataPtrAccess() {
    if (ok_) {
      wlr_buffer_end_data_ptr_access(buffer_);
    }
  }

  bool Ok() const { return ok_; }
  void* Data() const { return data_; }
  uint32_t Format() const { return format_; }
  size_t Stride() const { return stride_; }

 private:
  wlr_buffer* const buffer_;
  bool ok_ = false;
  void* data_ = nullptr;
  uint32_t format_ = 0;
  size_t stride_ = 0;
};

/// A box that animates between two others.
struct AnimatedBox {
  double x = 0.0;
  double y = 0.0;
  double width = 0.0;
  double height = 0.0;
};

double Clamp01(double value) { return std::clamp(value, 0.0, 1.0); }

/// QEasingCurve::OutQuint, as used by gxde-kwin's multitask timelines.
double OutQuint(double progress) {
  const double remaining = 1.0 - Clamp01(progress);
  return 1.0 - remaining * remaining * remaining * remaining * remaining;
}

uint64_t MonotonicMsec() {
  return std::chrono::duration_cast<std::chrono::milliseconds>(
             std::chrono::steady_clock::now().time_since_epoch())
      .count();
}

AnimatedBox Lerp(const AnimatedBox& from, const AnimatedBox& to,
                 double progress) {
  return {from.x + (to.x - from.x) * progress,
          from.y + (to.y - from.y) * progress,
          from.width + (to.width - from.width) * progress,
          from.height + (to.height - from.height) * progress};
}

bool PointInBox(double x, double y, const kywc_box& box) {
  return x >= box.x && y >= box.y && x < box.x + box.width &&
         y < box.y + box.height;
}

int RoundToInt(double value) { return static_cast<int>(std::lround(value)); }

GChars UriToExistingPath(const char* uri) {
  if (uri == nullptr || *uri == '\0') {
    return nullptr;
  }
  GChars path(g_str_has_prefix(uri, "file://")
                  ? g_filename_from_uri(uri, nullptr, nullptr)
                  : g_strdup(uri));
  if (path != nullptr && file_exists(path.get())) {
    return path;
  }
  return nullptr;
}

/// Returns the settings schema with the given id, or nullptr if it is not
/// installed. Release it with g_settings_schema_unref().
GSettingsSchema* LookupSchema(const char* id) {
  GSettingsSchemaSource* source = g_settings_schema_source_get_default();
  return source != nullptr ? g_settings_schema_source_lookup(source, id, true)
                           : nullptr;
}

/// The wallpaper lives in background-uris, and that is the only key
/// dde-daemon updates when it changes. The legacy picture-uri key is left at
/// whatever it held at install time, so reading it shows a stale wallpaper
/// forever.
///
/// background-uris is an array with one entry per workspace, but
/// gxde-desktop-panel ignores the indexing and paints entry 0 on every
/// workspace, so match that rather than previewing wallpapers that are never
/// actually shown.
GChars WallpaperPathFromAppearance() {
  GSettingsSchema* schema = LookupSchema("com.deepin.dde.appearance");
  if (schema == nullptr) {
    return nullptr;
  }
  GChars path;
  if (g_settings_schema_has_key(schema, "background-uris")) {
    GSettings* settings = g_settings_new_full(schema, nullptr, nullptr);
    char** uris = g_settings_get_strv(settings, "background-uris");
    if (uris != nullptr && uris[0] != nullptr) {
      path = UriToExistingPath(uris[0]);
    }
    g_strfreev(uris);
    g_object_unref(settings);
  }
  g_settings_schema_unref(schema);
  return path;
}

GChars WallpaperPathFromGnomeWrap() {
  GSettingsSchema* schema =
      LookupSchema("com.deepin.wrap.gnome.desktop.background");
  if (schema == nullptr) {
    return nullptr;
  }
  GChars path;
  if (g_settings_schema_has_key(schema, "picture-uri")) {
    GSettings* settings = g_settings_new_full(schema, nullptr, nullptr);
    const GChars uri(g_settings_get_string(settings, "picture-uri"));
    path = UriToExistingPath(uri.get());
    g_object_unref(settings);
  }
  g_settings_schema_unref(schema);
  return path;
}

GChars GetWallpaperPath() {
  GChars path = WallpaperPathFromAppearance();
  if (path != nullptr) {
    return path;
  }
  path = WallpaperPathFromGnomeWrap();
  if (path != nullptr) {
    return path;
  }
  constexpr const char* kFallbacks[] = {
      "/usr/share/backgrounds/default_background.jpg",
      "/usr/share/wallpapers/deepin/desktop.jpg",
  };
  for (const char* fallback : kFallbacks) {
    if (file_exists(fallback)) {
      return GChars(g_strdup(fallback));
    }
  }
  return nullptr;
}

/// Shows the middle of buffer that has the aspect ratio of width x height,
/// scaled to that size.
void SceneBufferSetCover(ky_scene_buffer* scene_buffer,
                         const wlr_buffer* buffer, int width, int height) {
  if (scene_buffer == nullptr || buffer == nullptr || width <= 0 ||
      height <= 0) {
    return;
  }
  const double destination_ratio = static_cast<double>(width) / height;
  const double source_ratio =
      static_cast<double>(buffer->width) / buffer->height;
  wlr_fbox source = {0, 0, static_cast<double>(buffer->width),
                     static_cast<double>(buffer->height)};
  if (source_ratio > destination_ratio) {
    source.width = buffer->height * destination_ratio;
    source.x = (buffer->width - source.width) / 2.0;
  } else {
    source.height = buffer->width / destination_ratio;
    source.y = (buffer->height - source.height) / 2.0;
  }
  ky_scene_buffer_set_source_box(scene_buffer, &source);
  ky_scene_buffer_set_dest_size(scene_buffer, width, height);
}

void CairoRoundedRectangle(cairo_t* cairo, double width, double height,
                           double radius) {
  constexpr double kPi = std::numbers::pi;
  cairo_new_sub_path(cairo);
  cairo_arc(cairo, width - radius, radius, radius, -kPi / 2.0, 0);
  cairo_arc(cairo, width - radius, height - radius, radius, 0, kPi / 2.0);
  cairo_arc(cairo, radius, height - radius, radius, kPi / 2.0, kPi);
  cairo_arc(cairo, radius, radius, radius, kPi, kPi * 1.5);
  cairo_close_path(cairo);
}

/// Returns a width x height copy of source with rounded corners, stretched
/// or, with cover, scaled to cover it. Returns nullptr if it cannot.
Buffer CreateRoundedCopy(wlr_buffer* source, int width, int height, int radius,
                         bool cover) {
  if (source == nullptr || width <= 0 || height <= 0) {
    return nullptr;
  }

  const DataPtrAccess source_access(source, WLR_BUFFER_DATA_PTR_ACCESS_READ);
  if (!source_access.Ok()) {
    return nullptr;
  }
  cairo_format_t source_format = CAIRO_FORMAT_INVALID;
  if (source_access.Format() == DRM_FORMAT_ARGB8888) {
    source_format = CAIRO_FORMAT_ARGB32;
  } else if (source_access.Format() == DRM_FORMAT_XRGB8888) {
    source_format = CAIRO_FORMAT_RGB24;
  } else {
    return nullptr;
  }

  // Declared before its access, so the access ends before the buffer is
  // dropped on the way out.
  Buffer destination(painter_create_buffer(width, height, 1.0f));
  const DataPtrAccess destination_access(destination.get(),
                                         WLR_BUFFER_DATA_PTR_ACCESS_WRITE);
  if (!destination_access.Ok() ||
      destination_access.Format() != DRM_FORMAT_ARGB8888) {
    return nullptr;
  }

  cairo_surface_t* source_surface = cairo_image_surface_create_for_data(
      static_cast<unsigned char*>(source_access.Data()), source_format,
      source->width, source->height, static_cast<int>(source_access.Stride()));
  cairo_surface_t* destination_surface = cairo_image_surface_create_for_data(
      static_cast<unsigned char*>(destination_access.Data()),
      CAIRO_FORMAT_ARGB32, width, height,
      static_cast<int>(destination_access.Stride()));
  cairo_t* cairo = cairo_create(destination_surface);
  cairo_set_operator(cairo, CAIRO_OPERATOR_SOURCE);
  cairo_set_source_rgba(cairo, 0, 0, 0, 0);
  cairo_paint(cairo);

  CairoRoundedRectangle(cairo, width, height, radius);
  cairo_clip(cairo);
  cairo_set_operator(cairo, CAIRO_OPERATOR_OVER);
  if (cover) {
    const double scale = std::max(static_cast<double>(width) / source->width,
                                  static_cast<double>(height) / source->height);
    cairo_translate(cairo, (width - source->width * scale) / 2.0,
                    (height - source->height * scale) / 2.0);
    cairo_scale(cairo, scale, scale);
  } else {
    cairo_scale(cairo, static_cast<double>(width) / source->width,
                static_cast<double>(height) / source->height);
  }
  cairo_set_source_surface(cairo, source_surface, 0, 0);
  cairo_pattern_set_filter(cairo_get_source(cairo), CAIRO_FILTER_BILINEAR);
  cairo_paint(cairo);

  cairo_destroy(cairo);
  cairo_surface_destroy(destination_surface);
  cairo_surface_destroy(source_surface);
  return destination;
}

/// Paints a rounded Material surface at the active output's scale.
Buffer PaintSurface(int width, int height, int radius, float scale, float* fill,
                    float* outline, int outline_width) {
  if (width <= 0 || height <= 0) {
    return nullptr;
  }
  draw_info info = {};
  info.width = width;
  info.height = height;
  info.scale = scale;
  info.solid_rgba = fill;
  info.corner_mask = CORNER_MASK_ALL;
  info.corner_radius =
      static_cast<float>(std::min(radius, std::min(width, height) / 2));
  info.border_rgba = outline;
  info.border_width =
      static_cast<float>(std::min(outline_width, std::min(width, height) / 2));
  info.border_mask = BORDER_MASK_ALL;
  return Buffer(painter_draw_buffer(&info));
}

/// Applies an opaque Material state layer over a control's container.
void BlendStateLayer(float* fill, const float* foreground, float opacity) {
  for (int i = 0; i < 3; i++) {
    fill[i] += (foreground[i] - fill[i]) * opacity;
  }
}

/// What the pointer is over.
enum class Control {
  kNone,
  kWindow,
  kWindowClose,
  kWindowTop,
  kWorkspace,
  kWorkspaceClose,
  kAddWorkspace,
};

/// A window of the current workspace. Standard layout, so that
/// wl_container_of() can get back from a listener to it.
struct WindowItem {
  view* window = nullptr;
  bool source_hidden = false;
  thumbnail* window_thumbnail = nullptr;
  ky_scene_tree* tree = nullptr;
  ky_scene_rect* highlight = nullptr;
  ky_scene_buffer* buffer = nullptr;
  ky_scene_buffer* close_button = nullptr;
  ky_scene_buffer* top_button = nullptr;
  kywc_box geometry = {};
  AnimatedBox original;
  AnimatedBox target;
  AnimatedBox from;
  AnimatedBox to;
  AnimatedBox current;
  kywc_box close_geometry = {};
  kywc_box top_geometry = {};
  wl_listener thumbnail_update = {};
  wl_listener thumbnail_destroy = {};
  wl_listener view_destroy = {};
};

/// A workspace in the bar on top. Standard layout, see WindowItem.
struct WorkspaceItem {
  workspace* desktop = nullptr;
  ky_scene_tree* tree = nullptr;
  ky_scene_buffer* wallpaper = nullptr;
  ky_scene_buffer* buffer = nullptr;
  ky_scene_buffer* card = nullptr;
  ky_scene_buffer* label = nullptr;
  ky_scene_buffer* close_button = nullptr;
  thumbnail* desktop_thumbnail = nullptr;
  kywc_box geometry = {};
  int thumbnail_width = 0;
  int thumbnail_height = 0;
  kywc_box close_geometry = {};
  wl_listener thumbnail_update = {};
  wl_listener thumbnail_destroy = {};
  wl_listener desktop_destroy = {};
};

// wl_container_of() needs standard layout to get back to the item.
static_assert(std::is_standard_layout_v<WindowItem>);
static_assert(std::is_standard_layout_v<WorkspaceItem>);

/// Places a window item at its current animated box.
void ApplyWindowAnimation(const WindowItem& item) {
  const int x = RoundToInt(item.current.x);
  const int y = RoundToInt(item.current.y);
  const int width =
      std::max(kWindowBorderWidth * 2 + 1, RoundToInt(item.current.width));
  const int height =
      std::max(kWindowBorderWidth * 2 + 1, RoundToInt(item.current.height));
  const int content_width = width - kWindowBorderWidth * 2;
  const int content_height = height - kWindowBorderWidth * 2;

  ky_scene_node_set_position(&item.tree->node, x, y);
  ky_scene_rect_set_size(item.highlight, width, height);
  ky_scene_buffer_set_dest_size(item.buffer, content_width, content_height);
  ky_scene_node_set_position(&item.close_button->node,
                             content_width - 25 + kWindowBorderWidth,
                             -17 + kWindowBorderWidth);
  ky_scene_node_set_position(&item.top_button->node, -22 + kWindowBorderWidth,
                             -17 + kWindowBorderWidth);
}

void HandleThumbnailUpdate(wl_listener* listener, void* data) {
  auto* item = wl_container_of(listener, static_cast<WindowItem*>(nullptr),
                               thumbnail_update);
  const auto* event = static_cast<thumbnail_update_event*>(data);
  if (event->buffer_changed && item->buffer->buffer != event->buffer) {
    ky_scene_buffer_set_buffer(item->buffer, event->buffer);
  } else {
    ky_scene_node_push_damage(&item->buffer->node, KY_SCENE_DAMAGE_HARMLESS,
                              nullptr);
  }
  ky_scene_buffer_set_dest_size(
      item->buffer, RoundToInt(item->current.width) - kWindowBorderWidth * 2,
      RoundToInt(item->current.height) - kWindowBorderWidth * 2);
  // The thumbnail stands in for the window while the view is shown.
  if (item->window->tree->node.enabled) {
    item->source_hidden = true;
    ky_scene_node_set_enabled(&item->window->tree->node, false);
  }
}

void HandleThumbnailDestroy(wl_listener* listener, void* /*data*/) {
  auto* item = wl_container_of(listener, static_cast<WindowItem*>(nullptr),
                               thumbnail_destroy);
  wl_list_remove(&item->thumbnail_update.link);
  wl_list_remove(&item->thumbnail_destroy.link);
  item->window_thumbnail = nullptr;
  ky_scene_buffer_set_buffer(item->buffer, nullptr);
}

void HandleWorkspaceThumbnailUpdate(wl_listener* listener, void* data) {
  auto* item = wl_container_of(listener, static_cast<WorkspaceItem*>(nullptr),
                               thumbnail_update);
  const auto* event = static_cast<thumbnail_update_event*>(data);
  const Buffer rounded =
      CreateRoundedCopy(event->buffer, item->thumbnail_width,
                        item->thumbnail_height, kInnerRadius, false);
  if (rounded != nullptr) {
    ky_scene_buffer_set_buffer(item->buffer, rounded.get());
  } else if (event->buffer_changed && item->buffer->buffer != event->buffer) {
    ky_scene_buffer_set_buffer(item->buffer, event->buffer);
  } else {
    ky_scene_node_push_damage(&item->buffer->node, KY_SCENE_DAMAGE_HARMLESS,
                              nullptr);
  }
  ky_scene_buffer_set_dest_size(item->buffer, item->thumbnail_width,
                                item->thumbnail_height);
}

void HandleWorkspaceThumbnailDestroy(wl_listener* listener, void* /*data*/) {
  auto* item = wl_container_of(listener, static_cast<WorkspaceItem*>(nullptr),
                               thumbnail_destroy);
  wl_list_remove(&item->thumbnail_update.link);
  wl_list_remove(&item->thumbnail_destroy.link);
  item->desktop_thumbnail = nullptr;
  ky_scene_buffer_set_buffer(item->buffer, nullptr);
}

/// A window belongs to the view when its geometry intersects the area.
/// Comparing view->output fails when outputs overlap (clone or mirror).
bool ViewIntersectsArea(const view& window, const kywc_box& area) {
  const kywc_box& geometry = window.base.geometry;
  return geometry.x < area.x + area.width &&
         geometry.x + geometry.width > area.x &&
         geometry.y < area.y + area.height &&
         geometry.y + geometry.height > area.y;
}

/// Returns the windows of the workspace that the view shows on output.
std::vector<view*> ShownViews(workspace* desktop, const output& screen) {
  std::vector<view*> views;
  wl_list* head = &desktop->view_proxies;
  for (wl_list* link = head->next; link != head; link = link->next) {
    auto* proxy = wl_container_of(link, static_cast<view_proxy*>(nullptr),
                                  workspace_link);
    view* window = proxy->view;
    if (window->base.mapped && !window->base.skip_switcher &&
        ViewIntersectsArea(*window, screen.geometry)) {
      views.push_back(window);
    }
  }
  return views;
}

class MultitaskView;

/// The view, while the server runs.
MultitaskView* instance = nullptr;

/// The multitask view. There is one, made by multitask_view_create().
class MultitaskView {
 public:
  explicit MultitaskView(view_manager* manager);
  MultitaskView(const MultitaskView&) = delete;
  MultitaskView& operator=(const MultitaskView&) = delete;
  ~MultitaskView();

  /// Creates the timer and binds the shortcuts. Returns false
  /// if any of it fails.
  bool Init();

  /// Shows the view, or hides it if it is shown.
  void Toggle() { SetEnabled(!enabled_); }

 private:
  static void HandleOutputDestroy(wl_listener* listener, void* data);
  static void HandleServerDestroy(wl_listener* listener, void* data);
  static void HandleItemViewDestroy(wl_listener* listener, void* data);
  static void HandleDesktopDestroy(wl_listener* listener, void* data);
  static void HandleThemeUpdate(wl_listener* listener, void* data);
  static int HandleAnimationTick(void* data);
  static void HandleShortcut(key_binding* binding, void* data);

  static bool HandlePointerMotion(seat_pointer_grab* grab, uint32_t time,
                                  double lx, double ly);
  static bool HandlePointerButton(seat_pointer_grab* grab, uint32_t time,
                                  uint32_t button, bool pressed);
  static bool HandlePointerAxis(seat_pointer_grab* grab, uint32_t time,
                                bool vertical, double value);
  static void HandlePointerCancel(seat_pointer_grab* grab);
  static bool HandleKey(seat_keyboard_grab* grab, keyboard* keys, uint32_t time,
                        uint32_t key, bool pressed, uint32_t modifiers);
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

  void SetEnabled(bool enabled);
  bool Show();
  void Teardown();
  void DestroyContents();
  void SetOutput(output* screen);
  void ScheduleFrame();

  /// Re-reads the wallpaper and decodes it once per show, so that a
  /// wallpaper changed while the view was hidden is picked up.
  wlr_buffer* ReloadWallpaper();

  /// Creates the workspace bar and returns its height.
  int CreateWorkspaceBar(const kywc_box& area);
  bool CreateWindowItems(const kywc_box& area, int workspace_bar_height);

  /// Applies the current palette without rebuilding the live thumbnails.
  void ApplyPalette();
  /// Paints the live backdrop and fades the workspace controls.
  void SetWorkspaceOpacity(double opacity);
  void PaintWorkspaceCard(size_t index);
  void PaintWindowControls(int index);
  void PaintControls();
  void PaintControl(ky_scene_buffer* target, const char* glyph, int size,
                    bool emphasized, Control control, int index);
  float StateOpacity(Control control, int index) const;
  void SetItemHover(int index);
  void UpdateHover(double lx, double ly);

  void StartAnimation(bool closing);
  void StartDropAnimation(WindowItem* dropped,
                          const WorkspaceItem& destination);
  void FinishDropAnimation();
  int AnimationTick();

  bool PointerMotion(double lx, double ly);
  bool PointerButton(seat_pointer_grab* grab, uint32_t button, bool pressed);

  view_manager* const manager_;
  ky_scene_tree* tree_ = nullptr;
  ky_scene_buffer* desktop_wallpaper_ = nullptr;
  ky_scene_rect* backdrop_ = nullptr;
  ky_scene_buffer* workspace_bar_ = nullptr;
  kywc_box workspace_bar_geometry_ = {};
  ky_scene_buffer* add_button_ = nullptr;
  kywc_box add_geometry_ = {};

  // Each item owns listeners, so their addresses must not move.
  std::vector<std::unique_ptr<WindowItem>> items_;
  std::vector<std::unique_ptr<WorkspaceItem>> workspaces_;

  int hovered_item_ = -1;
  int hovered_workspace_ = -1;
  int pressed_item_ = -1;
  int pressed_workspace_ = -1;
  Control hovered_control_ = Control::kNone;
  Control pressed_control_ = Control::kNone;
  double press_x_ = 0.0;
  double press_y_ = 0.0;
  bool dragging_ = false;
  bool enabled_ = false;
  bool closing_ = false;
  bool animating_ = false;
  bool dropping_ = false;

  view* pending_drop_view_ = nullptr;
  workspace* pending_drop_workspace_ = nullptr;

  wl_event_source* animation_timer_ = nullptr;
  uint64_t animation_started_at_ = 0;
  double workspace_opacity_ = 0.0;
  double workspace_opacity_from_ = 0.0;

  Buffer wallpaper_buffer_;

  output* output_ = nullptr;
  seat* grab_seat_ = nullptr;
  wl_listener output_destroy_ = {};
  seat_pointer_grab pointer_grab_ = {};
  seat_keyboard_grab keyboard_grab_ = {};
  seat_touch_grab touch_grab_ = {};
  wl_listener server_destroy_ = {};
  wl_listener theme_update_ = {};
};

MultitaskView::MultitaskView(view_manager* manager) : manager_(manager) {
  output_destroy_.notify = HandleOutputDestroy;
  wl_list_init(&output_destroy_.link);
  server_destroy_.notify = HandleServerDestroy;
  wl_list_init(&server_destroy_.link);
  theme_update_.notify = HandleThemeUpdate;
  wl_list_init(&theme_update_.link);
  pointer_grab_.interface = &kPointerImpl;
  pointer_grab_.data = this;
  keyboard_grab_.interface = &kKeyboardImpl;
  keyboard_grab_.data = this;
  touch_grab_.interface = &kTouchImpl;
  touch_grab_.data = this;

  view_layer* layer = view_manager_get_layer(LAYER_ON_SCREEN_DISPLAY, false);
  if (layer == nullptr) {
    return;
  }
  tree_ = ky_scene_tree_create(layer->tree);
  if (tree_ == nullptr) {
    return;
  }
  ky_scene_node_set_enabled(&tree_->node, false);
  // Created empty and filled on show, so a wallpaper change is picked up.
  desktop_wallpaper_ = ky_scene_buffer_create(tree_, nullptr);
  backdrop_ = ky_scene_rect_create(tree_, 0, 0, kTransparent);
  workspace_bar_ = ky_scene_buffer_create(tree_, nullptr);
}

MultitaskView::~MultitaskView() {
  if (enabled_ || closing_ || output_ != nullptr) {
    Teardown();
  }
  wl_list_remove(&server_destroy_.link);
  wl_list_remove(&theme_update_.link);
  wl_list_remove(&output_destroy_.link);
  if (animation_timer_ != nullptr) {
    wl_event_source_remove(animation_timer_);
  }
  if (tree_ != nullptr) {
    ky_scene_node_destroy(&tree_->node);
  }
}

bool MultitaskView::Init() {
  if (tree_ == nullptr || desktop_wallpaper_ == nullptr ||
      backdrop_ == nullptr || workspace_bar_ == nullptr) {
    return false;
  }
  animation_timer_ = wl_event_loop_add_timer(manager_->server->event_loop,
                                             HandleAnimationTick, this);
  if (animation_timer_ == nullptr) {
    return false;
  }

  // The timer and the grabs must be released before the display and the
  // event loop go away.
  wl_signal_add(&manager_->server->events.terminate, &server_destroy_);
  material_theme_add_update_listener(&theme_update_);

  // Without default key bindings the view is still reachable by other means.
  if (kywc_key_binding_defaults_disabled()) {
    return true;
  }
  bool registered = false;
  for (const char* shortcut : kShortcuts) {
    key_binding* binding =
        kywc_key_binding_create(shortcut, "toggle multitasking view");
    if (binding == nullptr) {
      continue;
    }
    if (kywc_key_binding_register(binding, KEY_BINDING_TYPE_TOGGLE_SHOW_WINDOWS,
                                  HandleShortcut, this)) {
      registered = true;
    } else {
      kywc_key_binding_destroy(binding);
    }
  }
  return registered;
}

void MultitaskView::ScheduleFrame() {
  if (output_ != nullptr) {
    output_schedule_frame(output_->wlr_output);
  }
}

wlr_buffer* MultitaskView::ReloadWallpaper() {
  if (wallpaper_buffer_ != nullptr) {
    ky_scene_buffer_set_buffer(desktop_wallpaper_, nullptr);
    wallpaper_buffer_.reset();
  }

  const GChars path = GetWallpaperPath();
  if (path == nullptr) {
    return nullptr;
  }
  draw_info info = {};
  info.image = path.get();
  info.scale = 1.0f;
  wallpaper_buffer_.reset(painter_draw_buffer(&info));
  ky_scene_buffer_set_buffer(desktop_wallpaper_, wallpaper_buffer_.get());
  return wallpaper_buffer_.get();
}

void MultitaskView::ApplyPalette() {
  if (output_ == nullptr) {
    return;
  }
  const material_palette& palette = *material_theme_palette();
  const kywc_box& bar = workspace_bar_geometry_;
  const float scale = output_->base.state.scale;
  float surface[4];
  material_color_rgba(palette.surface_container, surface);
  const Buffer container = PaintSurface(bar.width, bar.height, kTrayRadius,
                                        scale, surface, nullptr, 0);
  ky_scene_buffer_set_buffer(workspace_bar_, container.get());
  ky_scene_node_set_position(&workspace_bar_->node, bar.x, bar.y);
  ky_scene_buffer_set_dest_size(workspace_bar_, bar.width, bar.height);
  for (size_t i = 0; i < workspaces_.size(); ++i) {
    PaintWorkspaceCard(i);
  }
  for (const auto& item : items_) {
    float outline[4];
    material_color_rgba(palette.outline_variant, outline);
    ky_scene_rect_set_color(item->highlight, outline);
  }
  if (hovered_item_ >= 0) {
    float outline[4];
    material_color_rgba(palette.secondary, outline);
    ky_scene_rect_set_color(items_[hovered_item_]->highlight, outline);
  }
  PaintControls();
  SetWorkspaceOpacity(workspace_opacity_);
  ScheduleFrame();
}

void MultitaskView::SetWorkspaceOpacity(double opacity) {
  const auto value = static_cast<float>(Clamp01(opacity));
  workspace_opacity_ = value;
  float backdrop[4];
  material_color_rgba(material_theme_palette()->surface_container_low,
                      backdrop);
  backdrop[3] = value * (wallpaper_buffer_ != nullptr ? 0.86f : 1.0f);
  for (int i = 0; i < 3; ++i) {
    backdrop[i] *= backdrop[3];
  }
  ky_scene_rect_set_color(backdrop_, backdrop);
  ky_scene_buffer_set_opacity(workspace_bar_, value);
  for (const auto& item : workspaces_) {
    ky_scene_buffer_set_opacity(item->card, value);
    ky_scene_buffer_set_opacity(item->wallpaper, value);
    ky_scene_buffer_set_opacity(item->buffer, value);
    ky_scene_buffer_set_opacity(item->label, value);
    ky_scene_buffer_set_opacity(item->close_button, value);
  }
  if (add_button_ != nullptr) {
    ky_scene_buffer_set_opacity(add_button_, value);
  }
}

float MultitaskView::StateOpacity(Control control, int index) const {
  int hover_index = -1;
  int press_index = -1;
  if (control == Control::kWorkspaceClose || control == Control::kWorkspace) {
    hover_index = hovered_workspace_;
    press_index = pressed_workspace_;
  } else if (control != Control::kAddWorkspace) {
    hover_index = hovered_item_;
    press_index = pressed_item_;
  }
  if (hovered_control_ != control || hover_index != index) {
    return 0.0f;
  }
  return pressed_control_ == control && press_index == index ? 0.10f : 0.08f;
}

void MultitaskView::PaintWorkspaceCard(size_t index) {
  const WorkspaceItem& item = *workspaces_[index];
  const material_palette& palette = *material_theme_palette();
  const bool active = item.desktop->activated;
  const float scale = output_->base.state.scale;
  float fill[4];
  float outline[4];
  float foreground[4];
  material_color_rgba(
      active ? palette.secondary_container : palette.surface_container_highest,
      fill);
  material_color_rgba(active ? palette.secondary : palette.outline_variant,
                      outline);
  material_color_rgba(
      active ? palette.on_secondary_container : palette.on_surface, foreground);
  BlendStateLayer(fill, foreground,
                  StateOpacity(Control::kWorkspace, static_cast<int>(index)));
  const Buffer card = PaintSurface(item.geometry.width, item.geometry.height,
                                   kWorkspaceCornerRadius, scale, fill, outline,
                                   active ? 3 : 1);
  ky_scene_buffer_set_buffer(item.card, card.get());
  ky_scene_buffer_set_dest_size(item.card, item.geometry.width,
                                item.geometry.height);

  draw_info label = {};
  label.width = item.thumbnail_width;
  label.height = kWorkspaceLabelHeight;
  label.scale = scale;
  label.text = item.desktop->name;
  label.font = "sans-serif";
  label.font_size = 10;
  label.font_rgba = foreground;
  label.align = TEXT_ALIGN_CENTER;
  label.text_padding_left = 1;
  const Buffer caption(painter_draw_buffer(&label));
  ky_scene_buffer_set_buffer(item.label, caption.get());
  ky_scene_buffer_set_dest_size(item.label, label.width, label.height);
}

void MultitaskView::PaintControl(ky_scene_buffer* target, const char* glyph,
                                 int size, bool emphasized, Control control,
                                 int index) {
  const material_palette& palette = *material_theme_palette();
  float fill[4];
  float foreground[4];
  material_color_rgba(
      emphasized ? palette.secondary_container : palette.surface_container,
      fill);
  material_color_rgba(
      emphasized ? palette.on_secondary_container : palette.on_surface,
      foreground);
  BlendStateLayer(fill, foreground, StateOpacity(control, index));

  draw_info info = {};
  info.width = size;
  info.height = size;
  info.scale = output_->base.state.scale;
  info.solid_rgba = fill;
  info.corner_radius = static_cast<float>(size) / 2.0f;
  info.corner_mask = CORNER_MASK_ALL;
  info.symbol_svg = glyph;
  info.symbol_rgba = foreground;
  info.symbol_size = std::min(22, size - 4);
  info.symbol_inset = -1;
  const Buffer button(painter_draw_buffer(&info));
  ky_scene_buffer_set_buffer(target, button.get());
  ky_scene_buffer_set_dest_size(target, size, size);
}

void MultitaskView::PaintWindowControls(int index) {
  const WindowItem& item = *items_[index];
  PaintControl(item.close_button, material_symbol_svg(MATERIAL_SYMBOL_CLOSE),
               kButtonSize, false, Control::kWindowClose, index);
  PaintControl(item.top_button,
               material_symbol_svg(MATERIAL_SYMBOL_ALWAYS_ON_TOP), kButtonSize,
               item.window->base.kept_above, Control::kWindowTop, index);
}

void MultitaskView::PaintControls() {
  if (hovered_item_ >= 0) {
    PaintWindowControls(hovered_item_);
  }
  if (hovered_workspace_ >= 0 && workspaces_.size() > 1) {
    PaintControl(workspaces_[hovered_workspace_]->close_button,
                 material_symbol_svg(MATERIAL_SYMBOL_CLOSE), kButtonSize, false,
                 Control::kWorkspaceClose, hovered_workspace_);
  }
  if (add_button_ != nullptr) {
    PaintControl(add_button_, kAddGlyph, add_geometry_.width, true,
                 Control::kAddWorkspace, -1);
  }
}

void MultitaskView::SetItemHover(int index) {
  if (hovered_item_ == index) {
    return;
  }
  const material_palette& palette = *material_theme_palette();
  float outline[4];
  if (hovered_item_ >= 0) {
    const WindowItem& old = *items_[hovered_item_];
    material_color_rgba(palette.outline_variant, outline);
    ky_scene_rect_set_color(old.highlight, outline);
    ky_scene_node_set_enabled(&old.close_button->node, false);
    ky_scene_node_set_enabled(&old.top_button->node, false);
  }
  hovered_item_ = index;
  if (index >= 0) {
    const WindowItem& item = *items_[index];
    material_color_rgba(palette.secondary, outline);
    ky_scene_rect_set_color(item.highlight, outline);
    ky_scene_node_set_enabled(&item.close_button->node, true);
    ky_scene_node_set_enabled(&item.top_button->node, true);
  }
  ScheduleFrame();
}

void MultitaskView::UpdateHover(double lx, double ly) {
  const int old_item = hovered_item_;
  const int old_workspace = hovered_workspace_;
  const Control old_control = hovered_control_;
  int item_index = -1;
  int workspace_index = -1;
  for (size_t i = 0; i < items_.size(); i++) {
    const WindowItem& item = *items_[i];
    if (PointInBox(lx, ly, item.geometry) ||
        PointInBox(lx, ly, item.close_geometry) ||
        PointInBox(lx, ly, item.top_geometry)) {
      item_index = static_cast<int>(i);
      break;
    }
  }
  for (size_t i = 0; i < workspaces_.size(); i++) {
    const WorkspaceItem& item = *workspaces_[i];
    if (PointInBox(lx, ly, item.geometry) ||
        PointInBox(lx, ly, item.close_geometry)) {
      workspace_index = static_cast<int>(i);
      break;
    }
  }
  if (hovered_workspace_ != workspace_index) {
    if (hovered_workspace_ >= 0) {
      ky_scene_node_set_enabled(
          &workspaces_[hovered_workspace_]->close_button->node, false);
    }
    hovered_workspace_ = workspace_index;
    if (workspace_index >= 0 && workspaces_.size() > 1) {
      ky_scene_node_set_enabled(
          &workspaces_[workspace_index]->close_button->node, true);
    }
  }
  SetItemHover(item_index);

  hovered_control_ = Control::kNone;
  if (PointInBox(lx, ly, add_geometry_) &&
      workspaces_.size() < kMaxDesktopCount) {
    hovered_control_ = Control::kAddWorkspace;
  } else if (item_index >= 0) {
    const WindowItem& item = *items_[item_index];
    if (PointInBox(lx, ly, item.close_geometry)) {
      hovered_control_ = Control::kWindowClose;
    } else if (PointInBox(lx, ly, item.top_geometry)) {
      hovered_control_ = Control::kWindowTop;
    } else {
      hovered_control_ = Control::kWindow;
    }
  } else if (workspace_index >= 0) {
    const WorkspaceItem& item = *workspaces_[workspace_index];
    hovered_control_ =
        PointInBox(lx, ly, item.close_geometry) && workspaces_.size() > 1
            ? Control::kWorkspaceClose
            : Control::kWorkspace;
  }
  if (old_workspace != hovered_workspace_ || old_control != hovered_control_) {
    if (old_workspace >= 0 && old_workspace != hovered_workspace_) {
      PaintWorkspaceCard(old_workspace);
    }
    if (hovered_workspace_ >= 0) {
      PaintWorkspaceCard(hovered_workspace_);
    }
  }
  if (old_item != hovered_item_ || old_workspace != hovered_workspace_ ||
      old_control != hovered_control_) {
    PaintControls();
    ScheduleFrame();
  }
}

void MultitaskView::DestroyContents() {
  for (const auto& item : items_) {
    view* window = item->window;
    if (item->source_hidden && window->base.mapped && !window->base.minimized) {
      ky_scene_node_set_enabled(&window->tree->node, true);
    }
    wl_list_remove(&item->view_destroy.link);
    if (item->window_thumbnail != nullptr) {
      // Its destroy listener unlinks the item.
      thumbnail_destroy(item->window_thumbnail);
    }
    ky_scene_node_destroy(&item->tree->node);
  }
  items_.clear();
  for (const auto& item : workspaces_) {
    wl_list_remove(&item->desktop_destroy.link);
    if (item->desktop_thumbnail != nullptr) {
      thumbnail_destroy(item->desktop_thumbnail);
    }
    ky_scene_node_destroy(&item->tree->node);
  }
  workspaces_.clear();
  if (add_button_ != nullptr) {
    ky_scene_node_destroy(&add_button_->node);
    add_button_ = nullptr;
  }
  // The indices point into the items that are gone.
  hovered_item_ = -1;
  hovered_workspace_ = -1;
  pressed_item_ = -1;
  pressed_workspace_ = -1;
  hovered_control_ = Control::kNone;
  pressed_control_ = Control::kNone;
  dragging_ = false;
}

void MultitaskView::SetOutput(output* screen) {
  wl_list_remove(&output_destroy_.link);
  wl_list_init(&output_destroy_.link);
  output_ = screen;
  if (screen != nullptr) {
    wl_signal_add(&screen->base.events.destroy, &output_destroy_);
  }
}

void MultitaskView::Teardown() {
  if (animation_timer_ != nullptr) {
    wl_event_source_timer_update(animation_timer_, 0);
  }
  if (grab_seat_ != nullptr) {
    seat* grabbed = std::exchange(grab_seat_, nullptr);
    seat_end_pointer_grab(grabbed, &pointer_grab_);
    seat_end_keyboard_grab(grabbed, &keyboard_grab_);
    seat_end_touch_grab(grabbed, &touch_grab_);
    cursor_lock_image(grabbed->cursor, false);
    cursor_rebase(grabbed->cursor);
  }

  ky_scene_node_set_enabled(&tree_->node, false);
  DestroyContents();
  ky_scene_buffer_set_buffer(desktop_wallpaper_, nullptr);
  ky_scene_buffer_set_buffer(workspace_bar_, nullptr);
  wallpaper_buffer_.reset();
  ScheduleFrame();
  SetOutput(nullptr);
  enabled_ = false;
  closing_ = false;
  animating_ = false;
  dropping_ = false;
  pending_drop_view_ = nullptr;
  pending_drop_workspace_ = nullptr;
}

void MultitaskView::StartAnimation(bool closing) {
  closing_ = closing;
  dropping_ = false;
  animating_ = true;
  animation_started_at_ = MonotonicMsec();
  workspace_opacity_from_ = workspace_opacity_;

  SetItemHover(-1);
  for (const auto& item : items_) {
    item->from = item->current;
    item->to = closing ? item->original : item->target;
  }
  wl_event_source_timer_update(animation_timer_, kAnimationTickMs);
  ScheduleFrame();
}

void MultitaskView::StartDropAnimation(WindowItem* dropped,
                                       const WorkspaceItem& destination) {
  closing_ = false;
  dropping_ = true;
  animating_ = true;
  animation_started_at_ = MonotonicMsec();
  workspace_opacity_from_ = workspace_opacity_;
  pending_drop_view_ = dropped->window;
  pending_drop_workspace_ = destination.desktop;

  SetItemHover(-1);
  if (hovered_workspace_ >= 0) {
    ky_scene_node_set_enabled(
        &workspaces_[hovered_workspace_]->close_button->node, false);
  }
  for (const auto& item : items_) {
    item->from = item->current;
    item->to = item->current;
  }

  const kywc_box& screen = output_->geometry;
  const kywc_box& geometry = dropped->window->base.geometry;
  const double scale_x =
      static_cast<double>(destination.thumbnail_width) / screen.width;
  const double scale_y =
      static_cast<double>(destination.thumbnail_height) / screen.height;
  dropped->to = {
      destination.geometry.x + kWorkspaceContentInset +
          (geometry.x - screen.x) * scale_x - kWindowBorderWidth,
      destination.geometry.y + kWorkspaceContentInset +
          (geometry.y - screen.y) * scale_y - kWindowBorderWidth,
      geometry.width * scale_x + kWindowBorderWidth * 2,
      geometry.height * scale_y + kWindowBorderWidth * 2,
  };
  ky_scene_node_raise_to_top(&dropped->tree->node);
  wl_event_source_timer_update(animation_timer_, kAnimationTickMs);
  ScheduleFrame();
}

int MultitaskView::AnimationTick() {
  if (!animating_ || output_ == nullptr) {
    return 0;
  }

  const double progress =
      static_cast<double>(MonotonicMsec() - animation_started_at_) /
      kAnimationDurationMs;
  const double eased = OutQuint(progress);
  for (const auto& item : items_) {
    item->current = Lerp(item->from, item->to, eased);
    ApplyWindowAnimation(*item);
  }

  const double target_opacity = closing_ ? 0.0 : 1.0;
  SetWorkspaceOpacity(workspace_opacity_from_ +
                      (target_opacity - workspace_opacity_from_) * eased);

  if (progress >= 1.0) {
    animating_ = false;
    if (closing_) {
      Teardown();
      return 0;
    }
    if (dropping_) {
      FinishDropAnimation();
      return 0;
    }
    SetWorkspaceOpacity(1.0);
    wl_event_source_timer_update(animation_timer_, 0);
  } else {
    wl_event_source_timer_update(animation_timer_, kAnimationTickMs);
  }
  ScheduleFrame();
  return 0;
}

int MultitaskView::CreateWorkspaceBar(const kywc_box& area) {
  const uint32_t workspace_count = workspace_manager_get_count();
  const int count = static_cast<int>(workspace_count);
  if (count == 0 || area.width <= 0 || area.height <= 0) {
    return -1;
  }
  workspaces_.reserve(workspace_count);
  const int margin = std::clamp(area.width / 64, 4, 20);
  const int padding = std::clamp(area.width / 90, 6, 16);
  const int gap = padding;
  const bool can_add = workspace_count < kMaxDesktopCount;
  const int add_size = std::clamp(area.width / 12, 28, kAddButtonSize);
  const int add_width = can_add ? add_size + gap : 0;
  const int usable_width = area.width - 2 * (margin + padding) - add_width;
  const int workspace_width =
      std::clamp((usable_width - (count - 1) * gap) / count,
                 2 * kWorkspaceContentInset + 1, kWorkspaceMaxWidth);
  const auto aspect = static_cast<double>(area.height) / area.width;
  const int thumbnail_height = std::clamp(
      RoundToInt((workspace_width - 2 * kWorkspaceContentInset) * aspect), 1,
      std::max(1, area.height / 5));
  const int workspace_height =
      thumbnail_height + 2 * kWorkspaceContentInset + kWorkspaceLabelHeight;
  const int tray_width =
      count * workspace_width + (count - 1) * gap + 2 * padding + add_width;
  const int tray_height = workspace_height + 2 * padding;
  const int tray_x = area.x + (area.width - tray_width) / 2;
  const int tray_y = area.y + margin;
  workspace_bar_geometry_ = {tray_x, tray_y, tray_width, tray_height};
  int x = tray_x + padding;
  const int y = tray_y + padding;
  wlr_buffer* wallpaper = wallpaper_buffer_.get();

  const int radius[4] = {kInnerRadius, kInnerRadius, kInnerRadius,
                         kInnerRadius};
  for (int i = 0; i < count; ++i) {
    workspace* desktop = workspace_by_position(i);
    if (desktop == nullptr) {
      x += workspace_width + gap;
      continue;
    }
    auto item = std::make_unique<WorkspaceItem>();
    item->desktop = desktop;
    item->geometry = {x, y, workspace_width, workspace_height};
    item->thumbnail_width = workspace_width - kWorkspaceContentInset * 2;
    item->thumbnail_height = thumbnail_height;
    item->tree = ky_scene_tree_create(tree_);
    if (item->tree == nullptr) {
      return -1;
    }
    item->card = ky_scene_buffer_create(item->tree, nullptr);
    const Buffer rounded_wallpaper =
        CreateRoundedCopy(wallpaper, item->thumbnail_width,
                          item->thumbnail_height, kInnerRadius, true);
    item->wallpaper = ky_scene_buffer_create(
        item->tree,
        rounded_wallpaper != nullptr ? rounded_wallpaper.get() : wallpaper);
    item->buffer = ky_scene_buffer_create(item->tree, nullptr);
    item->label = ky_scene_buffer_create(item->tree, nullptr);
    item->close_button = ky_scene_buffer_create(item->tree, nullptr);
    if (item->card == nullptr || item->wallpaper == nullptr ||
        item->buffer == nullptr || item->label == nullptr ||
        item->close_button == nullptr) {
      ky_scene_node_destroy(&item->tree->node);
      return -1;
    }
    ky_scene_node_set_position(&item->tree->node, x, y);

    ky_scene_node_set_position(&item->wallpaper->node, kWorkspaceContentInset,
                               kWorkspaceContentInset);
    ky_scene_node_set_radius(&item->wallpaper->node, radius);
    if (rounded_wallpaper != nullptr) {
      ky_scene_buffer_set_dest_size(item->wallpaper, item->thumbnail_width,
                                    item->thumbnail_height);
    } else {
      SceneBufferSetCover(item->wallpaper, wallpaper, item->thumbnail_width,
                          item->thumbnail_height);
    }

    ky_scene_node_set_position(&item->buffer->node, kWorkspaceContentInset,
                               kWorkspaceContentInset);
    ky_scene_node_set_radius(&item->buffer->node, radius);
    ky_scene_buffer_set_dest_size(item->buffer, item->thumbnail_width,
                                  item->thumbnail_height);

    ky_scene_node_set_position(&item->label->node, kWorkspaceContentInset,
                               item->thumbnail_height + kWorkspaceContentInset);

    const int button_x = std::max(0, workspace_width - kButtonSize - 4);
    item->close_geometry = {x + button_x, y + 4, kButtonSize, kButtonSize};
    ky_scene_node_set_position(&item->close_button->node, button_x, 4);
    ky_scene_node_set_enabled(&item->close_button->node, false);

    // Start listening once the item has all of its scene nodes.
    item->desktop_destroy.notify = HandleDesktopDestroy;
    wl_signal_add(&desktop->events.destroy, &item->desktop_destroy);
    item->desktop_thumbnail = thumbnail_create_from_workspace_with_options(
        item->desktop, &output_->base, 1.0f, THUMBNAIL_FILTER_PREVIEW);
    if (item->desktop_thumbnail != nullptr) {
      item->thumbnail_update.notify = HandleWorkspaceThumbnailUpdate;
      thumbnail_add_update_listener(item->desktop_thumbnail,
                                    &item->thumbnail_update);
      item->thumbnail_destroy.notify = HandleWorkspaceThumbnailDestroy;
      thumbnail_add_destroy_listener(item->desktop_thumbnail,
                                     &item->thumbnail_destroy);
      thumbnail_mark_wants_update(item->desktop_thumbnail, true);
      thumbnail_update(item->desktop_thumbnail);
    }
    workspaces_.push_back(std::move(item));
    x += workspace_width + gap;
  }

  add_geometry_ = {};
  if (can_add) {
    add_geometry_ = {x, y + (workspace_height - add_size) / 2, add_size,
                     add_size};
    add_button_ = ky_scene_buffer_create(tree_, nullptr);
    if (add_button_ == nullptr) {
      return -1;
    }
    ky_scene_node_set_position(&add_button_->node, add_geometry_.x,
                               add_geometry_.y);
  }
  return 2 * margin + tray_height;
}

bool MultitaskView::CreateWindowItems(const kywc_box& area,
                                      int workspace_bar_height) {
  // Laid out from the end of the workspace list, which is the top of the
  // stack.
  std::vector<view*> views =
      ShownViews(workspace_manager_get_current(), *output_);
  if (views.empty()) {
    return true;
  }
  items_.reserve(views.size());
  std::ranges::reverse(views);

  // The layout works in floats, like gxde-kwin's.
  const auto area_x = static_cast<float>(area.x);
  const auto area_width = static_cast<float>(area.width);
  const auto area_height = static_cast<float>(area.height);
  const auto spacing_x =
      static_cast<float>(RoundToInt(area_width * kSpacingWidthScale));
  const auto spacing_y =
      static_cast<float>(RoundToInt(area_height * kSpacingHeightScale));
  const auto content_y = static_cast<float>(area.y + workspace_bar_height);
  const auto content_height =
      static_cast<float>(area.height - workspace_bar_height);
  // The size of a window when it is at most row_height high.
  auto scaled_size = [](const view& window, float row_height) {
    auto width = static_cast<float>(window.base.geometry.width);
    auto height = static_cast<float>(window.base.geometry.height);
    if (height > row_height) {
      width *= row_height / height;
      height = row_height;
    }
    return std::pair<float, float>(width, height);
  };

  // Shrink the rows, and add rows, until all windows fit.
  float scale_height = area_height * kFirstWindowScale;
  int rows = 1;
  int used_rows = 1;
  bool overlap = false;
  do {
    overlap = false;
    float row_width = spacing_x;
    used_rows = 1;
    for (const view* window : views) {
      const float width = scaled_size(*window, scale_height).first;
      row_width += width + spacing_x;
      if (row_width > area_width) {
        used_rows++;
        if (used_rows > rows) {
          overlap = true;
          break;
        }
        row_width = spacing_x + width + spacing_x;
      }
    }
    if (overlap) {
      scale_height -= 15.0f;
      const auto row_count = static_cast<float>(rows);
      const float critical = (content_height - (row_count + 2.0f) * spacing_y) /
                             (row_count + 1.0f);
      if (scale_height <= critical) {
        rows++;
      }
    }
  } while (overlap && scale_height > 32.0f);

  std::vector<float> row_widths(used_rows, 0.0f);
  int row = 0;
  row_widths[0] = spacing_x;
  for (const view* window : views) {
    const float width = scaled_size(*window, scale_height).first;
    if (row_widths[row] + width + spacing_x > area_width &&
        row + 1 < used_rows) {
      row++;
      row_widths[row] = spacing_x;
    }
    row_widths[row] += width + spacing_x;
  }

  const auto used_row_count = static_cast<float>(used_rows);
  float window_y =
      content_y + (content_height - (used_row_count - 1.0f) * spacing_y -
                   used_row_count * scale_height) /
                      2.0f;
  row = 0;
  float x = area_x + (area_width - row_widths[0]) / 2.0f + spacing_x;
  float used_width = spacing_x;
  for (view* window : views) {
    const auto [width, height] = scaled_size(*window, scale_height);
    if (used_width + width + spacing_x > area_width && row + 1 < used_rows) {
      row++;
      used_width = spacing_x;
      x = area_x + (area_width - row_widths[row]) / 2.0f + spacing_x;
      window_y += scale_height + spacing_y;
    }

    const int target_width = RoundToInt(width);
    const int target_height = RoundToInt(height);
    const int target_x = RoundToInt(x);
    const int target_y = RoundToInt(window_y + (scale_height - height) / 2.0f);
    const kywc_box& screen = output_->geometry;

    auto item = std::make_unique<WindowItem>();
    item->window = window;
    item->geometry = {target_x - kWindowBorderWidth,
                      target_y - kWindowBorderWidth,
                      target_width + kWindowBorderWidth * 2,
                      target_height + kWindowBorderWidth * 2};
    item->target = {static_cast<double>(item->geometry.x),
                    static_cast<double>(item->geometry.y),
                    static_cast<double>(item->geometry.width),
                    static_cast<double>(item->geometry.height)};
    item->original = {
        static_cast<double>(window->base.geometry.x - screen.x -
                            kWindowBorderWidth),
        static_cast<double>(window->base.geometry.y - screen.y -
                            kWindowBorderWidth),
        static_cast<double>(window->base.geometry.width +
                            kWindowBorderWidth * 2),
        static_cast<double>(window->base.geometry.height +
                            kWindowBorderWidth * 2),
    };
    item->from = item->original;
    item->to = item->original;
    item->current = item->original;

    item->tree = ky_scene_tree_create(tree_);
    if (item->tree == nullptr) {
      return false;
    }
    item->highlight = ky_scene_rect_create(
        item->tree, target_width + kWindowBorderWidth * 2,
        target_height + kWindowBorderWidth * 2, kTransparent);
    item->buffer = ky_scene_buffer_create(item->tree, nullptr);
    item->close_button = ky_scene_buffer_create(item->tree, nullptr);
    item->top_button = ky_scene_buffer_create(item->tree, nullptr);
    if (item->highlight == nullptr || item->buffer == nullptr ||
        item->close_button == nullptr || item->top_button == nullptr) {
      ky_scene_node_destroy(&item->tree->node);
      return false;
    }
    ky_scene_node_set_position(&item->tree->node, target_x - kWindowBorderWidth,
                               target_y - kWindowBorderWidth);
    ky_scene_node_set_radius(&item->highlight->node, kItemRadius);
    ky_scene_node_set_radius(&item->buffer->node, kWindowContentRadius);
    ky_scene_node_set_position(&item->buffer->node, kWindowBorderWidth,
                               kWindowBorderWidth);
    ky_scene_buffer_set_dest_size(item->buffer, target_width, target_height);
    item->close_geometry = {target_x + target_width - 25, target_y - 17,
                            kButtonSize, kButtonSize};
    item->top_geometry = {target_x - 22, target_y - 17, kButtonSize,
                          kButtonSize};
    ky_scene_node_set_position(&item->close_button->node,
                               target_width - 25 + kWindowBorderWidth,
                               -17 + kWindowBorderWidth);
    ky_scene_buffer_set_dest_size(item->close_button, kButtonSize, kButtonSize);
    ky_scene_node_set_enabled(&item->close_button->node, false);
    ky_scene_node_set_position(&item->top_button->node,
                               -22 + kWindowBorderWidth,
                               -17 + kWindowBorderWidth);
    ky_scene_buffer_set_dest_size(item->top_button, kButtonSize, kButtonSize);
    ky_scene_node_set_enabled(&item->top_button->node, false);
    ApplyWindowAnimation(*item);

    item->window_thumbnail = thumbnail_create_from_view(
        window,
        THUMBNAIL_DISABLE_SHADOW | THUMBNAIL_ENABLE_SECURITY |
            THUMBNAIL_FILTER_PREVIEW,
        1.0f);
    if (item->window_thumbnail == nullptr) {
      ky_scene_node_destroy(&item->tree->node);
      return false;
    }
    item->thumbnail_update.notify = HandleThumbnailUpdate;
    thumbnail_add_update_listener(item->window_thumbnail,
                                  &item->thumbnail_update);
    item->thumbnail_destroy.notify = HandleThumbnailDestroy;
    thumbnail_add_destroy_listener(item->window_thumbnail,
                                   &item->thumbnail_destroy);
    thumbnail_mark_wants_update(item->window_thumbnail, true);
    thumbnail_update(item->window_thumbnail);
    if (item->window_thumbnail == nullptr) {
      ky_scene_node_destroy(&item->tree->node);
      return false;
    }
    item->view_destroy.notify = HandleItemViewDestroy;
    wl_signal_add(&window->base.events.destroy, &item->view_destroy);
    items_.push_back(std::move(item));
    x += width + spacing_x;
    used_width += width + spacing_x;
  }
  return true;
}

bool MultitaskView::Show() try {
  SetOutput(input_current_output(input_manager_get_default_seat()));
  if (output_ == nullptr) {
    return false;
  }
  const wlr_buffer* wallpaper = ReloadWallpaper();
  const kywc_box& area = output_->geometry;
  if (wallpaper != nullptr) {
    ky_scene_node_set_position(&desktop_wallpaper_->node, 0, 0);
    SceneBufferSetCover(desktop_wallpaper_, wallpaper, area.width, area.height);
  }
  ky_scene_rect_set_size(backdrop_, area.width, area.height);
  ky_scene_node_set_position(&tree_->node, area.x, area.y);
  ky_scene_node_set_position(&backdrop_->node, 0, 0);
  const kywc_box local = {0, 0, area.width, area.height};
  const int workspace_bar_height = CreateWorkspaceBar(local);
  if (workspace_bar_height < 0 ||
      !CreateWindowItems(local, workspace_bar_height)) {
    return false;
  }
  hovered_item_ = -1;
  hovered_workspace_ = -1;
  pressed_item_ = -1;
  pressed_workspace_ = -1;
  hovered_control_ = Control::kNone;
  pressed_control_ = Control::kNone;
  workspace_opacity_ = 0.0;
  ApplyPalette();
  ky_scene_node_set_enabled(&tree_->node, true);
  ScheduleFrame();
  return true;
} catch (const std::bad_alloc&) {
  return false;
}

void MultitaskView::FinishDropAnimation() {
  view* dropped = pending_drop_view_;
  workspace* destination = pending_drop_workspace_;
  // Where the other windows are now, so that they fly on from there.
  std::vector<std::pair<view*, AnimatedBox>> positions;
  for (const auto& item : items_) {
    if (item->window != dropped) {
      positions.emplace_back(item->window, item->current);
    }
  }

  dropping_ = false;
  pending_drop_view_ = nullptr;
  pending_drop_workspace_ = nullptr;
  DestroyContents();
  view_set_workspace(dropped, destination);
  if (!Show()) {
    Teardown();
    return;
  }

  for (const auto& item : items_) {
    for (const auto& [window, box] : positions) {
      if (item->window == window) {
        item->current = box;
        ApplyWindowAnimation(*item);
        break;
      }
    }
  }
  SetWorkspaceOpacity(1.0);
  StartAnimation(false);
}

bool MultitaskView::PointerMotion(double lx, double ly) {
  if (animating_) {
    return true;
  }
  const double local_x = lx - output_->geometry.x;
  const double local_y = ly - output_->geometry.y;
  UpdateHover(local_x, local_y);
  const double dx = local_x - press_x_;
  const double dy = local_y - press_y_;
  if (pressed_item_ >= 0 && pressed_control_ == Control::kWindow) {
    if (!dragging_ && dx * dx + dy * dy > kDragThresholdSquared) {
      dragging_ = true;
    }
    if (dragging_) {
      WindowItem& item = *items_[pressed_item_];
      item.current.x = local_x - item.current.width / 2.0;
      item.current.y = local_y - item.current.height / 2.0;
      ApplyWindowAnimation(item);
      ky_scene_node_raise_to_top(&item.tree->node);
      ScheduleFrame();
    }
  } else if (pressed_workspace_ >= 0 &&
             pressed_control_ == Control::kWorkspace) {
    if (!dragging_ && dx * dx + dy * dy > kDragThresholdSquared) {
      dragging_ = true;
    }
    if (dragging_) {
      const WorkspaceItem& item = *workspaces_[pressed_workspace_];
      // Whole pixels, as the C version did.
      const int half_width = item.geometry.width / 2;
      const int half_height = item.geometry.height / 2;
      ky_scene_node_set_position(&item.tree->node,
                                 static_cast<int>(local_x - half_width),
                                 static_cast<int>(local_y - half_height));
      ky_scene_node_raise_to_top(&item.tree->node);
      ScheduleFrame();
    }
  }
  return true;
}

bool MultitaskView::PointerButton(seat_pointer_grab* grab, uint32_t button,
                                  bool pressed) {
  if (button != BTN_LEFT || animating_) {
    return true;
  }
  if (pressed) {
    pressed_item_ = hovered_item_;
    pressed_workspace_ = hovered_workspace_;
    pressed_control_ = hovered_control_;
    dragging_ = false;
    press_x_ = grab->seat->cursor->lx - output_->geometry.x;
    press_y_ = grab->seat->cursor->ly - output_->geometry.y;
    if (pressed_workspace_ >= 0) {
      PaintWorkspaceCard(pressed_workspace_);
    }
    PaintControls();
    ScheduleFrame();
    return true;
  }

  if (pressed_control_ == Control::kWindowClose && pressed_item_ >= 0 &&
      hovered_item_ == pressed_item_ &&
      hovered_control_ == Control::kWindowClose) {
    view* window = items_[pressed_item_]->window;
    Teardown();
    kywc_view_close(&window->base);
  } else if (pressed_control_ == Control::kWindowTop && pressed_item_ >= 0 &&
             hovered_item_ == pressed_item_ &&
             hovered_control_ == Control::kWindowTop) {
    const WindowItem& item = *items_[pressed_item_];
    kywc_view_toggle_kept_above(&item.window->base);
  } else if (pressed_control_ == Control::kAddWorkspace &&
             hovered_control_ == Control::kAddWorkspace &&
             workspace_manager_get_count() < kMaxDesktopCount) {
    Teardown();
    workspace_create(nullptr, workspace_manager_get_count());
    SetEnabled(true);
  } else if (pressed_control_ == Control::kWorkspaceClose &&
             hovered_control_ == Control::kWorkspaceClose &&
             hovered_workspace_ >= 0 &&
             hovered_workspace_ == pressed_workspace_ &&
             workspace_manager_get_count() > 1) {
    workspace* desktop = workspaces_[hovered_workspace_]->desktop;
    Teardown();
    workspace_destroy(desktop);
    SetEnabled(true);
  } else if (dragging_ && pressed_workspace_ >= 0 &&
             pressed_control_ == Control::kWorkspace) {
    workspace* desktop = workspaces_[pressed_workspace_]->desktop;
    const int destination = hovered_workspace_;
    DestroyContents();
    if (destination >= 0) {
      workspace_set_position(desktop, destination);
    }
    if (Show()) {
      StartAnimation(false);
    } else {
      Teardown();
    }
  } else if (dragging_ && pressed_item_ >= 0 && hovered_workspace_ >= 0) {
    WindowItem* item = items_[pressed_item_].get();
    const WorkspaceItem& destination = *workspaces_[hovered_workspace_];
    if (destination.desktop == workspace_manager_get_current()) {
      StartAnimation(false);
    } else {
      StartDropAnimation(item, destination);
    }
  } else if (!dragging_ && pressed_item_ >= 0) {
    view* window = items_[pressed_item_]->window;
    kywc_view_activate(&window->base);
    view_set_focus(window, grab->seat);
    SetEnabled(false);
  } else if (hovered_workspace_ >= 0) {
    workspace* desktop = workspaces_[hovered_workspace_]->desktop;
    SetEnabled(false);
    workspace_activate(desktop);
  } else {
    SetEnabled(false);
  }
  pressed_item_ = -1;
  pressed_workspace_ = -1;
  pressed_control_ = Control::kNone;
  dragging_ = false;
  if (hovered_workspace_ >= 0) {
    PaintWorkspaceCard(hovered_workspace_);
  }
  PaintControls();
  ScheduleFrame();
  return true;
}

void MultitaskView::SetEnabled(bool enabled) {
  seat* default_seat = input_manager_get_default_seat();
  if (enabled) {
    if (enabled_ && !closing_) {
      return;
    }
    if (closing_) {
      enabled_ = true;
      StartAnimation(false);
      return;
    }
    if (default_seat == nullptr || !Show()) {
      Teardown();
      return;
    }
    enabled_ = true;
    grab_seat_ = default_seat;
    cursor_set_image(default_seat->cursor, CURSOR_DEFAULT);
    cursor_lock_image(default_seat->cursor, true);
    seat_start_pointer_grab(default_seat, &pointer_grab_);
    seat_start_keyboard_grab(default_seat, &keyboard_grab_);
    seat_start_touch_grab(default_seat, &touch_grab_);
    StartAnimation(false);
  } else {
    if (!enabled_ || closing_) {
      return;
    }
    enabled_ = false;
    StartAnimation(true);
  }
}

void MultitaskView::HandleOutputDestroy(wl_listener* /*listener*/,
                                        void* /*data*/) {
  // The output showing the view is unplugged, there is nothing left to show
  // it on.
  instance->SetOutput(nullptr);
  instance->Teardown();
}

void MultitaskView::HandleServerDestroy(wl_listener* /*listener*/,
                                        void* /*data*/) {
  delete instance;
  instance = nullptr;
}

void MultitaskView::HandleItemViewDestroy(wl_listener* /*listener*/,
                                          void* /*data*/) {
  // The animation keeps view pointers until it completes. A destroyed view
  // cannot take part in a flying-back animation, so tear down at once.
  instance->Teardown();
}

void MultitaskView::HandleDesktopDestroy(wl_listener* /*listener*/,
                                         void* /*data*/) {
  // The view keeps workspace pointers, for the clicks and for a window that
  // is being dropped. Tear down before they dangle. Teardown() unlinks this
  // listener before it frees the item, so wl_signal_emit_mutable() goes on
  // safely.
  instance->Teardown();
}

void MultitaskView::HandleThemeUpdate(wl_listener* /*listener*/,
                                      void* /*data*/) {
  instance->ApplyPalette();
}

int MultitaskView::HandleAnimationTick(void* data) {
  return static_cast<MultitaskView*>(data)->AnimationTick();
}

void MultitaskView::HandleShortcut(key_binding* /*binding*/, void* data) {
  static_cast<MultitaskView*>(data)->Toggle();
}

bool MultitaskView::HandlePointerMotion(seat_pointer_grab* grab,
                                        uint32_t /*time*/, double lx,
                                        double ly) {
  return static_cast<MultitaskView*>(grab->data)->PointerMotion(lx, ly);
}

bool MultitaskView::HandlePointerButton(seat_pointer_grab* grab,
                                        uint32_t /*time*/, uint32_t button,
                                        bool pressed) {
  return static_cast<MultitaskView*>(grab->data)
      ->PointerButton(grab, button, pressed);
}

bool MultitaskView::HandlePointerAxis(seat_pointer_grab* /*grab*/,
                                      uint32_t /*time*/, bool /*vertical*/,
                                      double /*value*/) {
  return true;
}

void MultitaskView::HandlePointerCancel(seat_pointer_grab* grab) {
  static_cast<MultitaskView*>(grab->data)->SetEnabled(false);
}

bool MultitaskView::HandleKey(seat_keyboard_grab* grab, keyboard* /*keys*/,
                              uint32_t /*time*/, uint32_t key, bool pressed,
                              uint32_t /*modifiers*/) {
  auto* self = static_cast<MultitaskView*>(grab->data);
  if (self->closing_) {
    return true;
  }
  if (pressed && (key == KEY_ESC || key == KEY_S || key == KEY_TAB)) {
    self->SetEnabled(false);
  }
  return true;
}

void MultitaskView::HandleKeyboardCancel(seat_keyboard_grab* grab) {
  static_cast<MultitaskView*>(grab->data)->SetEnabled(false);
}

bool MultitaskView::HandleTouch(seat_touch_grab* grab, uint32_t /*time*/,
                                bool down) {
  auto* self = static_cast<MultitaskView*>(grab->data);
  return self->PointerButton(&self->pointer_grab_, BTN_LEFT, down);
}

bool MultitaskView::HandleTouchMotion(seat_touch_grab* grab, uint32_t /*time*/,
                                      double lx, double ly) {
  return static_cast<MultitaskView*>(grab->data)->PointerMotion(lx, ly);
}

void MultitaskView::HandleTouchCancel(seat_touch_grab* grab) {
  static_cast<MultitaskView*>(grab->data)->SetEnabled(false);
}

/// See multitask_view_create().
bool CreateMultitaskView(view_manager* manager) {
  auto view = std::make_unique<MultitaskView>(manager);
  if (!view->Init()) {
    return false;
  }
  instance = view.release();
  return true;
}

/// See multitask_view_toggle().
bool ToggleMultitaskView() {
  if (instance == nullptr) {
    return false;
  }
  instance->Toggle();
  return true;
}

}  // namespace
}  // namespace shell
}  // namespace flakewm

const multitask_view_impl material_multitask_view = {
    .create = flakewm::shell::CreateMultitaskView,
    .toggle = flakewm::shell::ToggleMultitaskView,
};
