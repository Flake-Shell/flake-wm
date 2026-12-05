// SPDX-FileCopyrightText: 2026 GXDE OS Team
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include <pango/pangocairo.h>
#include <wayland-server-core.h>

extern "C" {
#include <wlr/types/wlr_buffer.h>
}

#include <algorithm>
#include <array>
#include <memory>
#include <new>

#include "include/nls.h"
#include "src/c_compact.h"
#include "src/shell/ai_input_ui.h"

namespace flakewm {  // NOLINT(modernize-concat-nested-namespaces)
namespace shell {
namespace {

ky_scene_buffer* CreateOverlay(ky_scene_tree* parent, wlr_buffer* buffer,
                               int width, int height) {
  auto* overlay = ky_scene_buffer_create(parent, buffer);
  if (overlay != nullptr) {
    ky_scene_node_set_input_bypassed(&overlay->node, true);
    ky_scene_buffer_set_dest_size(overlay, width, height);
  }
  return overlay;
}

/** Keep both horizontal insets when Pango mirrors the text alignment. */
bool IsRightToLeft(const char* text) {
  auto* context =
      pango_font_map_create_context(pango_cairo_font_map_get_default());
  auto* layout = pango_layout_new(context);
  pango_layout_set_text(layout, text, -1);
  const bool right_to_left =
      pango_layout_get_direction(layout, 0) == PANGO_DIRECTION_RTL;
  g_object_unref(layout);
  g_object_unref(context);
  return right_to_left;
}

}  // namespace

/** Draw the label at twice its logical size for sharp text on HiDPI outputs. */
ky_scene_buffer* CreateAiInputCursorLabel(ky_scene_tree* parent) {
  constexpr int kFontSize = 9;
  constexpr int kHorizontalPadding = 7;
  constexpr char kFont[] = "Sans";
  // TRANSLATORS: Short label next to the AI-controlled mouse pointer.
  const char* text = tr("AI Agent");
  int width = 0;
  int height = 0;
  painter_get_text_size(text, kFont, kFontSize, &width, &height);

  std::array<float, 4> background = {0.97F, 0.98F, 1.0F, 0.91F};
  std::array<float, 4> rim = {0.27F, 0.33F, 0.43F, 0.30F};
  std::array<float, 4> foreground = {0.13F, 0.19F, 0.28F, 1.0F};
  draw_info info = {};
  info.width = width + 2 * kHorizontalPadding;
  info.height = height + 4;
  info.scale = 2.0F;
  info.solid_rgba = background.data();
  info.corner_mask = CORNER_MASK_ALL;
  info.corner_radius = 4.0F;
  info.border_rgba = rim.data();
  info.border_width = 1.0F;
  info.border_mask = BORDER_MASK_ALL;
  info.text = text;
  info.font = kFont;
  info.font_rgba = foreground.data();
  info.font_size = kFontSize;
  info.align = TEXT_ALIGN_LEFT;
  info.text_padding_left = kHorizontalPadding;
  info.layout_is_right_to_left = IsRightToLeft(text);

  auto* buffer = painter_draw_buffer(&info);
  if (buffer == nullptr) {
    return nullptr;
  }
  auto* label = CreateOverlay(parent, buffer, info.width, info.height);
  wlr_buffer_drop(buffer);
  return label;
}

namespace {

constexpr int kButtonInset = 4;
constexpr int kFontSize = 11;
constexpr char kFont[] = "Sans";

struct DropBuffer {
  void operator()(wlr_buffer* buffer) const { wlr_buffer_drop(buffer); }
};

using Buffer = std::unique_ptr<wlr_buffer, DropBuffer>;

/** Owns the shared banner artwork and the scene nodes for each output. */
class ControlStatus final : public AiInputControlStatus {
 public:
  explicit ControlStatus(ky_scene_tree* parent) : parent_(parent) {}
  ~ControlStatus() override {
    if (tree_ != nullptr) {
      ky_scene_node_destroy(&tree_->node);
    }
  }

  bool Show(wlr_output_layout* layout);
  bool Reposition(wlr_output_layout* layout) override;
  bool HitTestStop(double x, double y) const override {
    return FindButton(x, y) != nullptr;
  }
  void SetStopPressed(double x, double y, bool pressed) override;

 private:
  ky_scene_buffer* FindButton(double x, double y) const;

