add_executable(flakewm)

target_sources(flakewm PRIVATE
  main.cc
  server.c
  misc/gxde_identifier.cc
  output/lsg_immersive_client/lsg_immersive_client.cc
  app_id_resolver.c
  patches/matrix.c
  patches/damage_ring.c
  patches/linux_dmabuf.c
  patches/vulkan_sync.c
  patches/buffer_completion.c
  patches/text_source.c

  plugin/config.c
  plugin/plugin.c
)

# backend
target_sources(flakewm PRIVATE
  backend/backend.c
  backend/primary_gpu/primary_gpu.cc
  backend/primary_gpu/selection.cc
)

if(HAVE_FBDEV)
  target_sources(flakewm PRIVATE
    backend/fbdev/backend.c
    backend/fbdev/fbdev.c
  )
endif()

# config
target_sources(flakewm PRIVATE
  config/common.c
  config/config.c
  config/gtk_theme.c
)

if(WLCOM_KDE_GLOBAL_ACCEL)
  add_executable(qtkey-mapper config/qtkey_mapper.c)
  if(CMAKE_SYSTEM_NAME STREQUAL "FreeBSD")
    # the xkbcommon keysym header is under /usr/local/include there
    target_include_directories(qtkey-mapper PRIVATE
      $<TARGET_PROPERTY:PkgConfig::WLCOM_DEPS,INTERFACE_INCLUDE_DIRECTORIES>
    )
  endif()
  wlcom_capture_header(flakewm config/qtkey_map_table.h qtkey-mapper)

  target_sources(flakewm PRIVATE
    config/kde_global_accel.c
  )
endif()

if(WLCOM_KDE_INPUT)
  target_sources(flakewm PRIVATE
    config/kde_input.c
  )
endif()

if(WLCOM_UKUI_SHORTCUT)
  target_sources(flakewm PRIVATE
    config/ukui_shortcut.c
  )
endif()

if(WLCOM_UKUI_GSETTINGS)
  target_sources(flakewm PRIVATE
    config/ukui_gsettings.c
  )
endif()

if(WLCOM_UKUI_VIEW_MODE)
  target_sources(flakewm PRIVATE
    config/ukui_view_mode.c
  )
endif()

# effect
target_sources(flakewm PRIVATE
  effect/animator.c
  effect/blur.c
  effect/capture.c
  effect/circle_progressbar.c
  effect/config.c
  effect/effect.c
  effect/ext_image_copy_capture.c
  effect/fade.c
  effect/gxde_screenshot.c
  effect/hyprland_toplevel_export.c
  effect/hyprland_toplevel_mapping.c
  effect/locate_pointer.c
  effect/magic_lamp.c
  effect/mouse_click.c
  effect/mouse_trail.c
  effect/move.c
  effect/output_transform.c
  effect/showfps.c
  effect/scale.c
  effect/shake_cursor.c
  effect/shake_view.c
  effect/soft_gamma.c
  effect/tap_ripple.c
  effect/touch_click.c
  effect/touch_long.c
  effect/touch_trail.c
  effect/trail.c
  effect/translation.c
  effect/transform.c
  effect/zoom.c
)

target_sources(flakewm PRIVATE
  effect/ky_capture.c
)

target_sources(flakewm PRIVATE
  effect/treeland_capture.c
)

if(WLCOM_UKUI_SCREENSHOT)
  target_sources(flakewm PRIVATE
    effect/screenshot.c
  )
endif()

if(WLCOM_UKUI_WATERMARK)
  target_sources(flakewm PRIVATE
    effect/watermark.c
  )
endif()

if(WLCOM_KDE_SLIDE)
  target_sources(flakewm PRIVATE
    effect/slide.c
  )
endif()

wlcom_embed_files(flakewm FILES
  effect/shaders/blur_tex.vert
  effect/shaders/blur_first_down.frag
  effect/shaders/blur_first_down.vert
  effect/shaders/blur_tex_rgba.frag
  effect/shaders/blur.vert
  effect/shaders/blur_up.frag
  effect/shaders/blur_down.frag
  effect/shaders/circle_progressbar.vert
  effect/shaders/circle_progressbar.frag
  effect/shaders/magic_lamp.vert
  effect/shaders/magic_lamp.frag
  effect/shaders/shape_color.vert
  effect/shaders/shape_color.frag
  effect/shaders/tap_ripple.vert
  effect/shaders/tap_ripple.frag
)

# input
target_sources(flakewm PRIVATE
  input/action.c
  input/binding.c
  input/config.c
  input/cursor.c
  input/cursor_shape.c
  input/event.c
  input/gesture.c
  input/hotkey.c
  input/emergency_term.c
  input/hyprland_focus_grab.c
  input/hyprland_global_shortcuts.c
  input/idle.c
  input/idle_inhibit.c
  input/ai_input_use/ai_input_use.cc
  input/input.c
  input/text_input.c
  input/keyboard.c
  input/keyboard_group.c
  input/libinput.c
  input/monitor.c
  input/pointer_warp.c
  input/tablet.c
  input/text_input_v1.c
  input/text_input_v2.c
  input/toplevel_drag.c
  input/touch.c
  input/transient_seat.c
  input/vicinae_hotkey.c
  input/xx_hotkey.c
  input/seat.c
  input/selection.c
  input/selection_data.c
)

