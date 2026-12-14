// SPDX-FileCopyrightText: 2023 KylinSoft Co., Ltd.
//
// SPDX-License-Identifier: GPL-1.0-or-later

#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#include <linux/input-event-codes.h>
#include <wlr/types/wlr_buffer.h>
#include <wlr/types/wlr_seat.h>
#include <wlr/util/box.h>

#include "effect/fade.h"
#include "input/cursor.h"
#include "nls.h"
#include "output.h"
#include "painter.h"
#include "scene/decoration.h"
#include "src/shell/material/icons/icons.h"
#include "src/shell/material/ssd/ssd.h"
#include "theme.h"
#include "util/time.h"
#include "view/action.h"
#include "src/shell/material/theme/theme.h"
#include "src/shell/shell_ui.h"
#include "src/view/view_p.h"
#include "widget/scaled_buffer.h"
#include "widget/widget.h"

enum {
    RESIZE_BORDER = 13,
    MATERIAL_FRAME_BORDER = 2,
    MATERIAL_BUTTON_SIZE = 34,
    MATERIAL_BUTTON_CENTER = MATERIAL_BUTTON_SIZE / 2,
    MATERIAL_BUTTON_STATE_RADIUS = 14,
    MATERIAL_TITLE_HEIGHT = MATERIAL_BUTTON_SIZE,
    MATERIAL_ICON_SIZE = 18,
    MATERIAL_TITLE_INSET = 10,
    MATERIAL_TITLE_ICON_GAP = 8,
    MATERIAL_SHADOW_RADIUS = 36,
    MATERIAL_SHADOW_OFFSET_Y = 6,
    MATERIAL_TOOLTIP_RADIUS = 4,
    MATERIAL_TOOLTIP_FONT_SIZE = 9,
    RIPPLE_FRAME_MS = 16,
    RIPPLE_EXPAND_MS = 220,
    RIPPLE_MIN_HOLD_MS = 100,
    RIPPLE_FADE_MS = 150,
};

enum {
    /* buttons */
    SSD_BUTTON_MINIMIZE = 0,
    SSD_BUTTON_MAXIMIZE,
    SSD_BUTTON_CLOSE,

    /* titlebar */
    SSD_TITLE_ICON,
    SSD_TITLE_TEXT,

    /* title_rect, border, extend */
    SSD_FRAME_RECT,

    SSD_PART_COUNT,
};

enum button_state {
    BUTTON_STATE_NONE = 0,
    BUTTON_STATE_HOVER,
    BUTTON_STATE_CLICKED,
};

enum button_mask {
    BUTTON_MASK_NONE = 0,
    BUTTON_MASK_MINIMIZE = 1 << 0,
    BUTTON_MASK_MAXIMIZE = 1 << 1,
    BUTTON_MASK_CLOSE = 1 << 2,
    BUTTON_MASK_ALL = (1 << 3) - 1,
};

enum ssd_update_cause {
    SSD_UPDATE_CAUSE_NONE = 0,
    SSD_UPDATE_CAUSE_SIZE = 1 << 0,
    SSD_UPDATE_CAUSE_MAXIMIZE = 1 << 1,
    SSD_UPDATE_CAUSE_TILE = 1 << 2,
    SSD_UPDATE_CAUSE_TITLE = 1 << 3,
    SSD_UPDATE_CAUSE_ACTIVATE = 1 << 4,
    SSD_UPDATE_CAUSE_FULLSCREEN = 1 << 5,
    SSD_UPDATE_CAUSE_CREATE = 1 << 6,
    SSD_UPDATE_CAUSE_ALL = (1 << 7) - 1,
};

struct ssd_tooltip {
    struct wl_list link;
    struct widget *minimize, *maximize, *restore, *close;
    struct wl_listener theme_update;

    struct seat *seat;
    struct wl_listener seat_destroy;

    struct ssd_part *hovered_part;
    struct wl_listener hovered_view_unmap;

    struct wl_event_source *timer;
    bool timer_triggered, timer_for_hidden;
};

struct ssd_manager {
    /* enable or disable all ssds */
    struct wl_event_loop *event_loop;
    struct wl_list ssds;
    struct wl_list tooltips;

    struct wl_listener new_view;
    struct wl_listener new_seat;
    struct wl_listener server_destroy;
};

struct ssd_part {
    enum button_state button_state;
    struct wl_event_source *ripple_timer;
    uint32_t ripple_start, ripple_release;
    bool ripple_released;
    int ripple_x, ripple_y;
    int type;
    struct ssd *ssd;
    struct ky_scene_node *node;

    float scale;
};

struct ssd {
    struct wl_list link;

    struct kywc_view *kywc_view;
    struct wl_listener view_map;
    struct wl_listener view_unmap;
    struct wl_listener view_destroy;
    struct wl_listener view_decoration;
    struct wl_listener view_activate;
    struct wl_listener view_size;
    struct wl_listener view_tile;
    struct wl_listener view_title;
    struct wl_listener view_maximize;
    struct wl_listener view_fullscreen;
    struct wl_listener view_icon_update;

    struct wl_listener theme_update;

    struct ky_scene_tree *tree;
    struct ky_scene_tree *button_tree;
    struct ky_scene_tree *titlebar_tree;

    struct ssd_part parts[SSD_PART_COUNT];
    struct widget *title_text;

    bool created;
    /* view size to reduce redraw */
    int view_width, view_height;
    uint32_t buttons;
    int button_count;

    /**
     * Per-window overrides from treeland_personalization_window_context_v1.
     *
     * When unset (@c *_override is false) the theme is used, exactly as before.
     * Widths and radii follow the protocol: -1 means the system default, 0
     * disables, and >0 is a custom value.
     */
    bool shadow_override;
    int shadow_radius, shadow_offset_x, shadow_offset_y;
    float shadow_color[4];

    bool border_override;
    int border_width;
    float border_color[4];
};

static struct ssd_manager *manager = NULL;

static struct ssd *ssd_from_kywc_view(struct kywc_view *kywc_view);

static int ssd_frame_border(const struct kywc_view *view, const struct ssd *ssd)
{
    if (view->maximized || view->tiled || view->fullscreen) {
        return 0;
    }
    if (ssd && ssd->border_override && ssd->border_width >= 0) {
        return ssd->border_width;
    }
    return view->ssd & KYWC_SSD_BORDER ? MATERIAL_FRAME_BORDER : 0;
}

int material_ssd_content_radius(struct kywc_view *view)
{
    int border = ssd_frame_border(view, ssd_from_kywc_view(view));
    return border < MATERIAL_WINDOW_RADIUS ? MATERIAL_WINDOW_RADIUS - border : 0;
}

static struct theme *ssd_theme(void)
{
    static struct theme style;
    const struct material_palette *palette = material_theme_palette();
    const struct theme *desktop = theme_manager_get_theme();

    style.layout_is_right_to_left = desktop->layout_is_right_to_left;
    style.ssd_need_maximize_button = desktop->ssd_need_maximize_button;
    style.font_name = "Roboto, Noto Sans, Sans";
    int font_size = desktop->font_size > 0 ? desktop->font_size : 9;
    if (style.font_size != font_size) {
        int text_height;
        painter_get_text_size("fg", style.font_name, font_size, NULL, &text_height);
        style.font_size = font_size;
        style.title_height = text_height + 8;
        if (style.title_height < MATERIAL_TITLE_HEIGHT) {
            style.title_height = MATERIAL_TITLE_HEIGHT;
        }
        style.subtitle_height = style.title_height;
    }
    style.button_width = MATERIAL_BUTTON_SIZE;
    style.icon_size = MATERIAL_ICON_SIZE;
    style.shadow_border = MATERIAL_SHADOW_RADIUS;
    style.shadow_offset_y = MATERIAL_SHADOW_OFFSET_Y;
    material_color_rgba(palette->surface_container, style.active_bg_color);
    material_color_rgba(palette->surface_container_low, style.inactive_bg_color);
    material_color_rgba(palette->on_surface, style.active_text_color);
    material_color_rgba(palette->on_surface_variant, style.inactive_text_color);
    material_color_rgba(palette->primary, style.active_border_color);
    material_color_rgba(palette->primary, style.inactive_border_color);
    material_color_rgba(palette->shadow, style.active_shadow_color);
    material_color_rgba(palette->shadow, style.inactive_shadow_color);
    style.active_shadow_color[3] = 0.44f;
    style.inactive_shadow_color[3] = 0.26f;
    return &style;
}


