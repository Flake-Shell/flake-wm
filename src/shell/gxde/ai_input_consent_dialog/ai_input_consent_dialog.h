// SPDX-FileCopyrightText: 2026 GXDE OS Team
//
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef SRC_SHELL_GXDE_AI_INPUT_CONSENT_DIALOG_AI_INPUT_CONSENT_DIALOG_H_
#define SRC_SHELL_GXDE_AI_INPUT_CONSENT_DIALOG_AI_INPUT_CONSENT_DIALOG_H_

#include <memory>

#include "src/shell/ai_input_ui.h"

namespace flakewm {  // NOLINT(modernize-concat-nested-namespaces)
namespace shell {
namespace gxde {

/** Create the GXTK7-style consent prompt using the compositor renderer. */
std::unique_ptr<AiInputConsentDialog> CreateAiInputConsentDialog(
    ky_scene_tree* parent, wlr_output_layout* layout);

}  // namespace gxde
}  // namespace shell
}  // namespace flakewm

#endif  // SRC_SHELL_GXDE_AI_INPUT_CONSENT_DIALOG_AI_INPUT_CONSENT_DIALOG_H_