if(HAVE_LIBEIS)
  target_sources(flakewm PRIVATE
    input/hyprland_input_capture.c
  )
endif()

if(WLCOM_KDE_KEYSTATE)
  target_sources(flakewm PRIVATE
    input/kde_keystate.c
  )
endif()

if(WLCOM_CLIPBOARD_PERSIST)
  target_sources(flakewm PRIVATE
    input/selection_persist.c
  )
endif()

# output
target_sources(flakewm PRIVATE
  output/drm_lease.c
  output/gamma.c
  output/gamma_dbus.c
  output/hyprland_ctm_control.c
  output/night_mode.c
  output/config.c
  output/layout.c
  output/modes.c
  output/output.c
  output/xdg_output.c
  output/ky_output.c
)

if(WLCOM_KDE_OUTPUT)
  target_sources(flakewm PRIVATE
    output/kde_output.c
  )
endif()

if(WLCOM_WLR_OUTPUT)
  target_sources(flakewm PRIVATE
    output/wlr_output.c
  )
endif()

if(WLCOM_UKUI_OUTPUT)
  target_sources(flakewm PRIVATE
    output/ukui_output.c
  )
endif()

# painter
target_sources(flakewm PRIVATE
  painter/image.c
  painter/painter.c
  painter/render.c
)

# render
target_sources(flakewm PRIVATE
  render/pass.c
  render/pixel_format.c
  render/renderer.c
  render/shm_buffer.c
  render/wayland_drm.c
)

if(WLCOM_TRACY)
  target_sources(flakewm PRIVATE
    render/profile.c
    render/opengl/profile.c
  )
endif()

target_sources(flakewm PRIVATE
  render/opengl/buffer.c
  render/opengl/egl.c
  render/opengl/pass.c
  render/opengl/renderer.c
  render/opengl/texture/texture.cc
)

wlcom_embed_files(flakewm SUFFIX _str FILES
  render/opengl/shaders/common.vert
  render/opengl/shaders/quad.frag
  render/opengl/shaders/tex_rgba.frag
  render/opengl/shaders/tex_rgbx.frag
  render/opengl/shaders/tex_external.frag
  render/opengl/shaders/quad_ex.frag
  render/opengl/shaders/tex_rgba_ex.frag
  render/opengl/shaders/tex_rgbx_ex.frag
  render/opengl/shaders/tex_external_ex.frag
)

# scene
target_sources(flakewm PRIVATE
  scene/animation.c
  scene/box.c
  scene/buffer.c
  scene/commit_timing.c
  scene/decoration.c
  scene/fifo.c
  scene/hyprland_surface.c
  scene/output.c
  scene/rect.c
  scene/render.c
  scene/scene.c
  scene/surface.c
  scene/subsurface.c
  scene/thumbnail.c
  scene/xdg_shell.c
)

wlcom_embed_files(flakewm FILES
  scene/shaders/decoration.vert
  scene/shaders/decoration.frag
)

# security
target_sources(flakewm PRIVATE
  security/security.c
)

# theme
target_sources(flakewm PRIVATE
  theme/config.c
  theme/icon.c
  theme/theme.c
  theme/transition.c
)

if(WLCOM_UKUI_THEME)
  target_sources(flakewm PRIVATE
    theme/ukui_theme.c
  )
endif()

wlcom_embed_files(flakewm SUFFIX _src FILES
  theme/icons/base_light.svg
  theme/icons/base_dark.svg
  theme/icons/unknown.svg
)

# util
target_sources(flakewm PRIVATE
  util/dbus.c
  util/debug.c
  util/file.c
  util/hash_table.c
  util/identifier.c
  util/kywc_log_sink.cc
  util/limit.c
  util/logger.c
  util/matrix.c
  util/vec2.c
  util/queue.c
  util/quirks.c
  util/region.c
  util/spawn.c
  util/string.c
  util/sysfs.c
  util/time.c
  util/wayland.c
)

# view
target_sources(flakewm PRIVATE
  view/action.c
  view/config.c
  view/decoration.c
  view/ext_background_effect.c
  view/ext_workspace.c
  view/global_authentication.c
  view/hyprland_lock_notify.c
  view/interactive.c
  view/maximize_switcher.c
  view/window_switcher.c
  view/modal.c
  view/positioner.c
  view/session_lock.c
  view/split_screen_switcher.c
  view/ssd.c
  view/stack_mode.c
  view/tile_preview.c
  view/view.c
  view/window_menu.c
  view/workspace.c
  view/xdg_dialog.c
  view/xdg_popup.c
  view/xdg_shell.c
  view/xdg_activation.c
  view/xdg_extras.c
)