static const char *ssd_part_name[SSD_PART_COUNT] = {
    "button_minimize", "button_maximize", "button_close", "title_icon", "title_text", "frame_rect",
};

/**
 * button tooltip support
 */

static struct ssd_tooltip *ssd_tooltip_create(struct seat *seat);

static void ssd_check_buttons(struct ssd *ssd);

static struct ssd_tooltip *ssd_tooltip_from_seat(struct seat *seat)
{
    struct ssd_tooltip *tooltip;
    wl_list_for_each(tooltip, &manager->tooltips, link) {
        if (tooltip->seat == seat) {
            return tooltip;
        }
    }
    return ssd_tooltip_create(seat);
}

static void ssd_tooltip_show(struct seat *seat, struct ssd_part *part, bool enabled)
{
    struct ssd_tooltip *tooltip = ssd_tooltip_from_seat(seat);
    if (!tooltip) {
        return;
    }
    struct theme *theme = ssd_theme();
    struct widget *widget;

    switch (part->type) {
    case SSD_BUTTON_MINIMIZE:
        widget = tooltip->minimize;
        break;
    case SSD_BUTTON_MAXIMIZE:
        widget = part->ssd->kywc_view->maximized ? tooltip->restore : tooltip->maximize;
        break;
    case SSD_BUTTON_CLOSE:
        widget = tooltip->close;
        break;
    default:
        return;
    }

    if (!enabled) {
        wl_event_source_timer_update(tooltip->timer, 0);
        tooltip->timer_triggered = false;
        tooltip->timer_for_hidden = false;

        tooltip->hovered_part = NULL;
        wl_list_remove(&tooltip->hovered_view_unmap.link);
        wl_list_init(&tooltip->hovered_view_unmap.link);

        struct ky_scene_node *node = ky_scene_node_from_widget(widget);
        if (node->enabled) {
            popup_add_fade_effect(node, FADE_OUT, true, false, widget_get_scale(widget));
        }
        /* make sure restore and maximize widgets both are disabled */
        if (part->type == SSD_BUTTON_MAXIMIZE) {
            widget_set_enabled(tooltip->restore, false);
            widget_update(tooltip->restore, true);
            widget_set_enabled(tooltip->maximize, false);
            widget_update(tooltip->maximize, true);
        } else {
            widget_set_enabled(widget, false);
            widget_update(widget, true);
        }
        return;
    }

    if (!tooltip->timer_triggered) {
        wl_event_source_timer_update(tooltip->timer, 500);
        tooltip->timer_for_hidden = false;

        tooltip->hovered_part = part;
        wl_list_remove(&tooltip->hovered_view_unmap.link);
        wl_signal_add(&part->ssd->kywc_view->events.unmap, &tooltip->hovered_view_unmap);
        return;
    }

    widget_set_enabled(widget, true);
    widget_update(widget, true);

    int x = seat->cursor->lx;
    int y = seat->cursor->ly + theme->icon_size;
    int w, h;
    widget_get_size(widget, &w, &h);

    struct output *output = input_current_output(seat);
    int max_x = output->geometry.x + output->geometry.width;
    int max_y = output->geometry.y + output->geometry.height;
    if (x + w > max_x) {
        x = max_x - w;
    }
    if (y + h > max_y) {
        y = seat->cursor->ly - h;
    }

    struct ky_scene_node *node = ky_scene_node_from_widget(widget);
    ky_scene_node_set_position(node, x, y);
    ky_scene_node_raise_to_top(node);
    popup_add_fade_effect(node, FADE_IN, true, false, widget_get_scale(widget));

    tooltip->timer_for_hidden = true;
    wl_event_source_timer_update(tooltip->timer, 10000);
}

/** Updates only the palette of a tooltip so its text and geometry stay stable. */
static void ssd_tooltip_apply_palette(struct widget *widget)
{
    const struct material_palette *palette = material_theme_palette();
    float background[4], foreground[4];
    material_color_rgba(palette->inverse_surface, background);
    material_color_rgba(palette->inverse_on_surface, foreground);
    widget_set_background_color(widget, background);
    widget_set_front_color(widget, foreground);
    widget_update(widget, true);
}

static void ssd_tooltip_draw_widget(struct widget *widget, const char *text)
{
    struct theme *theme = ssd_theme();
    int width = 0, height = 0;
    painter_get_text_size(text, theme->font_name, MATERIAL_TOOLTIP_FONT_SIZE, &width, &height);

    widget_set_text(widget, text, TEXT_ALIGN_CENTER, TEXT_ATTR_NONE);
    widget_set_font(widget, theme->font_name, MATERIAL_TOOLTIP_FONT_SIZE);
    widget_set_max_size(widget, width + height + 16, height * 2);
    widget_set_auto_resize(widget, AUTO_RESIZE_EXTEND);
    widget_set_round_corner(widget, CORNER_MASK_ALL, MATERIAL_TOOLTIP_RADIUS);
    ssd_tooltip_apply_palette(widget);
}

static void ssd_tooltip_draw_widgets(struct ssd_tooltip *tooltip)
{
    ssd_tooltip_draw_widget(tooltip->minimize, tr("Minimize"));
    ssd_tooltip_draw_widget(tooltip->maximize, tr("Maximize"));
    ssd_tooltip_draw_widget(tooltip->restore, tr("Restore"));
    ssd_tooltip_draw_widget(tooltip->close, tr("Close"));
}

static void ssd_tooltip_handle_theme_update(struct wl_listener *listener, void *data)
{
    struct ssd_tooltip *tooltip = wl_container_of(listener, tooltip, theme_update);
    struct theme_update_event *update_event = data;
    int allowed_mask = THEME_UPDATE_MASK_FONT | THEME_UPDATE_MASK_BACKGROUND_COLOR |
                       THEME_UPDATE_MASK_CORNER_RADIUS | THEME_UPDATE_MASK_OPACITY |
                       THEME_UPDATE_MASK_SHADOW_COLOR;
    if (update_event->update_mask & allowed_mask) {
        ssd_tooltip_draw_widgets(tooltip);
    }
}

static int handle_tooltip(void *data)
{
    struct ssd_tooltip *tooltip = data;
    tooltip->timer_triggered = true;
    ssd_tooltip_show(tooltip->seat, tooltip->hovered_part, !tooltip->timer_for_hidden);
    return 0;
}

static void ssd_tooltip_handle_seat_destroy(struct wl_listener *listener, void *data)
{
    struct ssd_tooltip *tooltip = wl_container_of(listener, tooltip, seat_destroy);
    wl_list_remove(&tooltip->seat_destroy.link);
    wl_list_remove(&tooltip->theme_update.link);
    wl_list_remove(&tooltip->hovered_view_unmap.link);
    wl_list_remove(&tooltip->link);

    widget_destroy(tooltip->minimize);
    widget_destroy(tooltip->maximize);
    widget_destroy(tooltip->restore);
    widget_destroy(tooltip->close);

    wl_event_source_remove(tooltip->timer);
    free(tooltip);
}

