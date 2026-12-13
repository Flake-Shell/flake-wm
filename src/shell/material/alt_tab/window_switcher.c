/*
 * Copyright (C) 2026 CharOfString <root@charofstring.cc>
 *
 * This program is free software: you can redistribute it and/or modify it
 * under the terms of the GNU General Public License as published by the Free
 * Software Foundation, either version 3 of the License, or (at your option)
 * any later version.
 *
 * This program is distributed in the hope that it will be useful, but WITHOUT
 * ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or
 * FITNESS FOR A PARTICULAR PURPOSE. See the GNU General Public License for
 * more details.
 *
 * You should have received a copy of the GNU General Public License along
 * with this program. If not, see <https://www.gnu.org/licenses/>.
 */

#include <limits.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#include <linux/input-event-codes.h>
#include <wlr/types/wlr_buffer.h>
#include <wlr/types/wlr_keyboard.h>
#include <wlr/types/wlr_output.h>

#include <kywc/binding.h>

#include "input/event.h"
#include "input/cursor.h"
#include "input/seat.h"
#include "output.h"
#include "painter.h"
#include "scene/decoration.h"
#include "server.h"
#include "src/shell/material/theme/theme.h"
#include "view/workspace.h"
#include "src/shell/shell_ui.h"
#include "src/view/view_p.h"

/* Material 3 shape and layout values in compositor logical pixels. */
enum {
    POPUP_RADIUS = 28,
    POPUP_PADDING = 20,
    POPUP_SHADOW = 24,
    CARD_RADIUS = 12,
    CARD_GAP = 12,
    CARD_MIN_SIZE = 108,
    CARD_MAX_SIZE = 152,
    ICON_MAX_SIZE = 128,
    ICON_PADDING = 12,
    FOCUS_WIDTH = 3,
    MAX_COLUMNS = 7,
    MAX_ROWS = 2,
    PAGE_HEIGHT = 24,
};

struct switcher_item {
    struct window_switcher *switcher;
    struct view *view;
    struct ky_scene_tree *tree;
    struct ky_scene_rect *focus;
    struct ky_scene_rect *card;
    struct ky_scene_buffer *icon;
    int index;
    bool hovered;
    bool pressed;

    struct wl_listener view_unmap;
    struct wl_listener view_app_id;
};

struct window_switcher {
    struct ky_scene_tree *tree;
    struct ky_scene_decoration *panel;
    struct ky_scene_buffer *page_label;

    struct switcher_item **items;
    size_t item_count;
    size_t item_capacity;
    int current;
    int page_start;
    int page_size;
    int columns;
    int card_size;
    int width;
    bool enabled;

    struct output *output;
    struct seat_pointer_grab pointer_grab;
    struct seat_keyboard_grab keyboard_grab;
    struct seat_touch_grab touch_grab;

    struct wl_listener theme_update;
    struct wl_listener output_destroy;
    struct wl_listener server_destroy;
};

static struct window_switcher *switcher;

static void window_switcher_set_enabled(bool enabled);
static void update_item_colors(struct switcher_item *item);
static void show_page(int start);
static void update_page_label(void);

static bool ensure_item_capacity(size_t count) {
    if (count <= switcher->item_capacity) {
        return true;
    }

    if (count > INT_MAX || count > SIZE_MAX / sizeof(*switcher->items) / 2) {
        return false;
    }
    size_t capacity = switcher->item_capacity ? switcher->item_capacity * 2 : 16;

    struct switcher_item** items = realloc(switcher->items, capacity * sizeof(*items));
    if (!items) {
        return false;
    }

    switcher->items = items;
    switcher->item_capacity = capacity;
    return true;
}

static struct ky_scene_node* item_get_root(void* data) {
    struct switcher_item* item = data;
    return &item->switcher->tree->node;
}

static struct ky_scene_node* switcher_get_root(void* data) {
    struct window_switcher* window_switcher = data;
    return &window_switcher->tree->node;
}

static bool item_hover(struct seat *seat, struct ky_scene_node *node, double x, double y,
                       uint32_t time, bool first, bool hold, void *data) {
    struct switcher_item *item = data;
    if (item && !hold && !item->hovered) {
        item->hovered = true;
        update_item_colors(item);
    }
    return false;
}

