// SPDX-FileCopyrightText: 2026 GXDE OS Team
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "src/shell/gxde/ai_input_consent_dialog/ai_input_consent_dialog.h"

#include <cairo.h>
#include <pango/pangocairo.h>

extern "C" {
#include <wlr/types/wlr_buffer.h>
}

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <new>
#include <numbers>

#include "include/nls.h"
#include "src/c_compact.h"

extern "C" {
#include "include/theme.h"
}

namespace flakewm {  // NOLINT(modernize-concat-nested-namespaces)
namespace shell {
namespace gxde {
namespace {

using Color = std::array<double, 4>;

// Metrics and colors from GXTK7 Dialog.qml, DialogButtonBox.qml and
// GxdePalette.qml. Draw them into a compositor buffer using Cairo and Pango.
constexpr int kMinWidth = 380;
constexpr int kWidth = 480;
constexpr int kInset = 20;
constexpr int kFooterHeight = 28;
constexpr double kRadius = 8.0;
constexpr int kShadowSpread = 14;
constexpr int kShadowOffset = 2;
constexpr int kScale = 2;
constexpr char kFont[] = "Sans";

constexpr Color Rgb(double r, double g, double b) {
  return {r / 255.0, g / 255.0, b / 255.0, 1.0};
}

struct Palette {
  Color background;
  Color border;
  Color title;
  Color message;
  Color action_top_border;
  Color action_divider;
  Color deny;
  Color recommended;
  double shadow_opacity;
};

constexpr Palette kLight = {
    .background = Rgb(255, 255, 255),
    .border = {0.0, 0.0, 0.0, 0.08},
    .title = Rgb(0, 0, 0),
    .message = Rgb(68, 68, 68),
    .action_top_border = {0.0, 0.0, 0.0, 0.06},
    .action_divider = {0.0, 0.0, 0.0, 0.10},
    .deny = Rgb(184, 35, 54),
    .recommended = Rgb(0, 135, 255),
    .shadow_opacity = 0.16,
};

constexpr Palette kDark = {
    .background = Rgb(30, 31, 35),
    .border = {1.0, 1.0, 1.0, 0.06},
    .title = Rgb(240, 240, 240),
    .message = Rgb(184, 184, 184),
    .action_top_border = {1.0, 1.0, 1.0, 0.06},
    .action_divider = {1.0, 1.0, 1.0, 0.10},
    .deny = Rgb(255, 119, 133),
    .recommended = Rgb(76, 194, 255),
    .shadow_opacity = 0.30,
};

void SetColor(cairo_t* cr, const Color& color) {
  cairo_set_source_rgba(cr, color[0], color[1], color[2], color[3]);
}

void RoundPanel(cairo_t* cr, int width, int height, double spread = 0) {
  constexpr double kPi = std::numbers::pi_v<double>;
  const double radius = kRadius + spread;
  cairo_new_path(cr);
  cairo_arc(cr, width - kRadius, kRadius, radius, -kPi / 2, 0);
  cairo_arc(cr, width - kRadius, height - kRadius, radius, 0, kPi / 2);
  cairo_arc(cr, kRadius, height - kRadius, radius, kPi / 2, kPi);
  cairo_arc(cr, kRadius, kRadius, radius, kPi, 3 * kPi / 2);
  cairo_close_path(cr);
}

/** Paint a soft falloff behind the card, including its rounded corners. */
void DrawShadow(cairo_t* cr, int width, int height, double opacity) {
  constexpr double kBlur = 4.0;
  constexpr double kFalloff = std::numbers::sqrt2_v<double> * kBlur;
  constexpr int kInnerSteps = (static_cast<int>(kRadius) - 1) * kScale;
  cairo_translate(cr, kShadowSpread, kShadowSpread);
  double previous_alpha = 0.0;
  for (int step = kShadowSpread * kScale; step >= -kInnerSteps; --step) {
    const double spread = static_cast<double>(step) / kScale;
    // A blurred edge falls off on both sides, including beneath the offset
    // card.
    const double target_alpha = opacity * 0.5 * std::erfc(spread / kFalloff);
    // Overlapping fills should reach target_alpha without compounding opacity.
    cairo_set_source_rgba(
        cr, 0, 0, 0, (target_alpha - previous_alpha) / (1 - previous_alpha));
    RoundPanel(cr, width, height, spread);
    cairo_fill(cr);
    previous_alpha = target_alpha;
  }
}

struct DropLayout {
  void operator()(PangoLayout* layout) const { g_object_unref(layout); }
};

using TextLayout = std::unique_ptr<PangoLayout, DropLayout>;

void ConfigureLayout(PangoLayout* layout, const char* text, int width, int size,
                     PangoWeight weight) {
  auto* font = pango_font_description_new();
  pango_font_description_set_family(font, kFont);
  pango_font_description_set_weight(font, weight);
  pango_font_description_set_absolute_size(font, size * PANGO_SCALE);
  pango_layout_set_font_description(layout, font);
  pango_font_description_free(font);
  pango_layout_set_text(layout, text, -1);
  pango_layout_set_width(layout, width * PANGO_SCALE);
}

void DrawButtonText(cairo_t* cr, const char* text, const Color& color,
                    PangoWeight weight, const wlr_box& box) {
  TextLayout layout(pango_cairo_create_layout(cr));
  ConfigureLayout(layout.get(), text, box.width, 13, weight);
  pango_layout_set_single_paragraph_mode(layout.get(), true);
  pango_layout_set_ellipsize(layout.get(), PANGO_ELLIPSIZE_END);
  pango_layout_set_alignment(layout.get(), PANGO_ALIGN_CENTER);
  int text_height = 0;
  pango_layout_get_pixel_size(layout.get(), nullptr, &text_height);

  cairo_move_to(cr, box.x, box.y + (box.height - text_height) / 2.0);
  SetColor(cr, color);
  pango_cairo_show_layout(cr, layout.get());
}

struct TextSection {
  TextLayout layout;
  Color color = {};
  int y = 0;
};

void Fill(cairo_t* cr, const wlr_box& box, const Color& color) {
  cairo_rectangle(cr, box.x, box.y, box.width, box.height);
  SetColor(cr, color);
  cairo_fill(cr);
}

void HighlightAction(cairo_t* cr, const wlr_box& box, bool pressed,
                     bool destructive) {
  constexpr std::array<Color, 2> kDenyHover = {Rgb(197, 45, 64),
                                               Rgb(169, 32, 53)};
  constexpr std::array<Color, 2> kDenyPress = {Rgb(153, 29, 48),
                                               Rgb(126, 23, 39)};
  constexpr std::array<Color, 2> kAllowHover = {Rgb(140, 207, 255),
                                                Rgb(75, 184, 255)};
  constexpr std::array<Color, 2> kAllowPress = {Rgb(11, 140, 255),
                                                Rgb(10, 161, 255)};
  const auto& hover = destructive ? kDenyHover : kAllowHover;
  const auto& press = destructive ? kDenyPress : kAllowPress;
  const auto& [top, bottom] = pressed ? press : hover;
  auto* gradient = cairo_pattern_create_linear(0, box.y, 0, box.y + box.height);
  cairo_pattern_add_color_stop_rgb(gradient, 0, top[0], top[1], top[2]);
  cairo_pattern_add_color_stop_rgb(gradient, 1, bottom[0], bottom[1],
                                   bottom[2]);
  cairo_rectangle(cr, box.x, box.y, box.width, box.height);
  cairo_set_source(cr, gradient);
  cairo_fill(cr);
  cairo_pattern_destroy(gradient);
}

/** Owns the scene node and visual feedback of the GXDE consent prompt. */
class ConsentDialog final : public AiInputConsentDialog {
 public:
  ~ConsentDialog() override {
    if (node_ != nullptr) {
      ky_scene_node_destroy(&node_->node);
    }
    if (shadow_ != nullptr) {
      ky_scene_node_destroy(&shadow_->node);
    }
  }

