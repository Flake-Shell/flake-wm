// SPDX-FileCopyrightText: 2026 GXDE OS Team
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef SRC_SHELL_MATERIAL_PRESENT_WINDOWS_OVERVIEW_GRID_H_
#define SRC_SHELL_MATERIAL_PRESENT_WINDOWS_OVERVIEW_GRID_H_

#include <span>

namespace flakewm {
namespace shell {
namespace material {

/// A box in output-local logical coordinates.
struct OverviewBox {
  double x = 0.0;
  double y = 0.0;
  double w = 0.0;
  double h = 0.0;
};

/// Centers previews in order and preserves their aspect ratios.
void LayoutOverview(std::span<OverviewBox> windows, const OverviewBox& area);

}  // namespace material
}  // namespace shell
}  // namespace flakewm

#endif  // SRC_SHELL_MATERIAL_PRESENT_WINDOWS_OVERVIEW_GRID_H_
