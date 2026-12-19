// SPDX-FileCopyrightText: 2023 KylinSoft Co., Ltd.
//
// SPDX-License-Identifier: GPL-1.0-or-later

#define _POSIX_C_SOURCE 200809L
#include <stdlib.h>
#include <string.h>

#include <wlr/backend/libinput.h>
#include <wlr/backend/session.h>
#include <wlr/types/wlr_cursor.h>
#include <wlr/types/wlr_keyboard_shortcuts_inhibit_v1.h>
#include <wlr/types/wlr_pointer.h>
#include <wlr/types/wlr_pointer_constraints_v1.h>
#include <wlr/types/wlr_pointer_gestures_v1.h>
#include <wlr/types/wlr_relative_pointer_v1.h>
#include <wlr/types/wlr_seat.h>
#include <wlr/types/wlr_tablet_tool.h>
#include <wlr/types/wlr_virtual_keyboard_v1.h>
#include <wlr/types/wlr_virtual_pointer_v1.h>

#include <kywc/identifier.h>
#include <kywc/log.h>

#include "input/input.h"
#include "input/seat.h"
#include "input_p.h"
#include "output.h"
#include "server.h"

static struct input_manager *input_manager = NULL;

void input_rebase_all_cursor(void)
{
    struct seat *seat;
    wl_list_for_each(seat, &input_manager->seats, link) {
        cursor_rebase(seat->cursor);
    }
}

static void keymap_rules_finish(struct keymap_rules *rules)
{
    free((void *)rules->xkb_rules);
    free((void *)rules->xkb_model);
    free((void *)rules->xkb_layout);
    free((void *)rules->xkb_variant);
    free((void *)rules->xkb_options);
}

void input_set_all_cursor(const char *cursor_theme, uint32_t cursor_size)
{
    struct seat *seat;
    wl_list_for_each(seat, &input_manager->seats, link) {
        seat_set_cursor(seat, cursor_theme, cursor_size);
    }
}

void input_add_new_listener(struct wl_listener *listener)
{
    wl_signal_add(&input_manager->events.new_input, listener);
}

static void handle_server_destroy(struct wl_listener *listener, void *data)
{
    wl_list_remove(&input_manager->server_destroy.link);

    struct seat *seat, *seat_tmp;
    wl_list_for_each_safe(seat, seat_tmp, &input_manager->seats, link) {
        seat_destroy(seat);
    }

    struct input_keymap *keymap, *keymap_tmp;
    wl_list_for_each_safe(keymap, keymap_tmp, &input_manager->keymaps, link) {
        wl_list_remove(&keymap->link);
        xkb_keymap_unref(keymap->keymap);
        keymap_rules_finish(&keymap->rules);
        free(keymap);
    }
    queue_fence_finish(&input_manager->fence);

    free(input_manager);
    input_manager = NULL;
}

static void input_clear_mapped_output(struct input *input)
{
    /* current mapped output is being off or destroyed */
    struct input_state state = input->state;
    state.mapped_to_output = NULL;

    if (input->prop.type == WLR_INPUT_DEVICE_TOUCH) {
        struct kywc_output *primary = kywc_output_get_primary();
        /* if it is primary, map to NULL and listen for primary change to remap */
        /* otherwise, map to the primary */
        if (!primary || primary->destroying) {
            if (wl_list_empty(&input->primary_output.link)) {
                kywc_output_add_primary_listener(&input->primary_output);
            }
        } else {
            state.mapped_to_output = primary->name;
        }
    }

    input_set_state(input, &state);
}

static void handle_primary_output(struct wl_listener *listener, void *data)
{
    struct input *input = wl_container_of(listener, input, primary_output);
    struct input_state state = input->state;

    struct kywc_output *primary = data;
    if (!primary || primary->destroying) {
        return;
    }
    wl_list_remove(&input->primary_output.link);
    wl_list_init(&input->primary_output.link);
    state.mapped_to_output = primary->name;
    input_set_state(input, &state);
}

static void input_detach_viewport(struct input *input)
{
    wl_list_remove(&input->viewport.link);
    wl_list_init(&input->viewport.link);
    wl_list_remove(&input->mapped_scene_destroy.link);
    wl_list_init(&input->mapped_scene_destroy.link);
}

