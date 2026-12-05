#!/bin/sh
# SPDX-FileCopyrightText: 2026 GXDE OS Team
#
# SPDX-License-Identifier: GPL-3.0-or-later

set -eu

compositor=$1
client=$2
enabled=$3

runtime=$(mktemp -d)
cleanup() {
    if [ -n "${pid:-}" ]; then
        kill "$pid" 2>/dev/null || true
        if ! wait "$pid"; then
            cat "$runtime/flakewm.log"
        fi
    fi
    rm -rf "$runtime"
}
trap cleanup EXIT

export XDG_RUNTIME_DIR="$runtime"
export XDG_CONFIG_HOME="$runtime/config"
export XDG_CACHE_HOME="$runtime/cache"
export WAYLAND_DISPLAY=wayland-0
export LC_ALL=C
unset WAYLAND_SOCKET
export WLR_BACKENDS=headless
export WLR_HEADLESS_OUTPUTS=1
export KYWC_RENDERER=pixman
export KYWC_RENDERER_ALLOW_SOFTWARE=1
export FLAKEWM_AI_INPUT_USE="$enabled"
mkdir "$XDG_CONFIG_HOME" "$XDG_CACHE_HOME"

"$compositor" -Dnoxwayland > "$runtime/flakewm.log" 2>&1 &
pid=$!
for attempt in $(seq 1 200); do
    if [ -S "$XDG_RUNTIME_DIR/$WAYLAND_DISPLAY" ]; then
        break
    fi
    if ! kill -0 "$pid" 2>/dev/null; then
        cat "$runtime/flakewm.log"
        exit 1
    fi
    sleep 0.05
done

if [ "$enabled" = "1" ]; then
    "$client"
else
    "$client" --disabled
fi
kill "$pid"
status=0
wait "$pid" || status=$?
pid=
if [ "$status" -ne 0 ]; then
    cat "$runtime/flakewm.log"
    exit "$status"
fi