target_sources(flakewm PRIVATE
  view/ky_toplevel.c
  view/dbus_toplevel.c
  view/hyprland_ipc.c
  view/ky_workspace.c
)

if(WLCOM_KDE_VIRTUAL_DESKTOP)
  target_sources(flakewm PRIVATE
    view/kde_virtual_desktop.c
  )
endif()

if(WLCOM_WLR_FOREIGN_TOPLEVEL)
  target_sources(flakewm PRIVATE
    view/wlr_foreign_toplevel.c
  )
endif()

if(WLCOM_WLR_LAYER_SHELL)
  target_sources(flakewm PRIVATE
    view/wlr_layer_shell.c
  )
  if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    add_test(NAME show-desktop-layer-focus
      COMMAND sh "${PROJECT_SOURCE_DIR}/tests/run-show-desktop-layer-focus.sh")
  endif()
endif()

if(WLCOM_KDE_PLASMA_SHELL)
  target_sources(flakewm PRIVATE
    view/kde_plasma_shell.c
  )
endif()

if(WLCOM_KDE_PLASMA_WINDOW_MANAGEMENT)
  target_sources(flakewm PRIVATE
    view/kde_plasma_window.c
  )
endif()

if(WLCOM_KDE_APPMENU)
  target_sources(flakewm PRIVATE
    view/kde_appmenu.c
  )
endif()

if(WLCOM_KDE_BLUR)
  target_sources(flakewm PRIVATE
    view/kde_blur.c
  )
endif()

if(WLCOM_KDE_SLIDE)
  target_sources(flakewm PRIVATE
    view/kde_slide.c
  )
endif()

if(WLCOM_UKUI_SHELL)
  target_sources(flakewm PRIVATE
    view/ukui_shell.c
  )
endif()

if(WLCOM_UKUI_WINDOW_MANAGEMENT)
  target_sources(flakewm PRIVATE
    view/ukui_window.c
  )
endif()

if(WLCOM_UKUI_BLUR)
  target_sources(flakewm PRIVATE
    view/ukui_blur.c
  )
endif()

# 从Treeland移植的部分DDE Shell协议的实现
target_sources(flakewm PRIVATE
  view/dde_shell.c
  view/treeland_dde_shell.c
  view/treeland_personalization.c
  view/treeland_color_scheme.c
)

# widget
target_sources(flakewm PRIVATE
  widget/menu.c
  widget/scaled_buffer.c
  widget/widget.c
)

# xwayland
if(HAVE_XWAYLAND)
  target_sources(flakewm PRIVATE
    xwayland/dnd.c
    xwayland/drag_x11.c
    xwayland/selection/selection.cc
    xwayland/unmanaged.c
    xwayland/view.c
    xwayland/xsettings.c
    xwayland/xwayland.c
  )
endif()

# Shell UI for AI input
target_sources(flakewm PRIVATE
  shell/ai_input_ui.cc
  shell/gxde/ai_input_consent_dialog/ai_input_consent_dialog.cc
  shell/gxde/ai_input_overlays/ai_input_overlays.cc
)

# shell/gxde/multitasking
#
# Compositor-native ports of Deepin KWin's multitask view and Present Windows
# effect. buttons/ holds the upstream button icons; not all are used yet.
function(wlcom_multitask_assets source_dir install_dir)
  set(MULTITASK_SOURCE_ASSET_DIR "${CMAKE_CURRENT_SOURCE_DIR}/${source_dir}/buttons")
  set(MULTITASK_INSTALL_ASSET_DIR "${CMAKE_INSTALL_FULL_DATADIR}/flakewm/${install_dir}/buttons")
  file(CONFIGURE
    OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/${source_dir}/multitask_assets.h"
    CONTENT [[
#pragma once

#define MULTITASK_INSTALL_ASSET_DIR "@MULTITASK_INSTALL_ASSET_DIR@"

#define MULTITASK_SOURCE_ASSET_DIR "@MULTITASK_SOURCE_ASSET_DIR@"
]]
    @ONLY
  )
  install(DIRECTORY "${source_dir}/buttons"
    DESTINATION "${CMAKE_INSTALL_DATADIR}/flakewm/${install_dir}")
endfunction()

wlcom_multitask_assets(shell/gxde/multitasking multitask)
wlcom_multitask_assets(shell/material/workspace_switcher material/workspace_switcher)

