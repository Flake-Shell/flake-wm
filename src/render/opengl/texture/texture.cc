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

#include "src/render/opengl/texture/texture.h"

#include <drm_fourcc.h>
#include <epoxy/egl.h>
#include <epoxy/gl.h>
#include <pixman.h>
#include <wayland-util.h>

#include <cstddef>
#include <cstdint>
#include <cstdlib>

#include "absl/log/check.h"
#include "absl/log/log.h"
#include "absl/strings/str_cat.h"
#include "src/c_compact.h"

namespace flakewm {
namespace render {
namespace {

bool UpdateFromBuffer(wlr_texture* wlr_texture, wlr_buffer* buffer,
                      const pixman_region32_t* damage);
bool ReadPixels(wlr_texture* wlr_texture,
                const wlr_texture_read_pixels_options* options);
uint32_t PreferredReadFormat(wlr_texture* wlr_texture);
void Unref(wlr_texture* wlr_texture);
void HandleBufferDestroy(wlr_addon* addon);

/// How wlroots drives our textures.
const wlr_texture_impl kTextureImpl = {
    .update_from_buffer = UpdateFromBuffer,
    .read_pixels = ReadPixels,
    .preferred_read_format = PreferredReadFormat,
    .destroy = Unref,
};

/// Ties an imported texture to its buffer, so that the texture is reused for
/// the buffer and destroyed with it.
const wlr_addon_interface kBufferAddonImpl = {
    .name = "ky_opengl_texture",
    .destroy = HandleBufferDestroy,
};

/// Returns the texture that owns the addon.
ky_opengl_texture* TextureFromAddon(wlr_addon* addon) {
  return wl_container_of(addon, static_cast<ky_opengl_texture*>(nullptr),
                         buffer_addon);
}

/// Uploads the damaged part of a pixel buffer into a mutable texture. Returns
/// false if the buffer cannot be read or does not match the texture.
bool UpdateFromBuffer(wlr_texture* wlr_texture, wlr_buffer* buffer,
                      const pixman_region32_t* damage) {
  ky_opengl_texture* texture = ky_opengl_texture_from_wlr_texture(wlr_texture);
  if (texture->drm_format == DRM_FORMAT_INVALID) {
    return false;
  }

  void* data = nullptr;
  uint32_t format = DRM_FORMAT_INVALID;
  size_t stride = 0;
  if (!wlr_buffer_begin_data_ptr_access(buffer, WLR_BUFFER_DATA_PTR_ACCESS_READ,
                                        &data, &format, &stride)) {
    return false;
  }

  if (format != texture->drm_format) {
    wlr_buffer_end_data_ptr_access(buffer);
    return false;
  }

  const ky_pixel_format* fmt = ky_pixel_format_from_drm(texture->drm_format);
  CHECK(fmt != nullptr) << "A mutable texture has a known format";

  if (ky_pixel_format_pixels_per_block(fmt) != 1) {
    wlr_buffer_end_data_ptr_access(buffer);
    LOG(ERROR) << "Cannot update texture: block formats are not supported";
    return false;
  }

  if (!ky_pixel_format_check_stride(fmt, static_cast<int32_t>(stride),
                                    buffer->width)) {
    wlr_buffer_end_data_ptr_access(buffer);
    return false;
  }

  ky_egl_context prev_ctx = {};
  if (!ky_egl_make_current(texture->renderer->egl, &prev_ctx)) {
    wlr_buffer_end_data_ptr_access(buffer);
    return false;
  }
  ky_opengl_push_debug(texture->renderer);

  glBindTexture(GL_TEXTURE_2D, texture->tex);
  // Rows in formats such as RGB565 can start at any byte offset.
  GLint alignment = 0;
  glGetIntegerv(GL_UNPACK_ALIGNMENT, &alignment);
  glPixelStorei(GL_UNPACK_ALIGNMENT, 1);

  int rects_len = 0;
  const pixman_box32_t* rects = pixman_region32_rectangles(damage, &rects_len);
  for (int i = 0; i < rects_len; i++) {
    const pixman_box32_t& rect = rects[i];

    glPixelStorei(GL_UNPACK_ROW_LENGTH_EXT,
                  static_cast<GLint>(stride / fmt->bytes_per_block));
    glPixelStorei(GL_UNPACK_SKIP_PIXELS_EXT, rect.x1);
    glPixelStorei(GL_UNPACK_SKIP_ROWS_EXT, rect.y1);

    const int width = rect.x2 - rect.x1;
    const int height = rect.y2 - rect.y1;
    glTexSubImage2D(GL_TEXTURE_2D, 0, rect.x1, rect.y1, width, height,
                    fmt->gl_format, fmt->gl_type, data);
  }

  glPixelStorei(GL_UNPACK_ROW_LENGTH_EXT, 0);
  glPixelStorei(GL_UNPACK_SKIP_PIXELS_EXT, 0);
  glPixelStorei(GL_UNPACK_SKIP_ROWS_EXT, 0);
  glPixelStorei(GL_UNPACK_ALIGNMENT, alignment);

  glBindTexture(GL_TEXTURE_2D, 0);

  ky_opengl_pop_debug(texture->renderer);
  ky_egl_restore_context(&prev_ctx);

  wlr_buffer_end_data_ptr_access(buffer);
  return true;
}

/// Reads a part of the texture into options->data. Returns false if the
/// format cannot be read or the box does not fit.
///
/// Readback moved from renderers to textures in wlroots 0.18. The framebuffer
/// lives only for this call, since readback may run between render passes.
bool ReadPixels(wlr_texture* wlr_texture,
                const wlr_texture_read_pixels_options* options) {
  ky_opengl_texture* texture = ky_opengl_texture_from_wlr_texture(wlr_texture);
  const ky_pixel_format* fmt = ky_pixel_format_from_drm(options->format);
  if (texture->target != GL_TEXTURE_2D || fmt == nullptr ||
      !ky_opengl_pixel_format_is_supported(texture->renderer, fmt) ||
      ky_pixel_format_pixels_per_block(fmt) != 1 ||
      (fmt->gl_format == GL_BGRA_EXT &&
       !texture->renderer->exts.EXT_read_format_bgra)) {
    return false;
  }

  wlr_box src = {};
  wlr_texture_read_pixels_options_get_src_box(options, wlr_texture, &src);
  const uint64_t row_pixels = options->stride / fmt->bytes_per_block;
  const uint64_t max_rows =
      SIZE_MAX / (options->stride != 0 ? options->stride : 1);
  if (options->data == nullptr || src.x < 0 || src.y < 0 || src.width <= 0 ||
      src.height <= 0 ||
      static_cast<uint64_t>(src.x) + src.width > wlr_texture->width ||
      static_cast<uint64_t>(src.y) + src.height > wlr_texture->height ||
      static_cast<uint64_t>(options->dst_x) + src.width > row_pixels ||
      static_cast<uint64_t>(options->dst_y) + src.height > max_rows) {
    return false;
  }

  ky_egl_context prev_ctx = {};
  if (!ky_egl_make_current(texture->renderer->egl, &prev_ctx)) {
    return false;
  }

  GLint previous_fbo = 0;
  GLint alignment = 0;
  glGetIntegerv(GL_FRAMEBUFFER_BINDING, &previous_fbo);
  glGetIntegerv(GL_PACK_ALIGNMENT, &alignment);
  GLuint fbo = 0;
  glGenFramebuffers(1, &fbo);
  glBindFramebuffer(GL_FRAMEBUFFER, fbo);
  glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, texture->target,
                         texture->tex, 0);
  bool ok = glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
  if (ok) {
    glFinish();
    glGetError();
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    unsigned char* data =
        static_cast<unsigned char*>(options->data) +
        static_cast<size_t>(options->dst_y) * options->stride +
        static_cast<size_t>(options->dst_x) * fmt->bytes_per_block;
    // Each glReadPixels() call waits for the GPU. Reading row by row makes a
    // window-sized capture wait about a thousand times, so read all rows in
    // one call whenever the destination layout allows it.
    const bool tight = options->stride ==
                       static_cast<uint64_t>(src.width) * fmt->bytes_per_block;
    const bool row_length = !tight && texture->renderer->exts.pack_row_length &&
                            options->stride % fmt->bytes_per_block == 0 &&
                            row_pixels <= INT32_MAX;
    if (tight || row_length) {
      GLint previous_row_length = 0;
      if (row_length) {
        glGetIntegerv(GL_PACK_ROW_LENGTH, &previous_row_length);
        glPixelStorei(GL_PACK_ROW_LENGTH, static_cast<GLint>(row_pixels));
      }
      glReadPixels(src.x, src.y, src.width, src.height, fmt->gl_format,
                   fmt->gl_type, data);
      if (row_length) {
        glPixelStorei(GL_PACK_ROW_LENGTH, previous_row_length);
      }
    } else {
      // GLES 2.0 without GL_NV_pack_subimage cannot skip the padding at the
      // end of each destination row.
      for (int y = 0; y < src.height; y++) {
        glReadPixels(src.x, src.y + y, src.width, 1, fmt->gl_format,
                     fmt->gl_type,
                     data + static_cast<size_t>(y) * options->stride);
      }
    }
    ok = glGetError() == GL_NO_ERROR;
  }
  glPixelStorei(GL_PACK_ALIGNMENT, alignment);
  glBindFramebuffer(GL_FRAMEBUFFER, static_cast<GLuint>(previous_fbo));
  glDeleteFramebuffers(1, &fbo);
  ky_egl_restore_context(&prev_ctx);
  return ok;
}

/// Returns the format that ReadPixels() reads best.
uint32_t PreferredReadFormat(wlr_texture* wlr_texture) {
  ky_opengl_texture* texture = ky_opengl_texture_from_wlr_texture(wlr_texture);
  if (texture->target != GL_TEXTURE_2D) {
    return DRM_FORMAT_INVALID;
  }
  // An opaque texture, such as an XRGB output buffer, has no alpha worth
  // reading back: glReadPixels() leaves that byte as whatever is stored,
  // often 0. Answer the X format, so that screencopy clients treat the byte
  // as padding instead of making a fully transparent image. wlroots' gles2
  // renderer does the same.
  if (texture->renderer->exts.EXT_read_format_bgra) {
    return texture->has_alpha ? DRM_FORMAT_ARGB8888 : DRM_FORMAT_XRGB8888;
  }
  return texture->has_alpha ? DRM_FORMAT_ABGR8888 : DRM_FORMAT_XBGR8888;
}

/// Drops a reference. An imported texture stays around while its buffer
/// lives, in case the buffer is used again; it still listens to the buffer's
/// destroy event.
void Unref(wlr_texture* wlr_texture) {
  ky_opengl_texture* texture = ky_opengl_texture_from_wlr_texture(wlr_texture);
  if (texture->buffer != nullptr) {
    wlr_buffer_unlock(texture->buffer);
  } else {
    ky_opengl_texture_destroy(texture);
  }
}

void HandleBufferDestroy(wlr_addon* addon) {
  ky_opengl_texture_destroy(TextureFromAddon(addon));
}

/// Returns the GL internal format for uploading pixels of fmt.
GLint InternalFormat(const ky_opengl_renderer& renderer,
                     const ky_pixel_format& fmt) {
  // OpenGL ES requires internalFormat == format.
  GLint internal_format =
      fmt.gl_internalformat != 0 ? fmt.gl_internalformat : fmt.gl_format;
  // Desktop OpenGL has no BGRA or ABGR internal formats.
  if (!renderer.egl->is_gles) {
    if (internal_format == GL_BGRA_EXT || internal_format == GL_ABGR_EXT) {
      internal_format = GL_RGBA;
    } else if (internal_format == GL_BGR) {
      internal_format = GL_RGB;
    }
  }
  return internal_format;
}

/// Frees a texture that has a renderer link but no GL objects yet.
void FreeUnfinishedTexture(ky_opengl_texture* texture) {
  wl_list_remove(&texture->link);
  std::free(texture);
}

/// Creates a mutable texture from pixels. Returns nullptr if it cannot.
wlr_texture* TextureFromPixels(wlr_renderer* wlr_renderer, uint32_t drm_format,
                               uint32_t stride, uint32_t width, uint32_t height,
                               const void* data) {
  ky_opengl_renderer* renderer =
      ky_opengl_renderer_from_wlr_renderer(wlr_renderer);

  const ky_pixel_format* fmt = ky_pixel_format_from_drm(drm_format);
  if (fmt == nullptr) {
    LOG(ERROR) << "Unsupported pixel format 0x" << absl::Hex(drm_format);
    return nullptr;
  }

  if (ky_pixel_format_pixels_per_block(fmt) != 1) {
    LOG(ERROR) << "Cannot upload texture: block formats are not supported";
    return nullptr;
  }

  if (!ky_pixel_format_check_stride(fmt, static_cast<int32_t>(stride),
                                    static_cast<int32_t>(width))) {
    return nullptr;
  }

  ky_opengl_texture* texture =
      ky_opengl_texture_create(renderer, width, height);
  if (texture == nullptr) {
    return nullptr;
  }
  texture->target = GL_TEXTURE_2D;
  texture->has_alpha = fmt->has_alpha;
  texture->drm_format = fmt->drm_format;

  ky_egl_context prev_ctx = {};
  if (!ky_egl_make_current(renderer->egl, &prev_ctx)) {
    FreeUnfinishedTexture(texture);
    return nullptr;
  }
  ky_opengl_push_debug(renderer);

  glGenTextures(1, &texture->tex);
  glBindTexture(GL_TEXTURE_2D, texture->tex);

  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
  GLint alignment = 0;
  glGetIntegerv(GL_UNPACK_ALIGNMENT, &alignment);
  glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
  glPixelStorei(GL_UNPACK_ROW_LENGTH_EXT,
                static_cast<GLint>(stride / fmt->bytes_per_block));
  glTexImage2D(GL_TEXTURE_2D, 0, InternalFormat(*renderer, *fmt),
               static_cast<GLsizei>(width), static_cast<GLsizei>(height), 0,
               fmt->gl_format, fmt->gl_type, data);
  glPixelStorei(GL_UNPACK_ROW_LENGTH_EXT, 0);
  glPixelStorei(GL_UNPACK_ALIGNMENT, alignment);

  glBindTexture(GL_TEXTURE_2D, 0);

  ky_opengl_pop_debug(renderer);
  ky_egl_restore_context(&prev_ctx);

  return &texture->wlr_texture;
}

/// Reads one pixel in the middle of a freshly imported texture and logs it.
/// A debugging aid, enabled by KYWC_READBACK.
void LogCenterPixel(const ky_opengl_texture& texture,
                    const wlr_dmabuf_attributes& attribs) {
  GLuint fbo = 0;
  glGenFramebuffers(1, &fbo);
  glBindFramebuffer(GL_FRAMEBUFFER, fbo);
  glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D,
                         texture.tex, 0);
  const GLenum status = glCheckFramebufferStatus(GL_FRAMEBUFFER);
  unsigned char px[4] = {0, 0, 0, 0};
  if (status == GL_FRAMEBUFFER_COMPLETE) {
    glReadPixels(attribs.width / 2, attribs.height / 2, 1, 1, GL_RGBA,
                 GL_UNSIGNED_BYTE, px);
  }
  LOG(INFO) << "KYDBG readback fbo_status 0x" << absl::Hex(status)
            << " center RGBA " << static_cast<int>(px[0]) << " "
            << static_cast<int>(px[1]) << " " << static_cast<int>(px[2]) << " "
            << static_cast<int>(px[3]);
  glBindFramebuffer(GL_FRAMEBUFFER, 0);
  glDeleteFramebuffers(1, &fbo);
}

/// Imports a DMA-BUF as an immutable texture. Returns nullptr if it cannot.
wlr_texture* TextureFromDmabuf(wlr_renderer* wlr_renderer,
                               wlr_dmabuf_attributes* attribs) {
  ky_opengl_renderer* renderer =
      ky_opengl_renderer_from_wlr_renderer(wlr_renderer);
  // For glEGLImageTargetTexture2DOES().
  if (!renderer->exts.OES_egl_image) {
    return nullptr;
  }

  ky_opengl_texture* texture =
      ky_opengl_texture_create(renderer, static_cast<uint32_t>(attribs->width),
                               static_cast<uint32_t>(attribs->height));
  if (texture == nullptr) {
    return nullptr;
  }
  // Nothing can be written into an imported texture.
  texture->drm_format = DRM_FORMAT_INVALID;

  const ky_pixel_format* fmt = ky_pixel_format_from_drm(attribs->format);
  // Unknown formats are assumed to have an alpha channel.
  texture->has_alpha = fmt == nullptr || fmt->has_alpha;

  ky_egl_context prev_ctx = {};
  if (!ky_egl_make_current(renderer->egl, &prev_ctx)) {
    FreeUnfinishedTexture(texture);
    return nullptr;
  }

  bool external_only = false;
  texture->image =
      ky_egl_create_image_from_dmabuf(renderer->egl, attribs, &external_only);
  if (texture->image == EGL_NO_IMAGE_KHR) {
    LOG(ERROR) << "Failed to create EGL image from DMA-BUF";
    ky_egl_restore_context(&prev_ctx);
    FreeUnfinishedTexture(texture);
    return nullptr;
  }

  const bool use_external =
      external_only || std::getenv("KYWC_EGL_EXTERNAL") != nullptr;
  if (use_external && !renderer->exts.OES_egl_image_external) {
    LOG(ERROR) << "Cannot import DMA-BUF format 0x"
               << absl::Hex(attribs->format, absl::kZeroPad8)
               << " with modifier 0x"
               << absl::Hex(attribs->modifier, absl::kZeroPad16)
               << ": GL_OES_EGL_image_external is not supported";
    ky_egl_destroy_image(renderer->egl, texture->image);
    ky_egl_restore_context(&prev_ctx);
    FreeUnfinishedTexture(texture);
    return nullptr;
  }

  texture->target = use_external ? GL_TEXTURE_EXTERNAL_OES : GL_TEXTURE_2D;

  ky_opengl_push_debug(renderer);

  glGenTextures(1, &texture->tex);
  glBindTexture(texture->target, texture->tex);
  glTexParameteri(texture->target, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
  glTexParameteri(texture->target, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
  glEGLImageTargetTexture2DOES(texture->target, texture->image);
  const GLenum gl_err = glGetError();
  glBindTexture(texture->target, 0);

  LOG(INFO) << "KYDBG dmabuf-tex " << attribs->width << "x" << attribs->height
            << " fmt 0x" << absl::Hex(attribs->format, absl::kZeroPad8)
            << " mod 0x" << absl::Hex(attribs->modifier, absl::kZeroPad16)
            << " planes " << attribs->n_planes << " external_only "
            << static_cast<int>(external_only) << " target 0x"
            << absl::Hex(texture->target) << " has_alpha "
            << static_cast<int>(texture->has_alpha) << " glerr 0x"
            << absl::Hex(gl_err);

  if (std::getenv("KYWC_READBACK") != nullptr &&
      texture->target == GL_TEXTURE_2D) {
    LogCenterPixel(*texture, *attribs);
  }

  ky_opengl_pop_debug(renderer);
  ky_egl_restore_context(&prev_ctx);

  return &texture->wlr_texture;
}

/// Returns the texture of a DMA-BUF backed buffer, made the first time and
/// reused afterwards. Returns nullptr if it cannot.
wlr_texture* TextureFromDmabufBuffer(ky_opengl_renderer* renderer,
                                     wlr_buffer* buffer,
                                     wlr_dmabuf_attributes* dmabuf) {
  wlr_addon* addon =
      wlr_addon_find(&buffer->addons, renderer, &kBufferAddonImpl);
  if (addon != nullptr) {
    ky_opengl_texture* texture = TextureFromAddon(addon);
    if (!ky_opengl_texture_invalidate(texture)) {
      LOG(ERROR) << "Failed to invalidate texture";
      return nullptr;
    }
    wlr_buffer_lock(texture->buffer);
    return &texture->wlr_texture;
  }

  wlr_texture* wlr_texture = TextureFromDmabuf(&renderer->wlr_renderer, dmabuf);
  if (wlr_texture == nullptr) {
    return nullptr;
  }

  ky_opengl_texture* texture = ky_opengl_texture_from_wlr_texture(wlr_texture);
  texture->buffer = wlr_buffer_lock(buffer);
  wlr_addon_init(&texture->buffer_addon, &buffer->addons, renderer,
                 &kBufferAddonImpl);
  return &texture->wlr_texture;
}

/// See ky_opengl_texture_from_buffer().
wlr_texture* TextureFromBuffer(wlr_renderer* wlr_renderer, wlr_buffer* buffer) {
  ky_opengl_renderer* renderer =
      ky_opengl_renderer_from_wlr_renderer(wlr_renderer);

  wlr_dmabuf_attributes dmabuf = {};
  if (wlr_buffer_get_dmabuf(buffer, &dmabuf)) {
    return TextureFromDmabufBuffer(renderer, buffer, &dmabuf);
  }
  if (wlr_buffer_is_wayland_buffer(buffer)) {
    return wlr_texture_from_wayland_buffer(renderer, buffer);
  }

  void* data = nullptr;
  uint32_t format = DRM_FORMAT_INVALID;
  size_t stride = 0;
  if (!wlr_buffer_begin_data_ptr_access(buffer, WLR_BUFFER_DATA_PTR_ACCESS_READ,
                                        &data, &format, &stride)) {
    return nullptr;
  }
  wlr_texture* texture =
      TextureFromPixels(wlr_renderer, format, static_cast<uint32_t>(stride),
                        static_cast<uint32_t>(buffer->width),
                        static_cast<uint32_t>(buffer->height), data);
  wlr_buffer_end_data_ptr_access(buffer);
  return texture;
}

/// See ky_opengl_texture_create().
ky_opengl_texture* CreateTexture(ky_opengl_renderer* renderer, uint32_t width,
                                 uint32_t height) {
  // calloc(), since C callers may free() it.
  auto* texture = static_cast<ky_opengl_texture*>(
      std::calloc(1, sizeof(ky_opengl_texture)));
  if (texture == nullptr) {
    PLOG(ERROR) << "Allocation failed";
    return nullptr;
  }
  wlr_texture_init(&texture->wlr_texture, &renderer->wlr_renderer,
                   &kTextureImpl, width, height);
  texture->renderer = renderer;
  wl_list_insert(&renderer->textures, &texture->link);
  return texture;
}

/// See ky_opengl_texture_invalidate().
bool InvalidateTexture(ky_opengl_texture* texture) {
  if (texture->image == EGL_NO_IMAGE_KHR) {
    return false;
  }
  // The GL implementation makes external changes visible right away.
  if (texture->target == GL_TEXTURE_EXTERNAL_OES) {
    return true;
  }

  ky_egl_context prev_ctx = {};
  // Without our context the calls would bind into whatever context is
  // current, such as the one of the in-process Qt shim.
  if (!ky_egl_make_current(texture->renderer->egl, &prev_ctx)) {
    return false;
  }
  ky_opengl_push_debug(texture->renderer);

  glBindTexture(texture->target, texture->tex);
  glEGLImageTargetTexture2DOES(texture->target, texture->image);
  glBindTexture(texture->target, 0);

  ky_opengl_pop_debug(texture->renderer);
  ky_egl_restore_context(&prev_ctx);
  return true;
}

/// See ky_opengl_texture_destroy().
void DestroyTexture(ky_opengl_texture* texture) {
  wl_list_remove(&texture->link);
  if (texture->buffer != nullptr) {
    wlr_addon_finish(&texture->buffer_addon);
  }

  ky_egl_context prev_ctx = {};
  if (ky_egl_make_current(texture->renderer->egl, &prev_ctx)) {
    ky_opengl_push_debug(texture->renderer);
    glDeleteTextures(1, &texture->tex);
    ky_opengl_pop_debug(texture->renderer);
    // libepoxy resolves eglDestroyImageKHR from the current display on its
    // first call and aborts when nothing is current, so keep the context
    // bound here.
    ky_egl_destroy_image(texture->renderer->egl, texture->image);
    ky_egl_restore_context(&prev_ctx);
  } else {
    // Texture names are per context: deleting this name in another current
    // context would free an unrelated texture. Leak the GL name and the EGL
    // image instead.
    LOG(ERROR) << "Cannot bind the EGL context; leaking GL texture "
               << texture->tex;
  }

  std::free(texture);
}

/// See ky_opengl_texture_from_wlr_texture().
ky_opengl_texture* TextureFromWlrTexture(wlr_texture* wlr_texture) {
  // Callers such as the blur effect pass the result of
  // ky_opengl_texture_from_buffer() straight in, which can be NULL.
  if (wlr_texture == nullptr) {
    return nullptr;
  }
  CHECK(wlr_texture->impl == &kTextureImpl) << "Not an OpenGL texture";
  return wl_container_of(wlr_texture, static_cast<ky_opengl_texture*>(nullptr),
                         wlr_texture);
}

/// See wlr_texture_is_opengl().
bool IsOpenGLTexture(const wlr_texture* wlr_texture) {
  return wlr_texture->impl == &kTextureImpl;
}

}  // namespace
}  // namespace render
}  // namespace flakewm

