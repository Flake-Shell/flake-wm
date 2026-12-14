// SPDX-FileCopyrightText: 2023 KylinSoft Co., Ltd.
//
// SPDX-License-Identifier: GPL-1.0-or-later

#define _POSIX_C_SOURCE 200809L
#include <assert.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include <wlr/types/wlr_buffer.h>
#include <wlr/util/box.h>

#include <kywc/log.h>

#include "base_dark_svg_src.h"
#include "base_light_svg_src.h"

#include "config.h"
#include "nls.h"
#include "painter.h"
#include "render/renderer.h"
#include "server.h"
#include "theme_p.h"
#include "src/shell/gxde/appearance/appearance.h"
#include "util/time.h"

#define FALLBACK_THEME_NAME "fallback"
#define THEME_TRANSITION_MS 240
#define THEME_TRANSITION_FRAME_MS 16

static struct theme_manager *manager = NULL;
static const char *fallback_icon_name = "fallback";

static const float chameleon_light_border_color[4] = { 0.0, 0.0, 0.0, 0.20 };
static const float chameleon_dark_border_color[4] = { 1.0, 1.0, 1.0, 0.20 };
static const float chameleon_light_active_shadow_color[4] = { 0.0, 0.0, 0.0, 0.50 };
static const float chameleon_dark_active_shadow_color[4] = { 0.0, 0.0, 0.0, 0.60 };
static const float chameleon_inactive_shadow_color[4] = { 0.0, 0.0, 0.0, 0.25 };

static bool set_frame_color(float dst[static 4], const float src[static 4]) {
    if (!memcmp(dst, src, sizeof(float[4]))) {
        return false;
    }

    memcpy(dst, src, sizeof(float[4]));
    return true;
}

static uint32_t apply_chameleon_frame_colors(struct theme *theme, enum theme_type type) {
    const float *border =
        type == THEME_TYPE_DARK ? chameleon_dark_border_color : chameleon_light_border_color;
    const float *active_shadow = type == THEME_TYPE_DARK ? chameleon_dark_active_shadow_color
        : chameleon_light_active_shadow_color;
    uint32_t mask = THEME_UPDATE_MASK_NONE;

    bool border_changed = set_frame_color(theme->active_border_color, border);
    border_changed |= set_frame_color(theme->inactive_border_color, border);
    if (border_changed) {
        mask |= THEME_UPDATE_MASK_BORDER_COLOR;
    }
    bool shadow_changed = set_frame_color(theme->active_shadow_color, active_shadow);
    shadow_changed |=
        set_frame_color(theme->inactive_shadow_color, chameleon_inactive_shadow_color);
    if (shadow_changed) {
        mask |= THEME_UPDATE_MASK_SHADOW_COLOR;
    }

    return mask;
}

/* fallback light widget theme from DDE 15 theme */
static struct widget_theme widget_light = {
    .name = FALLBACK_THEME_NAME,
    .type = THEME_TYPE_LIGHT,
    .builtin = true,

    .active_border_color = { 0.0, 0.0, 0.0, 0.20 },
    .inactive_border_color = { 0.0, 0.0, 0.0, 0.20 },
    .active_bg_color = { 1.0, 1.0, 1.0, 1.0 },
    .inactive_bg_color = { 1.0, 1.0, 1.0, 1.0 },
    .active_text_color = { 48.0 / 255.0, 48.0 / 255.0, 48.0 / 255.0, 1.0 },
    .inactive_text_color = { 150.0 / 255.0, 150.0 / 255.0, 150.0 / 255.0, 1.0 },
    .active_shadow_color = { 0.0, 0.0, 0.0, 0.50 },
    .inactive_shadow_color = { 0.0, 0.0, 0.0, 0.25 },
    .accent_color = { 55.0 / 255, 144.0 / 255, 250.0 / 255, 1.0 },
    .modal_mask_color = { 0, 0, 0, 0.2 },

    .button_svg = base_light_svg_src,
};

/* fallback dark theme from (DDE 15 Dark) */
static struct widget_theme widget_dark = {
    .name = FALLBACK_THEME_NAME,
    .type = THEME_TYPE_DARK,
    .builtin = true,

