import CoreGraphics
import CSafeIFF
import Foundation

public struct DecodedIFFImage: Sendable {
    public let cgImage: CGImage
    public let metadata: IFFMetadata
    public let chunkyData: [UInt8]?

    public init(cgImage: CGImage, metadata: IFFMetadata, chunkyData: [UInt8]? = nil) {
        self.cgImage = cgImage
        self.metadata = metadata
        self.chunkyData = chunkyData
    }
}

public enum IFFDecoderError: Error, LocalizedError, Equatable, Sendable {
    case invalidData
    case decodeFailed

    public var errorDescription: String? {
        switch self {
        case .invalidData:
            return "The data is not a valid IFF container."
        case .decodeFailed:
            return "Failed to decode the IFF image."
        }
    }
}

public enum IFFDecoder {
    public static func decode(
        data: Data,
        withAlpha: Bool = true,
        includeChunkyData: Bool = false
    ) throws -> DecodedIFFImage {
        guard data.count >= 12 else {
            throw IFFDecoderError.invalidData
        }

        return try data.withUnsafeBytes { rawBuffer in
            guard let baseAddress = rawBuffer.baseAddress?.assumingMemoryBound(to: UInt8.self),
                  rawBuffer.count >= 12 else {
                throw IFFDecoderError.invalidData
            }

            if baseAddress[0] != 0x46 || // 'F'
               baseAddress[1] != 0x4F || // 'O'
               baseAddress[2] != 0x52 || // 'R'
               baseAddress[3] != 0x4D {  // 'M'
                throw IFFDecoderError.invalidData
            }

            var rawImage: Unmanaged<CGImage>?
            var rawMetadata = CSafeIFF.IFFMetadata()
            var rawChunky: UnsafeMutablePointer<UInt8>?
            var rawChunkyLength = 0

            let decoded = iff_decodeImageFromData(
                baseAddress,
                rawBuffer.count,
                withAlpha,
                includeChunkyData,
                &rawImage,
                &rawMetadata,
                &rawChunky,
                &rawChunkyLength
            )

            defer {
                if let rawChunky {
                    iff_freeBuffer(rawChunky)
                }
            }

            guard decoded, let cgImage = rawImage?.takeRetainedValue() else {
                throw IFFDecoderError.decodeFailed
            }

            let formType: IFFFormType
            switch rawMetadata.formType {
            case IFF_FORM_ILBM:
                formType = .ilbm
            case IFF_FORM_PBM:
                formType = .pbm
            default:
                throw IFFDecoderError.decodeFailed
            }

            let metadata = IFFMetadata(
                width: Int(rawMetadata.width),
                height: Int(rawMetadata.height),
                depth: Int(rawMetadata.depth),
                colorCount: Int(rawMetadata.colorCount),
                compression: rawMetadata.compression,
                masking: rawMetadata.masking,
                transparentColor: rawMetadata.transparentColor,
                xAspect: rawMetadata.xAspect,
                yAspect: rawMetadata.yAspect,
                pageWidth: rawMetadata.pageWidth,
                pageHeight: rawMetadata.pageHeight,
                viewMode: rawMetadata.hasCAMG ? rawMetadata.viewMode : nil,
                formType: formType,
                hasCMAP: rawMetadata.hasCMAP
            )

            let chunkyData: [UInt8]?
            if includeChunkyData, let rawChunky {
                chunkyData = Array(UnsafeBufferPointer(start: rawChunky, count: rawChunkyLength))
            } else {
                chunkyData = nil
            }

            return DecodedIFFImage(
                cgImage: cgImage,
                metadata: metadata,
                chunkyData: chunkyData
            )
        }
    }

    public static func decode(
        contentsOf url: URL,
        withAlpha: Bool = true,
        includeChunkyData: Bool = false
    ) throws -> DecodedIFFImage {
        let data = try Data(contentsOf: url)
        return try decode(
            data: data,
            withAlpha: withAlpha,
            includeChunkyData: includeChunkyData
        )
    }

    public static func createCGImage(
        from data: Data,
        withAlpha: Bool = true
    ) -> CGImage? {
        guard !data.isEmpty else {
            return nil
        }

        return data.withUnsafeBytes { rawBuffer in
            guard let baseAddress = rawBuffer.baseAddress?.assumingMemoryBound(to: UInt8.self),
                  rawBuffer.count > 0 else {
                return nil
            }
            return iff_createSafeImageFromData(baseAddress, rawBuffer.count, withAlpha)
        }
    }
}