static void item_leave(struct seat *seat, struct ky_scene_node *node, bool last, void *data) {
    struct switcher_item *item = data;
    if (!item) {
        return;
    }
    struct input_event_node *next = input_event_node_from_node(seat->cursor->hover.node);
    if (!next || next->data != item) {
        item->hovered = false;
        item->pressed = false;
        update_item_colors(item);
    }
}

static void select_index(int64_t index) {
    int count = switcher->item_count;
    if (!count) {
        return;
    }

    index %= count;
    if (index < 0) {
        index += count;
    }
    int previous = switcher->current;
    switcher->current = index;
    int start = switcher->current / switcher->page_size * switcher->page_size;
    if (switcher->page_start != start) {
        show_page(start);
    } else {
        if (previous >= 0) {
            update_item_colors(switcher->items[previous]);
        }
        update_item_colors(switcher->items[index]);
        update_page_label();
    }
    output_schedule_frame(switcher->output->wlr_output);
}

static void activate_current(void) {
    if (switcher->current < 0 || switcher->current >= (int)switcher->item_count) {
        return;
    }

    struct view* view = switcher->items[switcher->current]->view;
    if (view->base.minimized) {
        kywc_view_set_minimized(&view->base, false);
    }
    kywc_view_activate(&view->base);
    view_set_focus(view, switcher->keyboard_grab.seat);
}

static void item_click(struct seat* seat, struct ky_scene_node* node, uint32_t button, bool pressed,
                       uint32_t time, enum click_state state, void* data) {
    if (button != BTN_LEFT) {
        return;
    }

    struct switcher_item *item = data;
    if (pressed) {
        item->pressed = true;
        select_index(item->index);
        return;
    }
    if (item->pressed) {
        select_index(item->index);
        activate_current();
        window_switcher_set_enabled(false);
    }
}

static const struct input_event_node_impl item_impl = {
    .hover = item_hover,
    .leave = item_leave,
    .click = item_click,
};

static const struct input_event_node_impl switcher_impl = { 0 };

static void pointer_grab_cancel(struct seat_pointer_grab* grab) {
    window_switcher_set_enabled(false);
}

static bool pointer_grab_button(struct seat_pointer_grab* grab, uint32_t time, uint32_t button,
                                bool pressed) {
    struct input_event_node* inode = input_event_node_from_node(grab->seat->cursor->hover.node);
    if (inode && input_event_node_root(inode) == &switcher->tree->node) {
        if (inode->impl->click) {
            inode->impl->click(grab->seat, grab->seat->cursor->hover.node, button, pressed, time,
                               CLICK_STATE_NONE, inode->data);
        }
    } else if (pressed) {
        window_switcher_set_enabled(false);
    }
    return true;
}

static bool pointer_grab_motion(struct seat_pointer_grab* grab, uint32_t time, double lx,
                                double ly) {
    return false;
}

static bool pointer_grab_axis(struct seat_pointer_grab* grab, uint32_t time, bool vertical,
                              double value) {
    return true;
}

static const struct seat_pointer_grab_interface pointer_grab_impl = {
    .motion = pointer_grab_motion,
    .button = pointer_grab_button,
    .axis = pointer_grab_axis,
    .cancel = pointer_grab_cancel,
};

static bool touch_grab_touch(struct seat_touch_grab* grab, uint32_t time, bool down) {
    return pointer_grab_button(&switcher->pointer_grab, time, BTN_LEFT, down);
}

static bool touch_grab_motion(struct seat_touch_grab* grab, uint32_t time, double lx, double ly) {
    return false;
}

static void touch_grab_cancel(struct seat_touch_grab* grab) {
    window_switcher_set_enabled(false);
}

static const struct seat_touch_grab_interface touch_grab_impl = {
    .touch = touch_grab_touch,
    .motion = touch_grab_motion,
    .cancel = touch_grab_cancel,
};