# Material Color Utilities is kept pristine in libs/.
set(material_color_root "${PROJECT_SOURCE_DIR}/libs/material-color-utilities")
add_library(flakewm-material-palette STATIC
  shell/material/palette/palette.cc
)
target_sources(flakewm-material-palette PRIVATE
  "${material_color_root}/cpp/cam/cam.cc"
  "${material_color_root}/cpp/cam/hct.cc"
  "${material_color_root}/cpp/cam/hct_solver.cc"
  "${material_color_root}/cpp/cam/viewing_conditions.cc"
  "${material_color_root}/cpp/contrast/contrast.cc"
  "${material_color_root}/cpp/dislike/dislike.cc"
  "${material_color_root}/cpp/dynamiccolor/dynamic_color.cc"
  "${material_color_root}/cpp/dynamiccolor/dynamic_scheme.cc"
  "${material_color_root}/cpp/dynamiccolor/material_dynamic_colors.cc"
  "${material_color_root}/cpp/palettes/tones.cc"
  "${material_color_root}/cpp/scheme/scheme_content.cc"
  "${material_color_root}/cpp/scheme/scheme_expressive.cc"
  "${material_color_root}/cpp/scheme/scheme_fidelity.cc"
  "${material_color_root}/cpp/scheme/scheme_fruit_salad.cc"
  "${material_color_root}/cpp/scheme/scheme_monochrome.cc"
  "${material_color_root}/cpp/scheme/scheme_neutral.cc"
  "${material_color_root}/cpp/scheme/scheme_rainbow.cc"
  "${material_color_root}/cpp/scheme/scheme_tonal_spot.cc"
  "${material_color_root}/cpp/scheme/scheme_vibrant.cc"
  "${material_color_root}/cpp/temperature/temperature_cache.cc"
  "${material_color_root}/cpp/utils/utils.cc"
  "${material_color_root}/cpp/quantize/lab.cc"
)
target_include_directories(flakewm-material-palette PRIVATE
  "${PROJECT_SOURCE_DIR}" "${material_color_root}")
# This upstream revision uses std::optional without including its header.
set_source_files_properties("${material_color_root}/cpp/temperature/temperature_cache.cc"
  PROPERTIES COMPILE_OPTIONS "-include;optional")
target_link_libraries(flakewm-material-palette PRIVATE absl::strings)
target_link_libraries(flakewm PRIVATE flakewm-material-palette)
install(FILES "${material_color_root}/LICENSE"
  DESTINATION "${CMAKE_INSTALL_DATADIR}/flakewm/material"
  RENAME LICENSE.material-color-utilities)
install(FILES "${PROJECT_SOURCE_DIR}/res/icons/LICENSE"
  DESTINATION "${CMAKE_INSTALL_DATADIR}/flakewm/material"
  RENAME LICENSE.material-symbols)

add_executable(material-palette-test "${PROJECT_SOURCE_DIR}/tests/material-palette.cc")
target_include_directories(material-palette-test PRIVATE "${PROJECT_SOURCE_DIR}")
target_link_libraries(material-palette-test PRIVATE flakewm-material-palette)
add_test(NAME material-palette COMMAND material-palette-test)

add_executable(material-symbol-tint-test
  "${PROJECT_SOURCE_DIR}/tests/material-symbol-tint.c"
  painter/render.c)
target_include_directories(material-symbol-tint-test PRIVATE
  "${PROJECT_SOURCE_DIR}" "${PROJECT_SOURCE_DIR}/include")
target_link_libraries(material-symbol-tint-test PRIVATE Wlroots::wlroots PkgConfig::WLCOM_DEPS)
add_test(NAME material-symbol-tint COMMAND material-symbol-tint-test)

add_executable(painter-jpeg-test
  "${PROJECT_SOURCE_DIR}/tests/painter-jpeg.c"
  painter/image.c util/file.c util/hash_table.c util/string.c)
target_include_directories(painter-jpeg-test PRIVATE
  "${PROJECT_SOURCE_DIR}" "${PROJECT_SOURCE_DIR}/include")
target_link_libraries(painter-jpeg-test PRIVATE Wlroots::wlroots PkgConfig::WLCOM_DEPS)
add_test(NAME painter-jpeg COMMAND painter-jpeg-test)

add_executable(material-overview-grid-test
  "${PROJECT_SOURCE_DIR}/tests/material-overview-grid.cc"
  shell/material/present_windows/overview_grid.cc)
target_include_directories(material-overview-grid-test PRIVATE "${PROJECT_SOURCE_DIR}")
add_test(NAME material-overview-grid COMMAND material-overview-grid-test)

add_executable(primary-gpu-selection-test
  "${PROJECT_SOURCE_DIR}/tests/primary-gpu-selection.cc"
  backend/primary_gpu/selection.cc)
target_include_directories(primary-gpu-selection-test PRIVATE "${PROJECT_SOURCE_DIR}")
target_link_libraries(primary-gpu-selection-test PRIVATE absl::strings)
add_test(NAME primary-gpu-selection COMMAND primary-gpu-selection-test)

add_test(NAME material-shell-option COMMAND flakewm --use-material-shell --version)

