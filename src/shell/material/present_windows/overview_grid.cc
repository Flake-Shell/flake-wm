// SPDX-FileCopyrightText: 2026 GXDE OS Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include "src/shell/material/present_windows/overview_grid.h"

#include <algorithm>
#include <cstddef>
#include <span>

namespace flakewm {
namespace shell {
namespace material {
namespace {

constexpr double kTargetAspect = 1.6;
constexpr double kMaxPreviewScale = 1.25;

/// Leaves up to 12 logical pixels of breathing room on each edge of a cell.
double ContentSize(double size) { return size - std::min(24.0, size * 0.2); }

}  // namespace

void LayoutOverview(std::span<OverviewBox> windows, const OverviewBox& area) {
  if (windows.empty() || area.w <= 0.0 || area.h <= 0.0) {
    return;
  }
  const std::size_t count = windows.size();
  std::size_t columns = 1;
  double best = 0;
  for (std::size_t candidate = 1; candidate <= count; ++candidate) {
    const std::size_t rows = 1 + (count - 1) / candidate;
    const double width = ContentSize(area.w / candidate);
    const double height = ContentSize(area.h / rows);
    // Growing the cells is less useful when a row would be mostly empty.
    const double occupancy =
        static_cast<double>(count) / (static_cast<double>(candidate) * rows);
    const double score = std::min(width / kTargetAspect, height) * occupancy;
    if (score > best) {
      columns = candidate;
      best = score;
    }
  }
  const double cell_width = area.w / columns;
  const double cell_height = area.h / (1 + (count - 1) / columns);
  for (std::size_t i = 0; i < count; ++i) {
    OverviewBox& box = windows[i];
    const std::size_t row_start = i - i % columns;
    const std::size_t row_count = std::min(columns, count - row_start);
    const double center_x =
        area.x + (area.w - row_count * cell_width) / 2 +
        (static_cast<double>(i % columns) + 0.5) * cell_width;
    const double center_y =
        area.y + (static_cast<double>(i / columns) + 0.5) * cell_height;
    const double scale =
        std::min({ContentSize(cell_width) / box.w,
                  ContentSize(cell_height) / box.h, kMaxPreviewScale});
    box.w *= scale;
    box.h *= scale;
    box.x = center_x - box.w / 2;
    box.y = center_y - box.h / 2;
  }
}

}  // namespace material
}  // namespace shell
}  // namespace flakewm