static bool keyboard_grab_key(struct seat_keyboard_grab* grab, struct keyboard* keyboard,
                              uint32_t time, uint32_t key, bool pressed, uint32_t modifiers) {
    if (!pressed) {
        if (key == KEY_LEFTALT || key == KEY_RIGHTALT) {
            activate_current();
            window_switcher_set_enabled(false);
        }
        return true;
    }

    switch (key) {
    case KEY_TAB:
        select_index(switcher->current + ((modifiers & WLR_MODIFIER_SHIFT) ? -1 : 1));
        break;
    case KEY_LEFT:
        select_index(switcher->current - 1);
        break;
    case KEY_RIGHT:
        select_index(switcher->current + 1);
        break;
    case KEY_UP:
        select_index(switcher->current - switcher->columns);
        break;
    case KEY_DOWN:
        select_index((int64_t)switcher->current + switcher->columns);
        break;
    case KEY_ENTER:
    case KEY_KPENTER:
        activate_current();
        window_switcher_set_enabled(false);
        break;
    case KEY_ESC:
        window_switcher_set_enabled(false);
        break;
    default:
        break;
    }

    return true;
}

static void keyboard_grab_cancel(struct seat_keyboard_grab* grab) {
    window_switcher_set_enabled(false);
}

static const struct seat_keyboard_grab_interface keyboard_grab_impl = {
    .key = keyboard_grab_key,
    .cancel = keyboard_grab_cancel,
};

/** Creates a rounded scene rectangle using the same radius at each corner. */
static struct ky_scene_rect *create_rect(struct ky_scene_tree *parent, int radius) {
    struct ky_scene_rect *rect = ky_scene_rect_create(parent, 0, 0, (float[4]){ 0 });
    if (rect) {
        ky_scene_node_set_radius(&rect->node, (int[4]){ radius, radius, radius, radius });
    }
    return rect;
}

/** Paints a single-line label at the output's buffer scale. */
static void set_label(struct ky_scene_buffer *node, const char *text, int width, int height,
                      int font_size, uint32_t argb, enum text_align align, float scale) {
    if (!text || !*text || width < 2 || height < 1) {
        ky_scene_buffer_set_buffer(node, NULL);
        return;
    }
    float foreground[4];
    material_color_rgba(argb, foreground);
    struct draw_info info = {
        .width = width, .height = height, .scale = scale,
        .text = text, .font = "sans-serif", .font_size = font_size, .font_rgba = foreground,
        .align = align, .text_padding_left = 1,
    };
    struct wlr_buffer *buffer = painter_draw_buffer(&info);
    ky_scene_buffer_set_buffer(node, buffer);
    ky_scene_buffer_set_dest_size(node, width, height);
    if (buffer) {
        wlr_buffer_drop(buffer);
    }
}

static void update_item_icon(struct switcher_item *item) {
    int card_size = item->switcher->card_size;
    int size = fmax(1, fmin(ICON_MAX_SIZE, card_size - 2 * ICON_PADDING));
    float scale = item->switcher->output->base.state.scale;
    struct wlr_buffer *buffer = view_get_icon_buffer_by_size(item->view, size, scale);
    ky_scene_buffer_set_buffer(item->icon, buffer);
    if (buffer) {
        int inset = (card_size - size) / 2;
        ky_scene_buffer_set_dest_size(item->icon, size, size);
        ky_scene_node_set_position(&item->icon->node, inset, inset);
    }
}

static void update_item_colors(struct switcher_item *item) {
    if (!item->tree) {
        return;
    }
    const struct material_palette *palette = material_theme_palette();
    bool selected = item->index == switcher->current;
    float card[4], foreground[4], focus[4];
    material_color_rgba(selected ? palette->secondary_container : palette->surface_container_highest,
                        card);
    material_color_rgba(selected ? palette->on_secondary_container : palette->on_surface,
                        foreground);
    material_color_rgba(palette->secondary, focus);

    float opacity = item->pressed ? 0.10f : item->hovered ? 0.08f : 0.0f;
    for (int i = 0; i < 3; i++) {
        card[i] += (foreground[i] - card[i]) * opacity;
    }
    ky_scene_rect_set_color(item->focus, focus);
    ky_scene_node_set_enabled(&item->focus->node, selected);
    ky_scene_rect_set_color(item->card, card);
}

static void handle_item_app_id(struct wl_listener *listener, void *data) {
    struct switcher_item *item = wl_container_of(listener, item, view_app_id);
    if (item->tree) {
        update_item_icon(item);
    }
}