    .active_border_color = { 1.0, 1.0, 1.0, 0.20 },
    .inactive_border_color = { 1.0, 1.0, 1.0, 0.20 },
    .active_bg_color = { 37.0 / 255.0, 37.0 / 255.0, 37.0 / 255.0, 1.0 },
    .inactive_bg_color = { 37.0 / 255.0, 37.0 / 255.0, 37.0 / 255.0, 1.0 },
    .active_text_color = { 236.0 / 255.0, 235.0 / 255.0, 235.0 / 255.0, 1.0 },
    .inactive_text_color = { 168.0 / 255.0, 168.0 / 255.0, 168.0 / 255.0, 1.0 },
    .active_shadow_color = { 0.0, 0.0, 0.0, 0.60 },
    .inactive_shadow_color = { 0.0, 0.0, 0.0, 0.25 },
    .accent_color = { 243.0 / 255, 34.0 / 255, 45.0 / 255, 1.0 },
    .modal_mask_color = { 0, 0, 0, 0.2 },

    .button_svg = base_dark_svg_src,
};

static struct wlr_buffer *draw_svg(const char *svg, int width, int height, float scale)
{
    struct draw_info info = { .width = width, .height = height, .scale = scale, .svg = svg };
    return painter_draw_buffer(&info);
}

static struct theme_buffer *draw_theme_buffer(struct theme *theme, float scale)
{
    struct theme_buffer *buffer = calloc(1, sizeof(struct theme_buffer));
    if (!buffer) {
        return NULL;
    }

    struct wlr_buffer *buf =
        draw_svg(theme->button_svg, theme->button_width * 4, theme->button_width * 3, scale);
    if (!buf) {
        free(buffer);
        return NULL;
    }

    buffer->scale = scale;
    wl_list_insert(&theme->scaled_buffers, &buffer->link);

    buffer->buffer = ky_renderer_upload_pixels(
        manager->server->renderer, manager->server->allocator, buf->width, buf->height, buf);
    if (buffer->buffer) {
        wlr_buffer_drop(buf);
    } else {
        buffer->buffer = buf;
    }

    return buffer;
}

static uint32_t theme_init(struct widget_theme *widget)
{
    struct theme *theme = &manager->theme;
    uint32_t mask = THEME_UPDATE_MASK_NONE;

    /* use name and type from widget */
    theme->name = widget->name;
    theme->builtin = widget->builtin;
    theme->dark_amount = widget->type == THEME_TYPE_DARK ? 1.0f : 0.0f;

    if (theme->type != widget->type) {
        theme->type = widget->type;
        mask |= THEME_UPDATE_MASK_TYPE;
    }

    mask |= apply_chameleon_frame_colors(theme, widget->type);

    if (memcmp(theme->active_bg_color, widget->active_bg_color, sizeof(float[4]))) {
        memcpy(theme->active_bg_color, widget->active_bg_color, sizeof(float[4]));
        mask |= THEME_UPDATE_MASK_BACKGROUND_COLOR;
    }
    if (memcmp(theme->inactive_bg_color, widget->inactive_bg_color, sizeof(float[4]))) {
        memcpy(theme->inactive_bg_color, widget->inactive_bg_color, sizeof(float[4]));
        mask |= THEME_UPDATE_MASK_BACKGROUND_COLOR;
    }

    if (memcmp(theme->active_text_color, widget->active_text_color, sizeof(float[4]))) {
        memcpy(theme->active_text_color, widget->active_text_color, sizeof(float[4]));
        mask |= THEME_UPDATE_MASK_FONT;
    }
    if (memcmp(theme->inactive_text_color, widget->inactive_text_color, sizeof(float[4]))) {
        memcpy(theme->inactive_text_color, widget->inactive_text_color, sizeof(float[4]));
        mask |= THEME_UPDATE_MASK_FONT;
    }

    if (memcmp(theme->modal_mask_color, widget->modal_mask_color, sizeof(float[4]))) {
        memcpy(theme->modal_mask_color, widget->modal_mask_color, sizeof(float[4]));
        mask |= THEME_UPDATE_MASK_MODAL_MASK_COLOR;
    }

    struct global_theme *global = &manager->global;
    theme->font_name = global->font_name;
    theme->font_size = global->font_size;

    if (global->accent_color < 0 &&
        memcmp(theme->accent_color, widget->accent_color, sizeof(float[4]))) {
        memcpy(theme->accent_color, widget->accent_color, sizeof(float[4]));
        mask |= THEME_UPDATE_MASK_ACCENT_COLOR;
    }
    if (global->accent_color >= 0) {
        theme->accent_color[0] = (float)((global->accent_color >> 16) & 0xff) / 255;
        theme->accent_color[1] = (float)((global->accent_color >> 8) & 0xff) / 255;
        theme->accent_color[2] = (float)(global->accent_color & 0xff) / 255;
        theme->accent_color[3] = 1.0;
    }

    theme->corner_radius = global->corner_radius;
    theme->disable_transparency = global->disable_transparency;
    theme->opacity = global->disable_transparency ? 100 : global->opacity;

    theme->layout_is_right_to_left = nls_layout_is_right_to_left();
    theme->text_is_right_align = nls_text_is_right_align();

    /* Patch: 对齐Deepin标题栏风格 */
    theme->text_justify = JUSTIFY_CENTER;

    theme->ssd_need_maximize_button = true;

    /* Patch: 对齐Deepin标题栏按钮宽度 */
    theme->button_width = 40;
    theme->icon_size = 24;
    theme->border_width = 1;
    theme->title_height = 40;
    theme->subtitle_height = 40;
    
    /* Patch: 对齐chameleon「云璃」的外观 - 深色窗体使用更大的窗体阴影 */
    theme->shadow_border = theme->type == THEME_TYPE_DARK ? 80 : 40;
    theme->shadow_offset_x = 0;
    theme->shadow_offset_y = 20;
    theme->normal_radius = 8;

    return mask;
}

