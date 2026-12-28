import CoreGraphics
import Foundation
import SwiftLibIFF
import Testing

@Suite("SwiftLibIFF Decoder Tests")
struct SwiftLibIFFTests {

    // MARK: - Test IFF Fixture Builders

    private static func appendUInt16BE(_ value: UInt16, to data: inout Data) {
        data.append(UInt8(value >> 8))
        data.append(UInt8(value & 0xFF))
    }

    private static func appendInt16BE(_ value: Int16, to data: inout Data) {
        appendUInt16BE(UInt16(bitPattern: value), to: &data)
    }

    private static func appendUInt32BE(_ value: UInt32, to data: inout Data) {
        data.append(UInt8((value >> 24) & 0xFF))
        data.append(UInt8((value >> 16) & 0xFF))
        data.append(UInt8((value >> 8) & 0xFF))
        data.append(UInt8(value & 0xFF))
    }

    private static func makeChunk(_ id: String, payload: Data) -> Data {
        var chunk = Data(id.utf8)
        appendUInt32BE(UInt32(payload.count), to: &chunk)
        chunk.append(payload)
        if payload.count % 2 != 0 {
            chunk.append(0)
        }
        return chunk
    }

    private static func makeBMHD(
        width: UInt16,
        height: UInt16,
        depth: UInt8,
        masking: UInt8 = 0,
        compression: UInt8 = 0,
        transparentColor: UInt16 = 0,
        xAspect: UInt8 = 1,
        yAspect: UInt8 = 1,
        pageWidth: Int16 = 320,
        pageHeight: Int16 = 200
    ) -> Data {
        var payload = Data()
        appendUInt16BE(width, to: &payload)
        appendUInt16BE(height, to: &payload)
        appendInt16BE(0, to: &payload)
        appendInt16BE(0, to: &payload)
        payload.append(depth)
        payload.append(masking)
        payload.append(compression)
        payload.append(0)
        appendUInt16BE(transparentColor, to: &payload)
        payload.append(xAspect)
        payload.append(yAspect)
        appendInt16BE(pageWidth, to: &payload)
        appendInt16BE(pageHeight, to: &payload)
        return makeChunk("BMHD", payload: payload)
    }

    private static func makeCAMG(_ viewMode: UInt32) -> Data {
        var payload = Data()
        appendUInt32BE(viewMode, to: &payload)
        return makeChunk("CAMG", payload: payload)
    }

    private static func makeForm(_ formType: String, chunks: [Data]) -> Data {
        var body = Data(formType.utf8)
        for chunk in chunks {
            body.append(chunk)
        }
        var form = Data("FORM".utf8)
        appendUInt32BE(UInt32(body.count), to: &form)
        form.append(body)
        return form
    }

    private static func packILBMBody(
        pixels: [UInt8],
        width: Int,
        height: Int,
        depth: Int
    ) -> Data {
        let rowBytes = ((width + 15) / 16) * 2
        var body = Data()
        for y in 0..<height {
            for plane in 0..<depth {
                var planeRow = [UInt8](repeating: 0, count: rowBytes)
                for x in 0..<width {
                    let index = pixels[y * width + x]
                    if ((index >> plane) & 1) != 0 {
                        planeRow[x / 8] |= UInt8(1 << (7 - (x % 8)))
                    }
                }
                body.append(contentsOf: planeRow)
            }
        }
        return makeChunk("BODY", payload: body)
    }

    private static func rgbaBytes(of image: CGImage) throws -> [UInt8] {
        let provider = try #require(image.dataProvider)
        let data = try #require(provider.data) as Data
        return Array(data)
    }

    // MARK: - Decode & Metadata Tests

