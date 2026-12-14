// SPDX-FileCopyrightText: 2026 GXDE OS Team
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef SRC_SHELL_MATERIAL_THEME_THEME_H_
#define SRC_SHELL_MATERIAL_THEME_THEME_H_

#include "src/shell/material/palette/palette.h"

#ifdef __cplusplus
extern "C" {
#endif

struct server;
struct wl_listener;

/// Initializes theme preferences and calls redraw when the palette changes.
void material_theme_init(struct server *server, void (*redraw)(void));

/// Returns the palette for the current animation frame.
const struct material_palette *material_theme_palette(void);

/// Registers a listener to repaint when the displayed palette changes.
bool material_theme_add_update_listener(struct wl_listener *listener);

/// Converts ARGB to straight-alpha RGBA for the compositor.
void material_color_rgba(uint32_t argb, float rgba[4]);

#ifdef __cplusplus
}
#endif

#endif  // SRC_SHELL_MATERIAL_THEME_THEME_H_
