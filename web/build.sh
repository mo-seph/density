#!/usr/bin/env bash
# Build the firmware core (firmware/lib/core) plus the browser Hal (web/wasm) to WebAssembly,
# and refresh the page's copies of the board definitions (sync-boards.sh).
# Output: web/wasm/density.js (ES module loader) and web/wasm/density.wasm. Both are checked
# in, so the page works without Emscripten; run this after any change to firmware/lib/core.
#
# Needs:
#   - Emscripten (emcc). Looked for on PATH, then in $EMSDK, then in ~/emsdk.
#   - ArduinoJson headers, which PlatformIO fetches into .pio/libdeps/native/ArduinoJson
#     the first time the native tests run:  ~/.platformio/penv/bin/pio test -e native
#     (or set ARDUINOJSON_SRC to a folder containing ArduinoJson.h).
set -euo pipefail

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
FW="$(cd "$HERE/../firmware" && pwd)"
OUT="$HERE/wasm"

if ! command -v em++ >/dev/null 2>&1; then
    for env in "${EMSDK:-}/emsdk_env.sh" "$HOME/emsdk/emsdk_env.sh"; do
        if [ -f "$env" ]; then
            # shellcheck disable=SC1090
            source "$env" >/dev/null 2>&1
            break
        fi
    done
fi
if ! command -v em++ >/dev/null 2>&1; then
    cat >&2 <<'EOF'
build.sh: emcc (Emscripten) not found.
Install the emsdk outside this project, for example:
    git clone https://github.com/emscripten-core/emsdk.git ~/emsdk
    cd ~/emsdk && ./emsdk install latest && ./emsdk activate latest
(emsdk needs Python 3.10 or newer; if the default python3 is older, set
 EMSDK_PYTHON=/path/to/python3.12 before running ./emsdk.)
Then run this script again; it finds ~/emsdk by itself.
EOF
    exit 1
fi

AJ="${ARDUINOJSON_SRC:-$FW/.pio/libdeps/native/ArduinoJson/src}"
if [ ! -f "$AJ/ArduinoJson.h" ]; then
    cat >&2 <<EOF
build.sh: ArduinoJson headers not found at
    $AJ
PlatformIO downloads them the first time the native tests run. From $FW run:
    ~/.platformio/penv/bin/pio test -e native
(or set ARDUINOJSON_SRC to a folder containing ArduinoJson.h).
EOF
    exit 1
fi

echo "emcc: $(emcc --version 2>/dev/null | head -n1)"
echo "ArduinoJson: $AJ"

CORE_SRC=("$FW"/lib/core/src/*.cpp)

em++ -std=gnu++17 -O2 -Wall -Wextra -Wno-unused-parameter \
    -fno-exceptions -fno-rtti \
    -I "$FW/lib/core/include" -I "$FW/lib/core/src" -I "$AJ" -I "$OUT" \
    "${CORE_SRC[@]}" "$OUT/density_web.cpp" \
    -o "$OUT/density.js" \
    -sMODULARIZE=1 -sEXPORT_ES6=1 -sEXPORT_NAME=createDensity \
    -sENVIRONMENT=web,node \
    -sALLOW_MEMORY_GROWTH=1 -sINITIAL_MEMORY=4194304 \
    -sFILESYSTEM=0 \
    -sEXPORTED_RUNTIME_METHODS=cwrap,UTF8ToString,stringToUTF8,lengthBytesUTF8,HEAPU8 \
    -sEXPORTED_FUNCTIONS=_malloc,_free

# The page fetches board layouts and example configs from web/boards/. The prototype's sources
# are in hardware/density-proto/board/ (outside web/, so not served when only web/ is published);
# copy them in. The smoke test fails if a copy differs from its source.
"$HERE/sync-boards.sh"

# Record what was built, for the page footer and for anyone wondering if it is stale.
{
    echo "{"
    echo "  \"built\": \"$(date -u +%Y-%m-%dT%H:%M:%SZ)\","
    echo "  \"emscripten\": \"$(emcc --version 2>/dev/null | head -n1 | sed -E 's/.* ([0-9]+\.[0-9]+\.[0-9]+).*/\1/')\","
    echo "  \"core_commit\": \"$(git -C "$FW" log -1 --format=%h -- lib/core 2>/dev/null || echo unknown)\","
    echo "  \"core_dirty\": $( [ -n "$(git -C "$FW" status --porcelain -- lib/core 2>/dev/null)" ] && echo true || echo false)"
    echo "}"
} > "$OUT/build-info.json"

ls -l "$OUT/density.js" "$OUT/density.wasm"
cat "$OUT/build-info.json"
echo "Built. Check it with: npm test (in web/)"