    @Test("Decodes 2-plane ILBM with full metadata and chunky data")
    func decodeILBMWithMetadataAndChunkyData() throws {
        let cmap = Data([
            10, 20, 30,
            40, 50, 60,
            70, 80, 90,
            200, 210, 220
        ])
        let pixels: [UInt8] = [0, 1, 2, 3, 3, 2, 1, 0]
        let iff = Self.makeForm("ILBM", chunks: [
            Self.makeBMHD(
                width: 4,
                height: 2,
                depth: 2,
                masking: 2,
                compression: 0,
                transparentColor: 1,
                xAspect: 10,
                yAspect: 11,
                pageWidth: 640,
                pageHeight: 400
            ),
            Self.makeChunk("CMAP", payload: cmap),
            Self.makeCAMG(0x0000_0000),
            Self.packILBMBody(pixels: pixels, width: 4, height: 2, depth: 2)
        ])

        let decoded = try IFFDecoder.decode(
            data: iff,
            withAlpha: true,
            includeChunkyData: true
        )

        #expect(decoded.cgImage.width == 4)
        #expect(decoded.cgImage.height == 2)
        #expect(decoded.chunkyData == pixels)

        let meta = decoded.metadata
        #expect(meta.width == 4)
        #expect(meta.height == 2)
        #expect(meta.depth == 2)
        #expect(meta.colorCount == 4)
        #expect(meta.compression == 0)
        #expect(meta.compressionName == "None")
        #expect(meta.masking == 2)
        #expect(meta.maskingName == "Transparent Color")
        #expect(meta.transparentColor == 1)
        #expect(meta.xAspect == 10)
        #expect(meta.yAspect == 11)
        #expect(meta.pageWidth == 640)
        #expect(meta.pageHeight == 400)
        #expect(meta.viewMode == 0)
        #expect(meta.formType == .ilbm)
        #expect(meta.hasCMAP == true)

        let rgba = try Self.rgbaBytes(of: decoded.cgImage)
        // Pixel (0,0) = index 0 -> {10, 20, 30, 255}
        #expect(Array(rgba[0..<4]) == [10, 20, 30, 255])
        // Pixel (1,0) = index 1 (transparent) -> premultiplied {0, 0, 0, 0}
        #expect(Array(rgba[4..<8]) == [0, 0, 0, 0])
        // Pixel (3,0) = index 3 -> {200, 210, 220, 255}
        #expect(Array(rgba[12..<16]) == [200, 210, 220, 255])
    }

    @Test("Omits chunkyData when includeChunkyData is false and sets viewMode nil when CAMG absent")
    func decodeWithoutChunkyOrCAMG() throws {
        let pixels: [UInt8] = [0, 1]
        let iff = Self.makeForm("ILBM", chunks: [
            Self.makeBMHD(width: 2, height: 1, depth: 1),
            Self.packILBMBody(pixels: pixels, width: 2, height: 1, depth: 1)
        ])

        let decoded = try IFFDecoder.decode(data: iff)
        #expect(decoded.chunkyData == nil)
        #expect(decoded.metadata.viewMode == nil)
        #expect(decoded.metadata.hasCMAP == false)
        #expect(decoded.metadata.colorCount == 2)

        let rgba = try Self.rgbaBytes(of: decoded.cgImage)
        #expect(rgba == [0, 0, 0, 255, 255, 255, 255, 255])
    }

    @Test("Decodes odd-width ByteRun1 PBM from file URL")
    func decodeOddWidthPBMFromURL() throws {
        let cmap = Data([
            0, 0, 0,
            255, 0, 0,
            0, 255, 0,
            0, 0, 255
        ])
        // 3x2 PBM -> paddedWidth = 4 per row
        let rleBody = Data([
            3, 1, 2, 3, 0xFF,
            3, 3, 2, 1, 0xEE
        ])
        let iff = Self.makeForm("PBM ", chunks: [
            Self.makeBMHD(width: 3, height: 2, depth: 8, compression: 1),
            Self.makeChunk("CMAP", payload: cmap),
            Self.makeChunk("BODY", payload: rleBody)
        ])

        let tempURL = FileManager.default.temporaryDirectory
            .appendingPathComponent("swiftlibiff-\(UUID().uuidString).lbm")
        try iff.write(to: tempURL)
        defer { try? FileManager.default.removeItem(at: tempURL) }

        let decoded = try IFFDecoder.decode(contentsOf: tempURL, includeChunkyData: true)
        #expect(decoded.metadata.formType == .pbm)
        #expect(decoded.metadata.compressionName == "ByteRun1")
        #expect(decoded.chunkyData == [1, 2, 3, 3, 2, 1])

        let rgba = try Self.rgbaBytes(of: decoded.cgImage)
        #expect(Array(rgba[0..<4]) == [255, 0, 0, 255])
        #expect(Array(rgba[12..<16]) == [0, 0, 255, 255])
    }