static void handle_mapped_scene_destroy(struct wl_listener *listener, void *data)
{
    struct input *input = wl_container_of(listener, input, mapped_scene_destroy);
    /* Output disable/destroy can arrive after its scene output is freed.
     * Detach while the signal heads are still alive, not during remapping. */
    input_detach_viewport(input);
}

static void handle_mapped_output_disable(struct wl_listener *listener, void *data)
{
    struct input *input = wl_container_of(listener, input, mapped_output_disable);
    input_clear_mapped_output(input);
}

static void handle_mapped_output_viewport(struct wl_listener *listener, void *data)
{
    struct input *input = wl_container_of(listener, input, viewport);
    struct wlr_cursor *wlr_cursor = input->seat->cursor->wlr_cursor;
    struct output *output = output_from_kywc_output(input->mapped_output);
    if (output->scene_output->viewport.has_src) {
        wlr_cursor_map_input_to_region(wlr_cursor, input->wlr_input,
                                       &output->scene_output->viewport.src);
    } else {
        wlr_cursor_map_input_to_output(wlr_cursor, input->wlr_input, output->wlr_output);
    }
}

static void input_destroy(struct input *input)
{
    /* Tell the user the name of the removed device. */
    input_notify_destroy(input);

    wl_signal_emit_mutable(&input->events.destroy, NULL);

    wl_list_remove(&input->link);
    wl_list_remove(&input->mapped_output_disable.link);
    wl_list_remove(&input->primary_output.link);
    input_detach_viewport(input);

    kywc_log(KYWC_DEBUG, "input device %s destroy", input->name);

    if (input->seat) {
        seat_remove_input(input);
    }

    free((void *)input->name);
    free(input);
}

static void handle_input_destroy(struct wl_listener *listener, void *data)
{
    struct input *input = wl_container_of(listener, input, destroy);

    wl_list_remove(&input->destroy.link);

    input_destroy(input);
}

static void input_get_ids(struct wlr_input_device *device, unsigned int *vendor, unsigned int *product)
{
    *vendor = *product = 0;
    if (wlr_input_device_is_libinput(device)) {
        struct libinput_device *libinput = wlr_libinput_get_device_handle(device);
        *vendor = libinput_device_get_id_vendor(libinput);
        *product = libinput_device_get_id_product(libinput);
    } else if (device->type == WLR_INPUT_DEVICE_TABLET) {
        struct wlr_tablet *tablet = wlr_tablet_from_input_device(device);
        *vendor = tablet->usb_vendor_id;
        *product = tablet->usb_product_id;
    }
}

static void input_get_prop(struct input *input, struct input_prop *prop)
{
    struct wlr_input_device *wlr_input = input->wlr_input;

    input->prop.type = wlr_input->type;
    input_get_ids(wlr_input, &input->prop.vendor, &input->prop.product);
    input->prop.is_virtual = strncmp(input->name, "V_", 2) == 0;
    input->prop.support_mapped_to_output = wlr_input->type == WLR_INPUT_DEVICE_POINTER ||
                                           wlr_input->type == WLR_INPUT_DEVICE_TOUCH ||
                                           wlr_input->type == WLR_INPUT_DEVICE_TABLET;

    if (input->device) {
        libinput_get_prop(input, prop);
    }
}

static void input_get_state(struct input *input, struct input_state *state)
{
    struct wlr_input_device *wlr_input = input->wlr_input;

    state->seat = input->seat ? input->seat->name : NULL;
    state->mapped_to_output = input->mapped_output ? input->mapped_output->name : NULL;

    state->scroll_factor = input->state.scroll_factor > 0 ? input->state.scroll_factor
                                                          : input->default_state.scroll_factor;
    state->double_click_time = input->state.double_click_time > 0
                                   ? input->state.double_click_time
                                   : input->default_state.double_click_time;

    if (input->prop.type == WLR_INPUT_DEVICE_KEYBOARD) {
        struct wlr_keyboard *wlr_keyboard = wlr_keyboard_from_input_device(wlr_input);
        state->repeat_rate = wlr_keyboard->repeat_info.rate;
        state->repeat_delay = wlr_keyboard->repeat_info.delay;
    }

    if (input->device) {
        libinput_get_state(input, state);
    }
}