static void ssd_tooltip_handle_hoverd_view_unmap(struct wl_listener *listener, void *data)
{
    struct ssd_tooltip *tooltip = wl_container_of(listener, tooltip, hovered_view_unmap);

    wl_list_remove(&tooltip->hovered_view_unmap.link);
    wl_list_init(&tooltip->hovered_view_unmap.link);

    if (tooltip->hovered_part) {
        ssd_tooltip_show(tooltip->seat, tooltip->hovered_part, false);
    }
}

static struct ssd_tooltip *ssd_tooltip_create(struct seat *seat)
{
    struct ssd_tooltip *tooltip = calloc(1, sizeof(struct ssd_tooltip));
    if (!tooltip) {
        return NULL;
    }

    tooltip->hovered_view_unmap.notify = ssd_tooltip_handle_hoverd_view_unmap;
    wl_list_init(&tooltip->hovered_view_unmap.link);

    tooltip->seat = seat;
    tooltip->seat_destroy.notify = ssd_tooltip_handle_seat_destroy;
    wl_signal_add(&seat->events.destroy, &tooltip->seat_destroy);
    wl_list_insert(&manager->tooltips, &tooltip->link);

    tooltip->theme_update.notify = ssd_tooltip_handle_theme_update;
    theme_manager_add_update_listener(&tooltip->theme_update);

    struct wl_event_loop *loop = wl_display_get_event_loop(seat->wlr_seat->display);
    tooltip->timer = wl_event_loop_add_timer(loop, handle_tooltip, tooltip);

    /* create widgets in popup layer */
    struct view_layer *layer = view_manager_get_layer(LAYER_POPUP, false);
    tooltip->minimize = widget_create(layer->tree);
    tooltip->maximize = widget_create(layer->tree);
    tooltip->restore = widget_create(layer->tree);
    tooltip->close = widget_create(layer->tree);
    ssd_tooltip_draw_widgets(tooltip);

    return tooltip;
}

static uint32_t get_resize_type(struct ssd_part *part, double x, double y)
{
    struct ky_scene_rect *frame = ky_scene_rect_from_node(part->node);
    int border = ssd_frame_border(part->ssd->kywc_view, part->ssd);
    int x1 = MATERIAL_WINDOW_RADIUS;
    int x2 = frame->width - x1;
    int y2 = frame->height - x1;
    int sx = floor(x);
    int sy = floor(y);

    uint32_t resize_edges = KYWC_EDGE_NONE;

    if (sx <= x1) {
        if (sy <= x1) {
            resize_edges = KYWC_EDGE_TOP | KYWC_EDGE_LEFT;
        } else if (sy <= y2) {
            resize_edges = KYWC_EDGE_LEFT;
        } else {
            resize_edges = KYWC_EDGE_BOTTOM | KYWC_EDGE_LEFT;
        }
    } else if (sx >= x2) {
        if (sy <= x1) {
            resize_edges = KYWC_EDGE_TOP | KYWC_EDGE_RIGHT;
        } else if (sy < y2) {
            resize_edges = KYWC_EDGE_RIGHT;
        } else {
            resize_edges = KYWC_EDGE_BOTTOM | KYWC_EDGE_RIGHT;
        }
    } else if (sy >= y2) {
        resize_edges = KYWC_EDGE_BOTTOM;
    } else if (sy <= border) {
        resize_edges = KYWC_EDGE_TOP;
    }

    return resize_edges;
}

/** Paints the button and its state layer within the same logical hit area. */
static void ssd_part_set_button_buffer(struct ssd_part *part, enum button_state state)
{
    const struct material_palette *palette = material_theme_palette();
    bool restore = part->type == SSD_BUTTON_MAXIMIZE && part->ssd->kywc_view->maximized;
    enum material_symbol symbol;
    switch (part->type) {
    case SSD_BUTTON_MINIMIZE:
        symbol = MATERIAL_SYMBOL_MINIMIZE;
        break;
    case SSD_BUTTON_MAXIMIZE:
        symbol = restore ? MATERIAL_SYMBOL_RESTORE : MATERIAL_SYMBOL_MAXIMIZE;
        break;
    default:
        symbol = MATERIAL_SYMBOL_CLOSE;
        break;
    }

    float tint[4];
    material_color_rgba(palette->on_surface_variant, tint);
    uint32_t icon = palette->on_surface_variant & 0xffffff;
    unsigned int radius = 0, opacity = 0;
    if (part->ripple_timer) {
        uint32_t elapsed = current_time_msec() - part->ripple_start;
        double remaining = 1.0 - fmin(1.0, elapsed / (double)RIPPLE_EXPAND_MS);
        // Expand to the edge opposite the pointer, with an ease-out curve.
        double extent = MATERIAL_BUTTON_STATE_RADIUS +
                        hypot(part->ripple_x - MATERIAL_BUTTON_CENTER,
                              part->ripple_y - MATERIAL_BUTTON_CENTER);
        radius = ceil(3.0 + (extent - 3.0) * (1.0 - remaining * remaining * remaining));
        opacity = 100;
        if (part->ripple_released) {
            uint32_t fade_start = part->ripple_release - part->ripple_start;
            if (fade_start < RIPPLE_MIN_HOLD_MS) {
                fade_start = RIPPLE_MIN_HOLD_MS;
            }
            if (elapsed > fade_start) {
                opacity = 100.0 * (1.0 - fmin(1.0, (elapsed - fade_start) / (double)RIPPLE_FADE_MS));
            }
        }
    }
    part->button_state = state;
    const char *hover = state == BUTTON_STATE_HOVER && !part->ripple_timer ? "0.08" : "0";
    char svg[896];
    snprintf(svg, sizeof(svg),
             "<svg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 %d %d'>"
             "<defs><circle id='state' cx='%d' cy='%d' r='%d'/>"
             "<clipPath id='button'><use href='#state'/></clipPath></defs>"
             "<use href='#state' fill='#%06x' opacity='%s'/>"
             "<circle cx='%d' cy='%d' r='%u' fill='#%06x' opacity='0.%03u' "
             "clip-path='url(#button)'/></svg>",
             MATERIAL_BUTTON_SIZE, MATERIAL_BUTTON_SIZE, MATERIAL_BUTTON_CENTER,
             MATERIAL_BUTTON_CENTER, MATERIAL_BUTTON_STATE_RADIUS, icon, hover,
             part->ripple_x, part->ripple_y, radius, icon, opacity);
    struct draw_info info = {
        .width = MATERIAL_BUTTON_SIZE, .height = MATERIAL_BUTTON_SIZE, .scale = part->scale,
        .svg = svg,
        .symbol_svg = material_symbol_svg(symbol),
        .symbol_size = MATERIAL_ICON_SIZE,
        .symbol_inset = -1,
        .symbol_rgba = tint,
    };
    struct wlr_buffer *buf = painter_draw_buffer(&info);
    if (!buf) {
        return;
    }

    struct ky_scene_buffer *buffer = ky_scene_buffer_from_node(part->node);
    ky_scene_buffer_set_buffer(buffer, buf);
    if (buffer->buffer == buf) {
        ky_scene_buffer_set_dest_size(buffer, MATERIAL_BUTTON_SIZE, MATERIAL_BUTTON_SIZE);
    }
    wlr_buffer_drop(buf);
}

static void ssd_stop_ripple(struct ssd_part *part)
{
    if (part->ripple_timer) {
        wl_event_source_remove(part->ripple_timer);
        part->ripple_timer = NULL;
    }
}

