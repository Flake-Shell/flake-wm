// SPDX-FileCopyrightText: 2026 GXDE OS Team
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef SCALE_GEOMETRY_H_
#define SCALE_GEOMETRY_H_

#include <math.h>

#include "kywc/boxes.h"

/** Maps the captured frame around the animated client rectangle. */
static inline void scale_project_snapshot(const struct kywc_box *content,
                                          const struct kywc_box *snapshot,
                                          struct kywc_box *destination)
{
    if (content->width <= 0 || content->height <= 0) {
        return;
    }

    double sx = (double)destination->width / content->width;
    double sy = (double)destination->height / content->height;
    int left = lround((snapshot->x - (double)content->x) * sx);
    int top = lround((snapshot->y - (double)content->y) * sy);
    int right = lround((snapshot->x - (double)content->x + snapshot->width - content->width) * sx);
    int bottom = lround((snapshot->y - (double)content->y + snapshot->height - content->height) * sy);
    kywc_box_adjust(destination, left, top, right - left, bottom - top);
}

#endif  // SCALE_GEOMETRY_H_
