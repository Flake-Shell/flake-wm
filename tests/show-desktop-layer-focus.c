// SPDX-License-Identifier: GPL-3.0-or-later

#include <assert.h>

/* Exercise the real selection helper and focus entry point without a compositor. */
#include "../src/view/wlr_layer_shell.c"

struct test_context {
    struct wlr_layer_shell_manager manager;
    struct output outputs[2];
    struct layer_output layer_outputs[2];
};

struct test_layer {
    struct layer_shell shell;
    struct wlr_layer_surface_v1 layer_surface;
    struct wlr_surface surface;
};

static struct kywc_output *cursor_output;
static struct kywc_output *primary_output;

struct kywc_output *kywc_output_at_point(double lx, double ly)
{
    (void)lx;
    (void)ly;
    return cursor_output;
}

struct kywc_output *kywc_output_get_primary(void)
{
    return primary_output;
}

bool wlr_seat_keyboard_has_grab(struct wlr_seat *seat)
{
    return seat->keyboard_state.grab != seat->keyboard_state.default_grab;
}

void seat_focus_surface(struct seat *seat, struct wlr_surface *surface)
{
    seat->wlr_seat->keyboard_state.focused_surface = surface;
}

static void init_context(struct test_context *context)
{
    manager = &context->manager;
    wl_list_init(&manager->outputs);
    for (int i = 0; i < 2; i++) {
        struct layer_output *output = &context->layer_outputs[i];
        output->output = &context->outputs[i];
        wl_list_insert(manager->outputs.prev, &output->link);
        for (int layer = 0; layer < 4; layer++) {
            wl_list_init(&output->shells[layer]);
        }
    }
    cursor_output = &context->outputs[1].base;
    primary_output = &context->outputs[0].base;
}

static void add_layer(struct test_context *context, struct test_layer *layer, int output,
                      char *namespace, uint32_t level)
{
    layer->surface.mapped = true;
    layer->layer_surface.surface = &layer->surface;
    layer->layer_surface.namespace = namespace;
    layer->layer_surface.current.layer = level;
    layer->layer_surface.current.keyboard_interactive =
        ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_ON_DEMAND;
    layer->shell.layer_surface = &layer->layer_surface;
    wl_list_insert(&context->layer_outputs[output].shells[level], &layer->shell.link);
}

static void test_icons_priority(void)
{
    struct test_context context = { 0 };
    struct test_layer wallpaper = { 0 }, bottom = { 0 }, similar_name = { 0 };
    struct test_layer primary_icons = { 0 }, cursor_icons = { 0 };
    init_context(&context);
    add_layer(&context, &wallpaper, 1, "wallpaper", ZWLR_LAYER_SHELL_V1_LAYER_BACKGROUND);
    add_layer(&context, &bottom, 1, "other-bottom", ZWLR_LAYER_SHELL_V1_LAYER_BOTTOM);
    add_layer(&context, &similar_name, 1, "dde-shell/desktop-icons-menu",
              ZWLR_LAYER_SHELL_V1_LAYER_BOTTOM);
    add_layer(&context, &primary_icons, 0, "dde-shell/desktop-icons",
              ZWLR_LAYER_SHELL_V1_LAYER_BOTTOM);

    /* Exact icon namespace on another output beats every local fallback. */
    assert(layer_shell_find_desktop(&manager->outputs, cursor_output) ==
           &primary_icons.layer_surface);

    add_layer(&context, &cursor_icons, 1, "dde-shell/desktop-icons",
              ZWLR_LAYER_SHELL_V1_LAYER_BOTTOM);
    assert(layer_shell_find_desktop(&manager->outputs, cursor_output) ==
           &cursor_icons.layer_surface);
    assert(layer_shell_find_desktop(&manager->outputs, primary_output) ==
           &primary_icons.layer_surface);
}

static void test_ineligible_surfaces(void)
{
    struct test_context context = { 0 };
    struct test_layer disabled = { 0 }, unmapped = { 0 }, icons = { 0 };
    struct test_layer top = { 0 }, overlay = { 0 };
    init_context(&context);
    add_layer(&context, &icons, 0, "dde-shell/desktop-icons", ZWLR_LAYER_SHELL_V1_LAYER_BOTTOM);
    add_layer(&context, &disabled, 1, "dde-shell/desktop-icons", ZWLR_LAYER_SHELL_V1_LAYER_BOTTOM);
    disabled.layer_surface.current.keyboard_interactive =
        ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_NONE;
    add_layer(&context, &unmapped, 1, "dde-shell/desktop-icons", ZWLR_LAYER_SHELL_V1_LAYER_BOTTOM);
    unmapped.surface.mapped = false;
    add_layer(&context, &top, 1, "panel", ZWLR_LAYER_SHELL_V1_LAYER_TOP);
    add_layer(&context, &overlay, 1, "notifications", ZWLR_LAYER_SHELL_V1_LAYER_OVERLAY);

    assert(layer_shell_find_desktop(&manager->outputs, cursor_output) == &icons.layer_surface);
    icons.surface.mapped = false;
    assert(layer_shell_find_desktop(&manager->outputs, cursor_output) == NULL);
}