  ky_scene_tree* parent_;
  ky_scene_tree* tree_ = nullptr;
  ky_scene_tree* buttons_ = nullptr;
  ky_scene_buffer* pressed_ = nullptr;
  Buffer banner_;
  Buffer button_;
  int width_ = 0;
  int height_ = 0;
  int button_width_ = 0;
  bool right_to_left_ = false;
};

bool ControlStatus::Show(wlr_output_layout* layout) {
  constexpr int kPadding = 14;
  // TRANSLATORS: Warning shown while a client has an active AI input session.
  const char* warning = tr("Your computer is being controlled by an AI agent");
  // TRANSLATORS: Button that immediately revokes an active AI control session.
  const char* stop = tr("Stop AI control");
  right_to_left_ = IsRightToLeft(warning);

  int warning_width = 0;
  int warning_height = 0;
  int stop_width = 0;
  int stop_height = 0;
  painter_get_text_size(warning, kFont, kFontSize, &warning_width,
                        &warning_height);
  painter_get_text_size(stop, kFont, kFontSize, &stop_width, &stop_height);
  button_width_ = stop_width + 2 * kPadding;
  width_ = warning_width + 2 * kPadding + button_width_ + kButtonInset;
  height_ = std::max(warning_height, stop_height) + 16;

  std::array<float, 4> red = {0.76F, 0.07F, 0.13F, 0.97F};
  std::array<float, 4> white = {1.0F, 1.0F, 1.0F, 1.0F};
  draw_info info = {};
  info.width = width_;
  info.height = height_;
  info.scale = 2.0F;
  info.solid_rgba = red.data();
  info.corner_mask = CORNER_MASK_ALL;
  info.corner_radius = 8.0F;
  info.text = warning;
  info.font = kFont;
  info.font_rgba = white.data();
  info.font_size = kFontSize;
  info.align = TEXT_ALIGN_LEFT;
  info.text_padding_left = kPadding;
  info.layout_is_right_to_left = right_to_left_;
  banner_.reset(painter_draw_buffer(&info));

  info.width = button_width_;
  info.height = height_ - 2 * kButtonInset;
  info.solid_rgba = white.data();
  info.corner_radius = 5.0F;
  info.text = stop;
  info.font_rgba = red.data();
  info.layout_is_right_to_left = IsRightToLeft(stop);
  button_.reset(painter_draw_buffer(&info));
  return banner_ != nullptr && button_ != nullptr && Reposition(layout);
}

bool ControlStatus::Reposition(wlr_output_layout* layout) {
  constexpr int kMargin = 16;
  auto* tree = ky_scene_tree_create(parent_);
  if (tree == nullptr) {
    return false;
  }
  auto* backgrounds = ky_scene_tree_create(tree);
  auto* buttons = ky_scene_tree_create(tree);
  if (backgrounds == nullptr || buttons == nullptr) {
    ky_scene_node_destroy(&tree->node);
    return false;
  }

  for (auto* link = layout->outputs.next; link != &layout->outputs;
       link = link->next) {
    const auto* entry = wl_container_of(
        link, static_cast<wlr_output_layout_output*>(nullptr), link);
    wlr_box box = {};
    wlr_output_layout_get_box(layout, entry->output, &box);
    if (wlr_box_empty(&box)) {
      continue;
    }

    const int margin = std::min({kMargin, box.width / 4, box.height / 4});
    const double scale =
        std::min({1.0, static_cast<double>(box.width - 2 * margin) / width_,
                  static_cast<double>(box.height - 2 * margin) / height_});
    const int width = std::max(1, static_cast<int>(width_ * scale));
    const int height = std::max(1, static_cast<int>(height_ * scale));
    const int button_width =
        std::max(1, static_cast<int>(button_width_ * scale));
    const int inset = static_cast<int>(kButtonInset * scale);
    auto* banner = CreateOverlay(backgrounds, banner_.get(), width, height);
    auto* button =
        CreateOverlay(buttons, button_.get(), button_width, height - 2 * inset);
    if (banner == nullptr || button == nullptr) {
      ky_scene_node_destroy(&tree->node);
      return false;
    }

    const int x = box.x + box.width - width - margin;
    const int y = box.y + margin;
    ky_scene_node_set_position(&banner->node, x, y);
    const int button_x = right_to_left_ ? inset : width - button_width - inset;
    ky_scene_node_set_position(&button->node, x + button_x, y + inset);
  }

  if (wl_list_empty(&buttons->children)) {
    ky_scene_node_destroy(&tree->node);
    return false;
  }
  if (tree_ != nullptr) {
    ky_scene_node_destroy(&tree_->node);
  }
  tree_ = tree;
  buttons_ = buttons;
  pressed_ = nullptr;
  return true;
}

ky_scene_buffer* ControlStatus::FindButton(double x, double y) const {
  for (auto* link = buttons_->children.prev; link != &buttons_->children;
       link = link->prev) {
    auto* node =
        wl_container_of(link, static_cast<ky_scene_node*>(nullptr), link);
    auto* button = ky_scene_buffer_from_node(node);
    wlr_box box = {0, 0, button->dst_width, button->dst_height};
    if (ky_scene_node_coords(node, &box.x, &box.y) &&
        wlr_box_contains_point(&box, x, y)) {
      return button;
    }
  }
  return nullptr;
}

void ControlStatus::SetStopPressed(double x, double y, bool pressed) {
  auto* button = pressed ? FindButton(x, y) : nullptr;
  if (button == pressed_) {
    return;
  }
  if (pressed_ != nullptr) {
    ky_scene_buffer_set_opacity(pressed_, 1.0F);
  }
  pressed_ = button;
  if (pressed_ != nullptr) {
    ky_scene_buffer_set_opacity(pressed_, 0.82F);
  }
}

}  // namespace

std::unique_ptr<AiInputControlStatus> CreateAiInputControlStatus(
    ky_scene_tree* parent, wlr_output_layout* layout) {
  std::unique_ptr<ControlStatus> status(new (std::nothrow)
                                            ControlStatus(parent));
  if (status == nullptr || !status->Show(layout)) {
    return nullptr;
  }
  return status;
}

}  // namespace shell
}  // namespace flakewm
