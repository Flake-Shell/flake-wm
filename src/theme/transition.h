// SPDX-FileCopyrightText: 2026 GXDE OS Team
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef SRC_THEME_TRANSITION_H_
#define SRC_THEME_TRANSITION_H_

#include "theme.h"

enum theme_visual_role {
    THEME_VISUAL_ACTIVE_BACKGROUND,
    THEME_VISUAL_INACTIVE_BACKGROUND,
    THEME_VISUAL_ACTIVE_TEXT,
    THEME_VISUAL_INACTIVE_TEXT,
    THEME_VISUAL_ACTIVE_BORDER,
    THEME_VISUAL_INACTIVE_BORDER,
    THEME_VISUAL_ACTIVE_SHADOW,
    THEME_VISUAL_INACTIVE_SHADOW,
    THEME_VISUAL_ACCENT,
    THEME_VISUAL_MODAL_MASK,
    THEME_VISUAL_ROLE_COUNT,
};

/** The drawable values of one frame, with no references to theme resources. */
struct theme_visual {
    float colors[THEME_VISUAL_ROLE_COUNT][4];
    float dark;
    int shadow_radius;
};

void theme_visual_capture(struct theme_visual *visual, const struct theme *theme);

/** Applies a color frame and keeps title text readable on its changing surface. */
void theme_visual_apply(struct theme *theme, const struct theme_visual *from,
                        const struct theme_visual *to, float progress);

#endif  // SRC_THEME_TRANSITION_H_