static void input_get_default_state(struct input *input, struct input_state *state)
{
    state->seat = NULL;
    state->mapped_to_output = NULL;

    state->scroll_factor = 1.0;
    state->double_click_time = DEFAULT_DOUBLE_CLICK_TIME;

    if (input->prop.type == WLR_INPUT_DEVICE_KEYBOARD) {
        state->repeat_rate = 25;
        state->repeat_delay = 600;
    }

    if (input->device) {
        libinput_get_default_state(input, state);
    }

    /* enable tap-to-click by default on touchpads,
     * so that a tap simulates a left click and a two-finger tap simulates a right click */
    if (input->prop.tap_finger_count > 0) {
        state->tap_to_click = true;
        /* natural scrolling is the expected default on touchpads */
        if (input->prop.has_natural_scroll) {
            state->natural_scroll = true;
        }
    }
}

static void input_set_name(struct input *input, const char *name)
{
    static int index = 0;
    input->name = name;

    struct input *device;
    wl_list_for_each(device, &input_manager->inputs, link) {
        if (strcmp(device->name, name) == 0) {
            input->name = kywc_identifier_generate("%s_%d", name, ++index);
            free((void *)name);
            return;
        }
    }
}

static struct input *input_create(const char *name, struct wlr_input_device *wlr_input)
{
    struct input *input = calloc(1, sizeof(struct input));
    if (!input) {
        return NULL;
    }

    input->wlr_input = wlr_input;
    wlr_input->data = input;
    input_set_name(input, name);

    input->manager = input_manager;
    wl_signal_init(&input->events.destroy);
    wl_list_insert(&input_manager->inputs, &input->link);

    input->mapped_output_disable.notify = handle_mapped_output_disable;
    input->primary_output.notify = handle_primary_output;
    input->viewport.notify = handle_mapped_output_viewport;
    input->mapped_scene_destroy.notify = handle_mapped_scene_destroy;
    wl_list_init(&input->mapped_output_disable.link);
    wl_list_init(&input->primary_output.link);
    wl_list_init(&input->viewport.link);
    wl_list_init(&input->mapped_scene_destroy.link);

    if (wlr_input_device_is_libinput(wlr_input)) {
        input->device = wlr_libinput_get_device_handle(wlr_input);
    }

    input_get_prop(input, &input->prop);
    input_get_default_state(input, &input->default_state);
    input_get_state(input, &input->state);

    struct input_state state = input->state;
    /* enable tap-to-click by default on touchpads unless explicitly configured,
     * a tap simulates a left click and a two-finger tap simulates a right click */
    if (input->prop.tap_finger_count > 0) {
        state.tap_to_click = input->default_state.tap_to_click;
        if (input->prop.has_natural_scroll) {
            state.natural_scroll = input->default_state.natural_scroll;
        }
    }
    bool found = input_read_config(input, &state);
    if (!found) {
        // keep default
    }

    // map touch screen to primary output by default
    if (input->prop.type == WLR_INPUT_DEVICE_TOUCH && !state.mapped_to_output) {
        struct kywc_output *primary = kywc_output_get_primary();
        if (primary) {
            state.mapped_to_output = primary->name;
        }
    }

    /* a nested session has one pointer for each output window */
    if (input->prop.type == WLR_INPUT_DEVICE_POINTER && !state.mapped_to_output) {
        state.mapped_to_output = wlr_pointer_from_input_device(wlr_input)->output_name;
    }

    input_set_state(input, &state);

    wl_signal_emit_mutable(&input_manager->events.new_input, input);

    if (kywc_log_get_level() == KYWC_DEBUG) {
        kywc_log(KYWC_DEBUG, "input device %s create", input->name);
        input_prop_and_state_debug(input);
    }

    /* Tell the user the name of the added device. */
    input_notify_create(input);

    return input;
}

