// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef SRC_SHELL_SHELL_UI_H_
#define SRC_SHELL_SHELL_UI_H_

#ifdef __cplusplus
#include <cstddef>
extern "C" {
#else
#include <stdbool.h>
#include <stddef.h>
#endif

struct kywc_box;
struct kywc_view;
struct view;
struct view_manager;

/// Server-side window frames and per-window decoration overrides.
struct server_decoration_impl {
    bool (*create)(struct view_manager *manager);
    void (*set_shadow_override)(struct kywc_view *view, bool enabled, int radius, int offset_x,
                                int offset_y, const float *color);
    void (*set_border_override)(struct kywc_view *view, bool enabled, int width,
                                const float *color);
};

extern const struct server_decoration_impl gxde_server_decoration;
extern const struct server_decoration_impl material_server_decoration;

/// Creates the Material Alt+Tab switcher and registers its bindings.
bool material_window_switcher_create(struct view_manager* manager);

/// Operations implemented by both Shell variants.
struct multitask_view_impl {
    bool (*create)(struct view_manager* view_manager);
    bool (*toggle)(void);
};

extern const struct multitask_view_impl gxde_multitask_view;
extern const struct multitask_view_impl material_multitask_view;

/// Operations implemented by both Shell variants.
struct present_windows_impl {
    bool (*create)(struct view_manager* view_manager);
    bool (*toggle)(void);
    bool (*show_uuids)(const char* const* uuids, size_t count);
    bool (*portal_begin)(void);
    void (*portal_end)(void);
    bool (*portal_active)(void);
    bool (*portal_in_area)(int x, int y);
    void (*portal_set_reserved)(int x, int y, int w, int h);
    struct view* (*portal_view_at)(double lx, double ly, double* sx, double* sy);
    size_t (*portal_item_count)(void);
    struct view* (*portal_item)(size_t index, struct kywc_box* box);
};

extern const struct present_windows_impl gxde_present_windows;
extern const struct present_windows_impl material_present_windows;

#ifdef __cplusplus
}  // extern "C"
#endif

#endif  // SRC_SHELL_SHELL_UI_H_
