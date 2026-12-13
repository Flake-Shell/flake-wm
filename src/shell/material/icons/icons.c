// SPDX-FileCopyrightText: 2026 GXDE OS Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include "src/shell/material/icons/icons.h"

#include <stddef.h>

#include "material_symbol_always_on_top_svg.h"
#include "material_symbol_always_on_visible_workspace_svg.h"
#include "material_symbol_check_svg.h"
#include "material_symbol_close_svg.h"
#include "material_symbol_maximize_svg.h"
#include "material_symbol_minimize_svg.h"
#include "material_symbol_move_svg.h"
#include "material_symbol_move_workspace_left_svg.h"
#include "material_symbol_move_workspace_right_svg.h"
#include "material_symbol_normalize_window_svg.h"
#include "material_symbol_resize_svg.h"

const char *material_symbol_svg(enum material_symbol symbol)
{
    static const char *const symbols[] = {
        [MATERIAL_SYMBOL_CLOSE] = material_symbol_close_svg,
        [MATERIAL_SYMBOL_MINIMIZE] = material_symbol_minimize_svg,
        [MATERIAL_SYMBOL_MAXIMIZE] = material_symbol_maximize_svg,
        [MATERIAL_SYMBOL_RESTORE] = material_symbol_normalize_window_svg,
        [MATERIAL_SYMBOL_CHECK] = material_symbol_check_svg,
        [MATERIAL_SYMBOL_MOVE] = material_symbol_move_svg,
        [MATERIAL_SYMBOL_RESIZE] = material_symbol_resize_svg,
        [MATERIAL_SYMBOL_ALWAYS_ON_TOP] = material_symbol_always_on_top_svg,
        [MATERIAL_SYMBOL_ALWAYS_ON_VISIBLE_WORKSPACE] =
            material_symbol_always_on_visible_workspace_svg,
        // Map physical workspace directions to the direction drawn by each SVG.
        [MATERIAL_SYMBOL_MOVE_WORKSPACE_LEFT] = material_symbol_move_workspace_right_svg,
        [MATERIAL_SYMBOL_MOVE_WORKSPACE_RIGHT] = material_symbol_move_workspace_left_svg,
    };
    if ((unsigned int)symbol >= sizeof(symbols) / sizeof(symbols[0])) {
        return NULL;
    }
    return symbols[symbol];
}
