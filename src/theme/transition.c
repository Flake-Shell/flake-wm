// SPDX-FileCopyrightText: 2026 GXDE OS Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include "src/theme/transition.h"

#include <math.h>
#include <stddef.h>
#include <string.h>

static const size_t color_offsets[THEME_VISUAL_ROLE_COUNT] = {
    [THEME_VISUAL_ACTIVE_BACKGROUND] = offsetof(struct theme, active_bg_color),
    [THEME_VISUAL_INACTIVE_BACKGROUND] = offsetof(struct theme, inactive_bg_color),
    [THEME_VISUAL_ACTIVE_TEXT] = offsetof(struct theme, active_text_color),
    [THEME_VISUAL_INACTIVE_TEXT] = offsetof(struct theme, inactive_text_color),
    [THEME_VISUAL_ACTIVE_BORDER] = offsetof(struct theme, active_border_color),
    [THEME_VISUAL_INACTIVE_BORDER] = offsetof(struct theme, inactive_border_color),
    [THEME_VISUAL_ACTIVE_SHADOW] = offsetof(struct theme, active_shadow_color),
    [THEME_VISUAL_INACTIVE_SHADOW] = offsetof(struct theme, inactive_shadow_color),
    [THEME_VISUAL_ACCENT] = offsetof(struct theme, accent_color),
    [THEME_VISUAL_MODAL_MASK] = offsetof(struct theme, modal_mask_color),
};

static float mix(float from, float to, float progress)
{
    return from + (to - from) * progress;
}

static float linear(float srgb)
{
    return srgb <= 0.04045f ? srgb / 12.92f : powf((srgb + 0.055f) / 1.055f, 2.4f);
}

static float luminance(const float color[static 4])
{
    return 0.2126f * linear(color[0]) + 0.7152f * linear(color[1]) + 0.0722f * linear(color[2]);
}

static float contrast(float first, float second)
{
    return (fmaxf(first, second) + 0.05f) / (fminf(first, second) + 0.05f);
}

/** Keeps the interpolated tint as far as the background luminance permits. */
static void keep_readable(float text[static 4], const float background[static 4], float minimum)
{
    const float surface = luminance(background);
    if (contrast(luminance(text), surface) >= minimum) {
        return;
    }

    const float extreme = contrast(0.0f, surface) >= contrast(1.0f, surface) ? 0.0f : 1.0f;
    float low = 0.0f, high = 1.0f;
    for (int i = 0; i < 8; i++) {
        const float amount = (low + high) / 2.0f;
        float candidate[4] = { mix(text[0], extreme, amount), mix(text[1], extreme, amount),
                               mix(text[2], extreme, amount), text[3] };
        if (contrast(luminance(candidate), surface) >= minimum) {
            high = amount;
        } else {
            low = amount;
        }
    }
    for (size_t channel = 0; channel < 3; channel++) {
        text[channel] = mix(text[channel], extreme, high);
    }
}

void theme_visual_capture(struct theme_visual *visual, const struct theme *theme)
{
    for (size_t role = 0; role < THEME_VISUAL_ROLE_COUNT; role++) {
        memcpy(visual->colors[role], (const char *)theme + color_offsets[role],
               sizeof(visual->colors[role]));
    }
    visual->dark = theme->dark_amount;
    visual->shadow_radius = theme->shadow_border;
}

void theme_visual_apply(struct theme *theme, const struct theme_visual *from,
                        const struct theme_visual *to, float progress)
{
    struct theme_visual frame;
    if (progress <= 0.0f) {
        frame = *from;
    } else if (progress >= 1.0f) {
        frame = *to;
    } else {
        for (size_t role = 0; role < THEME_VISUAL_ROLE_COUNT; role++) {
            for (size_t channel = 0; channel < 4; channel++) {
                frame.colors[role][channel] =
                    mix(from->colors[role][channel], to->colors[role][channel], progress);
            }
        }
        keep_readable(frame.colors[THEME_VISUAL_ACTIVE_TEXT],
                      frame.colors[THEME_VISUAL_ACTIVE_BACKGROUND], 4.5f);
        keep_readable(frame.colors[THEME_VISUAL_INACTIVE_TEXT],
                      frame.colors[THEME_VISUAL_INACTIVE_BACKGROUND], 2.8f);
        frame.dark = mix(from->dark, to->dark, progress);
        frame.shadow_radius = lroundf(mix(from->shadow_radius, to->shadow_radius, progress));
    }

    for (size_t role = 0; role < THEME_VISUAL_ROLE_COUNT; role++) {
        memcpy((char *)theme + color_offsets[role], frame.colors[role], sizeof(frame.colors[role]));
    }
    theme->dark_amount = frame.dark;
    theme->shadow_border = frame.shadow_radius;
}
