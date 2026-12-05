#!/bin/sh
# SPDX-FileCopyrightText: 2026 GXDE OS Team
# SPDX-License-Identifier: GPL-3.0-or-later

set -eu

xgettext=$1
msgcmp=$2
source_dir=$3
catalog_dir=$4

scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT
template="$scratch/ai-input.pot"

"$xgettext" --directory="$source_dir" --output="$template" --keyword=tr --from-code=UTF-8 \
    examples/ai_input_request.c \
    src/shell/gxde/ai_input_consent_dialog/ai_input_consent_dialog.cc \
    src/shell/gxde/ai_input_overlays/ai_input_overlays.cc

for lang in ar es fr ja ko ru zh_CN zh_HK zh_TW; do
    if [ ! -s "$catalog_dir/$lang.gmo" ]; then
        echo "Missing compiled AI input catalog for $lang" >&2
        exit 1
    fi
    # On success, unrelated compositor entries can produce warnings.
    if ! "$msgcmp" --no-fuzzy-matching "$source_dir/po/$lang.po" "$template" \
        >"$scratch/msgcmp.log" 2>&1; then
        cat "$scratch/msgcmp.log" >&2
        exit 1
    fi
done
