// swift-tools-version: 5.9
import PackageDescription

let package = Package(
    name: "swiftlibIFF",
    platforms: [
        .macOS(.v13)
    ],
    products: [
        .library(
            name: "SwiftLibIFF",
            targets: ["SwiftLibIFF"]
        ),
        .library(
            name: "CSafeIFF",
            targets: ["CSafeIFF"]
        )
    ],
    targets: [
        .target(
            name: "CSafeIFF",
            path: "Sources/CSafeIFF",
            publicHeadersPath: "include",
            linkerSettings: [
                .linkedFramework("CoreGraphics"),
                .linkedFramework("CoreFoundation")
            ]
        ),
        .target(
            name: "SwiftLibIFF",
            dependencies: ["CSafeIFF"],
            path: "Sources/SwiftLibIFF"
        ),
        .testTarget(
            name: "SwiftLibIFFTests",
            dependencies: ["SwiftLibIFF", "CSafeIFF"],
            path: "Tests/SwiftLibIFFTests"
        )
    ]
)
