// SPDX-License-Identifier: GPL-3.0-or-later

#include <stdarg.h>

/* Drive the same request handlers Wayland dispatches for text-input-v2. */
#include "../src/input/text_input_v2.c"
#include "../src/input/text_input_v1.h"

static struct text_input_v2 input;
static int commits;
static uint32_t opcodes[8];
static size_t events;
static uint32_t deleted_before;
static uint32_t deleted_after;

void *wl_resource_get_user_data(struct wl_resource *resource)
{
    return &input;
}

void wl_resource_post_event(struct wl_resource *resource, uint32_t opcode, ...)
{
    if (events >= sizeof(opcodes) / sizeof(opcodes[0])) {
        abort();
    }
    opcodes[events++] = opcode;
    if (resource == (struct wl_resource *)&input &&
        opcode == ZWP_TEXT_INPUT_V2_DELETE_SURROUNDING_TEXT) {
        va_list args;
        va_start(args, opcode);
        deleted_before = va_arg(args, uint32_t);
        deleted_after = va_arg(args, uint32_t);
        va_end(args);
    }
}

void kywc_log(enum kywc_log_level level, const char *format, ...)
{
}

static void count_commit(struct wl_listener *listener, void *data)
{
    commits++;
}

static void update(const char *text, int cursor, int anchor, uint32_t reason)
{
    text_input_impl.set_surrounding_text(NULL, NULL, text, cursor, anchor);
    text_input_impl.set_content_type(NULL, NULL, 0, 0);
    text_input_impl.set_cursor_rectangle(NULL, NULL, 10, 10, 1, 16);
    text_input_impl.update_state(NULL, NULL, 0, reason);
}

int main(void)
{
    struct wl_listener listener = { .notify = count_commit };
    wl_signal_init(&input.events.commit);
    wl_signal_add(&input.events.commit, &listener);

    update("before", 6, 0, ZWP_TEXT_INPUT_V2_UPDATE_STATE_ENTER);
    update("before", 6, 0, ZWP_TEXT_INPUT_V2_UPDATE_STATE_CHANGE);
    if (commits != 1) {
        return EXIT_FAILURE;
    }
    update("before", 6, 6, ZWP_TEXT_INPUT_V2_UPDATE_STATE_CHANGE);
    update("before", 6, 6, ZWP_TEXT_INPUT_V2_UPDATE_STATE_RESET);
    update("after!", 6, 6, ZWP_TEXT_INPUT_V2_UPDATE_STATE_CHANGE);
    text_input_impl.set_cursor_rectangle(NULL, NULL, 20, 10, 1, 16);
    text_input_impl.update_state(NULL, NULL, 0, ZWP_TEXT_INPUT_V2_UPDATE_STATE_CHANGE);
    text_input_impl.set_content_type(NULL, NULL, 1, 0);
    text_input_impl.update_state(NULL, NULL, 0, ZWP_TEXT_INPUT_V2_UPDATE_STATE_CHANGE);
    free(input.surrounding.text);
    if (commits != 6) {
        return EXIT_FAILURE;
    }

    struct text_input_v1 v1 = { 0 };
    text_input_v1_send_preedit_string(&v1, NULL, 0);
    text_input_v2_send_preedit_string(&input, NULL, 0);
    if (events != 0) {
        return EXIT_FAILURE;
    }
    text_input_v1_send_preedit_string(&v1, "", 0);
    text_input_v2_send_preedit_string(&input, "", 0);
    if (events != 6) {
        return EXIT_FAILURE;
    }

    input.resource = (struct wl_resource *)&input;
    events = 0;
    text_input_v2_send_edit(&input, "乙", "bing", 4, 3, 0);
    if (events != 5 || deleted_before != 3 || deleted_after != 0 ||
        opcodes[0] != ZWP_TEXT_INPUT_V2_DELETE_SURROUNDING_TEXT ||
        opcodes[1] != ZWP_TEXT_INPUT_V2_COMMIT_STRING ||
        opcodes[4] != ZWP_TEXT_INPUT_V2_PREEDIT_STRING) {
        return EXIT_FAILURE;
    }

    events = 0;
    text_input_v2_send_edit(&input, NULL, NULL, 0, 0, 3);
    return events == 2 && deleted_before == 0 && deleted_after == 3 &&
                   opcodes[0] == ZWP_TEXT_INPUT_V2_DELETE_SURROUNDING_TEXT &&
                   opcodes[1] == ZWP_TEXT_INPUT_V2_COMMIT_STRING
               ? EXIT_SUCCESS
               : EXIT_FAILURE;
}
