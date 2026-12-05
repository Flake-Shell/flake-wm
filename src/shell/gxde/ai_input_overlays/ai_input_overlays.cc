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

/** Render the status once and share the image across the active outputs. */
wlr_buffer* DrawAiInputControlStatus() {
  constexpr int kFontSize = 11;
  constexpr int kPadding = 14;
  constexpr char kFont[] = "Sans";
  // TRANSLATORS: Warning shown while a client has an active AI input session.
  const char* text = tr("Your computer is being controlled by an AI agent");
  int width = 0;
  int height = 0;
  painter_get_text_size(text, kFont, kFontSize, &width, &height);

  std::array<float, 4> background = {0.76F, 0.07F, 0.13F, 0.97F};
  std::array<float, 4> foreground = {1.0F, 1.0F, 1.0F, 1.0F};
  draw_info info = {};
  info.width = width + 2 * kPadding;
  info.height = height + 12;
  info.scale = 2.0F;
  info.solid_rgba = background.data();
  info.corner_mask = CORNER_MASK_ALL;
  info.corner_radius = 8.0F;
  info.text = text;
  info.font = kFont;
  info.font_rgba = foreground.data();
  info.font_size = kFontSize;
  info.align = TEXT_ALIGN_LEFT;
  info.text_padding_left = kPadding;
  info.layout_is_right_to_left = IsRightToLeft(text);
  return painter_draw_buffer(&info);
}

/** Anchor each copy to its output, using logical coordinates and margins. */
bool UpdateAiInputControlStatus(ky_scene_tree* parent,
                                wlr_output_layout* layout, wlr_buffer* buffer,
                                ky_scene_tree*& status_tree) {
  constexpr int kMargin = 16;
  auto* tree = ky_scene_tree_create(parent);
  if (tree == nullptr) {
    return false;
  }

  int width = 0;
  int height = 0;
  painter_buffer_get_dest_size(buffer, &width, &height);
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
        std::min({1.0, static_cast<double>(box.width - 2 * margin) / width,
                  static_cast<double>(box.height - 2 * margin) / height});
    const int overlay_width = std::max(1, static_cast<int>(width * scale));
    const int overlay_height = std::max(1, static_cast<int>(height * scale));
    auto* overlay = CreateOverlay(tree, buffer, overlay_width, overlay_height);
    if (overlay == nullptr) {
      ky_scene_node_destroy(&tree->node);
      return false;
    }
    ky_scene_node_set_position(&overlay->node,
                               box.x + box.width - overlay_width - margin,
                               box.y + margin);
  }

  if (status_tree != nullptr) {
    ky_scene_node_destroy(&status_tree->node);
  }
  status_tree = tree;
  return true;
}

}  // namespace shell
}  // namespace flakewm