static void handle_item_view_unmap(struct wl_listener *listener, void *data) {
    window_switcher_set_enabled(false);
}

static bool add_item(struct view *view) {
    if (!ensure_item_capacity(switcher->item_count + 1)) {
        return false;
    }

    struct switcher_item *item = calloc(1, sizeof(*item));
    if (!item) {
        return false;
    }
    item->switcher = switcher;
    item->view = view;
    item->index = switcher->item_count;
    item->view_unmap.notify = handle_item_view_unmap;
    item->view_app_id.notify = handle_item_app_id;
    wl_signal_add(&view->base.events.unmap, &item->view_unmap);
    wl_signal_add(&view->base.events.app_id, &item->view_app_id);
    switcher->items[switcher->item_count++] = item;
    return true;
}

static bool collect_items(void) {
    struct workspace *workspace = workspace_manager_get_current();
    struct view_proxy *proxy;
    wl_list_for_each(proxy, &workspace->view_proxies, workspace_link) {
        struct view *view = proxy->view;
        if (!view->base.mapped || view->base.role != KYWC_VIEW_ROLE_NORMAL ||
            view->base.skip_switcher || !view_is_activatable(view)) {
            continue;
        }
        if (!add_item(view)) {
            return false;
        }
    }
    return switcher->item_count > 0;
}

/** Arranges icons in up to two rows and keeps the popup within the active output. */
static void calculate_layout(void) {
    const struct kywc_box *screen = &switcher->output->geometry;
    int available_width = fmax(1, screen->width - 4 * POPUP_PADDING);
    int available_height = fmax(1, screen->height - 4 * POPUP_PADDING);
    int columns = (available_width + CARD_GAP) / (CARD_MIN_SIZE + CARD_GAP);
    columns = fmax(1, fmin(MAX_COLUMNS, columns));
    switcher->columns = fmin(columns, switcher->item_count);

    int rows = switcher->item_count > (size_t)switcher->columns ? MAX_ROWS : 1;
    switcher->page_size = switcher->columns * rows;
    int page_height = switcher->item_count > (size_t)switcher->page_size ? PAGE_HEIGHT : 0;
    int gap_width = (switcher->columns - 1) * CARD_GAP;
    int gap_height = (rows - 1) * CARD_GAP;
    int fit_width = (available_width - gap_width) / switcher->columns;
    int fit_height = (available_height - gap_height - page_height) / rows;
    switcher->card_size = fmax(1, fmin(CARD_MAX_SIZE, fmin(fit_width, fit_height)));

    switcher->width = switcher->card_size * switcher->columns + gap_width + 2 * POPUP_PADDING;
    int grid_height = switcher->card_size * rows + gap_height;
    int height = grid_height + page_height + 2 * POPUP_PADDING;
    ky_scene_decoration_set_surface_size(switcher->panel, switcher->width, height);
    ky_scene_node_set_position(&switcher->tree->node,
                               screen->x + (screen->width - switcher->width) / 2,
                               screen->y + (screen->height - height) / 2);
    ky_scene_node_set_position(&switcher->page_label->node, POPUP_PADDING,
                               POPUP_PADDING + grid_height + 4);
}

static void hide_card(struct switcher_item *item) {
    if (!item->tree) {
        return;
    }
    struct ky_scene_tree *tree = item->tree;
    item->tree = NULL;
    ky_scene_node_destroy(&tree->node);
    item->hovered = false;
    item->pressed = false;
}

/** Creates the visible grid cell and centers its existing application icon. */
static void show_card(struct switcher_item *item, int slot) {
    item->tree = ky_scene_tree_create(switcher->tree);
    if (!item->tree) {
        return;
    }
    item->focus = create_rect(item->tree, CARD_RADIUS + FOCUS_WIDTH);
    item->card = create_rect(item->tree, CARD_RADIUS);
    item->icon = ky_scene_buffer_create(item->tree, NULL);
    if (!item->focus || !item->card || !item->icon ||
        !input_event_node_create(&item->tree->node, &item_impl, item_get_root, NULL, item)) {
        hide_card(item);
        return;
    }

    int size = switcher->card_size;
    int stride = size + CARD_GAP;
    int x = POPUP_PADDING + slot % switcher->columns * stride;
    int y = POPUP_PADDING + slot / switcher->columns * stride;
    ky_scene_node_set_position(&item->tree->node, x, y);
    ky_scene_rect_set_size(item->focus, size + 2 * FOCUS_WIDTH, size + 2 * FOCUS_WIDTH);
    ky_scene_node_set_position(&item->focus->node, -FOCUS_WIDTH, -FOCUS_WIDTH);
    ky_scene_rect_set_size(item->card, size, size);

    update_item_icon(item);
    update_item_colors(item);
}

