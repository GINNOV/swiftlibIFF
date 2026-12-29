# swiftlibIFF

Memory-safe, zero-dependency Swift Package for decoding Amiga IFF (`ILBM` / `PBM`, HAM6/HAM8, EHB, ByteRun1, masking) into `CGImage` and metadata on macOS 13+.

[![Latest Release](https://img.shields.io/github/v/release/GINNOV/swiftlibIFF?label=Latest%20Release&style=for-the-badge&color=2ea043)](https://github.com/GINNOV/swiftlibIFF/releases/latest) [![Changelog](https://img.shields.io/badge/Changelog-What's%20New-0969da?style=for-the-badge)](CHANGELOG.md) [![ginnov.github.io](https://img.shields.io/badge/Website-ginnov.github.io-6e40c9?style=for-the-badge)](https://ginnov.github.io)

## Highlights

- **Hardened C17 decoder (`CSafeIFF`)** with bounds- and overflow-checked chunk parsing and ByteRun1 decompression.
- **Full Amiga format coverage**: planar `ILBM` (1–8 bitplanes), chunky `PBM`, `HAM6`/`HAM8`, `EHB`, masking, CMAP-less grayscale fallback, and `CAMG` aspect scaling.
- **Idiomatic Swift API (`SwiftLibIFF`)** returning `CGImage`, `Sendable` metadata, and optional chunky palette indices.

## Want to use or tweak it yourself?

Give this to your coding agent to add `swiftlibIFF` to your project or set it up locally if you want to massage the code yourself:

```text
Add https://github.com/GINNOV/swiftlibIFF (from 1.0.0) to my Swift project via Swift Package Manager using the SwiftLibIFF product (or CSafeIFF for C), or clone it locally and run `swift test` and `bash Tests/run_c_safety_tests.sh` so I can inspect and modify the decoder.
```

## More in the Amiga Suite

Part of the open-source Amiga tools collection at [ginnov.github.io](https://ginnov.github.io):

| Project | What it does |
| --- | --- |
| [ADFinder](https://github.com/GINNOV/ADFinder) | Finder-style macOS manager for ADF/HDF disks — X-Copy Pro, NDOS trackloaders, DD/HD & RDB partitions, Bootblock Manager & Edit in PixDeluxe |
| [AmigaROMExplorer](https://github.com/GINNOV/AmigaROMExplorer) | macOS Kickstart ROM workbench, custom ROM builder, visual KS 1.3 boot screen editor, split-chip/EPROM prep, Quick Look & MCP server |
| [AuDeluxe](https://github.com/GINNOV/AuDeluxe) | macOS tracker player with ProTracker 2.3D view & Paula scope, IFF 8SVX, ADF audio extractor, WAV export & playable Quick Look |
| [PixDeluxe](https://github.com/GINNOV/PixDeluxe) | macOS Amiga pixel-art editor, IFF/ILBM/PBM viewer, folder browser, batch PNG/JPEG converter & built-in Finder Quick Look |
| [IFFViewer](https://github.com/GINNOV/IFFViewer) | Standalone macOS Finder thumbnails & Spacebar Quick Look previews for Amiga IFF images |
| [AmigaPlayground](https://github.com/GINNOV/AmigaPlayground) | Native macOS 68k assembly IDE with local Apple Silicon MLX AI, `vasm`, ADF export & emulator integration |
| [AmigaLoginScreen](https://github.com/GINNOV/AmigaLoginScreen) | Universal macOS droplet & CLI for classic Kickstart boot screens or pixel art on desktop & macOS 14+ lock screen |
| [send2adf](https://github.com/GINNOV/send2adf) | Lightweight C CLI to package files & folders into bootable 880 KB Amiga ADF disk images |
| [aMiLa](https://github.com/GINNOV/aMiLa) | Amiga 68k AI fine-tuning pipeline, MLX runtime, verified ASM/C dataset corpus & vAmigaWeb MCP server |
| [amiga-tutorials](https://github.com/GINNOV/amiga-tutorials) | Commodore Amiga 68k assembly tutorials, *Total Amiga Assembler* archive & NDK 3.9 starter project |

## Links & License

- Used by [PixDeluxe](https://github.com/GINNOV/PixDeluxe) and [IFFViewer](https://github.com/GINNOV/IFFViewer) · [CHANGELOG.md](CHANGELOG.md) · [Releases](https://github.com/GINNOV/swiftlibIFF/releases/latest) · [LICENSE](LICENSE)
