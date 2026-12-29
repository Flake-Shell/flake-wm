// SPDX-FileCopyrightText: CharOfString <root@charofstring.cc>
//
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef SRC_BACKEND_PRIMARY_GPU_PRIMARY_GPU_H_
#define SRC_BACKEND_PRIMARY_GPU_PRIMARY_GPU_H_

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

struct wlr_backend;
struct wlr_session;

/// Applies the primary GPU chosen by the user, which renders all outputs.
///
/// The choice is FLAKEWM_PRIMARY_GPU, or gpu.primary in config.json. This sets
/// WLR_DRM_DEVICES, so call it right before wlr_backend_autocreate() and call
/// primary_gpu_finish() right after it. A WLR_DRM_DEVICES set by the user wins.
///
/// Returns true if WLR_DRM_DEVICES was set and primary_gpu_finish() is needed.
bool primary_gpu_prepare(void);

/// Removes WLR_DRM_DEVICES again, so that clients do not inherit it, and
/// handles GPUs plugged in later, which wlroots does not do for a fixed device
/// list. Both parameters may be NULL if the backend was not created.
void primary_gpu_finish(struct wlr_backend *multi, struct wlr_session *session);

#ifdef __cplusplus
}
#endif

#endif  // SRC_BACKEND_PRIMARY_GPU_PRIMARY_GPU_H_