static int ssd_ripple_tick(void *data)
{
    struct ssd_part *part = data;
    uint32_t elapsed = current_time_msec() - part->ripple_start;
    uint32_t release = part->ripple_release - part->ripple_start;
    uint32_t fade_start = release < RIPPLE_MIN_HOLD_MS ? RIPPLE_MIN_HOLD_MS : release;
    if (part->ripple_released && elapsed >= fade_start + RIPPLE_FADE_MS) {
        ssd_stop_ripple(part);
    } else if (part->ripple_released || elapsed < RIPPLE_EXPAND_MS) {
        wl_event_source_timer_update(part->ripple_timer, RIPPLE_FRAME_MS);
    }
    ssd_part_set_button_buffer(part, part->button_state);
    return 0;
}

static void ssd_press_button(struct ssd_part *part, struct seat *seat)
{
    if (!part->ripple_timer) {
        part->ripple_timer =
            wl_event_loop_add_timer(manager->event_loop, ssd_ripple_tick, part);
    }
    double x = seat->cursor->sx, y = seat->cursor->sy;
    part->ripple_x = x >= 0 && x < MATERIAL_BUTTON_SIZE ? x : MATERIAL_BUTTON_CENTER;
    part->ripple_y = y >= 0 && y < MATERIAL_BUTTON_SIZE ? y : MATERIAL_BUTTON_CENTER;
    part->ripple_start = current_time_msec();
    part->ripple_released = false;
    if (part->ripple_timer) {
        wl_event_source_timer_update(part->ripple_timer, RIPPLE_FRAME_MS);
    }
    ssd_part_set_button_buffer(part, BUTTON_STATE_CLICKED);
}

static void ssd_release_button(struct ssd_part *part, enum button_state state)
{
    if (part->ripple_timer && !part->ripple_released) {
        part->ripple_release = current_time_msec();
        part->ripple_released = true;
        wl_event_source_timer_update(part->ripple_timer, RIPPLE_FRAME_MS);
    }
    ssd_part_set_button_buffer(part, state);
}

static bool ssd_hover(struct seat *seat, struct ky_scene_node *node, double x, double y,
                      uint32_t time, bool first, bool hold, void *data)
{
    struct ssd_part *part = data;

    /* we actually only need to process when first enter */
    if ((!first && part->type != SSD_FRAME_RECT) || hold) {
        return false;
    }

    // kywc_log(KYWC_DEBUG, "ssd hover %s", ssd_part_name[part->type]);
    switch (part->type) {
    case SSD_BUTTON_MINIMIZE ... SSD_BUTTON_CLOSE:
        ssd_part_set_button_buffer(part, BUTTON_STATE_HOVER);
        if (part->type != SSD_BUTTON_MAXIMIZE ||
            !view_show_split_screen_switcher(view_from_kywc_view(part->ssd->kywc_view), seat,
                                             true)) {
            ssd_tooltip_show(seat, part, true);
        }

        cursor_set_image(seat->cursor, CURSOR_DEFAULT);
        break;
    case SSD_FRAME_RECT:
        if (!part->ssd->kywc_view->maximized &&
            view_is_resizable(view_from_kywc_view(part->ssd->kywc_view))) {
            cursor_set_resize_image(seat->cursor, get_resize_type(part, x, y));
            break;
        }
        // fallthrough
    default:
        cursor_set_image(seat->cursor, CURSOR_DEFAULT);
        break;
    }
    return false;
}

static void ssd_leave(struct seat *seat, struct ky_scene_node *node, bool last, void *data)
{
    struct ssd_part *part = data;

    // kywc_log(KYWC_ERROR, "ssd leave %s", ssd_part_name[part->type]);
    switch (part->type) {
    case SSD_BUTTON_MINIMIZE ... SSD_BUTTON_CLOSE:
        ssd_release_button(part, BUTTON_STATE_NONE);
        ssd_tooltip_show(seat, part, false);
        view_show_split_screen_switcher(view_from_kywc_view(part->ssd->kywc_view), seat, false);
        break;
    case SSD_FRAME_RECT:
        /* we may have changed cursor image when hover */
        cursor_set_image(seat->cursor, CURSOR_DEFAULT);
        break;
    default:
        break;
    }
}

static void ssd_click(struct seat *seat, struct ky_scene_node *node, uint32_t button, bool pressed,
                      uint32_t time, enum click_state state, void *data)
{
    struct ssd_part *part = data;
    struct kywc_view *kywc_view = part->ssd->kywc_view;
    struct view *view = view_from_kywc_view(kywc_view);
    enum kywc_edges edges = KYWC_EDGE_NONE;

    if (part->type >= SSD_BUTTON_MINIMIZE && part->type <= SSD_BUTTON_CLOSE) {
        ssd_tooltip_show(seat, part, false);
    }

    view_activate_for_seat(view, seat);

    if (CLICK_STATE_DOUBLE == state) {
        if (button != BTN_LEFT) {
            return;
        }
        switch (part->type) {
        case SSD_FRAME_RECT:
            edges = get_resize_type(part, seat->cursor->sx, seat->cursor->sy);
            if (edges != KYWC_EDGE_NONE) {
                break;
            }
        // fallthrough if click in title
        case SSD_TITLE_TEXT:
            if (view_is_maximizable(view)) {
                kywc_view_toggle_maximized(kywc_view);
            }
            break;
        default:
            break;
        }
        return;
    }
    if (CLICK_STATE_FOCUS_LOST == state) {
        if (!pressed && part->type <= SSD_BUTTON_CLOSE) {
            ssd_release_button(part, BUTTON_STATE_NONE);
        }
        return;
    }

    if (LEFT_BUTTON_PRESSED(button, pressed) && part->type <= SSD_BUTTON_CLOSE) {
        ssd_press_button(part, seat);
    } else if (LEFT_BUTTON_RELEASED(button, pressed) && part->type <= SSD_BUTTON_CLOSE) {
        ssd_release_button(part, BUTTON_STATE_HOVER);
    }

    switch (part->type) {
    case SSD_BUTTON_CLOSE:
        if (LEFT_BUTTON_RELEASED(button, pressed)) {
            kywc_view_close(kywc_view);
        }
        return;
    case SSD_BUTTON_MAXIMIZE:
        if (LEFT_BUTTON_RELEASED(button, pressed)) {
            kywc_view_toggle_maximized(kywc_view);
            break;
        }
        return;
    case SSD_BUTTON_MINIMIZE:
        if (LEFT_BUTTON_RELEASED(button, pressed)) {
            kywc_view_set_minimized(kywc_view, true);
        }
        return;
    case SSD_TITLE_ICON:
        if (LEFT_BUTTON_RELEASED(button, pressed) || RIGHT_BUTTON_RELEASED(button, pressed)) {
            view_show_window_menu(view, seat, seat->cursor->lx, seat->cursor->ly);
        }
        return;
    case SSD_FRAME_RECT:
        edges = get_resize_type(part, seat->cursor->sx, seat->cursor->sy);
        if (edges != KYWC_EDGE_NONE) {
            break;
        }
        // fallthrough if press in title
    case SSD_TITLE_TEXT:
        if (LEFT_BUTTON_PRESSED(button, pressed)) {
            window_begin_move(view, seat);
        } else if (RIGHT_BUTTON_PRESSED(button, pressed)) {
            /* show window menu, menu will grab seat to hide itself */
            view_show_window_menu(view, seat, seat->cursor->lx, seat->cursor->ly);
            return;
        }
        break;
    default:
        break;
    }

    if (edges != KYWC_EDGE_NONE && pressed && button == BTN_LEFT) {
        window_begin_resize(view, edges, seat);
    }
}

static struct ky_scene_node *ssd_get_root(void *data)
{
    struct ssd_part *part = data;
    return &part->ssd->tree->node;
}