static void update_page_label(void) {
    char text[32] = "";
    if (switcher->item_count > (size_t)switcher->page_size) {
        snprintf(text, sizeof(text), "%d / %zu", switcher->current + 1, switcher->item_count);
    }
    set_label(switcher->page_label, text, switcher->width - 2 * POPUP_PADDING, PAGE_HEIGHT,
              10, material_theme_palette()->on_surface_variant, TEXT_ALIGN_CENTER,
              switcher->output->base.state.scale);
}

static void show_page(int start) {
    if (switcher->page_start >= 0) {
        size_t end = (size_t)switcher->page_start + switcher->page_size;
        for (size_t i = switcher->page_start; i < end && i < switcher->item_count; i++) {
            hide_card(switcher->items[i]);
        }
    }
    switcher->page_start = start;
    size_t end = (size_t)start + switcher->page_size;
    for (size_t i = start; i < end && i < switcher->item_count; i++) {
        show_card(switcher->items[i], i - start);
    }
    update_page_label();
}

static void destroy_items(void) {
    for (size_t i = 0; i < switcher->item_count; i++) {
        struct switcher_item *item = switcher->items[i];
        wl_list_remove(&item->view_unmap.link);
        wl_list_remove(&item->view_app_id.link);
        hide_card(item);
        free(item);
    }
    switcher->item_count = 0;
}

static void handle_output_destroy(struct wl_listener* listener, void* data) {
    window_switcher_set_enabled(false);
}

static bool show_switcher(int direction) {
    switcher->output = input_current_output(input_manager_get_default_seat());
    if (!switcher->output || !collect_items()) {
        destroy_items();
        switcher->output = NULL;
        return false;
    }

    calculate_layout();
    switcher->output_destroy.notify = handle_output_destroy;
    wl_signal_add(&switcher->output->base.events.destroy, &switcher->output_destroy);
    select_index(direction < 0 ? (int)switcher->item_count - 1 : (switcher->item_count > 1 ? 1 : 0));
    ky_scene_node_set_enabled(&switcher->tree->node, true);
    return true;
}

static void hide_switcher(void) {
    ky_scene_node_set_enabled(&switcher->tree->node, false);
    wl_list_remove(&switcher->output_destroy.link);
    wl_list_init(&switcher->output_destroy.link);
    destroy_items();
    switcher->current = -1;
    switcher->page_start = -1;
    ky_scene_buffer_set_buffer(switcher->page_label, NULL);
    switcher->output = NULL;
}

static void window_switcher_set_enabled(bool enabled) {
    if (switcher->enabled == enabled) {
        return;
    }

    struct seat* seat = input_manager_get_default_seat();
    switcher->enabled = enabled;
    if (!enabled) {
        hide_switcher();
        seat_end_pointer_grab(seat, &switcher->pointer_grab);
        seat_end_keyboard_grab(seat, &switcher->keyboard_grab);
        seat_end_touch_grab(seat, &switcher->touch_grab);
        return;
    }

    seat_start_pointer_grab(seat, &switcher->pointer_grab);
    seat_start_keyboard_grab(seat, &switcher->keyboard_grab);
    seat_start_touch_grab(seat, &switcher->touch_grab);
}

static void shortcut_action(struct key_binding* binding, void* data) {
    int direction = *(int*)data;
    if (switcher->enabled) {
        select_index(switcher->current + direction);
        return;
    }

    if (!show_switcher(direction)) {
        return;
    }
    window_switcher_set_enabled(true);
}