static void theme_finish(struct theme *theme)
{
    struct theme_buffer *buffer, *tmp;
    wl_list_for_each_safe(buffer, tmp, &theme->scaled_buffers, link) {
        wlr_buffer_drop(buffer->buffer);
        wl_list_remove(&buffer->link);
        free(buffer);
    }
}

static bool set_button_artwork(struct theme *theme, const char *svg)
{
    if (theme->button_svg == svg) {
        return false;
    }
    theme_finish(theme);
    theme->button_svg = svg;
    return true;
}

static void emit_theme_update(uint32_t mask)
{
    struct theme *theme = &manager->theme;
    struct theme_update_event event = { .theme_type = theme->type, .update_mask = mask };
    wl_signal_emit_mutable(&manager->events.update, &event);
    if (theme->disable_transparency &&
        (mask & (THEME_UPDATE_MASK_TYPE | THEME_UPDATE_MASK_BACKGROUND_COLOR |
                 THEME_UPDATE_MASK_TRANSITION))) {
        ky_scene_damage_whole(manager->server->scene);
    }
}

/** Changes the glyph artwork when the active title switches text polarity. */
static bool update_transition_artwork(struct theme *theme)
{
    const bool light_text = theme->active_text_color[0] > theme->active_bg_color[0];
    return set_button_artwork(theme, light_text ? widget_dark.button_svg : widget_light.button_svg);
}

static int handle_transition_frame(void *data)
{
    struct theme_manager *state = data;
    struct theme *theme = &state->theme;
    const uint32_t elapsed = current_time_msec() - state->transition.started_at;
    float progress = 1.0f;
    uint32_t mask = THEME_UPDATE_MASK_TRANSITION;
    if (elapsed < THEME_TRANSITION_MS &&
        wl_event_source_timer_update(state->transition.timer, THEME_TRANSITION_FRAME_MS) == 0) {
        progress = elapsed / (float)THEME_TRANSITION_MS;
        progress = progress * progress * (3.0f - 2.0f * progress);
    } else {
        state->transition.active = false;
        mask |= state->transition.final_mask;
    }
    theme_visual_apply(theme, &state->transition.from, &state->transition.to, progress);
    if (update_transition_artwork(theme)) {
        mask |= THEME_UPDATE_MASK_BUTTON_ARTWORK;
    }
    emit_theme_update(mask);
    return 0;
}

static void handle_server_terminate(struct wl_listener *listener, void *data)
{
    wl_list_remove(&manager->server_terminate.link);
    if (manager->transition.timer) {
        wl_event_source_remove(manager->transition.timer);
        manager->transition.timer = NULL;
    }
    manager->transition.active = false;
}

static void handle_server_destroy(struct wl_listener *listener, void *data)
{
    wl_list_remove(&manager->server_destroy.link);

    theme_finish(&manager->theme);
    free(manager->global.font_name);
    free(manager->icon_theme_name);
    free(manager);
    manager = NULL;
}