static const struct input_event_node_impl ssd_impl = {
    .hover = ssd_hover,
    .leave = ssd_leave,
    .click = ssd_click,
};

static void ssd_part_set_icon_buffer(struct ssd_part *part)
{
    struct kywc_view *kywc_view = part->ssd->kywc_view;
    struct view *view = view_from_kywc_view(kywc_view);

    struct wlr_buffer *buf = view_get_icon_buffer_by_size(view, MATERIAL_ICON_SIZE, part->scale);
    struct ky_scene_buffer *buffer = ky_scene_buffer_from_node(part->node);
    if (!buf) {
        ky_scene_buffer_set_buffer(buffer, NULL);
        return;
    }

    if (buffer->buffer != buf) {
        ky_scene_buffer_set_buffer(buffer, buf);
    }
    if (buffer->buffer != buf) {
        return;
    }

    ky_scene_buffer_set_dest_size(buffer, MATERIAL_ICON_SIZE, MATERIAL_ICON_SIZE);
}

static void ssd_update_title_icon(struct ssd *ssd)
{
    struct theme *theme = ssd_theme();
    struct view *view = view_from_kywc_view(ssd->kywc_view);
    int title_height = view->parent ? theme->subtitle_height : theme->title_height;
    int y = (title_height - MATERIAL_ICON_SIZE) / 2;
    int x = theme->layout_is_right_to_left ?
                ssd->kywc_view->geometry.width - MATERIAL_TITLE_INSET - MATERIAL_ICON_SIZE :
                MATERIAL_TITLE_INSET;
    ky_scene_node_set_position(ssd->parts[SSD_TITLE_ICON].node, x, y);
}

static void ssd_update_title_text(struct ssd *ssd, uint32_t cause)
{
    struct theme *theme = ssd_theme();
    struct kywc_view *view = ssd->kywc_view;
    struct view *tmp = view_from_kywc_view(view);

    int title_height = tmp->parent ? theme->subtitle_height : theme->title_height;
    struct ky_scene_buffer *icon = ky_scene_buffer_from_node(ssd->parts[SSD_TITLE_ICON].node);
    const int leading = MATERIAL_TITLE_INSET +
                        (icon->buffer ? MATERIAL_ICON_SIZE + MATERIAL_TITLE_ICON_GAP : 0);
    const int trailing = (title_height - MATERIAL_BUTTON_SIZE) / 2 +
                         ssd->button_count * MATERIAL_BUTTON_SIZE + 8;
    int max_width = view->geometry.width - leading - trailing;
    /* no space left for title text */
    if (max_width <= 0) {
        widget_set_enabled(ssd->title_text, false);
        widget_update(ssd->title_text, true);
        return;
    }

    /* redraw title buffer */
    if (cause & SSD_UPDATE_CAUSE_TITLE) {
        widget_set_text(ssd->title_text, view->title, TEXT_ALIGN_LEFT, TEXT_ATTR_NONE);
        widget_set_font(ssd->title_text, theme->font_name, theme->font_size);
    }
    if (cause & SSD_UPDATE_CAUSE_SIZE) {
        widget_set_max_size(ssd->title_text, max_width, title_height);
        widget_set_auto_resize(ssd->title_text, AUTO_RESIZE_ONLY);
    }
    if (cause & SSD_UPDATE_CAUSE_ACTIVATE) {
        widget_set_front_color(ssd->title_text, view->activated ? theme->active_text_color
                                                                : theme->inactive_text_color);
    }
    widget_set_enabled(ssd->title_text, true);
    widget_update(ssd->title_text, true);

    /* skip setting position if activate changed only */
    if (cause == SSD_UPDATE_CAUSE_ACTIVATE) {
        return;
    }

    /* get actual size when auto-sized */
    int text_width, text_height;
    widget_get_size(ssd->title_text, &text_width, &text_height);

    int y = (title_height - text_height) / 2;
    int x = theme->layout_is_right_to_left ? view->geometry.width - leading - text_width : leading;
    ky_scene_node_set_position(ssd->parts[SSD_TITLE_TEXT].node, x, y);
}

static void ssd_update_titlebar(struct ssd *ssd, uint32_t cause)
{
    struct theme *theme = ssd_theme();
    struct view *view = view_from_kywc_view(ssd->kywc_view);

    int button_w = theme->button_width;
    int title_h = view->parent ? theme->subtitle_height : theme->title_height;
    int view_w = ssd->kywc_view->geometry.width;

    /* set titlebar subtree position if theme changed */
    if (cause & SSD_UPDATE_CAUSE_CREATE) {
        ky_scene_node_set_position(&ssd->titlebar_tree->node, 0, -title_h);
    }

    /* set button tree position when view w or title height changed */
    if (cause & SSD_UPDATE_CAUSE_SIZE) {
        int pad = (title_h - button_w) / 2;
        int x = theme->layout_is_right_to_left ? pad : view_w - 3 * button_w - pad;
        ky_scene_node_set_position(&ssd->button_tree->node, x, pad);
        ssd_update_title_icon(ssd);
    }

    if (cause & SSD_UPDATE_CAUSE_CREATE) {
        ky_scene_node_set_enabled(ssd->parts[SSD_BUTTON_MINIMIZE].node,
                                  ssd->buttons & BUTTON_MASK_MINIMIZE);
        ky_scene_node_set_enabled(ssd->parts[SSD_BUTTON_MAXIMIZE].node,
                                  ssd->buttons & BUTTON_MASK_MAXIMIZE);
        ky_scene_node_set_enabled(ssd->parts[SSD_BUTTON_CLOSE].node,
                                  ssd->buttons & BUTTON_MASK_CLOSE);

        ky_scene_node_set_position(ssd->parts[SSD_BUTTON_MAXIMIZE].node, button_w, 0);
        if (theme->layout_is_right_to_left) {
            ky_scene_node_set_position(
                ssd->parts[SSD_BUTTON_MINIMIZE].node,
                ssd->buttons & BUTTON_MASK_MAXIMIZE ? 2 * button_w : button_w, 0);
            ky_scene_node_set_position(ssd->parts[SSD_BUTTON_CLOSE].node, 0, 0);
        } else {
            ky_scene_node_set_position(ssd->parts[SSD_BUTTON_MINIMIZE].node,
                                       ssd->buttons & BUTTON_MASK_MAXIMIZE ? 0 : button_w, 0);
            ky_scene_node_set_position(ssd->parts[SSD_BUTTON_CLOSE].node, 2 * button_w, 0);
        }
        ssd_part_set_button_buffer(&ssd->parts[SSD_BUTTON_MINIMIZE], BUTTON_STATE_NONE);
        ssd_part_set_button_buffer(&ssd->parts[SSD_BUTTON_CLOSE], BUTTON_STATE_NONE);
    }

    if (cause & (SSD_UPDATE_CAUSE_TITLE | SSD_UPDATE_CAUSE_ACTIVATE | SSD_UPDATE_CAUSE_SIZE)) {
        /* no need to redraw when resize height only */
        if (!(cause == SSD_UPDATE_CAUSE_SIZE && ssd->view_width == view_w)) {
            ssd_update_title_text(ssd, cause);
        }
    }

    if (cause & SSD_UPDATE_CAUSE_MAXIMIZE && ssd->buttons & BUTTON_MASK_MAXIMIZE) {
        /* set maximize and restore */
        ssd_part_set_button_buffer(&ssd->parts[SSD_BUTTON_MAXIMIZE], BUTTON_STATE_NONE);
    }
}

