#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
cd "$ROOT"

if [[ ! -x "$ROOT/.toolchain/nax-src/build/nax" ]]; then
    "$ROOT/scripts/bootstrap-nax.sh"
fi

FIXTURE="$ROOT/examples/openui_stream/fixtures/order_form.openui"
has_file=0
for arg in "$@"; do
    if [[ "$arg" == "--file" ]]; then
        has_file=1
    fi
done

case "$(uname -s):$(uname -m)" in
    Linux:x86_64)
        OUTPUT="$ROOT/build-linux/openui_stream"
        NAXUI_BUILD_SUPPORT_BINARIES=0 \
            "$ROOT/scripts/build-native.sh" \
            "$ROOT/examples/openui_stream/openui_stream.n" "$OUTPUT"
        ;;
    Darwin:arm64)
        OUTPUT="$ROOT/build-macos/openui_stream"
        NAXUI_BUILD_SUPPORT_BINARIES=0 \
            "$ROOT/scripts/build-native-macos.sh" \
            "$ROOT/examples/openui_stream/openui_stream.n" "$OUTPUT"
        ;;
    *)
        echo "error: OpenUI demo supports Linux x86_64 and macOS arm64, matching NaxUI's native targets." >&2
        echo "       Host: $(uname -s) $(uname -m)" >&2
        exit 2
        ;;
esac

if [[ "$has_file" == "0" ]]; then
    set -- --file "$FIXTURE" "$@"
fi

exec "$OUTPUT" "$@"