static void handle_server_ready(struct wl_listener *listener, void *data)
{
    /* if widget theme is not set, use fallback widget theme */
    if (!manager->theme.name) {
        /* load theme from config, global theme is synced */
        enum theme_type theme_type = theme_manager_read_config(manager);
        theme_manager_set_widget_theme(NULL, theme_type);
    }
    theme_manager_read_gtk_decoration_config(manager);
    config_set_gtk_decoration_layout(manager->global.gtk_decoration_minimize,
        manager->global.gtk_decoration_maximize,
        manager->global.gtk_decoration_close);
    /* just read the icon name, may shortcut in set_icon_theme  */
    const char *icon_theme_name = theme_manager_read_icon_config(manager);
    theme_manager_set_icon_theme(icon_theme_name);
    if (!manager->server->options.use_material_shell) {
        gxde_appearance_init();
    }
}

struct theme_manager *theme_manager_create(struct server *server)
{
    manager = calloc(1, sizeof(struct theme_manager));
    if (!manager) {
        return NULL;
    }

    wl_list_init(&manager->fallback_icon);
    wl_signal_init(&manager->events.update);
    wl_signal_init(&manager->events.icon_update);

    manager->server = server;
    manager->server_ready.notify = handle_server_ready;
    wl_signal_add(&server->events.ready, &manager->server_ready);
    manager->server_terminate.notify = handle_server_terminate;
    wl_signal_add(&server->events.terminate, &manager->server_terminate);
    if (!server->options.use_material_shell) {
        manager->transition.timer =
            wl_event_loop_add_timer(server->event_loop, handle_transition_frame, manager);
    }
    manager->server_destroy.notify = handle_server_destroy;
    server_add_destroy_listener(server, &manager->server_destroy);

    /* config support */
    theme_manager_config_init(manager);
    theme_manager_read_gtk_decoration_config(manager);
    manager->icon = icon_manager_create(manager);
    ukui_theme_manager_create(manager);
    wl_list_init(&manager->theme.scaled_buffers);

    return manager;
}

void theme_manager_add_update_listener(struct wl_listener *listener)
{
    wl_signal_add(&manager->events.update, listener);
}

void theme_manager_add_icon_update_listener(struct wl_listener *listener)
{
    wl_signal_add(&manager->events.icon_update, listener);
}

struct theme *theme_manager_get_theme(void)
{
    return &manager->theme;
}

static struct theme_buffer *theme_buffer_get_or_create(struct theme *theme, float scale)
{
    /* find scale buffer */
    struct theme_buffer *buffer;
    wl_list_for_each(buffer, &theme->scaled_buffers, link) {
        if (buffer->scale == scale) {
            return buffer;
        }
    }

    return draw_theme_buffer(theme, scale);
}

struct wlr_buffer *theme_buffer_load(struct theme *theme, float scale, enum theme_buffer_type type,
                                     struct wlr_fbox *src)
{
    struct theme_buffer *buffer = theme_buffer_get_or_create(theme, scale);
    if (!buffer) {
        return NULL;
    }

    if (src) {
        src->width = theme->button_width * scale;
        src->height = theme->button_width * scale;
        src->x = src->width * (type % 4);
        src->y = src->height * (int)(type / 4);
    }

    return buffer->buffer;
}

static bool set_widget_theme(const char *name, enum theme_type type, bool save)
{
    // fallback to builtin theme
    if (!name || !*name || !manager->load_widget_theme) {
        name = FALLBACK_THEME_NAME;
    }
    if (type > THEME_TYPE_DARK) {
        type = THEME_TYPE_DARK;
    }

    struct theme *current = &manager->theme;
    /* current theme is not changed */
    if (current->name && strcmp(current->name, name) == 0 && current->type == type) {
        if (save) {
            theme_manager_write_config(manager, type);
        }
        return true;
    }

    struct widget_theme *widget = NULL;
    if (strcmp(name, FALLBACK_THEME_NAME) == 0) {
        widget = type == THEME_TYPE_DARK ? &widget_dark : &widget_light;
    } else if (manager->load_widget_theme) {
        widget = manager->load_widget_theme(name, type);
    }
    if (!widget) {
        kywc_log(KYWC_WARN, "widget theme %s(%d) load failed", name, type);
        return false;
    }

    /* Rebase on what was drawn, including when the previous fade is interrupted. */
    const bool animate = manager->transition.timer && current->name && current->builtin &&
                         widget->builtin && current->type != widget->type;
    if (animate) {
        theme_visual_capture(&manager->transition.from, current);
    }
    uint32_t mask = theme_init(widget);
    if (save) {
        theme_manager_write_config(manager, type);
    }

    if (animate &&
        wl_event_source_timer_update(manager->transition.timer, THEME_TRANSITION_FRAME_MS) == 0) {
        theme_visual_capture(&manager->transition.to, current);
        manager->transition.started_at = current_time_msec();
        manager->transition.final_mask = mask & ~THEME_UPDATE_MASK_TYPE;
        manager->transition.active = true;
        theme_visual_apply(current, &manager->transition.from, &manager->transition.to, 0.0f);
        if (update_transition_artwork(current)) {
            mask |= THEME_UPDATE_MASK_BUTTON_ARTWORK;
        }
        mask |= THEME_UPDATE_MASK_TRANSITION;
    } else {
        if (manager->transition.active) {
            wl_event_source_timer_update(manager->transition.timer, 0);
            manager->transition.active = false;
        }
        theme_finish(current);
        current->button_svg = widget->button_svg;
    }
    emit_theme_update(mask);
    return true;
}

