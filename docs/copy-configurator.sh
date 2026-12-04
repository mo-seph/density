#!/usr/bin/env bash
# Copy the parts of the configurator that the browser needs into the built site.
# Used by docs/build-site.sh and .github/workflows/pages.yml, so both publish the same files.
#
#   docs/copy-configurator.sh <web dir> <destination>
#
# Copies index.html, css/, js/, boards/ and the built files in wasm/ (not tests, build scripts,
# package.json or the C++ sources). The destination is replaced; this also replaces the
# placeholder page MkDocs builds from docs/configurator.md.
set -euo pipefail

WEB="$1"
DEST="$2"

for f in index.html css js boards wasm/density.js wasm/density.wasm; do
    if [ ! -e "$WEB/$f" ]; then
        echo "copy-configurator.sh: $WEB/$f is missing" >&2
        exit 1
    fi
done

rm -rf "$DEST"
mkdir -p "$DEST/wasm"
cp "$WEB/index.html" "$DEST/"
cp -R "$WEB/css" "$WEB/js" "$WEB/boards" "$DEST/"
# Built WebAssembly and the small JSON files beside it (build-info.json for the page footer).
cp "$WEB/wasm/density.js" "$WEB/wasm/density.wasm" "$DEST/wasm/"
for j in "$WEB"/wasm/*.json; do
    [ -e "$j" ] && cp "$j" "$DEST/wasm/"
done
echo "Configurator copied to $DEST"
