// SPDX-FileCopyrightText: 2026 GXDE OS Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "src/shell/material/palette/palette.h"

namespace {

double LinearChannel(uint32_t argb, unsigned int shift) {
  const double srgb = ((argb >> shift) & 0xffu) / 255.0;
  return srgb <= 0.04045 ? srgb / 12.92
                        : std::pow((srgb + 0.055) / 1.055, 2.4);
}

double Luminance(uint32_t argb) {
  return 0.2126 * LinearChannel(argb, 16) + 0.7152 * LinearChannel(argb, 8) +
         0.0722 * LinearChannel(argb, 0);
}

double Contrast(uint32_t foreground, uint32_t background) {
  const double a = Luminance(foreground);
  const double b = Luminance(background);
  return (std::max(a, b) + 0.05) / (std::min(a, b) + 0.05);
}

}  // namespace

int main() {
  constexpr const char* kVariants[] = {
      "content", "expressive", "fidelity", "fruit-salad", "monochrome",
      "neutral", "rainbow", "tonal-spot", "vibrant",
  };
  for (const char* variant : kVariants) {
    material_palette light{};
    material_palette dark{};
    if (!material_palette_generate(0x6750a4, variant, false, &light) ||
        !material_palette_generate(0x6750a4, variant, true, &dark) ||
        Luminance(light.surface_container) <=
            Luminance(dark.surface_container)) {
      std::fprintf(stderr, "Invalid light or dark palette for %s\n", variant);
      return 1;
    }
    const material_palette* schemes[] = {&light, &dark};
    for (const material_palette* palette : schemes) {
      if (Contrast(palette->on_surface, palette->surface_container) < 4.5 ||
          Contrast(palette->on_surface_variant,
                   palette->surface_container_low) < 4.5 ||
          Contrast(palette->on_secondary_container,
                   palette->secondary_container) < 4.5 ||
          Contrast(palette->on_surface, palette->surface_container_highest) <
              4.5 ||
          Contrast(palette->secondary, palette->surface_container) < 3.0) {
        std::fprintf(stderr, "Insufficient Material Shell contrast for %s\n",
                     variant);
        return 1;
      }
    }
  }
  material_palette first{};
  material_palette second{};
  material_palette expressive{};
  if (!material_palette_generate(0x6750a4, "tonal-spot", false, &first) ||
      !material_palette_generate(0x008577, "tonal-spot", false, &second) ||
      !material_palette_generate(0x6750a4, "expressive", false, &expressive) ||
      first.secondary_container == second.secondary_container ||
      first.secondary_container == expressive.secondary_container ||
      material_palette_generate(0x1000000, "tonal-spot", false, &first) ||
      material_palette_generate(0x6750a4, "unknown", false, &first)) {
    std::fputs("Invalid seed or variant behavior\n", stderr);
    return 1;
  }
  material_palette animated{};
  material_palette_interpolate(&first, &second, 0.0, &animated);
  if (std::memcmp(&animated, &first, sizeof(animated)) != 0) {
    std::fputs("Palette transition did not start at its source\n", stderr);
    return 1;
  }
  material_palette_interpolate(&first, &second, 0.5, &animated);
  if (animated.primary == first.primary || animated.primary == second.primary ||
      animated.surface_container == first.surface_container ||
      animated.surface_container == second.surface_container) {
    std::fputs("A seed change did not blend the accent and surface\n", stderr);
    return 1;
  }
  material_palette_interpolate(&first, &second, 1.0, &animated);
  if (std::memcmp(&animated, &second, sizeof(animated)) != 0) {
    std::fputs("Palette transition did not reach its destination\n", stderr);
    return 1;
  }

  material_palette dark{};
  if (!material_palette_generate(0x6750a4, "tonal-spot", true, &dark)) {
    return 1;
  }
  for (int frame = 1; frame < 100; ++frame) {
    material_palette_interpolate(&first, &dark, frame / 100.0, &animated);
    if (Contrast(animated.on_surface, animated.surface_container) < 4.5 ||
        Contrast(animated.on_surface_variant, animated.surface_container_low) <
            4.5 ||
        Contrast(animated.on_secondary_container,
                 animated.secondary_container) < 4.5 ||
        Contrast(animated.inverse_on_surface, animated.inverse_surface) < 4.5) {
      std::fputs("Foreground lost contrast during a mode change\n", stderr);
      return 1;
    }
  }
  return 0;
}