bool theme_manager_set_widget_theme(const char *name, enum theme_type type)
{
    return set_widget_theme(name, type, true);
}

void theme_manager_apply_desktop_type(enum theme_type type)
{
    if (manager && !manager->server->terminate) {
        set_widget_theme(manager->theme.name, type, false);
    }
}

bool theme_manager_set_font(const char *name, int size)
{
    if (!name || !*name || size <= 0) {
        return false;
    }

    struct global_theme *global = &manager->global;
    struct theme *theme = &manager->theme;
    bool changed = false;

    if (!global->font_name || strcmp(name, global->font_name) != 0) {
        free(global->font_name);
        global->font_name = strdup(name);
        theme->font_name = global->font_name;
        changed = true;
    }
    if (global->font_size != size) {
        global->font_size = size;
        theme->font_size = global->font_size;
        changed = true;
    }

    if (!changed) {
        return true;
    }

    struct theme_update_event update_event = {
        .update_mask = THEME_UPDATE_MASK_FONT,
    };
    wl_signal_emit_mutable(&manager->events.update, &update_event);

    theme_manager_write_config(manager, THEME_TYPE_UNDEFINED);
    return true;
}

bool theme_manager_set_accent_color(int32_t color)
{
    struct global_theme *global = &manager->global;
    struct theme *theme = &manager->theme;

    if (global->accent_color == color) {
        return true;
    }

    global->accent_color = color;
    theme->accent_color[0] = (float)((global->accent_color >> 16) & 0xff) / 255;
    theme->accent_color[1] = (float)((global->accent_color >> 8) & 0xff) / 255;
    theme->accent_color[2] = (float)(global->accent_color & 0xff) / 255;
    theme->accent_color[3] = 1.0;
    if (manager->transition.active) {
        memcpy(manager->transition.from.colors[THEME_VISUAL_ACCENT], theme->accent_color,
               sizeof(theme->accent_color));
        memcpy(manager->transition.to.colors[THEME_VISUAL_ACCENT], theme->accent_color,
               sizeof(theme->accent_color));
    }

    struct theme_update_event update_event = {
        .update_mask = THEME_UPDATE_MASK_ACCENT_COLOR,
    };
    wl_signal_emit_mutable(&manager->events.update, &update_event);

    theme_manager_write_config(manager, THEME_TYPE_UNDEFINED);
    return true;
}

bool theme_manager_set_corner_radius(int32_t radius)
{
    struct global_theme *global = &manager->global;
    struct theme *theme = &manager->theme;

    if (global->corner_radius == radius) {
        return true;
    }

    global->corner_radius = radius;
    theme->corner_radius = global->corner_radius;

    struct theme_update_event update_event = {
        .update_mask = THEME_UPDATE_MASK_CORNER_RADIUS,
    };
    wl_signal_emit_mutable(&manager->events.update, &update_event);
    ky_scene_damage_whole(manager->server->scene);

    theme_manager_write_config(manager, THEME_TYPE_UNDEFINED);
    return true;
}

static bool set_force_round_corner_config(bool *option, bool enabled)
{
    if (*option == enabled) {
        return true;
    }

    *option = enabled;

    struct theme_update_event update_event = {
        .update_mask = THEME_UPDATE_MASK_CORNER_RADIUS,
    };
    wl_signal_emit_mutable(&manager->events.update, &update_event);
    ky_scene_damage_whole(manager->server->scene);

    theme_manager_write_config(manager, THEME_TYPE_UNDEFINED);
    config_manager_sync();
    return true;
}

bool theme_manager_set_force_round_corner(bool enabled)
{
    return set_force_round_corner_config(&manager->global.force_round_corner, enabled);
}

