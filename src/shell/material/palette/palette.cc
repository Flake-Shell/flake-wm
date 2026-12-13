// SPDX-FileCopyrightText: 2026 GXDE OS Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include "src/shell/material/palette/palette.h"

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
