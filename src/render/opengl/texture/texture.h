// Copyright (C) 2026 CharOfString <root@charofstring.cc>
// Original C source copyright (C) 2023 The wlroots contributors
// Original C source copyright (C) 2023 KylinSoft Co., Ltd.
//
// This program is free software: you can redistribute it and/or modify it under
// the terms of the GNU General Public License as published by the Free Software
// Foundation, either version 3 of the License, or (at your option) any later
// version.
//
// This program is distributed in the hope that it will be useful, but WITHOUT
// ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS
// FOR A PARTICULAR PURPOSE. See the GNU General Public License for more
// details.
//
// You should have received a copy of the GNU General Public License along with
// this program. If not, see <https://www.gnu.org/licenses/>.
// -----------------------------------------------------------------------------
// Textures of the OpenGL renderer: creating them from pixels, DMA-BUFs and
// buffers, updating them and reading them back. Implemented in C++, called
// from the C renderer code, hence the C linkage and the C names.

#ifndef SRC_RENDER_OPENGL_TEXTURE_TEXTURE_H_
#define SRC_RENDER_OPENGL_TEXTURE_TEXTURE_H_

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#else
#include <stdbool.h>
#endif

// The C compositor's types and names, hence the NOLINTs.

// NOLINTNEXTLINE(readability-identifier-naming)
struct ky_opengl_renderer;
// NOLINTNEXTLINE(readability-identifier-naming)
struct ky_opengl_texture;
// NOLINTNEXTLINE(readability-identifier-naming)
struct ky_opengl_texture_attribs;
// NOLINTNEXTLINE(readability-identifier-naming)
struct wlr_buffer;
// NOLINTNEXTLINE(readability-identifier-naming)
struct wlr_renderer;
// NOLINTNEXTLINE(readability-identifier-naming)
struct wlr_texture;

/// Creates a texture for buffer: imports a DMA-BUF or a wl_buffer, or uploads
/// the pixels. Returns NULL if it cannot.
// NOLINTNEXTLINE(readability-identifier-naming)
struct wlr_texture* ky_opengl_texture_from_buffer(
    struct wlr_renderer* wlr_renderer, struct wlr_buffer* buffer);

/// Allocates an empty texture of the renderer, with no GL texture yet. The
/// caller may release it with free() as long as it is not initialized further.
/// Returns NULL if it could not be allocated.
// NOLINTNEXTLINE(readability-identifier-naming)
struct ky_opengl_texture* ky_opengl_texture_create(
    struct ky_opengl_renderer* renderer, uint32_t width, uint32_t height);

/// Makes the GL texture see the current content of its EGL image. Returns false
/// if the texture has no EGL image.
// NOLINTNEXTLINE(readability-identifier-naming)
bool ky_opengl_texture_invalidate(struct ky_opengl_texture* texture);

/// Deletes the GL texture and the EGL image, and frees the texture.
// NOLINTNEXTLINE(readability-identifier-naming)
void ky_opengl_texture_destroy(struct ky_opengl_texture* texture);

/// Returns the texture behind wlr_texture, which must be an OpenGL texture,
/// or NULL for NULL.
// NOLINTNEXTLINE(readability-identifier-naming)
struct ky_opengl_texture* ky_opengl_texture_from_wlr_texture(
    struct wlr_texture* wlr_texture);

/// Returns true if wlr_texture belongs to the OpenGL renderer.
// NOLINTNEXTLINE(readability-identifier-naming)
bool wlr_texture_is_opengl(struct wlr_texture* wlr_texture);

/// Gets the GL target, name and alpha of an OpenGL texture.
// NOLINTNEXTLINE(readability-identifier-naming)
void ky_opengl_texture_get_attribs(struct wlr_texture* texture,
                                   struct ky_opengl_texture_attribs* attribs);

#ifdef __cplusplus
}  // extern "C"
#endif

#endif  // SRC_RENDER_OPENGL_TEXTURE_TEXTURE_H_
