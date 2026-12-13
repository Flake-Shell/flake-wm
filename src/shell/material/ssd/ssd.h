// SPDX-FileCopyrightText: 2026 GXDE OS Team
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef SRC_SHELL_MATERIAL_SSD_SSD_H_
#define SRC_SHELL_MATERIAL_SSD_SSD_H_

struct kywc_view;

/// The outside corner of the SSD frame.
enum { MATERIAL_WINDOW_RADIUS = 12 };

/// The radius at the inside edge of the SSD border.
int material_ssd_content_radius(struct kywc_view *view);

#endif  // SRC_SHELL_MATERIAL_SSD_SSD_H_