// The C entry points declared in the header.

// NOLINTNEXTLINE(readability-identifier-naming)
wlr_texture* ky_opengl_texture_from_buffer(wlr_renderer* wlr_renderer,
                                           wlr_buffer* buffer) {
  return flakewm::render::TextureFromBuffer(wlr_renderer, buffer);
}

// NOLINTNEXTLINE(readability-identifier-naming)
ky_opengl_texture* ky_opengl_texture_create(ky_opengl_renderer* renderer,
                                            uint32_t width, uint32_t height) {
  return flakewm::render::CreateTexture(renderer, width, height);
}

// NOLINTNEXTLINE(readability-identifier-naming)
bool ky_opengl_texture_invalidate(ky_opengl_texture* texture) {
  return flakewm::render::InvalidateTexture(texture);
}

// NOLINTNEXTLINE(readability-identifier-naming)
void ky_opengl_texture_destroy(ky_opengl_texture* texture) {
  flakewm::render::DestroyTexture(texture);
}

// NOLINTNEXTLINE(readability-identifier-naming)
ky_opengl_texture* ky_opengl_texture_from_wlr_texture(
    wlr_texture* wlr_texture) {
  return flakewm::render::TextureFromWlrTexture(wlr_texture);
}

// NOLINTNEXTLINE(readability-identifier-naming)
bool wlr_texture_is_opengl(wlr_texture* wlr_texture) {
  return flakewm::render::IsOpenGLTexture(wlr_texture);
}

// NOLINTNEXTLINE(readability-identifier-naming)
void ky_opengl_texture_get_attribs(wlr_texture* wlr_texture,
                                   ky_opengl_texture_attribs* attribs) {
  const ky_opengl_texture* texture =
      flakewm::render::TextureFromWlrTexture(wlr_texture);
  *attribs = {
      .target = texture->target,
      .tex = texture->tex,
      .has_alpha = texture->has_alpha,
  };
}
