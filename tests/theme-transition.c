// SPDX-FileCopyrightText: 2026 GXDE OS Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "src/theme/transition.h"

static bool near(float first, float second)
{
    return fabsf(first - second) < 0.0001f;
}

int main(void)
{
    const struct theme light = {
        .active_bg_color = { 1.0f, 1.0f, 1.0f, 1.0f },
        .inactive_bg_color = { 1.0f, 1.0f, 1.0f, 1.0f },
        .active_text_color = { 0.19f, 0.19f, 0.19f, 1.0f },
        .inactive_text_color = { 0.59f, 0.59f, 0.59f, 1.0f },
        .accent_color = { 0.0f, 0.5f, 1.0f, 1.0f },
        .shadow_border = 40,
    };
    const struct theme dark = {
        .active_bg_color = { 0.15f, 0.15f, 0.15f, 1.0f },
        .inactive_bg_color = { 0.15f, 0.15f, 0.15f, 1.0f },
        .active_text_color = { 0.92f, 0.92f, 0.92f, 1.0f },
        .inactive_text_color = { 0.66f, 0.66f, 0.66f, 1.0f },
        .accent_color = { 1.0f, 0.0f, 0.0f, 1.0f },
        .shadow_border = 80,
        .dark_amount = 1.0f,
    };
    struct theme_visual from, to, interruption;
    theme_visual_capture(&from, &light);
    theme_visual_capture(&to, &dark);

    struct theme frame = { .font_size = 9 };
    theme_visual_apply(&frame, &from, &to, 0.5f);
    if (!near(frame.active_bg_color[0], 0.575f) || !near(frame.dark_amount, 0.5f) ||
        !near(frame.accent_color[0], 0.5f) || frame.shadow_border != 60 ||
        frame.active_text_color[0] >= 0.3f || frame.font_size != 9) {
        fputs("Invalid intermediate appearance\n", stderr);
        return 1;
    }

    theme_visual_capture(&interruption, &frame);
    theme_visual_apply(&frame, &interruption, &from, 0.0f);
    if (!near(frame.active_bg_color[0], 0.575f) || !near(frame.dark_amount, 0.5f) ||
        frame.shadow_border != 60) {
        fputs("Interrupted transition jumped away from the visible frame\n", stderr);
        return 1;
    }
    theme_visual_apply(&frame, &interruption, &from, 1.0f);
    if (memcmp(frame.active_bg_color, light.active_bg_color, sizeof(light.active_bg_color)) ||
        memcmp(frame.active_text_color, light.active_text_color, sizeof(light.active_text_color)) ||
        frame.dark_amount != 0.0f || frame.shadow_border != light.shadow_border) {
        fputs("Transition did not reach the exact target\n", stderr);
        return 1;
    }

    return 0;
}