target_sources(flakewm PRIVATE
  shell/gxde/appearance/appearance.c
  shell/gxde/multitasking/multitask_view/multitask_view.cc
  shell/gxde/multitasking/launcher_interface/launcher_interface.cc
  shell/gxde/multitasking/present_windows/present_windows.cc
  shell/material/alt_tab/window_switcher.c
  shell/material/icons/icons.c
  shell/material/workspace_switcher/multitask_view.cc
  shell/material/present_windows/overview_grid.cc
  shell/material/present_windows/present_windows.cc
  shell/material/ssd/ssd.c
  shell/material/theme/theme.c
  shell/material/window_menu/window_menu.c
  shell/material/split_screen_switcher/style.c
  shell/shell_ui.c
)

# vendor/gxde/portal
target_sources(flakewm PRIVATE
  vendor/gxde/portal/portal.c
  vendor/gxde/portal/portal_dbus.c
)

target_include_directories(flakewm PRIVATE
  "${PROJECT_SOURCE_DIR}"
  "${PROJECT_BINARY_DIR}"
  "${PROJECT_SOURCE_DIR}/include"
)

target_link_libraries(flakewm PRIVATE
  absl::check
  absl::log
  absl::log_entry
  absl::log_globals
  absl::log_initialize
  absl::log_sink
  absl::log_sink_registry
  absl::raw_logging_internal
  absl::strings
  wlcom-protocols
  Wlroots::wlroots
  PkgConfig::WAYLAND_SERVER
  # lsg_immersive_client is a client of the host display of the wayland backend
  PkgConfig::WAYLAND_CLIENT
  PkgConfig::WLCOM_DEPS
  PkgConfig::SDBUS
  Threads::Threads
  m
  dl
  rt
)
# lsg_immersive_client needs the dde_shell client header. Its interface objects
# already come from wlcom-protocols, so only the header generation is needed.
add_dependencies(flakewm wlcom-client-protocol-dde-shell)

if(HAVE_NLS)
  target_link_libraries(flakewm PRIVATE Intl::Intl)
endif()

if(HAVE_XWAYLAND)
  target_link_libraries(flakewm PRIVATE PkgConfig::WLCOM_XWAYLAND_DEPS)
endif()

if(HAVE_LIBUNWIND)
  target_link_libraries(flakewm PRIVATE PkgConfig::LIBUNWIND)
else()
  target_include_directories(flakewm PRIVATE ${Backtrace_INCLUDE_DIRS})
  target_link_libraries(flakewm PRIVATE ${Backtrace_LIBRARIES})
endif()

if(HAVE_LIBEIS)
  target_link_libraries(flakewm PRIVATE PkgConfig::LIBEIS)
endif()

if(WLCOM_TRACY)
  target_link_libraries(flakewm PRIVATE PkgConfig::TRACY)
endif()

# Plugins resolve compositor symbols at load time, see wlcom.syms.
set(wlcom_symbols_file "${PROJECT_SOURCE_DIR}/wlcom.syms")
if(CMAKE_SYSTEM_NAME STREQUAL "FreeBSD")
  # also keeps environ and __progname, which live in the executable there
  set(wlcom_symbols_file "${PROJECT_SOURCE_DIR}/wlcom.freebsd.syms")
endif()
set_target_properties(flakewm PROPERTIES
  # Keep ./build/flakewm working for nested test runs.
  RUNTIME_OUTPUT_DIRECTORY "${PROJECT_BINARY_DIR}"
  ENABLE_EXPORTS ON
  LINK_DEPENDS "${wlcom_symbols_file}"
)
target_link_options(flakewm PRIVATE
  "LINKER:--version-script,${wlcom_symbols_file}"
)