    @Test("Decodes HAM6 across multiple scanlines resetting held color per row")
    func decodeHAM6ResetsPerScanline() throws {
        var cmap = Data(repeating: 0, count: 16 * 3)
        cmap[0] = 10; cmap[1] = 20; cmap[2] = 30     // palette[0]
        cmap[3] = 100; cmap[4] = 150; cmap[5] = 200  // palette[1]

        let pixels: [UInt8] = [
            0x01, 0x2F, // row 0: set pal[1], modify R -> {255, 150, 200}
            0x2F, 0x00  // row 1: modify R from pal[0] -> {255, 20, 30}, then pal[0]
        ]
        let iff = Self.makeForm("ILBM", chunks: [
            Self.makeBMHD(width: 2, height: 2, depth: 6),
            Self.makeChunk("CMAP", payload: cmap),
            Self.makeCAMG(0x0000_0800),
            Self.packILBMBody(pixels: pixels, width: 2, height: 2, depth: 6)
        ])

        let decoded = try IFFDecoder.decode(data: iff)
        #expect(decoded.metadata.viewMode == 0x0000_0800)

        let rgba = try Self.rgbaBytes(of: decoded.cgImage)
        #expect(Array(rgba[0..<4]) == [100, 150, 200, 255])
        #expect(Array(rgba[4..<8]) == [255, 150, 200, 255])
        #expect(Array(rgba[8..<12]) == [255, 20, 30, 255])
        #expect(Array(rgba[12..<16]) == [10, 20, 30, 255])
    }

    @Test("createCGImage returns image for valid input and nil for invalid or empty input")
    func createCGImageHelper() {
        #expect(IFFDecoder.createCGImage(from: Data()) == nil)
        #expect(IFFDecoder.createCGImage(from: Data("NOT_IFF_DATA".utf8)) == nil)

        let iff = Self.makeForm("ILBM", chunks: [
            Self.makeBMHD(width: 1, height: 1, depth: 1),
            Self.packILBMBody(pixels: [1], width: 1, height: 1, depth: 1)
        ])
        let image = IFFDecoder.createCGImage(from: iff)
        #expect(image != nil)
        #expect(image?.width == 1)
        #expect(image?.height == 1)
    }

    @Test("Throws typed errors for invalid and malformed data")
    func errorHandling() {
        #expect(throws: IFFDecoderError.invalidData) {
            try IFFDecoder.decode(data: Data())
        }
        #expect(throws: IFFDecoderError.invalidData) {
            try IFFDecoder.decode(data: Data("RIFF0000ILBM".utf8))
        }

        let badDepthIFF = Self.makeForm("ILBM", chunks: [
            Self.makeBMHD(width: 1, height: 1, depth: 24),
            Self.makeChunk("BODY", payload: Data([0, 0]))
        ])
        #expect(throws: IFFDecoderError.decodeFailed) {
            try IFFDecoder.decode(data: badDepthIFF)
        }

        #expect(IFFDecoderError.invalidData.errorDescription != nil)
        #expect(IFFDecoderError.decodeFailed.errorDescription != nil)
    }

    @Test("Metadata human-readable names cover all compression and masking cases")
    func metadataHumanReadableNames() {
        func makeMeta(compression: UInt8, masking: UInt8) -> IFFMetadata {
            IFFMetadata(
                width: 1,
                height: 1,
                depth: 1,
                colorCount: 2,
                compression: compression,
                masking: masking,
                transparentColor: 0,
                xAspect: 1,
                yAspect: 1,
                pageWidth: 320,
                pageHeight: 200,
                viewMode: nil,
                formType: .ilbm,
                hasCMAP: false
            )
        }

        #expect(makeMeta(compression: 0, masking: 0).compressionName == "None")
        #expect(makeMeta(compression: 1, masking: 0).compressionName == "ByteRun1")
        #expect(makeMeta(compression: 9, masking: 0).compressionName == "Unknown")

        #expect(makeMeta(compression: 0, masking: 0).maskingName == "None")
        #expect(makeMeta(compression: 0, masking: 1).maskingName == "Image Mask")
        #expect(makeMeta(compression: 0, masking: 2).maskingName == "Transparent Color")
        #expect(makeMeta(compression: 0, masking: 3).maskingName == "Lasso")
        #expect(makeMeta(compression: 0, masking: 9).maskingName == "Unknown")
    }
}