  bool Show(ky_scene_tree* parent, wlr_output_layout* layout);
  bool Reposition(wlr_output_layout* layout) override;
  Area HitTest(double x, double y) const override;
  void SetPointer(Area hovered, Area pressed) override;

 private:
  void LayoutContent();
  bool Render() const;
  bool RenderShadow() const;
  void Draw(cairo_t* cr) const;
  void DrawAction(cairo_t* cr, Area area, const char* text, int left) const;

  ky_scene_buffer* shadow_ = nullptr;
  ky_scene_buffer* node_ = nullptr;
  const Palette* palette_ = &kLight;
  std::array<TextSection, 3> content_;
  int width_ = 0;
  int height_ = 0;
  int x_ = 0;
  int y_ = 0;
  bool right_to_left_ = false;
  Area hovered_ = Area::kOutside;
  Area pressed_ = Area::kOutside;
};

bool ConsentDialog::Show(ky_scene_tree* parent, wlr_output_layout* layout) {
  const auto* theme = theme_manager_get_theme();
  if (theme != nullptr && theme->type == THEME_TYPE_DARK) {
    palette_ = &kDark;
  }

  shadow_ = ky_scene_buffer_create(parent, nullptr);
  if (shadow_ == nullptr) {
    return false;
  }
  ky_scene_node_set_input_bypassed(&shadow_->node, true);
  node_ = ky_scene_buffer_create(parent, nullptr);
  return node_ != nullptr && Reposition(layout) && RenderShadow() && Render();
}

/** Measure wrapped sections once so drawing and hit testing share their bounds.
 */
void ConsentDialog::LayoutContent() {
  constexpr int kParagraphGap = 10;
  constexpr int kTop = 16;
  constexpr int kBottom = 16;
  struct Copy {
    const char* text;
    int size;
    PangoWeight weight;
    Color color;
  };
  const std::array<Copy, 3> copy = {{
      {tr("Allow the AI agent to control your computer?"), 16,
       PANGO_WEIGHT_MEDIUM, palette_->title},
      {tr("Your AI agent is requesting permission to control your computer. "
          "Granting permission will let the AI agent control your mouse and "
          "keyboard. Only allow AI agents you trust to use this session. If "
          "you did not ask an AI agent to control your computer, deny this "
          "request."),
       14, PANGO_WEIGHT_NORMAL, palette_->message},
      {tr("Your permission applies only to this request."), 12,
       PANGO_WEIGHT_NORMAL, palette_->message},
  }};

  auto* context =
      pango_font_map_create_context(pango_cairo_font_map_get_default());
  TextLayout title(pango_layout_new(context));
  pango_layout_set_text(title.get(), copy.front().text, -1);
  right_to_left_ =
      pango_layout_get_direction(title.get(), 0) == PANGO_DIRECTION_RTL;
  pango_context_set_base_dir(
      context, right_to_left_ ? PANGO_DIRECTION_RTL : PANGO_DIRECTION_LTR);
  const auto align = right_to_left_ ? PANGO_ALIGN_RIGHT : PANGO_ALIGN_LEFT;
  int y = kTop;
  for (size_t i = 0; i < content_.size(); ++i) {
    auto& section = content_[i];
    const auto& entry = copy[i];
    section.layout.reset(pango_layout_new(context));
    ConfigureLayout(section.layout.get(), entry.text, width_ - 2 * kInset,
                    entry.size, entry.weight);
    pango_layout_set_auto_dir(section.layout.get(), false);
    pango_layout_set_alignment(section.layout.get(), align);

    pango_layout_set_wrap(section.layout.get(), PANGO_WRAP_WORD_CHAR);
    pango_layout_set_spacing(section.layout.get(), 3 * PANGO_SCALE);
    section.color = entry.color;
    section.y = y;
    int text_height = 0;
    pango_layout_get_pixel_size(section.layout.get(), nullptr, &text_height);
    y += text_height + kParagraphGap;
  }

  g_object_unref(context);
  height_ = y - kParagraphGap + kBottom + kFooterHeight;
}

bool ConsentDialog::Reposition(wlr_output_layout* layout) {
  auto* output = wlr_output_layout_get_center_output(layout);
  if (output == nullptr) {
    return false;
  }

  wlr_box box = {};
  wlr_output_layout_get_box(layout, output, &box);
  if (box.width < kMinWidth) {
    return false;
  }

  const int width = std::min(kWidth, box.width - box.width % 2);
  const bool resized = width != width_;
  if (resized) {
    width_ = width;
    LayoutContent();
  }
  if (box.height < height_) {
    return false;
  }
  if (resized && node_->buffer != nullptr && (!RenderShadow() || !Render())) {
    return false;
  }
  x_ = box.x + (box.width - width_) / 2;
  y_ = box.y + (box.height - height_) / 2;
  ky_scene_node_set_position(&shadow_->node, x_ - kShadowSpread,
                             y_ - kShadowSpread + kShadowOffset);
  ky_scene_node_set_position(&node_->node, x_, y_);
  return true;
}

AiInputConsentDialog::Area ConsentDialog::HitTest(double x, double y) const {
  const double local_x = x - x_;
  const double local_y = y - y_;
  if (local_x < 0 || local_x >= width_ || local_y < 0 || local_y >= height_) {
    return Area::kOutside;
  }
  const double dx = local_x - std::clamp(local_x, kRadius, width_ - kRadius);
  const double dy = local_y - std::clamp(local_y, kRadius, height_ - kRadius);
  if (dx * dx + dy * dy > kRadius * kRadius) {
    return Area::kOutside;
  }
  if (local_y <= height_ - kFooterHeight) {
    return Area::kPanel;
  }
  const bool in_left_half = local_x < width_ / 2.0;
  return in_left_half == right_to_left_ ? Area::kAllow : Area::kDeny;
}

void ConsentDialog::SetPointer(Area hovered, Area pressed) {
  if (hovered != Area::kDeny && hovered != Area::kAllow) {
    hovered = Area::kOutside;
  }
  if (pressed != hovered) {
    pressed = Area::kOutside;
  }
  if (hovered_ == hovered && pressed_ == pressed) {
    return;
  }
  hovered_ = hovered;
  pressed_ = pressed;
  Render();
}

void ConsentDialog::DrawAction(cairo_t* cr, Area area, const char* text,
                               int left) const {
  constexpr int kActionPadding = 12;
  const wlr_box action = {left, height_ - kFooterHeight + 1, width_ / 2,
                          kFooterHeight - 1};
  const bool highlighted = hovered_ == area;
  const bool recommended = area == Area::kAllow;
  if (highlighted) {
    HighlightAction(cr, action, pressed_ == area, !recommended);
  }
  const auto& color = recommended ? palette_->recommended : palette_->deny;
  DrawButtonText(cr, text, highlighted ? Rgb(255, 255, 255) : color,
                 recommended ? PANGO_WEIGHT_MEDIUM : PANGO_WEIGHT_NORMAL,
                 {action.x + kActionPadding, action.y,
                  action.width - 2 * kActionPadding, action.height});
}

void ConsentDialog::Draw(cairo_t* cr) const {
  // Keep the footer flush with the card and clip both actions to its corners.
  RoundPanel(cr, width_, height_);
  cairo_clip(cr);
  SetColor(cr, palette_->background);
  cairo_paint(cr);
  for (const auto& section : content_) {
    cairo_move_to(cr, kInset, section.y);
    SetColor(cr, section.color);
    pango_cairo_show_layout(cr, section.layout.get());
  }

  const int footer_y = height_ - kFooterHeight;
  const int allow_x = right_to_left_ ? 0 : width_ / 2;
  const int deny_x = width_ / 2 - allow_x;
  DrawAction(cr, Area::kDeny, tr("Deny"), deny_x);
  DrawAction(cr, Area::kAllow, tr("Allow this session"), allow_x);
  Fill(cr, {0, footer_y, width_, 1}, palette_->action_top_border);
  Fill(cr, {width_ / 2, footer_y + 1, 1, kFooterHeight - 1},
       palette_->action_divider);

  RoundPanel(cr, width_, height_);
  cairo_set_line_width(cr, 2);
  SetColor(cr, palette_->border);
  cairo_stroke(cr);
}

template <typename Draw>
bool RenderBuffer(ky_scene_buffer* node, int width, int height, Draw draw) {
  auto* buffer = painter_create_buffer(width, height, kScale);
  if (buffer == nullptr) {
    return false;
  }

  void* pixels = nullptr;
  uint32_t format = 0;
  size_t stride = 0;
  if (!wlr_buffer_begin_data_ptr_access(buffer,
                                        WLR_BUFFER_DATA_PTR_ACCESS_WRITE,
                                        &pixels, &format, &stride)) {
    wlr_buffer_drop(buffer);
    return false;
  }

  auto* image = cairo_image_surface_create_for_data(
      static_cast<unsigned char*>(pixels), CAIRO_FORMAT_ARGB32, buffer->width,
      buffer->height, static_cast<int>(stride));
  auto* cr = cairo_create(image);
  cairo_set_operator(cr, CAIRO_OPERATOR_CLEAR);
  cairo_paint(cr);
  cairo_set_operator(cr, CAIRO_OPERATOR_OVER);
  cairo_scale(cr, kScale, kScale);
  draw(cr);
  const bool ok = cairo_status(cr) == CAIRO_STATUS_SUCCESS;
  cairo_destroy(cr);
  cairo_surface_flush(image);
  cairo_surface_destroy(image);
  wlr_buffer_end_data_ptr_access(buffer);

  if (ok) {
    ky_scene_buffer_set_dest_size(node, width, height);
    ky_scene_buffer_set_buffer(node, buffer);
  }
  wlr_buffer_drop(buffer);
  return ok;
}

bool ConsentDialog::Render() const {
  return RenderBuffer(node_, width_, height_,
                      [this](cairo_t* cr) { Draw(cr); });
}

bool ConsentDialog::RenderShadow() const {
  return RenderBuffer(shadow_, width_ + 2 * kShadowSpread,
                      height_ + 2 * kShadowSpread, [this](cairo_t* cr) {
                        DrawShadow(cr, width_, height_,
                                   palette_->shadow_opacity);
                      });
}

}  // namespace

std::unique_ptr<AiInputConsentDialog> CreateAiInputConsentDialog(
    ky_scene_tree* parent, wlr_output_layout* layout) {
  std::unique_ptr<ConsentDialog> dialog(new (std::nothrow) ConsentDialog());
  if (dialog == nullptr || !dialog->Show(parent, layout)) {
    return nullptr;
  }
  return dialog;
}

}  // namespace gxde
}  // namespace shell
}  // namespace flakewm
