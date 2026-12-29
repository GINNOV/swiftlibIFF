# Changelog

All notable changes to swiftlibIFF are documented here.

## 1.0.0 - 2026-12-28

First release of the memory-safe SwiftPM IFF/ILBM/PBM decoder package (`CSafeIFF` + `SwiftLibIFF`), shared by [PixDeluxe](https://github.com/GINNOV/PixDeluxe) and [IFFViewer](https://github.com/GINNOV/IFFViewer).

### Highlights

- **Safe C17 Core (`CSafeIFF`)**: bounds- and overflow-checked chunk parsing, ByteRun1 decompression, bitplane decoding, HAM6/HAM8 with per-scanline hold reset, EHB (`i + 32`), `masking == 1` & `2` with `{0, 0, 0, 0}` premultiplied alpha, CMAP-less 1–8 bit grayscale fallback, and odd-width PBM even-byte row padding.
- **Idiomatic Swift API (`SwiftLibIFF`)**: `IFFDecoder.decode(data:withAlpha:includeChunkyData:)` returning `CGImage`, byte-swapped `IFFMetadata`, and optional chunky pixel indices (`[UInt8]?`).
- **Verification**: ASan/UBSan C safety test suite (`-Wall -Wextra -Werror -fsanitize=address,undefined`), Swift Testing suite (strict concurrency), and universal `arm64` + `x86_64` macOS builds.
