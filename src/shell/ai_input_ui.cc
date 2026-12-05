// SPDX-FileCopyrightText: 2026 GXDE OS Team
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "src/shell/ai_input_ui.h"

#include <memory>

#include "src/shell/gxde/ai_input_consent_dialog/ai_input_consent_dialog.h"

namespace flakewm {  // NOLINT(modernize-concat-nested-namespaces)
namespace shell {

std::unique_ptr<AiInputConsentDialog> CreateAiInputConsentDialog(
    ky_scene_tree* parent, wlr_output_layout* layout) {
  return gxde::CreateAiInputConsentDialog(parent, layout);
}

}  // namespace shell
}  // namespace flakewm
