// SPDX-FileCopyrightText: 2026 GXDE OS Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include <stdint.h>
#include <stdio.h>

#include "src/painter/painter_p.h"

void kywc_log(enum kywc_log_level level, const char *format, ...)
{
    va_list args;
    va_start(args, format);
    vfprintf(stderr, format, args);
    va_end(args);
}

int main(void)
{
    static const char svg[] =
        "<svg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 8 8'>"
        "<path fill='#0890c0' d='M1 1h2v6H1z'/>"
        "<path fill='#769fe0' opacity='0.5' d='M5 1h2v6H5z'/></svg>";
    uint32_t pixels[16 * 16];
    struct painter_buffer buffer = {
        .base = { .width = 16, .height = 16 },
        .stride = 16 * sizeof(uint32_t),
        .scale = 1,
        .data = pixels,
        .own_data = true,
    };
    const float red[] = { 1, 0, 0, 1 };
    const float blue[] = { 0, 0, 1, 0.5f };
    struct draw_info info = {
        .width = 16, .height = 16, .scale = 1,
        .symbol_svg = svg, .symbol_size = 8, .symbol_inset = -1,
        .symbol_rgba = red,
    };
    if (!render_buffer(&buffer, &info) || pixels[0] ||
        pixels[8 * 16 + 6] != 0xffff0000 || pixels[8 * 16 + 10] != 0x80800000) {
        fputs("Red tint did not preserve the SVG alpha mask\n", stderr);
        return 1;
    }

    info.symbol_rgba = blue;
    if (!render_buffer(&buffer, &info) || pixels[0] ||
        pixels[8 * 16 + 6] != 0x80000080 || pixels[8 * 16 + 10] != 0x40000040) {
        fputs("Blue tint did not preserve premultiplied opacity\n", stderr);
        return 1;
    }
    return 0;
}
