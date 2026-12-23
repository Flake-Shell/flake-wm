# protocol

wayland协议支持情况
> https://wayland.app/protocols/

## Wayland core
> https://gitlab.freedesktop.org/wayland/wayland.git

| 协议名称               | 支持情况 | 说明       |
| :--------------------- | :------: | :--------- |
| wl_compositor          |    6     | 7          |
| wl_shm                 |    2     | 3          |
| wl_data_device_manager |    3     | 4          |
| wl_shell               |    -     | deprecated |
| wl_seat                |    9     | 11         |
| wl_output              |    4     |            |
| wl_subcompositor       |    1     |            |
| wl_fixes               |    no    | 2          |

## Wayland protocols
> https://gitlab.freedesktop.org/wayland/wayland-protocols.git

### stable

| 协议名称              | 支持情况 | 说明  |
| :-------------------- | :------: | :---- |
| wp_presentation       |    2     | 3     |
| wp_viewporter         |    1     |       |
| xdg_wm_base           |    7     | 最小化或不在当前工作区时发送 suspended；不发送 constrained |
| zwp_linux_dmabuf_v1   |    5     | 6     |
| zwp_tablet_manager_v2 |    1     | 2     |

### staging

| 协议名称                                             | 支持情况 | 说明                                  |
| :--------------------------------------------------- | :------: | :------------------------------------ |
| wp_alpha_modifier_v1                                 |    1     |                                       |
| wp_color_manager_v1                                  |    2     | 3；仅 parametric gamma22 + sRGB       |
| wp_color_representation_manager_v1                   |    no    | 1                                     |
| wp_commit_timing_manager_v1                          |    1     |                                       |
| wp_content_type_manager_v1                           |    1     |                                       |
| wp_cursor_shape_manager_v1                           |    2     |                                       |
| wp_drm_lease_device_v1                               |    1     | 仅 DRM 后端                           |
| ext_background_effect_manager_v1                     |    1     |                                       |
| ext_data_control_manager_v1                          |    1     |                                       |
| ext_foreign_toplevel_list_v1                         |    1     |                                       |
| ext_idle_notifier_v1                                 |    2     |                                       |
| ext_image_copy_capture_manager_v1                    |    1     |                                       |
| ext_output_image_capture_source_manager_v1           |    1     |                                       |
| ext_foreign_toplevel_image_capture_source_manager_v1 |    1     |                                       |
| ext_session_lock_manager_v1                          |    1     |                                       |
| ext_transient_seat_manager_v1                        |    1     |                                       |
| ext_workspace_manager_v1                             |    1     |                                       |
| wp_fifo_manager_v1                                   |    1     |                                       |
| wp_fractional_scale_manager_v1                       |    1     |                                       |
| wp_linux_drm_syncobj_manager_v1                      |    1     | 需后端/渲染器支持；`KYWC_SYNCOBJ=0` 关闭 |
| wp_pointer_warp_v1                                   |    1     |                                       |
| wp_security_context_manager_v1                       |    1     | 沙箱客户端看不到特权协议              |
| wp_single_pixel_buffer_manager_v1                    |    1     |                                       |
| wp_tearing_control_manager_v1                        |    1     |                                       |
| xdg_activation_v1                                    |    1     |                                       |
| xdg_wm_dialog_v1                                     |    1     |                                       |
| xdg_session_manager_v1                               |    no    | 1                                     |
| xdg_system_bell_v1                                   |    1     |                                       |
| xdg_toplevel_drag_manager_v1                         |    1     |                                       |
| xdg_toplevel_icon_manager_v1                         |    no    | 1                                     |
| xdg_toplevel_tag_manager_v1                          |    1     |                                       |
| xwayland_shell_v1                                    |    1     | 仅启用 Xwayland 时                    |

### unstable

