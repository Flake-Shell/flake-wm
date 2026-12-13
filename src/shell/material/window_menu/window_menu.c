// SPDX-FileCopyrightText: 2026 GXDE OS Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include "src/shell/material/window_menu/window_menu.h"

#include "src/shell/material/icons/icons.h"
#include "src/shell/material/theme/theme.h"
#include "widget/menu.h"

void material_style_window_menu(struct menu *menu, struct wl_event_loop *event_loop)
{
    const struct material_palette *palette = material_theme_palette();
    struct menu_style style = {
        .font = "Roboto Medium, Noto Sans, Sans",
        .ripple_loop = event_loop,
        .font_size = 11,
        .min_width = 112,
        .item_height = 48,
        .item_padding = 12,
        .vertical_padding = 8,
        .checkmark_size = 24,
        .checkmark_svg = material_symbol_svg(MATERIAL_SYMBOL_CHECK),
        .corner_radius = 4,
        .shadow_radius = 12,
        .shadow_offset_y = 3,
    };
    material_color_rgba(palette->surface_container, style.background);
    material_color_rgba(palette->on_surface, style.foreground);
    material_color_rgba(palette->on_surface, style.disabled);
    style.disabled[3] = 0.38f;
    material_color_rgba(palette->on_surface, style.hover);
    style.hover[3] = 0.08f;
    material_color_rgba(palette->outline_variant, style.divider);
    material_color_rgba(palette->shadow, style.shadow);
    for (int i = 0; i < 3; i++) {
        style.shadow[i] *= 0.18f;
    }
    style.shadow[3] = 0.18f;
    menu_set_style(menu, &style);
}
