#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Copy ORCH's engine sources (github.com/Plieuw/orch, firmware/include + firmware/src) into firmware/src/orch/,
# unchanged, and record which commit:  tools/vendor_orch.sh PATH_TO_ORCH_CHECKOUT
set -e
src=${1:?usage: tools/vendor_orch.sh PATH_TO_ORCH_CHECKOUT}
dst="$(dirname "$0")/../firmware/src/orch"
mkdir -p "$dst"
rm -f "$dst"/*.c "$dst"/*.h
cp "$src"/firmware/include/*.h "$src"/firmware/src/*.c "$dst"/
cp "$src"/firmware/src/*.h "$dst"/ 2>/dev/null || true
{
    echo "Vendored from https://github.com/Plieuw/orch (GPL-3.0-only), unchanged."
    echo "commit: $(git -C "$src" rev-parse HEAD)"
    echo "branch: $(git -C "$src" rev-parse --abbrev-ref HEAD)"
    echo "Update: tools/vendor_orch.sh PATH_TO_ORCH_CHECKOUT"
} > "$dst/VENDORED"
echo "vendored $(ls "$dst"/*.c | wc -l) sources, $(ls "$dst"/*.h | wc -l) headers from $(git -C "$src" rev-parse --short HEAD)"