static void ssd_update_frame(struct ssd *ssd, uint32_t cause)
{
    struct theme *theme = ssd_theme();
    struct kywc_view *view = ssd->kywc_view;
    int border = ssd_frame_border(view, ssd);
    struct ky_scene_decoration *frame =
        ky_scene_decoration_from_node(ssd->parts[SSD_FRAME_RECT].node);

    if (cause & (SSD_UPDATE_CAUSE_ACTIVATE | SSD_UPDATE_CAUSE_MAXIMIZE)) {
        const float *c =
            view->activated ? theme->active_border_color : theme->inactive_border_color;
        if (ssd->border_override && ssd->border_width != -1) {
            c = ssd->border_color;
        }

        float border_color[4] = { c[0] * c[3], c[1] * c[3], c[2] * c[3], c[3] };
        c = view->activated ? theme->active_shadow_color : theme->inactive_shadow_color;
        if (ssd->shadow_override && ssd->shadow_radius != -1) {
            c = ssd->shadow_color;
        }
        float shadow_color[4] = { c[0] * c[3], c[1] * c[3], c[2] * c[3], c[3] };

        ky_scene_decoration_set_margin_color(
            frame, view->activated ? theme->active_bg_color : theme->inactive_bg_color,
            border_color, shadow_color);
    }

    if (cause & (SSD_UPDATE_CAUSE_TILE | SSD_UPDATE_CAUSE_MAXIMIZE)) {
        uint32_t shadow_mask = SHADOW_MASK_ALL;
        if (view->maximized) {
            shadow_mask = SHADOW_MASK_NONE;
        } else if (view->tiled == KYWC_TILE_TOP) {
            shadow_mask = SHADOW_MASK_BOTTOM;
        } else if (view->tiled == KYWC_TILE_BOTTOM) {
            shadow_mask = SHADOW_MASK_TOP;
        } else if (view->tiled == KYWC_TILE_LEFT) {
            shadow_mask = SHADOW_MASK_RIGHT;
        } else if (view->tiled == KYWC_TILE_RIGHT) {
            shadow_mask = SHADOW_MASK_LEFT;
        } else if (view->tiled == KYWC_TILE_TOP_LEFT) {
            shadow_mask = SHADOW_MASK_RIGHT | SHADOW_MASK_BOTTOM;
        } else if (view->tiled == KYWC_TILE_BOTTOM_LEFT) {
            shadow_mask = SHADOW_MASK_RIGHT | SHADOW_MASK_TOP;
        } else if (view->tiled == KYWC_TILE_TOP_RIGHT) {
            shadow_mask = SHADOW_MASK_LEFT | SHADOW_MASK_BOTTOM;
        } else if (view->tiled == KYWC_TILE_BOTTOM_RIGHT) {
            shadow_mask = SHADOW_MASK_LEFT | SHADOW_MASK_TOP;
        }
        ky_scene_decoration_set_shadow_mask(frame, shadow_mask);
    }

    if (cause & SSD_UPDATE_CAUSE_SIZE) {
        ky_scene_decoration_set_surface_size(frame, view->geometry.width, view->geometry.height);
    }

    if (cause & (SSD_UPDATE_CAUSE_CREATE | SSD_UPDATE_CAUSE_TILE | SSD_UPDATE_CAUSE_MAXIMIZE)) {
        bool rounded = !view->maximized && !view->tiled;
        int radius = border < MATERIAL_WINDOW_RADIUS ? MATERIAL_WINDOW_RADIUS - border : 0;
        int bottom = rounded && view->has_round_corner ? radius : 0;
        int top = rounded && (view->ssd & KYWC_SSD_TITLE || view->has_round_corner)
            ? radius : 0;
        ky_scene_decoration_set_round_corner_radius(frame, (int[4]){ bottom, top, bottom, top });
    }

    if (cause & (SSD_UPDATE_CAUSE_CREATE | SSD_UPDATE_CAUSE_TILE | SSD_UPDATE_CAUSE_MAXIMIZE |
                 SSD_UPDATE_CAUSE_FULLSCREEN)) {
        struct view *tmp = view_from_kywc_view(view);
        int title = view->ssd & KYWC_SSD_TITLE
                        ? tmp->parent ? theme->subtitle_height : theme->title_height
                        : 0;
        int resize = view->ssd & KYWC_SSD_RESIZE ? RESIZE_BORDER : 0;

        int shadow_width = theme->shadow_border;
        int shadow_off_x = theme->shadow_offset_x;
        int shadow_off_y = theme->shadow_offset_y;

        /* Per-window override: -1 keeps the theme, 0 disables, >0 is custom */
        if (ssd->shadow_override && ssd->shadow_radius >= 0) {
            shadow_width = ssd->shadow_radius;
            shadow_off_x = ssd->shadow_offset_x;
            shadow_off_y = ssd->shadow_offset_y;
        }

        if (view->maximized && (title > 0 || border > 0)) {
            shadow_width = 0;
        }
        ky_scene_decoration_set_resize_width(frame, resize);
        ky_scene_decoration_set_margin(frame, title, border, shadow_width, shadow_off_x,
                                       shadow_off_y);

        ky_scene_node_set_position(ssd->parts[SSD_FRAME_RECT].node, -border, -border - title);
    }
}

static void ssd_update_margin(struct ssd *ssd)
{
    struct kywc_view *view = ssd->kywc_view;
    struct view *tmp = view_from_kywc_view(view);
    struct theme *theme = ssd_theme();
    int title =
        view->ssd & KYWC_SSD_TITLE ? tmp->parent ? theme->subtitle_height : theme->title_height : 0;

    view->margin.off_x = 0;
    view->margin.off_y = title;
    view->margin.off_width = 0;
    view->margin.off_height = title;
}

static void ssd_update_parts(struct ssd *ssd, uint32_t cause)
{
    assert(ssd->created && ssd->kywc_view->ssd != KYWC_SSD_NONE);

    if (cause & SSD_UPDATE_CAUSE_FULLSCREEN) {
        bool enabled = !ssd->kywc_view->fullscreen;
        ky_scene_node_set_enabled(&ssd->tree->node, enabled);
    }

    if (ssd->kywc_view->ssd & KYWC_SSD_TITLE) {
        ssd_update_titlebar(ssd, cause);
    }

    ssd_update_frame(ssd, cause);
}

static void ssd_update_buffer(struct ky_scene_buffer *buffer, float scale, void *data)
{
    struct ssd_part *part = data;

    part->scale = scale;
    /* update scene_buffer with new buffer */
    switch (part->type) {
    case SSD_BUTTON_MINIMIZE ... SSD_BUTTON_CLOSE:
        ssd_part_set_button_buffer(part, part->button_state);
        break;
    case SSD_TITLE_ICON:
        ssd_part_set_icon_buffer(part);
        break;
    }
    kywc_log(KYWC_DEBUG, "%s redraw in %f", ssd_part_name[part->type], scale);
}

static void ssd_destroy_buffer(struct ky_scene_buffer *buffer, void *data)
{
    struct ssd_part *part = data;
    kywc_log(KYWC_DEBUG, "%s node destroy", ssd_part_name[part->type]);
    ssd_stop_ripple(part);
}

