// SPDX-FileCopyrightText: 2026 GXDE OS Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include <stdio.h>

#include "effect/scale_geometry.h"
#include "kywc/boxes.h"

int main(void)
{
    const struct kywc_box maximized = { 0, 66, 1280, 734 };
    const struct kywc_box captured_maximized = { 0, 32, 1280, 768 };
    struct kywc_box destination = maximized;
    scale_project_snapshot(&maximized, &captured_maximized, &destination);
    if (!kywc_box_equal(&destination, &captured_maximized)) {
        fputs("The maximized frame misses the panel edge\n", stderr);
        return 1;
    }

    /* Material frame: 2px border, 34px title, 36px shadow with a 6px offset. */
    const struct kywc_box restored = { 160, 200, 640, 480 };
    const struct kywc_box captured_restored = { 122, 134, 716, 580 };
    const struct kywc_box expected_half_size = { 61, 67, 358, 290 };
    destination = (struct kywc_box){ 80, 100, 320, 240 };
    scale_project_snapshot(&restored, &captured_restored, &destination);
    if (!kywc_box_equal(&destination, &expected_half_size)) {
        fputs("Restore did not scale the captured border and shadow with the client\n", stderr);
        return 1;
    }

    destination = restored;
    scale_project_snapshot(&restored, &captured_restored, &destination);
    if (!kywc_box_equal(&destination, &captured_restored)) {
        fputs("The restored frame does not meet the live frame\n", stderr);
        return 1;
    }
    return 0;
}
