// SPDX-FileCopyrightText: 2026 GXDE OS Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include "src/shell/material/palette/palette.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <optional>
#include <string_view>

#include "cpp/cam/hct.h"
#include "cpp/dynamiccolor/dynamic_scheme.h"
#include "cpp/scheme/scheme_content.h"
#include "cpp/scheme/scheme_expressive.h"
#include "cpp/scheme/scheme_fidelity.h"
#include "cpp/scheme/scheme_fruit_salad.h"
#include "cpp/scheme/scheme_monochrome.h"
#include "cpp/scheme/scheme_neutral.h"
#include "cpp/scheme/scheme_rainbow.h"
#include "cpp/scheme/scheme_tonal_spot.h"
#include "cpp/scheme/scheme_vibrant.h"
#include "cpp/utils/utils.h"

// NOLINTNEXTLINE(modernize-concat-nested-namespaces)
namespace flakewm {
namespace shell {
namespace {

using material_color_utilities::DynamicScheme;
using material_color_utilities::Hct;

using SchemeFactory = DynamicScheme (*)(Hct, bool);

template <typename Scheme>
DynamicScheme CreateScheme(Hct seed, bool dark) {
  return Scheme(seed, dark, 0.0);
}

struct Variant {
  std::string_view name;
  SchemeFactory create;
};

constexpr Variant kVariants[] = {
    {"content", CreateScheme<material_color_utilities::SchemeContent>},
    {"expressive", CreateScheme<material_color_utilities::SchemeExpressive>},
    {"fidelity", CreateScheme<material_color_utilities::SchemeFidelity>},
    {"fruit-salad", CreateScheme<material_color_utilities::SchemeFruitSalad>},
    {"monochrome", CreateScheme<material_color_utilities::SchemeMonochrome>},
    {"neutral", CreateScheme<material_color_utilities::SchemeNeutral>},
    {"rainbow", CreateScheme<material_color_utilities::SchemeRainbow>},
    {"tonal-spot", CreateScheme<material_color_utilities::SchemeTonalSpot>},
    {"vibrant", CreateScheme<material_color_utilities::SchemeVibrant>},
};

std::optional<DynamicScheme> FindScheme(uint32_t primary,
                                        std::string_view name, bool dark) {
  for (const Variant& variant : kVariants) {
    if (name == variant.name) {
      return variant.create(Hct(0xff000000u | primary), dark);
    }
  }
  return std::nullopt;
}

uint32_t MixColor(uint32_t from, uint32_t to, double progress) {
  using material_color_utilities::ArgbFromRgb;
  using material_color_utilities::BlueFromInt;
  using material_color_utilities::GreenFromInt;
  using material_color_utilities::RedFromInt;
  const auto mix_channel = [progress](int start, int end) {
    return static_cast<int>(std::lround(std::lerp(start, end, progress)));
  };
  return ArgbFromRgb(mix_channel(RedFromInt(from), RedFromInt(to)),
                     mix_channel(GreenFromInt(from), GreenFromInt(to)),
                     mix_channel(BlueFromInt(from), BlueFromInt(to)));
}

double Luminance(uint32_t color) {
  using material_color_utilities::BlueFromInt;
  using material_color_utilities::GreenFromInt;
  using material_color_utilities::Linearized;
  using material_color_utilities::RedFromInt;
  return (0.2126 * Linearized(RedFromInt(color)) +
          0.7152 * Linearized(GreenFromInt(color)) +
          0.0722 * Linearized(BlueFromInt(color))) /
         100.0;
}

double Contrast(double first, double second) {
  return (std::max(first, second) + 0.05) / (std::min(first, second) + 0.05);
}

/// Pulls a blended foreground toward the nearest usable extreme when its
/// background passes through the same luminance during a light/dark change.
uint32_t KeepReadable(uint32_t foreground, uint32_t background) {
  constexpr double kMinContrast = 4.5;
  constexpr uint32_t kBlack = 0xff000000u;
  constexpr uint32_t kWhite = 0xffffffffu;
  const double background_luminance = Luminance(background);
  if (Contrast(Luminance(foreground), background_luminance) >= kMinContrast) {
    return foreground;
  }

  uint32_t readable =
      Contrast(0.0, background_luminance) >= Contrast(1.0, background_luminance)
          ? kBlack
          : kWhite;
  const uint32_t extreme = readable;
  double low = 0.0;
  double high = 1.0;
  for (int i = 0; i < 8; ++i) {
    const double mix = (low + high) / 2.0;
    const uint32_t candidate = MixColor(foreground, extreme, mix);
    if (Contrast(Luminance(candidate), background_luminance) >= kMinContrast) {
      high = mix;
      readable = candidate;
    } else {
      low = mix;
    }
  }
  return readable;
}

}  // namespace
}  // namespace shell
}  // namespace flakewm

bool material_palette_generate(uint32_t primary, const char* variant, bool dark,
                               struct material_palette* palette) {
  if (primary > 0xffffffu || variant == nullptr || palette == nullptr) {
    return false;
  }
  const auto scheme = flakewm::shell::FindScheme(primary, variant, dark);
  if (!scheme) {
    return false;
  }
  *palette = {
      .primary = scheme->GetPrimary(),
      .primary_container = scheme->GetPrimaryContainer(),
      .secondary = scheme->GetSecondary(),
      .surface_container_low = scheme->GetSurfaceContainerLow(),
      .surface_container = scheme->GetSurfaceContainer(),
      .surface_container_highest = scheme->GetSurfaceContainerHighest(),
      .on_surface = scheme->GetOnSurface(),
      .on_surface_variant = scheme->GetOnSurfaceVariant(),
      .outline_variant = scheme->GetOutlineVariant(),
      .secondary_container = scheme->GetSecondaryContainer(),
      .on_secondary_container = scheme->GetOnSecondaryContainer(),
      .inverse_surface = scheme->GetInverseSurface(),
      .inverse_on_surface = scheme->GetInverseOnSurface(),
      .shadow = scheme->GetShadow(),
  };
  return true;
}

void material_palette_interpolate(const material_palette* from,
                                  const material_palette* to, double progress,
                                  material_palette* palette) {
  if (progress <= 0.0) {
    *palette = *from;
    return;
  }
  if (progress >= 1.0) {
    *palette = *to;
    return;
  }

  using flakewm::shell::KeepReadable;
  using flakewm::shell::MixColor;
  const auto blend = [&](uint32_t material_palette::* role) {
    return MixColor(from->*role, to->*role, progress);
  };
  const uint32_t surface = blend(&material_palette::surface_container);
  const uint32_t surface_low = blend(&material_palette::surface_container_low);
  const uint32_t secondary = blend(&material_palette::secondary_container);
  const uint32_t inverse = blend(&material_palette::inverse_surface);
  *palette = {
      .primary = blend(&material_palette::primary),
      .primary_container = blend(&material_palette::primary_container),
      .secondary = blend(&material_palette::secondary),
      .surface_container_low = surface_low,
      .surface_container = surface,
      .surface_container_highest =
          blend(&material_palette::surface_container_highest),
      .on_surface = KeepReadable(blend(&material_palette::on_surface), surface),
      .on_surface_variant = KeepReadable(
          blend(&material_palette::on_surface_variant), surface_low),
      .outline_variant = blend(&material_palette::outline_variant),
      .secondary_container = secondary,
      .on_secondary_container = KeepReadable(
          blend(&material_palette::on_secondary_container), secondary),
      .inverse_surface = inverse,
      .inverse_on_surface =
          KeepReadable(blend(&material_palette::inverse_on_surface), inverse),
      .shadow = blend(&material_palette::shadow),
  };
}
