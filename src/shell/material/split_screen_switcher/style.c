// SPDX-FileCopyrightText: 2026 GXDE OS Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include "src/shell/material/split_screen_switcher/style.h"

#include "scene/decoration.h"
#include "scene/scene.h"
#include "src/shell/material/theme/theme.h"

void material_split_surface(struct ky_scene_decoration *decoration, struct ky_scene_rect *rect,
                            bool popup)
{
    const struct material_palette *palette = material_theme_palette();
    float surface[4], border[4] = { 0 }, shadow[4] = { 0 };
    int radius = popup ? 12 : 8;
    material_color_rgba(popup ? palette->surface_container : palette->surface_container_low, surface);
    if (popup) {
        material_color_rgba(palette->shadow, shadow);
        for (int i = 0; i < 3; i++) {
            shadow[i] *= 0.24f;
        }
        shadow[3] = 0.24f;
    } else {
        material_color_rgba(palette->outline_variant, border);
    }
    ky_scene_decoration_set_surface_blurred(decoration, false);
    ky_scene_decoration_set_margin(decoration, 0, popup ? 0 : 1, popup ? 16 : 0, 0, 3);
    ky_scene_decoration_set_margin_color(decoration, (float[4]){ 0 }, border, shadow);
    ky_scene_decoration_set_round_corner_radius(decoration, (int[4]){ radius, radius, radius, radius });
    ky_scene_node_set_radius(&rect->node, (int[4]){ radius, radius, radius, radius });
    ky_scene_node_set_position(&rect->node, popup ? 0 : 1, popup ? 0 : 1);
    ky_scene_rect_set_color(rect, surface);
}

void material_split_tile(struct ky_scene_rect *rect, enum material_split_tile_state state)
{
    const struct material_palette *palette = material_theme_palette();
    uint32_t argb = palette->outline_variant;
    if (state == MATERIAL_SPLIT_TILE_HOVERED) {
        argb = palette->primary_container;
    } else if (state == MATERIAL_SPLIT_TILE_PRESSED) {
        argb = palette->primary;
    }
    float color[4];
    material_color_rgba(argb, color);
    ky_scene_rect_set_color(rect, color);
}