static void ssd_create_parts(struct ssd *ssd, float scale)
{
    int start = ssd->kywc_view->ssd & KYWC_SSD_TITLE ? 0 : SSD_FRAME_RECT;

    /* create buffers from bottom to top */
    for (int i = SSD_PART_COUNT - 1; i >= start; i--) {
        ssd->parts[i].type = i;
        ssd->parts[i].ssd = ssd;

        struct ky_scene_tree *parent;
        if (i <= SSD_BUTTON_CLOSE) {
            parent = ssd->button_tree;
        } else if (i <= SSD_TITLE_TEXT) {
            parent = ssd->titlebar_tree;
        } else {
            parent = ssd->tree;
        }

        if (i < SSD_FRAME_RECT) {
            if (i == SSD_TITLE_TEXT) {
                ssd->title_text = widget_create(parent);
                ssd->parts[i].node = ky_scene_node_from_widget(ssd->title_text);
            } else {
                struct ky_scene_buffer *buf = scaled_buffer_create(
                    parent, scale, ssd_update_buffer, ssd_destroy_buffer, &ssd->parts[i]);
                ssd->parts[i].node = &buf->node;
                ssd->parts[i].scale = scale;
                /**
                 * set_buffer will emit output_enter,
                 * otherwise we cannot get initial output the view in.
                 */
                if (i == SSD_TITLE_ICON) {
                    ssd_part_set_icon_buffer(&ssd->parts[i]);
                } else {
                    ssd_part_set_button_buffer(&ssd->parts[i], BUTTON_STATE_NONE);
                }
            }
        } else {
            struct ky_scene_decoration *frame = ky_scene_decoration_create(parent);
            ssd->parts[i].node = ky_scene_node_from_decoration(frame);
            ky_scene_node_lower_to_bottom(ssd->parts[i].node);
        }

        input_event_node_create(ssd->parts[i].node, &ssd_impl, ssd_get_root, NULL, &ssd->parts[i]);
    }
}

static void handle_theme_update(struct wl_listener *listener, void *data)
{
    struct ssd *ssd = wl_container_of(listener, ssd, theme_update);
    struct theme_update_event *update_event = data;
    int allowed_mask = THEME_UPDATE_MASK_FONT | THEME_UPDATE_MASK_BACKGROUND_COLOR |
                       THEME_UPDATE_MASK_BORDER_COLOR | THEME_UPDATE_MASK_CORNER_RADIUS |
                       THEME_UPDATE_MASK_SHADOW_COLOR;
    if (update_event->update_mask & allowed_mask) {
        ssd_update_margin(ssd);
        ssd_check_buttons(ssd);
        ssd_update_parts(ssd, SSD_UPDATE_CAUSE_ALL);
    }
}

static void handle_view_icon_update(struct wl_listener *listener, void *data)
{
    struct ssd *ssd = wl_container_of(listener, ssd, view_icon_update);
    ssd_part_set_icon_buffer(&ssd->parts[SSD_TITLE_ICON]);
    ssd_update_title_text(ssd, SSD_UPDATE_CAUSE_SIZE);
}

static void handle_view_activate(struct wl_listener *listener, void *data)
{
    struct ssd *ssd = wl_container_of(listener, ssd, view_activate);
    ssd_update_parts(ssd, SSD_UPDATE_CAUSE_ACTIVATE);
}

static void handle_view_size(struct wl_listener *listener, void *data)
{
    struct ssd *ssd = wl_container_of(listener, ssd, view_size);
    ssd_update_parts(ssd, SSD_UPDATE_CAUSE_SIZE);

    ssd->view_width = ssd->kywc_view->geometry.width;
    ssd->view_height = ssd->kywc_view->geometry.height;
}

static void handle_view_tile(struct wl_listener *listener, void *data)
{
    struct ssd *ssd = wl_container_of(listener, ssd, view_tile);
    ssd_update_parts(ssd, SSD_UPDATE_CAUSE_TILE);
}

static void handle_view_title(struct wl_listener *listener, void *data)
{
    struct ssd *ssd = wl_container_of(listener, ssd, view_title);
    ssd_update_parts(ssd, SSD_UPDATE_CAUSE_TITLE);
}

static void handle_view_maximize(struct wl_listener *listener, void *data)
{
    struct ssd *ssd = wl_container_of(listener, ssd, view_maximize);
    ssd_update_parts(ssd, SSD_UPDATE_CAUSE_MAXIMIZE);
}

static void handle_view_fullscreen(struct wl_listener *listener, void *data)
{
    struct ssd *ssd = wl_container_of(listener, ssd, view_fullscreen);
    ssd_update_parts(ssd, SSD_UPDATE_CAUSE_FULLSCREEN);
}

static void ssd_check_buttons(struct ssd *ssd)
{
    struct theme *theme = ssd_theme();
    struct kywc_view *kywc_view = ssd->kywc_view;

    /* always has a close button */
    ssd->buttons = BUTTON_MASK_ALL;
    ssd->button_count = 3;

    if (!kywc_view->maximizable || kywc_view->modal || !theme->ssd_need_maximize_button ||
        (kywc_view->max_width != 0 && kywc_view->max_height != 0 &&
         kywc_view->min_width == kywc_view->max_width &&
         kywc_view->min_height == kywc_view->max_height)) {
        ssd->buttons &= ~BUTTON_MASK_MAXIMIZE;
        ssd->button_count--;
    }

    if (!kywc_view->minimizable || kywc_view->modal) {
        ssd->buttons &= ~BUTTON_MASK_MINIMIZE;
        ssd->button_count--;
    }
}

static void ssd_parts_create(struct ssd *ssd)
{
    if (ssd->created) {
        return;
    }
    ssd->created = true;
    ssd->view_width = ssd->view_height = 0;

    struct kywc_view *kywc_view = ssd->kywc_view;
    struct view *view = view_from_kywc_view(kywc_view);
    ssd->tree = ky_scene_tree_create(view->tree);
    ky_scene_node_lower_to_bottom(&ssd->tree->node);

    ssd->view_size.notify = handle_view_size;
    wl_signal_add(&kywc_view->events.size, &ssd->view_size);
    ssd->view_tile.notify = handle_view_tile;
    wl_signal_add(&kywc_view->events.tile, &ssd->view_tile);
    ssd->view_maximize.notify = handle_view_maximize;
    wl_signal_add(&kywc_view->events.maximize, &ssd->view_maximize);
    ssd->view_fullscreen.notify = handle_view_fullscreen;
    wl_signal_add(&kywc_view->events.fullscreen, &ssd->view_fullscreen);

    wl_list_init(&ssd->view_activate.link);
    wl_list_init(&ssd->view_title.link);
    wl_list_init(&ssd->view_icon_update.link);
    wl_list_init(&ssd->theme_update.link);

    if (kywc_view->ssd & KYWC_SSD_TITLE) {
        ssd->titlebar_tree = ky_scene_tree_create(ssd->tree);
        /* buttons is subtree of titlebar, only need to set tree pos */
        ssd->button_tree = ky_scene_tree_create(ssd->titlebar_tree);

        ssd->view_title.notify = handle_view_title;
        wl_signal_add(&kywc_view->events.title, &ssd->view_title);
        ssd->view_icon_update.notify = handle_view_icon_update;
        wl_signal_add(&view->events.icon_update, &ssd->view_icon_update);

        ssd_check_buttons(ssd);
    }

    if (kywc_view->ssd & (KYWC_SSD_TITLE | KYWC_SSD_BORDER)) {
        ssd->view_activate.notify = handle_view_activate;
        wl_signal_add(&kywc_view->events.activate, &ssd->view_activate);
        ssd->theme_update.notify = handle_theme_update;
        theme_manager_add_update_listener(&ssd->theme_update);
    }

    /**
     * detect scale by view geometry.
     * it doesn't matter if setting to 1.0, scale will be set to best value
     * in output_enter listener.
     */
    ssd_create_parts(ssd, view->output->state.scale);
    ssd_update_parts(ssd, SSD_UPDATE_CAUSE_ALL);

    ssd->view_width = kywc_view->geometry.width;
    ssd->view_height = kywc_view->geometry.height;
}