static void handle_new_input(struct wl_listener *listener, void *data)
{
    struct wlr_input_device *wlr_input = data;

    unsigned int vendor, product;
    input_get_ids(wlr_input, &vendor, &product);
    const char *name = kywc_identifier_generate("%d:%d:%d:%s", wlr_input->type, vendor,
                                                product, (wlr_input->name ? wlr_input->name : "unnamed"));

    struct input *input = input_create(name, wlr_input);
    if (!input) {
        return;
    }

    input->destroy.notify = handle_input_destroy;
    wl_signal_add(&wlr_input->events.destroy, &input->destroy);
}

static void handle_new_virtual_pointer(struct wl_listener *listener, void *data)
{
    struct wlr_virtual_pointer_v1_new_pointer_event *event = data;
    struct wlr_virtual_pointer_v1 *pointer = event->new_pointer;
    struct wlr_input_device *wlr_input = &pointer->pointer.base;

    const char *name = kywc_identifier_generate("V_%s", (wlr_input->name ? wlr_input->name : "unnamed"));

    struct input *input = input_create(name, wlr_input);
    if (!input) {
        return;
    }

    /* apply suggested seat and output */
    if (event->suggested_seat || event->suggested_output) {
        struct input_state state = input->state;
        if (event->suggested_seat) {
            state.seat = event->suggested_seat->name;
        }
        if (event->suggested_output) {
            state.mapped_to_output = event->suggested_output->name;
        }
        input_set_state(input, &state);
    }

    input->destroy.notify = handle_input_destroy;
    wl_signal_add(&wlr_input->events.destroy, &input->destroy);
}

static void handle_new_virtual_keyboard(struct wl_listener *listener, void *data)
{
    struct wlr_virtual_keyboard_v1 *keyboard = data;
    struct wlr_input_device *wlr_input = &keyboard->keyboard.base;

    const char *name = kywc_identifier_generate("V_%s", (wlr_input->name ? wlr_input->name : "unnamed"));

    struct input *input = input_create(name, wlr_input);
    if (!input) {
        return;
    }

    /* apply keyboard seat */
    if (strcmp(input->seat->name, keyboard->seat->name)) {
        struct input_state state = input->state;
        state.seat = keyboard->seat->name;
        input_set_state(input, &state);
    }

    input->destroy.notify = handle_input_destroy;
    wl_signal_add(&wlr_input->events.destroy, &input->destroy);
}

uint32_t input_manager_for_each_seat(seat_iterator_func_t iterator, void *data)
{
    uint32_t index = 0;
    struct seat *seat;
    wl_list_for_each(seat, &input_manager->seats, link) {
        if (iterator(seat, index++, data)) {
            break;
        }
    }
    return index;
}

static void handle_keyboard_shortcuts_inhibitor_destroy(struct wl_listener *listener, void *data)
{
    struct seat_keyboard_shortcuts_inhibitor *shortcuts_inhibitor =
        wl_container_of(listener, shortcuts_inhibitor, destroy);

    wl_list_remove(&shortcuts_inhibitor->link);
    wl_list_remove(&shortcuts_inhibitor->destroy.link);
    free(shortcuts_inhibitor);
}

static void handle_new_shortcuts_inhibitor(struct wl_listener *listener, void *data)
{
    struct wlr_keyboard_shortcuts_inhibitor_v1 *inhibitor = data;

    struct seat_keyboard_shortcuts_inhibitor *shortcuts_inhibitor =
        calloc(1, sizeof(struct seat_keyboard_shortcuts_inhibitor));
    if (!shortcuts_inhibitor) {
        return;
    }

    shortcuts_inhibitor->inhibitor = inhibitor;
    shortcuts_inhibitor->destroy.notify = handle_keyboard_shortcuts_inhibitor_destroy;
    wl_signal_add(&inhibitor->events.destroy, &shortcuts_inhibitor->destroy);

    struct seat *seat = seat_from_wlr_seat(inhibitor->seat);
    wl_list_insert(&seat->keyboard_shortcuts_inhibitors, &shortcuts_inhibitor->link);

    wlr_keyboard_shortcuts_inhibitor_v1_activate(inhibitor);
}

