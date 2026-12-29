# swiftlibIFF

Memory-safe, zero-dependency Swift Package for decoding Amiga IFF (`ILBM` / `PBM`, HAM6/HAM8, EHB, ByteRun1, masking) into `CGImage` and metadata on macOS 13+.

[![Latest Release](https://img.shields.io/github/v/release/GINNOV/swiftlibIFF?label=Latest%20Release&style=for-the-badge&color=2ea043)](https://github.com/GINNOV/swiftlibIFF/releases/latest) [![Changelog](https://img.shields.io/badge/Changelog-What's%20New-0969da?style=for-the-badge)](CHANGELOG.md)

## Highlights

- **Hardened C17 decoder (`CSafeIFF`)** with bounds- and overflow-checked chunk parsing and ByteRun1 decompression.
- **Full Amiga format coverage**: planar `ILBM` (1–8 bitplanes), chunky `PBM`, `HAM6`/`HAM8`, `EHB`, masking, CMAP-less grayscale fallback, and `CAMG` aspect scaling.
- **Idiomatic Swift API (`SwiftLibIFF`)** returning `CGImage`, `Sendable` metadata, and optional chunky palette indices.

## Want to use or tweak it yourself?

Give this to your coding agent to add `swiftlibIFF` to your project or set it up locally if you want to massage the code yourself:

```text
Add https://github.com/GINNOV/swiftlibIFF (from 1.0.0) to my Swift project via Swift Package Manager using the SwiftLibIFF product (or CSafeIFF for C), or clone it locally and run `swift test` and `bash Tests/run_c_safety_tests.sh` so I can inspect and modify the decoder.
```

## Links & License

- Used by [PixDeluxe](https://github.com/GINNOV/PixDeluxe) and [IFFViewer](https://github.com/GINNOV/IFFViewer) · [CHANGELOG.md](CHANGELOG.md) · [Releases](https://github.com/GINNOV/swiftlibIFF/releases/latest) · [LICENSE](LICENSE)