| 协议名称                                  | 支持情况 | 说明                 |
| :---------------------------------------- | :------: | :------------------- |
| zwp_fullscreen_shell_v1                   |    no    | 1                    |
| zwp_idle_inhibit_manager_v1               |    1     |                      |
| zwp_input_method_context_v1               |    no    | 1                    |
| zwp_input_timestamps_manager_v1           |    no    | 1                    |
| zwp_keyboard_shortcuts_inhibit_manager_v1 |    1     |                      |
| zwp_linux_dmabuf_v1                       |    -     | 见 stable            |
| zwp_linux_explicit_synchronization_v1     |    no    | 2                    |
| zwp_pointer_constraints_v1                |    1     |                      |
| zwp_pointer_gestures_v1                   |    3     |                      |
| zwp_primary_selection_device_manager_v1   |    1     |                      |
| zwp_relative_pointer_manager_v1           |    1     |                      |
| zwp_tablet_manager_v1                     |    -     | v2                   |
| zwp_text_input_manager_v1                 |    1     |                      |
| zwp_text_input_manager_v3                 |    1     | 2                    |
| zxdg_decoration_manager_v1                |    1     | 2                    |
| zxdg_exporter_v1 / zxdg_importer_v1       |    no    | 1，已有 v2           |
| zxdg_exporter_v2 / zxdg_importer_v2       |    1     |                      |
| zxdg_output_manager_v1                    |    3     |                      |
| xdg_shell                                 |    -     | xdg_wm_base          |
| zxdg_shell_v6                             |    -     | xdg_wm_base          |
| zwp_xwayland_keyboard_grab_manager_v1     |    no    | 1                    |

## wlr
> https://gitlab.freedesktop.org/wlroots/wlr-protocols.git

| 协议名称                         | 支持情况 | 说明       |
| :------------------------------- | :------: | :--------- |
| zwlr_data_control_manager_v1     |    2     |            |
| zwlr_export_dmabuf_manager_v1    |    1     |            |
| zwlr_foreign_toplevel_manager_v1 |    3     |            |
| zwlr_gamma_control_manager_v1    |    1     |            |
| zwlr_input_inhibit_manager_v1    |    -     | deprecated |
| zwlr_layer_shell_v1              |    5     | 保留区按 exclusive_edge 计算 |
| zwlr_output_manager_v1           |    4     |            |
| zwlr_output_power_manager_v1     |    1     |            |
| zwlr_screencopy_manager_v1       |    3     |            |
| zwlr_virtual_pointer_manager_v1  |    2     |            |

## kde
> https://invent.kde.org/libraries/plasma-wayland-protocols.git

| 协议名称                                       | 支持情况 | 说明  |
| :--------------------------------------------- | :------: | :---- |
| org_kde_kwin_appmenu_manager                   |    2     |       |
| org_kde_kwin_blur_manager                      |    1     | ukui  |
| org_kde_kwin_contrast_manager                  |    no    | 2     |
| org_kde_kwin_dpms_manager                      |    1     |       |
| org_kde_kwin_fake_input                        |    no    | 5     |
| org_kde_kwin_idle                              |    1     |       |
| kde_lockscreen_overlay_v1                      |    no    | 1     |
| kde_output_device_v2                           |    8     |       |
| kde_output_management_v2                       |    9     |       |
| kde_output_order_v1                            |    no    | 1     |
| kde_primary_output_v1                          |    2     |       |
| kde_screen_edge_manager_v1                     |    no    | 1     |
| org_kde_kwin_keystate                          |    5     |       |
| org_kde_plasma_virtual_desktop_management      |    2     |       |
| org_kde_kwin_outputmanagement                  |    -     | 4 v2  |
| org_kde_kwin_outputdevice                      |    -     | 4 v2  |
| org_kde_plasma_shell                           |    8     | ukui  |
| org_kde_plasma_window_management               |    17    |       |
| org_kde_kwin_remote_access_manager             |    no    | 1     |
| org_kde_kwin_server_decoration_palette_manager |    no    | 1     |
| org_kde_kwin_server_decoration_manager         |    1     |       |
| org_kde_kwin_shadow_manager                    |    no    | 2     |
| org_kde_kwin_slide_manager                     |    1     |       |
| zkde_screencast_unstable_v1                    |    no    | 3     |