static void handle_new_pointer_constraint(struct wl_listener *listener, void *data)
{
    struct wlr_pointer_constraint_v1 *constraint = data;
    struct seat *seat = seat_from_wlr_seat(constraint->seat);
    cursor_constraint_create(seat->cursor, constraint);
}

static struct xkb_keymap *get_or_create_keymap(struct keymap_rules *rules)
{
    struct input_keymap *keymap;
    wl_list_for_each(keymap, &input_manager->keymaps, link) {
        if (!keyboard_check_keymap_rules(&keymap->rules, rules)) {
            return keymap->keymap;
        }
    }

    keymap = calloc(1, sizeof(*keymap));
    if (!keymap) {
        return NULL;
    }
    keymap->keymap = keyboard_compile_keymap(rules);
    if (!keymap->keymap) {
        free(keymap);
        return NULL;
    }

    keymap->rules = (struct keymap_rules){
        .xkb_rules = rules->xkb_rules ? strdup(rules->xkb_rules) : NULL,
        .xkb_model = rules->xkb_model ? strdup(rules->xkb_model) : NULL,
        .xkb_layout = rules->xkb_layout ? strdup(rules->xkb_layout) : NULL,
        .xkb_variant = rules->xkb_variant ? strdup(rules->xkb_variant) : NULL,
        .xkb_options = rules->xkb_options ? strdup(rules->xkb_options) : NULL,
    };
    wl_list_insert(&input_manager->keymaps, &keymap->link);

    return keymap->keymap;
}

static void compile_keymap(void *job, void *gdata, int index)
{
    struct keymap_rules rules = { 0 };
    get_or_create_keymap(&rules);
}

static void handle_input_backend_destroy(struct wl_listener *listener, void *data)
{
    wl_list_remove(&input_manager->new_input.link);
    wl_list_init(&input_manager->new_input.link);
    wl_list_remove(&input_manager->backend_destroy.link);
    wl_list_init(&input_manager->backend_destroy.link);
}

static void handle_display_destroy(struct wl_listener *listener, void *data)
{
    wl_list_remove(&input_manager->display_destroy.link);
    wl_list_remove(&input_manager->new_input.link);
    wl_list_remove(&input_manager->backend_destroy.link);
    wl_list_remove(&input_manager->new_virtual_pointer.link);
    wl_list_remove(&input_manager->new_virtual_keyboard.link);
    wl_list_remove(&input_manager->new_shortcuts_inhibit.link);
    wl_list_remove(&input_manager->new_pointer_constraint.link);
}

struct input_manager *input_manager_create(struct server *server)
{
    input_manager = calloc(1, sizeof(struct input_manager));
    if (!input_manager) {
        return NULL;
    }

    input_manager->server = server;
    input_manager->display_destroy.notify = handle_display_destroy;
    wl_display_add_destroy_listener(server->display, &input_manager->display_destroy);
    wl_list_init(&input_manager->seats);
    wl_list_init(&input_manager->inputs);
    wl_signal_init(&input_manager->events.new_input);
    wl_signal_init(&input_manager->events.new_seat);

    input_manager->server_destroy.notify = handle_server_destroy;
    server_add_destroy_listener(server, &input_manager->server_destroy);

    wl_list_init(&input_manager->keymaps);
    queue_fence_init(&input_manager->fence);
    if (!queue_add_job(server->queue, input_manager, &input_manager->fence, compile_keymap, NULL)) {
        compile_keymap(input_manager, server, -1);
    }

    input_manager->new_input.notify = handle_new_input;
    wl_signal_add(&server->backend->events.new_input, &input_manager->new_input);
    input_manager->backend_destroy.notify = handle_input_backend_destroy;
    wl_signal_add(&server->backend->events.destroy, &input_manager->backend_destroy);

    input_manager->virtual_pointer = wlr_virtual_pointer_manager_v1_create(server->display);
    input_manager->new_virtual_pointer.notify = handle_new_virtual_pointer;
    wl_signal_add(&input_manager->virtual_pointer->events.new_virtual_pointer,
                  &input_manager->new_virtual_pointer);

