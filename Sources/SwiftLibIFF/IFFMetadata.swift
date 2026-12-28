import Foundation

public enum IFFFormType: String, Sendable, Hashable {
    case ilbm = "ILBM"
    case pbm = "PBM "
}

public struct IFFMetadata: Sendable, Hashable {
    public let width: Int
    public let height: Int
    public let depth: Int
    public let colorCount: Int
    public let compression: UInt8
    public let masking: UInt8
    public let transparentColor: UInt16
    public let xAspect: UInt8
    public let yAspect: UInt8
    public let pageWidth: Int16
    public let pageHeight: Int16
    public let viewMode: UInt32?
    public let formType: IFFFormType
    public let hasCMAP: Bool

    public init(
        width: Int,
        height: Int,
        depth: Int,
        colorCount: Int,
        compression: UInt8,
        masking: UInt8,
        transparentColor: UInt16,
        xAspect: UInt8,
        yAspect: UInt8,
        pageWidth: Int16,
        pageHeight: Int16,
        viewMode: UInt32?,
        formType: IFFFormType,
        hasCMAP: Bool
    ) {
        self.width = width
        self.height = height
        self.depth = depth
        self.colorCount = colorCount
        self.compression = compression
        self.masking = masking
        self.transparentColor = transparentColor
        self.xAspect = xAspect
        self.yAspect = yAspect
        self.pageWidth = pageWidth
        self.pageHeight = pageHeight
        self.viewMode = viewMode
        self.formType = formType
        self.hasCMAP = hasCMAP
    }

    public var compressionName: String {
        switch compression {
        case 0:
            return "None"
        case 1:
            return "ByteRun1"
        default:
            return "Unknown"
        }
    }

    public var maskingName: String {
        switch masking {
        case 0:
            return "None"
        case 1:
            return "Image Mask"
        case 2:
            return "Transparent Color"
        case 3:
            return "Lasso"
        default:
            return "Unknown"
        }
    }
}
