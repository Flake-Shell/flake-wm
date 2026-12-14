// SPDX-FileCopyrightText: 2026 GXDE OS Team
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef SRC_SHELL_MATERIAL_PALETTE_PALETTE_H_
#define SRC_SHELL_MATERIAL_PALETTE_PALETTE_H_

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/// Material 3 color roles as opaque ARGB colors.
struct material_palette {
    uint32_t primary;
    uint32_t primary_container;
    uint32_t secondary;
    uint32_t surface_container_low;
    uint32_t surface_container;
    uint32_t surface_container_highest;
    uint32_t on_surface;
    uint32_t on_surface_variant;
    uint32_t outline_variant;
    uint32_t secondary_container;
    uint32_t on_secondary_container;
    uint32_t inverse_surface;
    uint32_t inverse_on_surface;
    uint32_t shadow;
};

/// Builds a palette from a 24-bit seed color and a named Material variant.
/// Returns false for an invalid seed or variant.
bool material_palette_generate(uint32_t primary, const char *variant, bool dark,
                               struct material_palette *palette);

/// Interpolates opaque colors at a progress between zero and one.
void material_palette_interpolate(const struct material_palette *from,
                                  const struct material_palette *to, double progress,
                                  struct material_palette *palette);

#ifdef __cplusplus
}
#endif

#endif  // SRC_SHELL_MATERIAL_PALETTE_PALETTE_H_
