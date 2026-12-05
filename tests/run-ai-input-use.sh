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
    if [ -n "${nested_pid:-}" ]; then
        kill "$nested_pid" 2>/dev/null || true
        wait "$nested_pid" || cat "$runtime/nested.log"
    fi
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
wait_for_socket() {
    for attempt in $(seq 1 200); do
        if [ -S "$XDG_RUNTIME_DIR/$1" ]; then
            return
        fi
        if ! kill -0 "$2" 2>/dev/null; then
            break
        fi
        sleep 0.05
    done
    cat "$3"
    return 1
}
wait_for_socket "$WAYLAND_DISPLAY" "$pid" "$runtime/flakewm.log"

if [ "$enabled" = "revoke" ]; then
    mkdir "$runtime/nested-config"
    WLR_BACKENDS=wayland FLAKEWM_AI_INPUT_USE=1 XDG_CONFIG_HOME="$runtime/nested-config" \
        "$compositor" -Dnoxwayland > "$runtime/nested.log" 2>&1 &
    nested_pid=$!
    wait_for_socket wayland-1 "$nested_pid" "$runtime/nested.log"
    WAYLAND_DISPLAY=wayland-1 "$client" --revoked wayland-0
    kill "$nested_pid"
    nested_status=0
    wait "$nested_pid" || nested_status=$?
    nested_pid=
    if [ "$nested_status" -ne 0 ]; then
        cat "$runtime/nested.log"
        exit "$nested_status"
    fi
elif [ "$enabled" = "1" ]; then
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
