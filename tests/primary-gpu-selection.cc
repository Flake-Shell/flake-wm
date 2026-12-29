// SPDX-FileCopyrightText: CharOfString <root@charofstring.cc>
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include <cstdio>
#include <string>
#include <vector>

#include "src/backend/primary_gpu/selection.h"

namespace {

using flakewm::backend::GpuCard;

std::vector<GpuCard> HybridLaptop() {
  std::vector<GpuCard> cards = {
      {"/dev/dri/card0", "/dev/dri/renderD129", "0000:01:00.0", "nvidia",
       false},
      {"/dev/dri/card1", "/dev/dri/renderD128", "0000:03:00.0", "amdgpu", true},
      {"/dev/dri/card2", "", "", "udl", false},
  };
  flakewm::backend::SortByDefaultOrder(&cards);
  return cards;
}

bool Expect(const char* selector, bool matched, const std::string& order) {
  std::vector<GpuCard> cards = HybridLaptop();
  const bool result = flakewm::backend::MoveSelectedToFront(selector, &cards);
  const std::string joined = flakewm::backend::JoinCardNodes(cards);
  if (result == matched && joined == order) {
    return true;
  }
  std::fprintf(stderr, "Selector '%s': got %d %s, want %d %s\n", selector,
               result, joined.c_str(), matched, order.c_str());
  return false;
}

}  // namespace

int main() {
  const std::string boot_first = "/dev/dri/card1:/dev/dri/card0:/dev/dri/card2";
  const std::string nvidia_first =
      "/dev/dri/card0:/dev/dri/card1:/dev/dri/card2";
  const std::string usb_first = "/dev/dri/card2:/dev/dri/card1:/dev/dri/card0";

  bool ok = Expect("", false, boot_first);
  ok &= Expect("amdgpu", true, boot_first);
  for (const char* selector :
       {"nvidia", "/dev/dri/card0", "/dev/dri/renderD129", "0000:01:00.0",
        "01:00.0", "pci-0000_01_00_0", "pci-0000:01:00.0"}) {
    ok &= Expect(selector, true, nvidia_first);
  }
  ok &= Expect("udl", true, usb_first);
  for (const char* selector :
       {"/dev/dri/card9", "0000:09:00.0", "0001:01:00.0", "pci-", "i915"}) {
    ok &= Expect(selector, false, boot_first);
  }
  return ok ? 0 : 1;
}
