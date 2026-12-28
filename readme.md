# swiftlibIFF

A memory-safe, zero-dependency Swift Package for decoding Amiga IFF (`ILBM` and `PBM `) images into `CGImage` and structured metadata on macOS.

## Features

- **Bounds-checked C decoder (`CSafeIFF`)** hardened against truncated buffers, signed/unsigned chunk-size overflows, ByteRun1 row overflows, oversized dimensions, and malformed palettes.
- **Idiomatic Swift wrapper (`SwiftLibIFF`)** with `Sendable` metadata, optional chunky pixel index export, and typed errors.
- **Full Amiga format coverage**:
  - Planar `ILBM` (1–8 bitplanes, uncompressed and ByteRun1)
  - Chunky `PBM ` (uncompressed and ByteRun1, including even-byte row padding on odd widths)
  - `HAM6` / `HAM8` (with per-scanline hold-register reset to `palette[0]`)
  - `EHB` (Extra Half-Brite 6-plane mode)
  - Interleaved mask bitplane (`masking == 1`) and premultiplied transparent color (`masking == 2`)
  - CMAP-less grayscale fallback for 1–8 bit images
  - Aspect ratio scaling from `CAMG` viewport mode bits

## Requirements

- macOS 13.0+
- Swift 5.9+

## Installation

Add `swiftlibIFF` to your `Package.swift`:

```swift
dependencies: [
    .package(url: "https://github.com/GINNOV/swiftlibIFF.git", from: "2.0.0")
]
```

And link `SwiftLibIFF` (or `CSafeIFF` directly from C/Objective-C/Swift):

```swift
.target(
    name: "YourTarget",
    dependencies: [
        .product(name: "SwiftLibIFF", package: "swiftlibIFF")
    ]
)
```

## Usage

### Swift API (`SwiftLibIFF`)

```swift
import Foundation
import SwiftLibIFF

// Decode image, metadata, and optional chunky palette indices
let decoded = try IFFDecoder.decode(
    contentsOf: fileURL,
    withAlpha: true,
    includeChunkyData: true
)

let cgImage = decoded.cgImage
let metadata = decoded.metadata
print("\(metadata.width)x\(metadata.height) \(metadata.formType.rawValue)")
print("Compression: \(metadata.compressionName), Masking: \(metadata.maskingName)")

// Quick CGImage-only helper
let quickImage = IFFDecoder.createCGImage(from: data, withAlpha: true)
```

### C API (`CSafeIFF`)

```c
#include "safe_iff.h"

CGImageRef image = NULL;
IFFMetadata metadata;
uint8_t *chunky = NULL;
size_t chunkyLength = 0;

if (iff_decodeImageFromData(bytes, length, true, true, &image, &metadata, &chunky, &chunkyLength)) {
    // Use image and metadata...
    iff_freeBuffer(chunky);
    CGImageRelease(image);
}
```

## Testing

```bash
# Run C safety test suite under AddressSanitizer & UndefinedBehaviorSanitizer
bash Tests/run_c_safety_tests.sh

# Run Swift Testing suite
swift test

# Verify universal macOS release build
swift build -c release --arch arm64 --arch x86_64
```

## License

See [LICENSE](LICENSE).