## weston
> https://gitlab.freedesktop.org/wayland/weston.git

| 协议名称                  | 支持情况 | 说明 |
| :------------------------ | :------: | :--- |
| ivi_surface               |    no    | 1    |
| ivi_hmi_controller        |    no    | 1    |
| text_cursor_position      |    no    | 1    |
| weston_content_protection |    no    | 1    |
| weston_debug_v1           |    no    | 1    |
| weston_desktop_shell      |    no    | 1    |
| weston_direct_display_v1  |    no    | 1    |
| weston_capture_v1         |    no    | 1    |
| weston_test               |    no    | 1    |
| weston_touch_calibration  |    no    | 1    |

## external

| 协议名称                   | 支持情况 | 说明 |
| :------------------------- | :------: | :--- |
| wl_drm                     |    2     |      |
| wl_eglstream               |    no    | 1    |
| wl_eglstream_controller    |    no    | 2    |
| zwp_input_method_manager_v2 |    1     |      |
| zwp_virtual_keyboard_manager_v1 |    1     |      |
| zwp_text_input_manager_v2  |    1     | 保留编辑框选区，忽略重复的 change 更新，按协议顺序转发删除、上屏与预编辑 |
| qt_surface_extension       |    no    | 1    |
| gtk_shell1                 |    no    | 5    |
| vicinae_hotkey_manager_v1  |    1     | 与合成器快捷键冲突的组合会被拒绝 |
| xx_hotkey_manager_v1       |    1     | 与 vicinae 共用同一套规则；另支持按钮触发（不带 Ctrl/Alt/Super 时只允许侧键等辅助键）；set_seat、set_description 只接受不使用 |

## hyprland
> https://github.com/hyprwm/hyprland-protocols

| 协议名称                             | 支持情况 | 说明                                       |
| :----------------------------------- | :------: | :----------------------------------------- |
| hyprland_global_shortcuts_manager_v1 |    1     |       |
| hyprland_toplevel_export_manager_v1  |    2     |                                            |
| hyprland_toplevel_mapping_manager_v1 |    1     |                                            |
| hyprland_focus_grab_manager_v1       |    1     |                                            |
| hyprland_ctm_control_manager_v1      |    2     | 仅对角线（各通道缩放），非对角项忽略       |
| hyprland_surface_manager_v1          |    2     | visible region 仅接受，不裁剪              |
| hyprland_lock_notifier_v1            |    1     |                                            |
| hyprland_workspace_image_capture_source_manager_v1 | 1 | 工作区跨所有输出，按主输出截取 |
| hyprland_input_capture_manager_v1    |    2     | 需 libeis；屏障只能放在输出外边缘；Super+Shift+Escape 强制释放，锁屏或输出布局变化时也会释放 |

## gxwm
| 协议名称                   | 支持情况 | 说明 |
| :------------------------- | :------: | :--- |
| gxde_identifier_v1         |    1     |      |
| gxde_screenshot_manager_v1 |    1     |      |
| gxde_ai_input_use_manager_v1 |  1    | GXDE 会话默认开启，其他会话默认关闭；提供独立 AI 鼠标和键盘 |

### GXDE AI 输入

GXDE 会话的启动脚本 `startflakewm` 默认设置 `FLAKEWM_AI_INPUT_USE=1`，预先将该变量设为 `0` 可以关闭。
直接启动合成器或使用其他会话时，需要自行设置 `FLAKEWM_AI_INPUT_USE=1`。

启用后，未通过 Wayland 安全上下文连接的客户端可以绑定
`gxde_ai_input_use_manager_v1` 并请求一个控制会话。协议定义见
[gxde-ai-input-use-v1.xml](../protocols/gxde-ai-input-use-v1.xml)。合成器一次接受一个申请或会话。

