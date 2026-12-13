// SPDX-FileCopyrightText: 2026 GXDE OS Team
// SPDX-License-Identifier: GPL-3.0-or-later

#define _POSIX_C_SOURCE 200809L

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

#include <jpeglib.h>

#include "src/painter/painter_p.h"

enum { JPEG_WIDTH = 11, JPEG_HEIGHT = 7 };

void kywc_log(enum kywc_log_level level, const char *format, ...)
{
    va_list args;
    va_start(args, format);
    vfprintf(stderr, format, args);
    va_end(args);
}

static void write_image(FILE *file, J_COLOR_SPACE color_space, bool adobe,
                        JDIMENSION width, JDIMENSION height)
{
    struct jpeg_error_mgr errors;
    struct jpeg_compress_struct image = { .err = jpeg_std_error(&errors) };
    jpeg_create_compress(&image);
    jpeg_stdio_dest(&image, file);
    image.image_width = width;
    image.image_height = height;
    bool cmyk = color_space == JCS_CMYK;
    image.input_components = cmyk ? 4 : 3;
    image.in_color_space = color_space;
    jpeg_set_defaults(&image);
    image.write_Adobe_marker = adobe;
    jpeg_set_quality(&image, 100, TRUE);
    jpeg_start_compress(&image, TRUE);

    JSAMPLE *row = malloc((size_t)width * image.input_components);
    if (!row) {
        exit(1);
    }
    const JSAMPLE rgb[] = { 32, 96, 176 };
    for (JDIMENSION x = 0; x < width; ++x) {
        JSAMPLE *pixel = &row[x * image.input_components];
        for (int channel = 0; channel < 3; ++channel) {
            pixel[channel] = cmyk && !adobe ? 255 - rgb[channel] : rgb[channel];
        }
        if (cmyk) {
            pixel[3] = adobe ? 255 : 0;
        }
    }
    while (image.next_scanline < image.image_height) {
        JSAMPROW line = row;
        jpeg_write_scanlines(&image, &line, 1);
    }
    jpeg_finish_compress(&image);
    free(row);
    jpeg_destroy_compress(&image);
}

static bool verify_image(J_COLOR_SPACE color_space, bool adobe)
{
    char path[] = "/tmp/flakewm-painter-jpeg.XXXXXX";
    int fd = mkstemp(path);
    if (fd < 0) {
        return false;
    }
    FILE *file = fdopen(fd, "wb");
    if (!file) {
        close(fd);
        unlink(path);
        return false;
    }
    write_image(file, color_space, adobe, JPEG_WIDTH, JPEG_HEIGHT);
    if (fclose(file) != 0) {
        unlink(path);
        return false;
    }

    int width = 0, height = 0;
    uint8_t *pixels = image_read_from_file(path, &width, &height);
    unlink(path);
    bool valid = pixels && width == JPEG_WIDTH && height == JPEG_HEIGHT;
    if (valid) {
        for (int i = 0; i < JPEG_WIDTH * JPEG_HEIGHT; ++i) {
            const uint8_t *pixel = &pixels[i * 4];
            if (abs(pixel[0] - 176) > 2 || abs(pixel[1] - 96) > 2 ||
                abs(pixel[2] - 32) > 2 || pixel[3] != 255) {
                valid = false;
                break;
            }
        }
    }
    free(pixels);
    if (!valid) {
        fputs("JPEG must decode to opaque BGRA across the entire image\n", stderr);
    }
    return valid;
}

enum rejection_case {
    INCOMPLETE_HEADER,
    DECODE_LIMIT,
    FILE_LIMIT,
};

static bool verify_rejection(enum rejection_case kind)
{
    char path[] = "/tmp/flakewm-painter-jpeg.XXXXXX";
    int fd = mkstemp(path);
    if (fd < 0) {
        return false;
    }
    FILE *file = fdopen(fd, "wb");
    if (!file) {
        close(fd);
        unlink(path);
        return false;
    }

    if (kind == DECODE_LIMIT) {
        write_image(file, JCS_RGB, false, 8192, 4097);
    } else {
        write_image(file, JCS_RGB, false, JPEG_WIDTH, JPEG_HEIGHT);
    }
    bool ready = fflush(file) == 0;
    if (ready && kind == INCOMPLETE_HEADER) {
        ready = ftruncate(fd, 16) == 0;
    } else if (ready && kind == FILE_LIMIT) {
        ready = ftruncate(fd, 64 * 1024 * 1024 + 1) == 0;
    }
    if (fclose(file) != 0) {
        ready = false;
    }

    int width = 0, height = 0;
    uint8_t *pixels = ready ? image_read_from_file(path, &width, &height) : NULL;
    bool rejected = ready && pixels == NULL;
    free(pixels);
    unlink(path);
    if (!rejected) {
        fprintf(stderr, "JPEG rejection case %d did not fail safely\n", kind);
    }
    return rejected;
}

int main(void)
{
    return verify_image(JCS_RGB, false) && verify_image(JCS_CMYK, true) &&
           verify_image(JCS_CMYK, false) && verify_rejection(INCOMPLETE_HEADER) &&
           verify_rejection(DECODE_LIMIT) && verify_rejection(FILE_LIMIT) ? 0 : 1;
}