    input_manager->virtual_keyboard = wlr_virtual_keyboard_manager_v1_create(server->display);
    input_manager->new_virtual_keyboard.notify = handle_new_virtual_keyboard;
    wl_signal_add(&input_manager->virtual_keyboard->events.new_virtual_keyboard,
                  &input_manager->new_virtual_keyboard);

    input_manager->pointer_gestures = wlr_pointer_gestures_v1_create(server->display);
    input_manager->relative_pointer = wlr_relative_pointer_manager_v1_create(server->display);

    input_manager->shortcuts_inhibit = wlr_keyboard_shortcuts_inhibit_v1_create(server->display);
    input_manager->new_shortcuts_inhibit.notify = handle_new_shortcuts_inhibitor;
    wl_signal_add(&input_manager->shortcuts_inhibit->events.new_inhibitor,
                  &input_manager->new_shortcuts_inhibit);

    input_manager->pointer_constraints = wlr_pointer_constraints_v1_create(server->display);
    input_manager->new_pointer_constraint.notify = handle_new_pointer_constraint;
    wl_signal_add(&input_manager->pointer_constraints->events.new_constraint,
                  &input_manager->new_pointer_constraint);

    cursor_shape_manager_create(input_manager);
    pointer_warp_manager_create(input_manager);

    input_manager_config_init(input_manager);
    selection_manager_create(input_manager);
    input_monitor_create(input_manager);
    bindings_create(input_manager);
    emergency_term_binding_create(input_manager);
    input_method_manager_create(input_manager);

    touch_manager_create(input_manager);
    tablet_manager_create(input_manager);

    kde_keystate_manager_create(input_manager);
    transient_seat_manager_create(input_manager);

    idle_manager_create(server);
    idle_inhibit_manager_create(server);

    /* create the default seat */
    input_manager->default_seat = seat_create(input_manager, "seat0");
    input_manager->bind_seat = input_set_seat;

    /* wl_seat global must be advertised before the selection related ones */
    selection_manager_create_globals(input_manager);
    hyprland_global_shortcuts_create(input_manager);
    hyprland_focus_grab_manager_create(input_manager);
    vicinae_hotkey_manager_create(input_manager);
    xx_hotkey_manager_create(input_manager);
#if HAVE_LIBEIS
    hyprland_input_capture_manager_create(input_manager);
#endif

    return input_manager;
}

void input_set_seat(struct input *input, const char *seat)
{
    struct seat *target = seat_by_name(seat);
    if (target && target->is_ai) {
        return;
    }

    /* already have attached to seat */
    if (input->seat) {
        if (!strcmp(seat, input->seat->name)) {
            return;
        } else {
            /* remove from prev seat */
            seat_remove_input(input);
        }
    }

    input->seat = target;
    /* create a new seat */
    if (!input->seat) {
        input->seat = seat_create(input_manager, seat);
    }
    seat_add_input(input->seat, input);
}

static bool _input_set_state(struct input *input, struct input_state *state)
{
    struct wlr_input_device *wlr_input = input->wlr_input;

    /* config keyboard with input state */
    if (input->prop.type == WLR_INPUT_DEVICE_KEYBOARD) {
        struct wlr_keyboard *wlr_keyboard = wlr_keyboard_from_input_device(wlr_input);
        bool keymap_changed = !wlr_keyboard->keymap ||
                              keyboard_check_keymap_rules(&input->state.rules, &state->rules);
        bool repeat_info_changed = wlr_keyboard->repeat_info.rate != state->repeat_rate ||
                                   wlr_keyboard->repeat_info.delay != state->repeat_delay;

        /* we need remove this input and add later */
        if (!input->prop.is_virtual && wlr_keyboard->group &&
            (keymap_changed || repeat_info_changed)) {
            kywc_log(KYWC_DEBUG, "input %s is removed and be added later", input->name);
            seat_remove_input(input);
        }

        if (keymap_changed) {
            queue_fence_wait(&input_manager->fence);
            struct xkb_keymap *keymap = get_or_create_keymap(&state->rules);
            wlr_keyboard_set_keymap(wlr_keyboard, keymap);
        }
        if (repeat_info_changed) {
            wlr_keyboard_set_repeat_info(wlr_keyboard, state->repeat_rate, state->repeat_delay);
        }
    }

    input->state.scroll_factor = state->scroll_factor;
    input->state.double_click_time = state->double_click_time;

    /* choose a suitable seat, add the input device to the seat */
    input_manager->bind_seat(input, state->seat ? state->seat : "seat0");

    if (input->prop.support_mapped_to_output) {
        struct kywc_output *mapped_output = NULL;
        if (state->mapped_to_output) {
            mapped_output = kywc_output_by_name(state->mapped_to_output);
        }

        struct wlr_cursor *wlr_cursor = input->seat->cursor->wlr_cursor;
        struct wlr_output *wlr_output =
            mapped_output ? output_from_kywc_output(mapped_output)->wlr_output : NULL;
        wlr_cursor_map_input_to_output(wlr_cursor, wlr_input, wlr_output);
        input->mapped_output = mapped_output;
    }

    if (input->prop.type == WLR_INPUT_DEVICE_KEYBOARD) {
        input->state.rules = state->rules;
    }

    if (input->device) {
        return libinput_set_state(input, state);
    }

    return true;
}

