// SPDX-FileCopyrightText: 2026 GXDE OS Team
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef SRC_SHELL_MATERIAL_ICONS_ICONS_H_
#define SRC_SHELL_MATERIAL_ICONS_ICONS_H_

#ifdef __cplusplus
extern "C" {
#endif

enum material_symbol {
    MATERIAL_SYMBOL_CLOSE,
    MATERIAL_SYMBOL_MINIMIZE,
    MATERIAL_SYMBOL_MAXIMIZE,
    MATERIAL_SYMBOL_RESTORE,
    MATERIAL_SYMBOL_CHECK,
    MATERIAL_SYMBOL_MOVE,
    MATERIAL_SYMBOL_RESIZE,
    MATERIAL_SYMBOL_ALWAYS_ON_TOP,
    MATERIAL_SYMBOL_ALWAYS_ON_VISIBLE_WORKSPACE,
    MATERIAL_SYMBOL_MOVE_WORKSPACE_LEFT,
    MATERIAL_SYMBOL_MOVE_WORKSPACE_RIGHT,
};

/// Returns the embedded SVG. The painter uses its alpha channel as a tint mask.
const char *material_symbol_svg(enum material_symbol symbol);

#ifdef __cplusplus
}
#endif

#endif  // SRC_SHELL_MATERIAL_ICONS_ICONS_H_
