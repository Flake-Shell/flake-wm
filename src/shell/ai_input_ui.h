// SPDX-FileCopyrightText: 2026 GXDE OS Team
//
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef SRC_SHELL_AI_INPUT_UI_H_
#define SRC_SHELL_AI_INPUT_UI_H_

#include <memory>

struct ky_scene_buffer;
struct ky_scene_tree;
struct wlr_output_layout;

namespace flakewm {  // NOLINT(modernize-concat-nested-namespaces)
namespace shell {

/** Displays consent. The input subsystem decides who can accept it. */
class AiInputConsentDialog {
 public:
  enum class Area { kOutside, kPanel, kDeny, kAllow };

  virtual ~AiInputConsentDialog() = default;

  /** Recenter the prompt after an output change. */
  virtual bool Reposition(wlr_output_layout* layout) = 0;

  /** Identify the rendered area at the pointer hotspot. */
  virtual Area HitTest(double x, double y) const = 0;

  /** Update button feedback without changing the authorization state. */
  virtual void SetPointer(Area hovered, Area pressed) = 0;
};

/** Create a prompt with the current shell style. */
std::unique_ptr<AiInputConsentDialog> CreateAiInputConsentDialog(
    ky_scene_tree* parent, wlr_output_layout* layout);

/** Attach the translated AI pointer label to the scene. */
ky_scene_buffer* CreateAiInputCursorLabel(ky_scene_tree* parent);

/** Shows the active session banner and locates its stop button. */
class AiInputControlStatus {
 public:
  virtual ~AiInputControlStatus() = default;

  /** Move the banners after an output change. */
  virtual bool Reposition(wlr_output_layout* layout) = 0;

  /** Return whether the pointer hotspot is inside any stop button. */
  virtual bool HitTestStop(double x, double y) const = 0;

  /** Show pressed feedback on the button under the pointer. */
  virtual void SetStopPressed(double x, double y, bool pressed) = 0;
};

/** Create the active-session banner in the current shell style. */
std::unique_ptr<AiInputControlStatus> CreateAiInputControlStatus(
    ky_scene_tree* parent, wlr_output_layout* layout);

}  // namespace shell
}  // namespace flakewm

#endif  // SRC_SHELL_AI_INPUT_UI_H_
