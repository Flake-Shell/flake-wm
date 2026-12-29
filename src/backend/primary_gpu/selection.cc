// SPDX-FileCopyrightText: CharOfString <root@charofstring.cc>
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "src/backend/primary_gpu/selection.h"

#include <algorithm>
#include <string>
#include <string_view>
#include <vector>

#include "absl/strings/ascii.h"
#include "absl/strings/match.h"
#include "absl/strings/str_cat.h"
#include "absl/strings/str_join.h"
#include "absl/strings/str_replace.h"
#include "absl/strings/strip.h"

namespace flakewm {
namespace backend {
namespace {

// Brings every accepted spelling of a PCI address to 0000_03_00_0.
std::string NormalizePciAddress(std::string_view address) {
  std::string result = absl::StrReplaceAll(
      absl::AsciiStrToLower(absl::StripPrefix(address, "pci-")),
      {{":", "_"}, {".", "_"}});
  // lspci leaves out the domain when it is zero.
  if (std::ranges::count(result, '_') == 2) {
    result = absl::StrCat("0000_", result);
  }
  return result;
}

bool Matches(const GpuCard& card, std::string_view selector) {
  if (absl::StartsWith(selector, "/")) {
    return selector == card.card_node || selector == card.render_node;
  }
  if (selector == card.driver) {
    return true;
  }
  return !card.pci_address.empty() &&
         NormalizePciAddress(selector) == NormalizePciAddress(card.pci_address);
}

}  // namespace

void SortByDefaultOrder(std::vector<GpuCard>* cards) {
  std::ranges::stable_partition(*cards, &GpuCard::is_boot_display);
}

bool MoveSelectedToFront(std::string_view selector,
                         std::vector<GpuCard>* cards) {
  if (selector.empty()) {
    return false;
  }
  const auto selected = std::ranges::find_if(
      *cards,
      [selector](const GpuCard& card) { return Matches(card, selector); });
  if (selected == cards->end()) {
    return false;
  }
  std::rotate(cards->begin(), selected, selected + 1);
  return true;
}

std::string JoinCardNodes(const std::vector<GpuCard>& cards) {
  return absl::StrJoin(cards, ":", [](std::string* out, const GpuCard& card) {
    absl::StrAppend(out, card.card_node);
  });
}

}  // namespace backend
}  // namespace flakewm