static void register_shortcut(const char* keybind, int* direction) {
    if (kywc_key_binding_defaults_disabled()) {
        return;
    }
    struct key_binding* binding = kywc_key_binding_create(keybind, "switch windows");
    if (!binding) {
        return;
    }
    if (!kywc_key_binding_register(binding, KEY_BINDING_TYPE_WINDOW_SWITCHER, shortcut_action,
                                   direction)) {
        kywc_key_binding_destroy(binding);
    }
}

static void apply_colors(void) {
    const struct material_palette *palette = material_theme_palette();
    float surface[4], shadow[4];
    material_color_rgba(palette->surface_container, surface);
    material_color_rgba(palette->shadow, shadow);
    shadow[3] = 0.28f;
    for (int i = 0; i < 3; i++) {
        shadow[i] *= shadow[3];
    }
    ky_scene_decoration_set_surface_color(switcher->panel, surface);
    ky_scene_decoration_set_margin_color(switcher->panel, (float[4]){ 0 },
                                         (float[4]){ 0 }, shadow);
}

static void handle_theme_update(struct wl_listener *listener, void *data) {
    apply_colors();
    if (switcher->enabled) {
        for (size_t i = 0; i < switcher->item_count; i++) {
            struct switcher_item *item = switcher->items[i];
            if (item->tree) {
                update_item_colors(item);
            }
        }
        update_page_label();
    }
}

static void handle_server_destroy(struct wl_listener* listener, void* data) {
    if (switcher->enabled) {
        window_switcher_set_enabled(false);
    }
    wl_list_remove(&switcher->server_destroy.link);
    wl_list_remove(&switcher->theme_update.link);
    ky_scene_node_destroy(&switcher->tree->node);
    free(switcher->items);
    free(switcher);
    switcher = NULL;
}

bool material_window_switcher_create(struct view_manager* view_manager) {
    static int forward = 1;
    static int backward = -1;

    switcher = calloc(1, sizeof(*switcher));
    if (!switcher) {
        return false;
    }

    struct view_layer* layer = view_manager_get_layer(LAYER_SWITCHER, false);
    switcher->tree = ky_scene_tree_create(layer->tree);
    if (!switcher->tree) {
        free(switcher);
        switcher = NULL;
        return false;
    }
    ky_scene_node_set_enabled(&switcher->tree->node, false);
    wl_list_init(&switcher->output_destroy.link);
    switcher->current = -1;
    switcher->page_start = -1;
    switcher->panel = ky_scene_decoration_create(switcher->tree);
    switcher->page_label = ky_scene_buffer_create(switcher->tree, NULL);
    if (!switcher->panel || !switcher->page_label ||
        !input_event_node_create(&switcher->tree->node, &switcher_impl, switcher_get_root,
                                 NULL, switcher)) {
        ky_scene_node_destroy(&switcher->tree->node);
        free(switcher);
        switcher = NULL;
        return false;
    }

    ky_scene_decoration_set_margin(switcher->panel, 0, 0, POPUP_SHADOW, 0, 5);
    ky_scene_decoration_set_shadow_mask(switcher->panel, SHADOW_MASK_ALL);
    ky_scene_decoration_set_round_corner_radius(switcher->panel,
        (int[4]){ POPUP_RADIUS, POPUP_RADIUS, POPUP_RADIUS, POPUP_RADIUS });
    apply_colors();

    switcher->pointer_grab = (struct seat_pointer_grab){
        .interface = &pointer_grab_impl,
        .data = switcher,
    };
    switcher->keyboard_grab = (struct seat_keyboard_grab){
        .interface = &keyboard_grab_impl,
        .data = switcher,
    };
    switcher->touch_grab = (struct seat_touch_grab){
        .interface = &touch_grab_impl,
        .data = switcher,
    };

    switcher->theme_update.notify = handle_theme_update;
    wl_list_init(&switcher->theme_update.link);
    material_theme_add_update_listener(&switcher->theme_update);
    switcher->server_destroy.notify = handle_server_destroy;
    server_add_destroy_listener(view_manager->server, &switcher->server_destroy);

    register_shortcut("Alt+Tab", &forward);
    /* Shift+Tab is reported by xkbcommon as ISO_Left_Tab. */
    register_shortcut("Alt+Shift+ISO_Left_Tab", &backward);
    return true;
}