install(TARGETS flakewm RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
if(WLCOM_PRIVATE_LIBDIR)
  file(RELATIVE_PATH _wlcom_private_lib_rel
    "${CMAKE_INSTALL_PREFIX}/${CMAKE_INSTALL_BINDIR}"
    "${CMAKE_INSTALL_PREFIX}/${WLCOM_PRIVATE_LIBDIR}")
  set_property(TARGET flakewm PROPERTY INSTALL_RPATH "\$ORIGIN/${_wlcom_private_lib_rel}")
endif()

# shell/gxde/kwin_shim
#
# A Qt shim that stands in for the parts of KWin the gxde-kwin QML frontends
# (shell/gxde/window_switcher) use, backed by flakewm through libkywc.
if(WLCOM_LIBKYWC)
  # thumbnail_item uses <qpa/...>. Qt >= 6.9 ships the private module as its
  # own package, older releases create Qt6::GuiPrivate along with Qt6::Gui.
  find_package(Qt6 QUIET COMPONENTS Core DBus Gui Quick Qml
    OPTIONAL_COMPONENTS GuiPrivate
  )
  if(Qt6_FOUND AND TARGET Qt6::GuiPrivate)
    pkg_check_modules(KWIN_SHIM_DEPS REQUIRED IMPORTED_TARGET
      egl glesv2 libdrm
    )

    qt6_add_resources(kwin_shim_resources shell/gxde/kwin_shim/resources.qrc)

    add_library(occultation-exoskeleton STATIC
      shell/gxde/kwin_shim/exoskeleton/exoskeleton.cc
      shell/gxde/kwin_shim/exoskeleton/exoskeleton.h
      shell/gxde/kwin_shim/icon_item/icon_item.cc
      shell/gxde/kwin_shim/icon_item/icon_item.h
      shell/gxde/kwin_shim/registration/registration.cc
      shell/gxde/kwin_shim/switcher_item/switcher_item.cc
      shell/gxde/kwin_shim/switcher_item/switcher_item.h
      shell/gxde/kwin_shim/switcher_model/switcher_model.cc
      shell/gxde/kwin_shim/switcher_model/switcher_model.h
      shell/gxde/kwin_shim/thumbnail_item/thumbnail_item.cc
      shell/gxde/kwin_shim/thumbnail_item/thumbnail_item.h
      ${kwin_shim_resources}
    )
    set_target_properties(occultation-exoskeleton PROPERTIES AUTOMOC ON)
    target_compile_options(occultation-exoskeleton PUBLIC -Wno-unused-parameter)
    target_include_directories(occultation-exoskeleton PUBLIC
      "${PROJECT_SOURCE_DIR}"
    )
    target_link_libraries(occultation-exoskeleton PUBLIC
      Qt6::Core
      Qt6::DBus
      Qt6::Gui
      Qt6::GuiPrivate
      Qt6::Quick
      Qt6::Qml
      kywc
      PkgConfig::KWIN_SHIM_DEPS
    )

    add_executable(occultation-qml-smoke EXCLUDE_FROM_ALL
      shell/gxde/kwin_shim/smoke/smoke.cc
    )
    target_link_libraries(occultation-qml-smoke PRIVATE occultation-exoskeleton)

    add_executable(occultation-switcher-preview EXCLUDE_FROM_ALL
      shell/gxde/kwin_shim/preview/preview.cc
      shell/gxde/kwin_shim/preview_model/preview_model.cc
      shell/gxde/kwin_shim/preview_model/preview_model.h
      shell/gxde/kwin_shim/preview_switcher/preview_switcher.cc
      shell/gxde/kwin_shim/preview_switcher/preview_switcher.h
      shell/gxde/kwin_shim/preview_thumbnail_item/preview_thumbnail_item.cc
      shell/gxde/kwin_shim/preview_thumbnail_item/preview_thumbnail_item.h
    )
    set_target_properties(occultation-switcher-preview PROPERTIES AUTOMOC ON)
    target_link_libraries(occultation-switcher-preview PRIVATE
      occultation-exoskeleton
    )

    # occultation-qml-smoke is not built by default; build it on demand before
    # the test runs.
    add_test(NAME occultation-qml-smoke-build
      COMMAND "${CMAKE_COMMAND}" --build "${CMAKE_BINARY_DIR}"
        --target occultation-qml-smoke --config $<CONFIG>
    )
    set_tests_properties(occultation-qml-smoke-build PROPERTIES
      FIXTURES_SETUP occultation-qml-smoke-binary
    )
    add_test(NAME occultation-qml-smoke COMMAND occultation-qml-smoke)
    set_tests_properties(occultation-qml-smoke PROPERTIES
      LABELS occultation
      FIXTURES_REQUIRED occultation-qml-smoke-binary
      ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software"
    )
  else()
    message(WARNING "Qt 6 Quick was not found; the KWin shim will not be built")
  endif()
endif()

add_executable(text-input-state-test
  "${PROJECT_SOURCE_DIR}/tests/text-input-state.c"
  input/text_input_v1.c)
target_include_directories(text-input-state-test PRIVATE "${PROJECT_SOURCE_DIR}/include")
target_link_libraries(text-input-state-test PRIVATE wlcom-protocols Wlroots::wlroots
  PkgConfig::WAYLAND_SERVER)
add_test(NAME text-input-state COMMAND text-input-state-test)

add_executable(scale-geometry-test "${PROJECT_SOURCE_DIR}/tests/scale-geometry.c")
target_include_directories(scale-geometry-test PRIVATE "${PROJECT_SOURCE_DIR}/include")
target_link_libraries(scale-geometry-test PRIVATE m)
add_test(NAME scale-geometry COMMAND scale-geometry-test)

add_executable(theme-transition-test
  "${PROJECT_SOURCE_DIR}/tests/theme-transition.c" theme/transition.c)
target_include_directories(theme-transition-test PRIVATE
  "${PROJECT_SOURCE_DIR}" "${PROJECT_SOURCE_DIR}/include")
target_link_libraries(theme-transition-test PRIVATE PkgConfig::WAYLAND_SERVER m)
add_test(NAME theme-transition COMMAND theme-transition-test)

find_program(GXDE_APPEARANCE_DBUS_RUN_SESSION dbus-run-session)
if(GXDE_APPEARANCE_DBUS_RUN_SESSION)
  add_executable(gxde-appearance-test "${PROJECT_SOURCE_DIR}/tests/gxde-appearance.c"
    shell/gxde/appearance/appearance.c)
  target_include_directories(gxde-appearance-test PRIVATE
    "${PROJECT_SOURCE_DIR}" "${PROJECT_SOURCE_DIR}/include")
  target_link_libraries(gxde-appearance-test PRIVATE PkgConfig::SDBUS
    PkgConfig::WAYLAND_SERVER PkgConfig::WLCOM_DEPS)
  add_test(NAME gxde-appearance
    COMMAND "${GXDE_APPEARANCE_DBUS_RUN_SESSION}" -- "$<TARGET_FILE:gxde-appearance-test>")
endif()

find_program(WLCOM_TEST_DBUS_RUN_SESSION dbus-run-session)
if(WLCOM_TEST_DBUS_RUN_SESSION AND CMAKE_SYSTEM_NAME STREQUAL "Linux")
  # Client tests for the wlroots 0.20.3 adaptation, see WLR_UPGRADE.md. Each
  # runs in an isolated headless flakewm; exit code 77 means skipped.
  set(_headless_client "${PROJECT_SOURCE_DIR}/tests/run-headless-client.sh")
  set(_test_bus --config-file=${PROJECT_SOURCE_DIR}/tests/session-bus.conf)

  add_executable(scene-buffer-import-test "${PROJECT_SOURCE_DIR}/tests/scene-buffer-import.c")
  target_compile_definitions(scene-buffer-import-test PRIVATE _POSIX_C_SOURCE=200809L)
  target_link_libraries(scene-buffer-import-test PRIVATE wlcom-client-protocol-xdg-shell
    wlcom-client-protocol-viewporter PkgConfig::WAYLAND_CLIENT)
  add_test(NAME scene-buffer-import
    COMMAND "${WLCOM_TEST_DBUS_RUN_SESSION}" ${_test_bus} -- sh "${_headless_client}"
      "$<TARGET_FILE:flakewm>" pixman 0 "Failed to upload buffer"
      "$<TARGET_FILE:scene-buffer-import-test>")
  set_tests_properties(scene-buffer-import PROPERTIES TIMEOUT 60 SKIP_RETURN_CODE 77)
  # No output can be enabled when the renderer cannot allocate buffers, as on
  # virtual machines without 3D acceleration. Mapping windows must not crash.
  add_test(NAME no-output-xdg
    COMMAND "${WLCOM_TEST_DBUS_RUN_SESSION}" ${_test_bus} -- sh "${_headless_client}"
      "$<TARGET_FILE:flakewm>" noalloc 0 "All outputs will be disabled"
      "$<TARGET_FILE:scene-buffer-import-test>" --no-output)
  set_tests_properties(no-output-xdg PROPERTIES TIMEOUT 60 SKIP_RETURN_CODE 77)

  add_executable(syncobj-release-test "${PROJECT_SOURCE_DIR}/tests/syncobj-release.c")
  target_link_libraries(syncobj-release-test PRIVATE wlcom-client-protocol-xdg-shell
    wlcom-client-protocol-linux-dmabuf-v1 wlcom-client-protocol-linux-drm-syncobj-v1
    PkgConfig::WLCOM_DEPS PkgConfig::WAYLAND_CLIENT)
  add_test(NAME syncobj-release
    COMMAND "${WLCOM_TEST_DBUS_RUN_SESSION}" ${_test_bus} -- sh "${_headless_client}"
      "$<TARGET_FILE:flakewm>" gl 0 - "$<TARGET_FILE:syncobj-release-test>")
  set_tests_properties(syncobj-release PROPERTIES TIMEOUT 60 SKIP_RETURN_CODE 77)
  # Only the fallback output: client textures are dropped while no EGL context
  # is current, which must not abort.
  add_test(NAME syncobj-release-fallback
    COMMAND "${WLCOM_TEST_DBUS_RUN_SESSION}" ${_test_bus} -- sh "${_headless_client}"
      "$<TARGET_FILE:flakewm>" gl 0 - "$<TARGET_FILE:syncobj-release-test>")
  set_tests_properties(syncobj-release-fallback PROPERTIES TIMEOUT 60 SKIP_RETURN_CODE 77
    ENVIRONMENT FLAKEWM_TEST_OUTPUTS=0)

  # Copies a window into shm buffers with and without row padding, which the
  # OpenGL renderer reads back in one call each.
  add_executable(capture-readback-test "${PROJECT_SOURCE_DIR}/tests/capture-readback.c")
  target_compile_definitions(capture-readback-test PRIVATE _GNU_SOURCE)
  target_link_libraries(capture-readback-test PRIVATE wlcom-client-protocol-xdg-shell
    wlcom-client-protocol-ext-foreign-toplevel-list-v1
    wlcom-client-protocol-ext-image-capture-source-v1
    wlcom-client-protocol-ext-image-copy-capture-v1 PkgConfig::WAYLAND_CLIENT)
  foreach(_renderer gl pixman)
    add_test(NAME capture-readback-${_renderer}
      COMMAND "${WLCOM_TEST_DBUS_RUN_SESSION}" ${_test_bus} -- sh "${_headless_client}"
        "$<TARGET_FILE:flakewm>" ${_renderer} 0 - "$<TARGET_FILE:capture-readback-test>")
    set_tests_properties(capture-readback-${_renderer} PROPERTIES TIMEOUT 60
      SKIP_RETURN_CODE 77)
  endforeach()

  if(WLCOM_WLR_LAYER_SHELL AND WLCOM_WLR_OUTPUT)
    # A panel on one of two mirrored outputs reserves its space on both.
    add_executable(mirrored-usable-area-test
      "${PROJECT_SOURCE_DIR}/tests/mirrored-usable-area.c")
    target_compile_definitions(mirrored-usable-area-test PRIVATE _GNU_SOURCE)
    target_link_libraries(mirrored-usable-area-test PRIVATE wlcom-client-protocol-xdg-shell
      wlcom-client-protocol-zwlr-layer-shell-v1
      wlcom-client-protocol-wlr-output-management-v1 PkgConfig::WAYLAND_CLIENT)
    add_test(NAME mirrored-usable-area
      COMMAND "${WLCOM_TEST_DBUS_RUN_SESSION}" ${_test_bus} -- sh "${_headless_client}"
        "$<TARGET_FILE:flakewm>" pixman 0 - "$<TARGET_FILE:mirrored-usable-area-test>")
    set_tests_properties(mirrored-usable-area PROPERTIES TIMEOUT 60 SKIP_RETURN_CODE 77
      ENVIRONMENT FLAKEWM_TEST_OUTPUTS=2)
  endif()

  if(HAVE_XWAYLAND)
    add_executable(xwayland-association-test
      "${PROJECT_SOURCE_DIR}/tests/xwayland-association.c")
    target_link_libraries(xwayland-association-test PRIVATE PkgConfig::WLCOM_DEPS)
    add_test(NAME xwayland-association
      COMMAND "${WLCOM_TEST_DBUS_RUN_SESSION}" ${_test_bus} -- sh "${_headless_client}"
        "$<TARGET_FILE:flakewm>" pixman 1 - "$<TARGET_FILE:xwayland-association-test>")
    set_tests_properties(xwayland-association PROPERTIES TIMEOUT 120 SKIP_RETURN_CODE 77)
    add_test(NAME no-output-xwayland
      COMMAND "${WLCOM_TEST_DBUS_RUN_SESSION}" ${_test_bus} -- sh "${_headless_client}"
        "$<TARGET_FILE:flakewm>" noalloc 1 "All outputs will be disabled"
        "$<TARGET_FILE:xwayland-association-test>")
    set_tests_properties(no-output-xwayland PROPERTIES TIMEOUT 120 SKIP_RETURN_CODE 77)
  endif()

  add_executable(ai-input-use-test "${PROJECT_SOURCE_DIR}/tests/ai-input-use.c")
  target_compile_definitions(ai-input-use-test PRIVATE _POSIX_C_SOURCE=200809L)
  target_link_libraries(ai-input-use-test PRIVATE wlcom-client-protocol-gxde-ai-input-use-v1
    wlcom-client-protocol-ext-session-lock-v1 wlcom-client-protocol-xdg-shell
    wlcom-client-protocol-wlr-virtual-pointer-v1
    PkgConfig::WAYLAND_CLIENT)
  add_test(NAME ai-input-use
    COMMAND "${WLCOM_TEST_DBUS_RUN_SESSION}" ${_test_bus} -- sh "${PROJECT_SOURCE_DIR}/tests/run-ai-input-use.sh"
      "$<TARGET_FILE:flakewm>" "$<TARGET_FILE:ai-input-use-test>" 1)
  add_test(NAME ai-input-use-disabled
    COMMAND "${WLCOM_TEST_DBUS_RUN_SESSION}" ${_test_bus} -- sh "${PROJECT_SOURCE_DIR}/tests/run-ai-input-use.sh"
      "$<TARGET_FILE:flakewm>" "$<TARGET_FILE:ai-input-use-test>" 0)
  add_test(NAME ai-input-use-revoke
    COMMAND "${WLCOM_TEST_DBUS_RUN_SESSION}" ${_test_bus} -- sh "${PROJECT_SOURCE_DIR}/tests/run-ai-input-use.sh"
      "$<TARGET_FILE:flakewm>" "$<TARGET_FILE:ai-input-use-test>" revoke)
  set_tests_properties(ai-input-use ai-input-use-disabled ai-input-use-revoke PROPERTIES TIMEOUT 30)
endif()
