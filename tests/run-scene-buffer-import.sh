#!/bin/sh
# SPDX-FileCopyrightText: CharOfString <root@charofstring.cc>
#
# SPDX-License-Identifier: GPL-3.0-or-later

set -eu

runtime=$(mktemp -d)
log="$runtime/flakewm.log"
cleanup() {
    status=$?
    if [ -n "${pid:-}" ]; then
        kill "$pid" 2>/dev/null || true
        wait "$pid" || status=$?
    fi
    if [ "$status" -ne 0 ]; then
        cat "$log"
    fi
    rm -rf "$runtime"
    exit "$status"
}
trap cleanup EXIT

export XDG_RUNTIME_DIR="$runtime"
export XDG_CONFIG_HOME="$runtime/config"
export XDG_CACHE_HOME="$runtime/cache"
export WAYLAND_DISPLAY=wayland-0
unset WAYLAND_SOCKET
export WLR_BACKENDS=headless
export WLR_HEADLESS_OUTPUTS=1
export KYWC_RENDERER=pixman
mkdir "$XDG_CONFIG_HOME" "$XDG_CACHE_HOME"

"$1" -Dnoxwayland > "$log" 2>&1 &
pid=$!
for attempt in $(seq 1 200); do
    if [ -S "$runtime/$WAYLAND_DISPLAY" ]; then
        break
    fi
    kill -0 "$pid"
    sleep 0.05
done
test -S "$runtime/$WAYLAND_DISPLAY"
timeout 10 "$2"
grep -q 'Failed to upload buffer' "$log"