合成器显示授权窗口，并等待用户用鼠标点击「允许本次会话」或「拒绝」。申请在 45 秒后超时，
等待授权期间发送的输入会被忽略。客户端断开、锁屏或切换出当前桌面时，申请自动取消。

授权窗口、AI 光标标签、控制提示和示例客户端的状态文案支持联合国大会的六种工作语言
（阿拉伯语、中文、英语、法语、俄语和西班牙语），以及日语和韩语。中文提供简体、
台湾繁体和香港繁体版本，阿拉伯语授权窗口使用从右到左的布局。

客户端应监听 `closed(reason)`，向智能体报告具体结果。`denied`（3）表示用户明确拒绝，
`timed_out`（4）表示无人回应。收到拒绝后，智能体应结束本次请求，等待用户主动发起新的请求。
示例程序 `build/examples/ai-input-request` 会输出 `[DENIED]` 并以状态码 3 退出，
超时则输出 `[TIMED_OUT]` 并以状态码 4 退出。该程序用于验证授权流程，获准后会报告
`[APPROVED]` 并结束会话。实际控制客户端须保留收到 `ready` 的连接。

`ready` 事件返回新建的 `wl_seat` 在注册表中的编号。AI seat 有独立的指针、按钮和键盘焦点。指针使用系统光标主题，旁边显示本地化的半透明「AI Agent」标签。
客户端用输出布局的逻辑坐标移动指针，并用 Linux evdev 键码发送按键。接收端需要支持额外
的 Wayland seat。XWayland 窗口继续使用原有输入 seat。

控制会话期间，每个屏幕右上角都会显示红色提示「您的电脑正在被AI智能体控制」和「结束 AI 控制」按钮。
用户用本地指针点击按钮即可撤销授权。合成器发送 `closed(revoked)`（5），移除 AI seat、指针、
标签和提示，并丢弃该会话后续的输入。客户端要恢复控制，须重新申请授权。
以 `build/examples/ai-input-request --wait` 演示时，程序会在授权后保持连接，用户撤销时输出
`[REVOKED]` 并以状态码 7 退出。锁屏、桌面会话切换为非活动状态或控制客户端断开也会结束会话。

## kywc
> 继承自 kylin-wlcom

| 协议名称                  | 支持情况 | 说明 |
| :------------------------ | :------: | :--- |
| kywc_capture_manager_v1   |    2     |      |
| kywc_output_manager_v1    |    1     |      |
| kywc_toplevel_manager_v1  |    1     |      |
| kywc_workspace_manager_v1 |    1     |      |

## ukui
> https://gitee.com/openkylin/kylin-wayland-protocols

| 协议名称                  | 支持情况 | 说明 |
| :------------------------ | :------: | :--- |
| ukui_blur_manager_v1      |    1     |      |
| ukui_output_management_v1 |    1     |      |
| ukui_shell                |    4     |      |
| ukui_window_management    |    1     |      |

## dde (DWayland)

| 协议名称  | 支持情况 | 说明                                       |
| :-------- | :------: | :----------------------------------------- |
| dde_shell |    2     | Deepin/DTK 窗口属性（圆角、标题栏等） |

## treeland
> https://github.com/linuxdeepin/treeland-protocols

| 协议名称                            | 支持情况 | 说明                                            |
| :---------------------------------- | :------: | :---------------------------------------------- |
| treeland_dde_shell_manager_v1       |    2     |                                                 |
| treeland_app_id_resolver_manager_v1 |    1     |                                                 |
| treeland_capture_manager_v1         |    1     | 供 deepin-screen-recorder 录屏与点击窗口截图使用 |
| treeland_personalization_manager_v1 |    2     | Treeland Protocol包0.5.8和0.5.9都是导出v1版本，但是实际这两个版本里面的XML不一致，导致签名会对不上，我们内置了一套机制可以自适应这两个版本的变化 |
