// SPDX-FileCopyrightText: CharOfString <root@charofstring.cc>
//
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef SRC_BACKEND_PRIMARY_GPU_SELECTION_H_
#define SRC_BACKEND_PRIMARY_GPU_SELECTION_H_

#include <string>
#include <string_view>
#include <vector>

namespace flakewm {
namespace backend {

/// One GPU that has a KMS card node. Unknown fields are empty.
struct GpuCard {
  /// Card node, for example /dev/dri/card1.
  std::string card_node;
  /// Render node of the same device, for example /dev/dri/renderD128.
  std::string render_node;
  /// PCI address, for example 0000:03:00.0.
  std::string pci_address;
  /// Kernel driver, for example amdgpu.
  std::string driver;
  /// True if the firmware used this GPU for the boot display.
  bool is_boot_display = false;
};

/// Moves the boot display GPU to the front and keeps the order of the others.
void SortByDefaultOrder(std::vector<GpuCard>* cards);

/// Moves the first card that matches the selector to the front and keeps the
/// order of the others. The selector is one of:
///   - a card or render node path, with symbolic links already resolved
///   - a PCI address: 0000:03:00.0, 03:00.0 or pci-0000_03_00_0
///   - a kernel driver name
/// Returns false, and changes nothing, if no card matches.
bool MoveSelectedToFront(std::string_view selector,
                         std::vector<GpuCard>* cards);

/// Joins the card nodes with colons, as WLR_DRM_DEVICES expects them.
std::string JoinCardNodes(const std::vector<GpuCard>& cards);

}  // namespace backend
}  // namespace flakewm

#endif  // SRC_BACKEND_PRIMARY_GPU_SELECTION_H_
