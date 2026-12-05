// SPDX-FileCopyrightText: 2026 GXDE OS Team
//
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef SRC_INPUT_AI_INPUT_USE_AI_INPUT_USE_H_
#define SRC_INPUT_AI_INPUT_USE_AI_INPUT_USE_H_

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#else
#include <stdbool.h>
#endif

struct cursor;
struct input;
struct input_manager;
struct server;

/** Register the AI input global if enabled for this compositor. */
bool ai_input_use_create(struct server* server, struct input_manager* input);

/** Route local clicks to the consent prompt or active-session stop button. */
bool ai_input_use_pointer_button(struct input* device, double x, double y,
                                 uint32_t button, bool pressed);

/** Refresh the AI session controls when the pointer position changes. */
void ai_input_use_pointer_motion(const struct cursor* cursor);

/** Cancel a pending request or active session when the desktop locks. */
void ai_input_use_revoke(void);

#ifdef __cplusplus
}
#endif

#endif  // SRC_INPUT_AI_INPUT_USE_AI_INPUT_USE_H_
