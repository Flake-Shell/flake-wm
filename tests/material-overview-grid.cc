// SPDX-FileCopyrightText: 2026 GXDE OS Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include <cmath>
#include <cstddef>
#include <cstdio>
#include <span>

#include "src/shell/material/present_windows/overview_grid.h"

namespace {

using flakewm::shell::material::LayoutOverview;
using flakewm::shell::material::OverviewBox;

bool Near(double a, double b) { return std::abs(a - b) < 0.001; }

bool CheckLayout(std::span<OverviewBox> windows, const OverviewBox& area) {
  LayoutOverview(windows, area);
  for (std::size_t i = 0; i < windows.size(); ++i) {
    const OverviewBox& box = windows[i];
    if (box.w <= 0 || box.h <= 0 || !Near(box.w / box.h, 4.0 / 3) ||
        box.x < area.x || box.y < area.y || box.x + box.w > area.x + area.w ||
        box.y + box.h > area.y + area.h || box.w > 400) {
      return false;
    }
    for (const OverviewBox& other : windows.first(i)) {
      if (box.x < other.x + other.w && other.x < box.x + box.w &&
          box.y < other.y + other.h && other.y < box.y + box.h) {
        return false;
      }
    }
  }
  return true;
}

}  // namespace

int main() {
  constexpr OverviewBox kClient{42, 120, 320, 240};
  constexpr OverviewBox kLandscape{10, 72, 1280, 648};
  constexpr OverviewBox kPortrait{20, 72, 580, 1080};
  constexpr OverviewBox kSquare{25, 72, 950, 740};
  OverviewBox partial[]{kClient, kClient, kClient, kClient, kClient};
  OverviewBox landscape[]{kClient, kClient, kClient};
  OverviewBox portrait[]{kClient, kClient, kClient};
  OverviewBox single[]{kClient};
  if (!CheckLayout(landscape, kLandscape) ||
      !Near(landscape[0].y, landscape[2].y) ||
      !Near(landscape[0].x + landscape[2].x + landscape[2].w,
            2 * kLandscape.x + kLandscape.w) ||
      !CheckLayout(portrait, kPortrait) || portrait[2].y <= portrait[0].y ||
      !Near(portrait[2].x + portrait[2].w / 2, kPortrait.x + kPortrait.w / 2) ||
      !CheckLayout(partial, kSquare) || !Near(partial[0].y, partial[1].y) ||
      partial[4].y <= partial[3].y ||
      !Near(partial[4].x + partial[4].w / 2, kSquare.x + kSquare.w / 2) ||
      !CheckLayout(single, kPortrait) ||
      !Near(single[0].x + single[0].w / 2, kPortrait.x + kPortrait.w / 2) ||
      !Near(single[0].y + single[0].h / 2, kPortrait.y + kPortrait.h / 2)) {
    std::fputs("Present Windows did not fit or center the previews\n", stderr);
    return 1;
  }
  return 0;
}
