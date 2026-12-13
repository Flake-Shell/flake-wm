// SPDX-FileCopyrightText: 2026 GXDE OS Team
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef SRC_SHELL_MATERIAL_WINDOW_MENU_WINDOW_MENU_H_
#define SRC_SHELL_MATERIAL_WINDOW_MENU_WINDOW_MENU_H_

struct menu;
struct wl_event_loop;

/// Styles the window menu with the current Material 3 palette.
void material_style_window_menu(struct menu *menu, struct wl_event_loop *event_loop);

#endif  // SRC_SHELL_MATERIAL_WINDOW_MENU_WINDOW_MENU_H_