static void ssd_parts_destroy(struct ssd *ssd)
{
    if (!ssd->created) {
        return;
    }
    ssd->created = false;

    wl_list_remove(&ssd->view_activate.link);
    wl_list_remove(&ssd->view_size.link);
    wl_list_remove(&ssd->view_tile.link);
    wl_list_remove(&ssd->view_title.link);
    wl_list_remove(&ssd->view_maximize.link);
    wl_list_remove(&ssd->view_fullscreen.link);
    wl_list_remove(&ssd->theme_update.link);
    wl_list_remove(&ssd->view_icon_update.link);

    // XXX: destroyed in view_destroy, check ssd->tree ?
    ky_scene_node_destroy(&ssd->tree->node);
}

static void handle_view_decoration(struct wl_listener *listener, void *data)
{
    struct ssd *ssd = wl_container_of(listener, ssd, view_decoration);
    ssd_update_margin(ssd);
    /* view may not be mapped */
    if (!ssd->kywc_view->mapped) {
        return;
    }

    /* destroy first, may switched between extend_only and all */
    ssd_parts_destroy(ssd);
    if (ssd->kywc_view->ssd != KYWC_SSD_NONE) {
        ssd_parts_create(ssd);
    }
}

static void handle_view_map(struct wl_listener *listener, void *data)
{
    struct ssd *ssd = wl_container_of(listener, ssd, view_map);
    /* skip if not need ssd */
    if (ssd->kywc_view->ssd == KYWC_SSD_NONE) {
        return;
    }
    ssd_parts_create(ssd);
}

static void handle_view_unmap(struct wl_listener *listener, void *data)
{
    struct ssd *ssd = wl_container_of(listener, ssd, view_unmap);
    ssd_parts_destroy(ssd);
}

static void handle_view_destroy(struct wl_listener *listener, void *data)
{
    struct ssd *ssd = wl_container_of(listener, ssd, view_destroy);
    wl_list_remove(&ssd->view_destroy.link);
    wl_list_remove(&ssd->view_decoration.link);
    wl_list_remove(&ssd->view_map.link);
    wl_list_remove(&ssd->view_unmap.link);
    wl_list_remove(&ssd->link);
    free(ssd);
}

static void handle_new_view(struct wl_listener *listener, void *data)
{
    struct kywc_view *kywc_view = data;

    struct ssd *ssd = calloc(1, sizeof(struct ssd));
    if (!ssd) {
        return;
    }

    ssd->kywc_view = kywc_view;
    wl_list_insert(&manager->ssds, &ssd->link);

    ssd->view_decoration.notify = handle_view_decoration;
    wl_signal_add(&kywc_view->events.decoration, &ssd->view_decoration);
    ssd->view_map.notify = handle_view_map;
    wl_signal_add(&kywc_view->events.map, &ssd->view_map);
    ssd->view_unmap.notify = handle_view_unmap;
    wl_signal_add(&kywc_view->events.unmap, &ssd->view_unmap);
    ssd->view_destroy.notify = handle_view_destroy;
    wl_signal_add(&kywc_view->events.destroy, &ssd->view_destroy);
}

static void handle_server_destroy(struct wl_listener *listener, void *data)
{
    wl_list_remove(&manager->server_destroy.link);
    wl_list_remove(&manager->new_view.link);
    free(manager);
}

/**
 * @brief Look up the SSD instance belonging to a @c kywc_view
 *
 * @return the SSD instance, or NULL when the view has none
 */
static struct ssd *ssd_from_kywc_view(struct kywc_view *kywc_view)
{
    if (!manager) {
        return NULL;
    }

    struct ssd *ssd;
    wl_list_for_each(ssd, &manager->ssds, link) {
        if (ssd->kywc_view == kywc_view) {
            return ssd;
        }
    }
    return NULL;
}

/**
 * @brief Redraw the window frame after an override changed
 *
 * @c ssd_update_parts() asserts the SSD is created and enabled, so the same
 * check is done here first.
 */
static void ssd_refresh_frame(struct ssd *ssd)
{
    if (!ssd->created || ssd->kywc_view->ssd == KYWC_SSD_NONE) {
        return;
    }
    ssd_update_parts(ssd, SSD_UPDATE_CAUSE_CREATE | SSD_UPDATE_CAUSE_ACTIVATE);
}

/**
 * @brief Set the per-window shadow override, called by
 *        treeland_personalization_window_context_v1
 *
 * @param kywc_view the target window
 * @param enabled   false drops the override and returns to the theme default
 * @param radius    -1 keeps the theme default, 0 disables the shadow, >0 is custom
 * @param color     normalised RGBA, only used when radius > 0
 */
static void set_shadow_override(struct kywc_view *kywc_view, bool enabled, int radius, int offset_x,
                                int offset_y, const float color[static 4])
{
    struct ssd *ssd = ssd_from_kywc_view(kywc_view);
    if (!ssd) {
        return;
    }

    ssd->shadow_override = enabled;
    ssd->shadow_radius = radius;
    ssd->shadow_offset_x = offset_x;
    ssd->shadow_offset_y = offset_y;
    for (int i = 0; i < 4; i++) {
        ssd->shadow_color[i] = color[i];
    }

    ssd_refresh_frame(ssd);
}

/**
 * @brief Set the per-window border override, called by
 *        treeland_personalization_window_context_v1
 *
 * @param kywc_view the target window
 * @param enabled   false drops the override and returns to the theme default
 * @param width     -1 keeps the theme default, 0 disables the border, >0 is custom
 * @param color     normalised RGBA, only used when width > 0
 */
static void set_border_override(struct kywc_view *kywc_view, bool enabled, int width,
                                const float color[static 4])
{
    struct ssd *ssd = ssd_from_kywc_view(kywc_view);
    if (!ssd) {
        return;
    }

    ssd->border_override = enabled;
    ssd->border_width = width;
    for (int i = 0; i < 4; i++) {
        ssd->border_color[i] = color[i];
    }

    ssd_refresh_frame(ssd);
    view_update_round_corner(view_from_kywc_view(kywc_view));
}

/** Repaints decoration colors without interrupting button hover or ripple. */
static void redraw_material_ssd(void)
{
    struct ssd *ssd;
    wl_list_for_each(ssd, &manager->ssds, link) {
        if (!ssd->created || ssd->kywc_view->ssd == KYWC_SSD_NONE) {
            continue;
        }
        ssd_update_parts(ssd, SSD_UPDATE_CAUSE_ACTIVATE);
        if (ssd->kywc_view->ssd & KYWC_SSD_TITLE) {
            for (int i = SSD_BUTTON_MINIMIZE; i <= SSD_BUTTON_CLOSE; i++) {
                struct ssd_part *part = &ssd->parts[i];
                if (part->node->enabled) {
                    ssd_part_set_button_buffer(part, part->button_state);
                }
            }
        }
    }
    struct ssd_tooltip *tooltip;
    wl_list_for_each(tooltip, &manager->tooltips, link) {
        ssd_tooltip_apply_palette(tooltip->minimize);
        ssd_tooltip_apply_palette(tooltip->maximize);
        ssd_tooltip_apply_palette(tooltip->restore);
        ssd_tooltip_apply_palette(tooltip->close);
    }
}

static bool create_ssd_manager(struct view_manager *view_manager)
{
    manager = calloc(1, sizeof(struct ssd_manager));
    if (!manager) {
        return false;
    }

    wl_list_init(&manager->ssds);
    wl_list_init(&manager->tooltips);
    manager->event_loop = view_manager->server->event_loop;

    manager->server_destroy.notify = handle_server_destroy;
    server_add_destroy_listener(view_manager->server, &manager->server_destroy);
    manager->new_view.notify = handle_new_view;
    kywc_view_add_new_listener(&manager->new_view);
    material_theme_init(view_manager->server, redraw_material_ssd);

    return true;
}

const struct server_decoration_impl material_server_decoration = {
    .create = create_ssd_manager,
    .set_shadow_override = set_shadow_override,
    .set_border_override = set_border_override,
};