static void test_fallback_layers(void)
{
    struct test_context context = { 0 };
    struct test_layer bottom = { 0 }, background = { 0 }, icons = { 0 };
    init_context(&context);
    add_layer(&context, &bottom, 0, "legacy-desktop", ZWLR_LAYER_SHELL_V1_LAYER_BOTTOM);
    add_layer(&context, &background, 1, NULL, ZWLR_LAYER_SHELL_V1_LAYER_BACKGROUND);

    assert(layer_shell_find_desktop(&manager->outputs, cursor_output) == &background.layer_surface);
    assert(layer_shell_find_desktop(&manager->outputs, primary_output) == &bottom.layer_surface);
    add_layer(&context, &icons, 1, "dde-shell/desktop-icons", ZWLR_LAYER_SHELL_V1_LAYER_BOTTOM);
    icons.layer_surface.current.keyboard_interactive =
        ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_NONE;
    background.surface.mapped = false;
    assert(layer_shell_find_desktop(&manager->outputs, cursor_output) == &bottom.layer_surface);
    bottom.layer_surface.current.keyboard_interactive =
        ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_NONE;
    assert(layer_shell_find_desktop(&manager->outputs, cursor_output) == NULL);
}

static void test_focus_delivery(void)
{
    struct test_context context = { 0 };
    struct test_layer primary_icons = { 0 }, cursor_icons = { 0 };
    struct wlr_seat_keyboard_grab grab = { 0 };
    struct wlr_seat wlr_seat = { 0 };
    struct cursor cursor = { .lx = 1920, .ly = 100 };
    struct seat seat = { .wlr_seat = &wlr_seat, .cursor = &cursor };
    init_context(&context);
    wlr_seat.keyboard_state.default_grab = &grab;
    wlr_seat.keyboard_state.grab = &grab;

    assert(!wlr_layer_shell_focus_desktop(&seat));
    assert(wlr_seat.keyboard_state.focused_surface == NULL);
    add_layer(&context, &primary_icons, 0, "dde-shell/desktop-icons",
              ZWLR_LAYER_SHELL_V1_LAYER_BOTTOM);
    add_layer(&context, &cursor_icons, 1, "dde-shell/desktop-icons",
              ZWLR_LAYER_SHELL_V1_LAYER_BOTTOM);

    /* The dialog keeps focus until the grab ends, even with desktop icons mapped. */
    struct wlr_surface dialog = { 0 };
    struct wlr_seat_keyboard_grab exclusive = { 0 };
    wlr_seat.keyboard_state.focused_surface = &dialog;
    wlr_seat.keyboard_state.grab = &exclusive;
    assert(!wlr_layer_shell_focus_desktop(&seat));
    assert(wlr_seat.keyboard_state.focused_surface == &dialog);
    assert(wlr_seat.keyboard_state.grab == &exclusive);
    wlr_seat.keyboard_state.grab = &grab;

    struct seat_keyboard_grab menu = { 0 };
    seat.keyboard_grab = &menu;
    assert(!wlr_layer_shell_focus_desktop(&seat));
    assert(wlr_seat.keyboard_state.focused_surface == &dialog);
    seat.keyboard_grab = NULL;

    assert(wlr_layer_shell_focus_desktop(&seat));
    assert(wlr_seat.keyboard_state.focused_surface == &cursor_icons.surface);
    assert(wlr_seat.keyboard_state.grab == &grab);

    cursor_output = NULL;
    assert(wlr_layer_shell_focus_desktop(&seat));
    assert(wlr_seat.keyboard_state.focused_surface == &primary_icons.surface);

    seat.cursor = NULL;
    primary_output = &context.outputs[1].base;
    assert(wlr_layer_shell_focus_desktop(&seat));
    assert(wlr_seat.keyboard_state.focused_surface == &cursor_icons.surface);

    primary_output = NULL;
    cursor_icons.surface.mapped = false;
    assert(wlr_layer_shell_focus_desktop(&seat));
    assert(wlr_seat.keyboard_state.focused_surface == &primary_icons.surface);

    primary_icons.layer_surface.current.keyboard_interactive =
        ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_NONE;
    assert(!wlr_layer_shell_focus_desktop(&seat));
    assert(wlr_seat.keyboard_state.focused_surface == &primary_icons.surface);
    assert(wlr_seat.keyboard_state.grab == &grab);

    manager = NULL;
    assert(!wlr_layer_shell_focus_desktop(&seat));
    assert(wlr_seat.keyboard_state.focused_surface == &primary_icons.surface);
}

int main(void)
{
    test_icons_priority();
    test_ineligible_surfaces();
    test_fallback_layers();
    test_focus_delivery();
    return EXIT_SUCCESS;
}
