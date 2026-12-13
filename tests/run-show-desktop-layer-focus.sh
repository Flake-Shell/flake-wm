#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
set -eu
cd "$(dirname "$0")/.."
build_dir=$(mktemp -d "$PWD/tests/.show-desktop-layer-focus.XXXXXX")
trap 'rm -rf "$build_dir"' EXIT HUP INT TERM
wayland-scanner server-header protocols/wlr-layer-shell-unstable-v1.xml \
    "$build_dir/wlr-layer-shell-unstable-v1-protocol.h"
# Intentional splitting for compiler flags and pkg-config output.
${CC:-cc} -std=c11 -Wall -Wextra -Werror -Wno-unused-parameter \
    -D_GNU_SOURCE -DWLR_USE_UNSTABLE -DHAVE_WLR_LAYER_SHELL=1 \
    ${CFLAGS:-} -UNDEBUG -I"$build_dir" -I. -Iinclude -Ilibs/wlroots/include \
    $(pkg-config --cflags wayland-server pixman-1 xkbcommon json-c) \
    -ffunction-sections -fdata-sections tests/show-desktop-layer-focus.c \
    -Wl,--gc-sections $(pkg-config --libs wayland-server) -o "$build_dir/test"
timeout 20 "$build_dir/test"
printf '%s\n' 'show desktop layer focus tests passed'
