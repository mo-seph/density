#!/usr/bin/env bash
# Build the documentation site into site/, with the configurator in site/configurator/,
# the same way .github/workflows/pages.yml does on GitHub.
#
#   docs/build-site.sh            build (MkDocs --strict: any warning fails the build)
#   docs/build-site.sh --serve    build, then serve site/ on http://localhost:8000/
#
# MkDocs comes from a virtualenv in .venv-docs/ (created on first run from docs/requirements.txt;
# set VENV to use another). The configurator is copied from web/ as it is checked in: the
# WebAssembly is prebuilt, so no Emscripten is needed.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$ROOT"
VENV="${VENV:-$ROOT/.venv-docs}"

if [ ! -x "$VENV/bin/mkdocs" ]; then
    python3 -m venv "$VENV"
    "$VENV/bin/pip" install -q -r docs/requirements.txt
fi

"$VENV/bin/mkdocs" build --strict --site-dir "$ROOT/site"
"$ROOT/docs/copy-configurator.sh" "$ROOT/web" "$ROOT/site/configurator"

echo "Site built in $ROOT/site"
if [ "${1:-}" = "--serve" ]; then
    cd "$ROOT/site" && exec python3 -m http.server 8000
fi
