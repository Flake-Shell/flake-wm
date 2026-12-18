#!/bin/sh
# SPDX-FileCopyrightText: CharOfString <root@charofstring.cc>
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Runs one test client inside an isolated headless flakewm.
#
# Usage: run-headless-client.sh COMPOSITOR RENDERER XWAYLAND LOG_PATTERN CLIENT [ARGS...]
#   RENDERER     pixman, or gl for the first usable render node
#   XWAYLAND     1 to start Xwayland, 0 to run without it
#   LOG_PATTERN  text the compositor log must contain, or - for none
#
# flakewm starts the client as its session process, so the client only sees
# the private Wayland socket and the private X display. The test fails if the
# client fails or if flakewm does not exit cleanly afterwards. Exit code 77
# means skipped.

set -eu

compositor=$1
renderer=$2
xwayland=$3
pattern=$4
shift 4

runtime=$(mktemp -d)
log="$runtime/flakewm.log"
cleanup() {
    status=$?
    if [ -n "${pid:-}" ] && kill -0 "$pid" 2>/dev/null; then
        kill "$pid" 2>/dev/null || true
        wait "$pid" 2>/dev/null || true
    fi
    if [ "$status" -ne 0 ] && [ "$status" -ne 77 ]; then
        echo "--- flakewm log"
        cat "$log" 2>/dev/null || true
        echo "--- client log"
        cat "$runtime/client.log" 2>/dev/null || true
    fi
    rm -rf "$runtime"
    exit "$status"
}
trap cleanup EXIT

unset WAYLAND_DISPLAY WAYLAND_SOCKET DISPLAY
export XDG_RUNTIME_DIR="$runtime"
export XDG_CONFIG_HOME="$runtime/config"
export XDG_CACHE_HOME="$runtime/cache"
export LC_ALL=C
export WLR_BACKENDS=headless
export WLR_HEADLESS_OUTPUTS=1
mkdir "$XDG_CONFIG_HOME" "$XDG_CACHE_HOME"

case "$renderer" in
pixman)
    export KYWC_RENDERER=pixman
    ;;
gl)
    unset KYWC_RENDERER
    node=
    for candidate in /dev/dri/renderD*; do
        if [ -r "$candidate" ] && [ -w "$candidate" ]; then
            node=$candidate
            break
        fi
    done
    if [ -z "$node" ]; then
        echo "SKIP: no usable render node"
        exit 77
    fi
    # flakewm refuses a software fallback when a render node is requested.
    export WLR_RENDER_DRM_DEVICE="$node"
    ;;
*)
    echo "unknown renderer $renderer"
    exit 2
    ;;
esac

flags=
if [ "$xwayland" = "1" ]; then
    if ! command -v Xwayland > /dev/null; then
        echo "SKIP: Xwayland not found"
        exit 77
    fi
else
    flags=-Dnoxwayland
fi

# The session command is split with wordexp(), so pass the client and its
# arguments through a script instead.
session="$runtime/session.sh"
{
    echo '#!/bin/sh'
    printf 'exec > "%s" 2>&1\n' "$runtime/client.log"
    printf '"%s"' "$1"
    shift
    for arg in "$@"; do
        printf ' "%s"' "$arg"
    done
    printf '\necho $? > "%s"\n' "$runtime/client.rc"
} > "$session"
chmod +x "$session"

# flakewm exits on its own once the session process ends.
"$compositor" $flags -s "$session" > "$log" 2>&1 &
pid=$!
compositor_status=0
wait "$pid" || compositor_status=$?
pid=

if [ ! -f "$runtime/client.rc" ]; then
    echo "client did not run"
    exit 1
fi
client_status=$(cat "$runtime/client.rc")
if [ "$client_status" -eq 77 ]; then
    cat "$runtime/client.log"
    exit 77
fi
if [ "$client_status" -ne 0 ]; then
    echo "client failed with $client_status"
    exit 1
fi
if [ "$compositor_status" -ne 0 ]; then
    echo "flakewm exited with $compositor_status"
    exit 1
fi
if [ "$pattern" != "-" ] && ! grep -q "$pattern" "$log"; then
    echo "flakewm log lacks: $pattern"
    exit 1
fi
cat "$runtime/client.log"
