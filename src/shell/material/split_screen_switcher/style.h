// SPDX-FileCopyrightText: 2026 GXDE OS Team
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef SRC_SHELL_MATERIAL_SPLIT_SCREEN_SWITCHER_STYLE_H_
#define SRC_SHELL_MATERIAL_SPLIT_SCREEN_SWITCHER_STYLE_H_

#include <stdbool.h>

struct ky_scene_decoration;
struct ky_scene_rect;

enum material_split_tile_state {
    MATERIAL_SPLIT_TILE_IDLE,
    MATERIAL_SPLIT_TILE_HOVERED,
    MATERIAL_SPLIT_TILE_PRESSED,
};

/// Styles the popup or an individual layout card from the current palette.
void material_split_surface(struct ky_scene_decoration *decoration, struct ky_scene_rect *rect,
                            bool popup);

/// Tints a diagram segment to reflect its interaction state.
void material_split_tile(struct ky_scene_rect *rect, enum material_split_tile_state state);

#endif  // SRC_SHELL_MATERIAL_SPLIT_SCREEN_SWITCHER_STYLE_H_