bool theme_manager_set_force_round_corner_exclude_layer_shell(bool enabled)
{
    return set_force_round_corner_config(
        &manager->global.force_round_corner_exclude_layer_shell, enabled);
}

bool theme_manager_get_force_round_corner(void)
{
    return manager && manager->global.force_round_corner;
}

bool theme_manager_get_force_round_corner_exclude_layer_shell(void)
{
    return manager && manager->global.force_round_corner_exclude_layer_shell;
}

bool theme_manager_set_opacity(int32_t opacity)
{
    struct global_theme *global = &manager->global;
    struct theme *theme = &manager->theme;

    opacity = opacity < 0 ? 0 : (opacity > 100 ? 100 : opacity);
    if (global->opacity == opacity) {
        return true;
    }

    global->opacity = opacity;
    theme_manager_write_config(manager, THEME_TYPE_UNDEFINED);
    /* stored for when transparency is enabled again, nothing changes on screen */
    if (global->disable_transparency) {
        return true;
    }

    theme->opacity = global->opacity;

    struct theme_update_event update_event = {
        .update_mask = THEME_UPDATE_MASK_OPACITY,
    };
    wl_signal_emit_mutable(&manager->events.update, &update_event);
    return true;
}

bool theme_manager_set_disable_transparency(bool disabled)
{
    struct global_theme *global = &manager->global;
    struct theme *theme = &manager->theme;

    if (global->disable_transparency == disabled) {
        return true;
    }

    global->disable_transparency = disabled;
    theme->disable_transparency = disabled;

    uint32_t mask = THEME_UPDATE_MASK_TRANSPARENCY;
    int32_t opacity = disabled ? 100 : global->opacity;
    if (theme->opacity != opacity) {
        theme->opacity = opacity;
        mask |= THEME_UPDATE_MASK_OPACITY;
    }

    struct theme_update_event update_event = {
        .update_mask = mask,
    };
    wl_signal_emit_mutable(&manager->events.update, &update_event);
    /* every blur region switches between blurred content and the opaque backdrop */
    ky_scene_damage_whole(manager->server->scene);

    theme_manager_write_config(manager, THEME_TYPE_UNDEFINED);
    config_manager_sync();
    return true;
}

bool theme_manager_get_disable_transparency(void)
{
    return manager && manager->global.disable_transparency;
}

bool theme_manager_set_icon_theme(const char *icon_theme_name)
{
    if (!manager->icon_impl.set_icon_theme) {
        return false;
    }

    /* invalid or empty name */
    if (!icon_theme_name || !*icon_theme_name) {
        return false;
    }

    /* skip if icon_theme is hicolor */
    if (strcmp(icon_theme_name, FALLBACK_ICON_THEME_NAME) == 0) {
        return false;
    }

    bool ok = manager->icon_impl.set_icon_theme(manager->icon, icon_theme_name);
    if (!ok) {
        return false;
    }

    free(manager->icon_theme_name);
    manager->icon_theme_name = strdup(icon_theme_name);
    theme_manager_write_icon_config(manager, icon_theme_name);
    config_set_icon_theme(manager->icon_theme_name);
    wl_signal_emit_mutable(&manager->events.icon_update, NULL);

    return true;
}

const char *theme_manager_get_icon_theme(void)
{
    return manager ? manager->icon_theme_name : NULL;
}

struct icon *theme_icon_from_app_id(const char *app_id)
{
    struct icon *fallback = (struct icon *)manager->fallback_icon.prev;
    if (!app_id || !*app_id) {
        return fallback;
    }

    if (manager->icon_impl.get_icon) {
        struct icon *icon = manager->icon_impl.get_icon(manager->icon, app_id);
        if (icon) {
            return icon;
        }
    }

    return fallback;
}

bool theme_icon_is_fallback(struct icon *icon)
{
    return icon == (struct icon *)manager->fallback_icon.prev;
}

const char *theme_icon_get_name(struct icon *icon)
{
    if (theme_icon_is_fallback(icon)) {
        return fallback_icon_name;
    }

    if (manager->icon_impl.get_icon_name) {
        return manager->icon_impl.get_icon_name(icon);
    }

    return fallback_icon_name;
}

struct wlr_buffer *theme_icon_get_buffer(struct icon *icon, int size, float scale)
{
    /* hide the fallback icon */
    if (theme_icon_is_fallback(icon)) {
        return NULL;
    }

    if (manager->icon_impl.get_icon_buffer) {
        return manager->icon_impl.get_icon_buffer(icon, size, scale);
    }

    return NULL;
}