bool input_set_state(struct input *input, struct input_state *state)
{
    struct kywc_output *old_mapped_output = input->mapped_output;

    bool success = _input_set_state(input, state);
    /* update state anyway */
    input_get_state(input, &input->state);

    if (old_mapped_output != input->mapped_output) {
        wl_list_remove(&input->mapped_output_disable.link);
        input_detach_viewport(input);
        wl_list_init(&input->mapped_output_disable.link);

        if (input->mapped_output) {
            struct output *output = output_from_kywc_output(input->mapped_output);
            wl_signal_add(&output->events.disable, &input->mapped_output_disable);

            struct ky_scene_output *scene_output = output->scene_output;
            if (scene_output && scene_output->viewport.has_src) {
                wlr_cursor_map_input_to_region(input->seat->cursor->wlr_cursor, input->wlr_input,
                                               &output->scene_output->viewport.src);
            }
            if (scene_output) {
                wl_signal_add(&scene_output->events.viewport, &input->viewport);
                wl_signal_add(&scene_output->events.destroy, &input->mapped_scene_destroy);
            }

            if (output != input_current_output(input->seat)) {
                cursor_move_to_output_center(input->seat->cursor, input->mapped_output);
            }
        }
    }

    if (!input->prop.is_virtual) {
        input_write_config(input);
    }
    return success;
}

struct input *input_by_name(const char *name)
{
    struct input *input;
    wl_list_for_each(input, &input_manager->inputs, link) {
        if (!strcmp(input->name, name)) {
            return input;
        }
    }

    return NULL;
}

void input_manager_for_each_input(input_iterator_func_t iterator, void *data)
{
    if (!input_manager) {
        return;
    }
    struct input *input, *tmp;
    wl_list_for_each_safe(input, tmp, &input_manager->inputs, link) {
        if (iterator(input, data)) {
            return;
        }
    }
}

struct input *input_from_wlr_input(struct wlr_input_device *wlr_input)
{
    return wlr_input->data;
}

struct seat *input_manager_get_default_seat(void)
{
    return input_manager->default_seat;
}

struct output *input_current_output(struct seat *seat)
{
    struct wlr_output *wlr_output =
        wlr_output_layout_output_at(seat->layout, seat->cursor->lx, seat->cursor->ly);
    return wlr_output ? output_from_wlr_output(wlr_output) : NULL;
}

void input_manager_switch_vt(unsigned vt)
{
    struct server *server = input_manager->server;
    if (server->vtnr == vt) {
        return;
    }

    struct wlr_session *session = server->session;
    if (session) {
        server->active = false;
        if (!wlr_session_change_vt(session, vt)) {
            server->active = true;
        }
    }
}

struct seat *seat_by_name(const char *seat_name)
{
    struct seat *seat;
    wl_list_for_each(seat, &input_manager->seats, link) {
        if (strcmp(seat->name, seat_name) == 0) {
            return seat;
        }
    }
    return NULL;
}

void seat_add_new_listener(struct wl_listener *listener)
{
    wl_signal_add(&input_manager->events.new_seat, listener);
}
