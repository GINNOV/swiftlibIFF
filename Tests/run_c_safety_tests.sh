#!/bin/bash
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT_DIR="$(cd "$SCRIPT_DIR/.." && pwd)"
BUILD_DIR="$(mktemp -d "${TMPDIR:-/tmp}/swiftlibiff-c-tests.XXXXXX")"
trap 'rm -rf "$BUILD_DIR"' EXIT

clang \
    -std=c17 \
    -Wall -Wextra -Werror \
    -fsanitize=address,undefined \
    -fno-omit-frame-pointer \
    -O1 -g \
    -I"$ROOT_DIR/Sources/CSafeIFF/include" \
    "$ROOT_DIR/Sources/CSafeIFF/safe_iff.c" \
    "$SCRIPT_DIR/CSafeIFFTests/IFFDecoderSafetyTests.c" \
    -framework CoreGraphics \
    -framework CoreFoundation \
    -o "$BUILD_DIR/IFFDecoderSafetyTests"

"$BUILD_DIR/IFFDecoderSafetyTests"
