#include "safe_iff.h"

#include <CoreFoundation/CoreFoundation.h>
#include <limits.h>
#include <stdlib.h>
#include <string.h>

#define IFF_FOURCC(a, b, c, d) \
    (((uint32_t)(uint8_t)(a) << 24) | ((uint32_t)(uint8_t)(b) << 16) | \
     ((uint32_t)(uint8_t)(c) << 8)  | ((uint32_t)(uint8_t)(d)))

enum {
    IFF_MAX_DIMENSION = 32768,
    IFF_MAX_PIXELS = 100000000
};

typedef struct {
    const uint8_t *data;
    size_t size;
} Chunk;

typedef struct {
    uint32_t formType;
    Chunk bmhd, cmap, body, camg;
} IFFChunks;

static uint16_t read_u16be(const uint8_t *p) {
    return (uint16_t)(((uint16_t)p[0] << 8) | p[1]);
}

static int16_t read_i16be(const uint8_t *p) {
    uint16_t raw = read_u16be(p);
    int16_t value;
    memcpy(&value, &raw, sizeof(value));
    return value;
}

static uint32_t read_u32be(const uint8_t *p) {
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) |
           ((uint32_t)p[2] << 8)  | (uint32_t)p[3];
}

static bool checked_multiply(size_t a, size_t b, size_t *result) {
    if (a != 0 && b > SIZE_MAX / a) return false;
    *result = a * b;
    return true;
}

static bool parse_chunks(const uint8_t *data, size_t length, IFFChunks *chunks) {
    if (!data || !chunks || length < 12 || memcmp(data, "FORM", 4) != 0) return false;
    uint32_t declaredSize = read_u32be(data + 4);
    if (declaredSize < 4 || (size_t)declaredSize > length - 8) return false;
    uint32_t formType = read_u32be(data + 8);
    if (formType != IFF_FORM_ILBM && formType != IFF_FORM_PBM) return false;

    memset(chunks, 0, sizeof(*chunks));
    chunks->formType = formType;
    size_t formEnd = 8 + (size_t)declaredSize;
    size_t offset = 12;
    while (offset < formEnd) {
        if (formEnd - offset < 8) return false;
        uint32_t identifier = read_u32be(data + offset);
        size_t chunkSize = (size_t)read_u32be(data + offset + 4);
        offset += 8;
        if (chunkSize > formEnd - offset) return false;
        Chunk chunk = { data + offset, chunkSize };
        switch (identifier) {
            case IFF_FOURCC('B', 'M', 'H', 'D'): chunks->bmhd = chunk; break;
            case IFF_FOURCC('C', 'M', 'A', 'P'): chunks->cmap = chunk; break;
            case IFF_FOURCC('B', 'O', 'D', 'Y'): chunks->body = chunk; break;
            case IFF_FOURCC('C', 'A', 'M', 'G'): chunks->camg = chunk; break;
            default: break;
        }
        size_t padded = chunkSize + (chunkSize & 1u);
        if (padded > formEnd - offset) return false;
        offset += padded;
    }
    return offset == formEnd;
}

static bool unpack_byterun(const uint8_t **source, const uint8_t *sourceEnd,
                           uint8_t *destination, size_t destinationLength) {
    size_t written = 0;
    while (written < destinationLength) {
        if (*source >= sourceEnd) return false;
        int8_t control = (int8_t)*(*source)++;
        if (control >= 0) {
            size_t count = (size_t)control + 1u;
            if (count > destinationLength - written ||
                (size_t)(sourceEnd - *source) < count) return false;
            memcpy(destination + written, *source, count);
            *source += count;
            written += count;
        } else if (control != INT8_MIN) {
            size_t count = (size_t)(1 - (int)control);
            if (*source >= sourceEnd || count > destinationLength - written) return false;
            memset(destination + written, *(*source)++, count);
            written += count;
        }
    }
    return true;
}

static bool decode_indices(const IFFChunks *chunks, size_t width, size_t height,
                           uint8_t depth, uint8_t masking, uint8_t compression,
                           uint8_t *indices) {
    const uint8_t *source = chunks->body.data;
    const uint8_t *sourceEnd = source + chunks->body.size;

    if (chunks->formType == IFF_FORM_PBM) {
        size_t paddedWidth = width + (width & 1u);
        size_t paddedTotal;
        if (!checked_multiply(paddedWidth, height, &paddedTotal)) return false;

        if (compression == 0) {
            if (chunks->body.size < paddedTotal) return false;
            for (size_t y = 0; y < height; y++) {
                memcpy(indices + y * width, source, width);
                source += paddedWidth;
            }
            return true;
        }

        uint8_t *rowBuffer = malloc(paddedWidth);
        if (!rowBuffer) return false;
        for (size_t y = 0; y < height; y++) {
            if (!unpack_byterun(&source, sourceEnd, rowBuffer, paddedWidth)) {
                free(rowBuffer);
                return false;
            }
            memcpy(indices + y * width, rowBuffer, width);
        }
        free(rowBuffer);
        return true;
    }

    size_t rowBytes = ((width + 15u) / 16u) * 2u;
    size_t planeCount = (size_t)depth + (masking == 1u ? 1u : 0u);
    size_t rowStorage;
    if (!checked_multiply(rowBytes, planeCount, &rowStorage)) return false;
    uint8_t *planes = malloc(rowStorage);
    if (!planes) return false;

    for (size_t y = 0; y < height; y++) {
        for (size_t plane = 0; plane < planeCount; plane++) {
            uint8_t *destination = planes + plane * rowBytes;
            if (compression == 0) {
                if ((size_t)(sourceEnd - source) < rowBytes) {
                    free(planes);
                    return false;
                }
                memcpy(destination, source, rowBytes);
                source += rowBytes;
            } else if (!unpack_byterun(&source, sourceEnd, destination, rowBytes)) {
                free(planes);
                return false;
            }
        }
        for (size_t x = 0; x < width; x++) {
            uint8_t value = 0;
            for (uint8_t plane = 0; plane < depth; plane++) {
                value |= (uint8_t)(((planes[plane * rowBytes + x / 8u] >> (7u - (x % 8u))) & 1u) << plane);
            }
            indices[y * width + x] = value;
        }
    }
    free(planes);
    return true;
}

static int pixel_aspect(const IFFChunks *chunks) {
    if (chunks->camg.size < 4) return 0;
    uint32_t mode = read_u32be(chunks->camg.data);
    int aspect = (mode & 0x8000u ? 1 : 0) + ((mode & 0x8020u) == 0x8020u ? 1 : 0) +
                 (mode & 0x0008u ? 1 : 0) - (mode & 0x0004u ? 1 : 0);
    return aspect < -3 || aspect > 3 ? 0 : aspect;
}

bool iff_decodeImageFromData(
    const uint8_t *data,
    size_t length,
    bool withAlpha,
    bool includeChunky,
    CGImageRef *outImage,
    IFFMetadata *outMetadata,
    uint8_t **outChunkyData,
    size_t *outChunkyLength
) {
    if (outImage) *outImage = NULL;
    if (outMetadata) memset(outMetadata, 0, sizeof(*outMetadata));
    if (outChunkyData) *outChunkyData = NULL;
    if (outChunkyLength) *outChunkyLength = 0;

    if (!data || !outImage) return false;
    if (includeChunky && !outChunkyData) return false;

    IFFChunks chunks;
    if (!parse_chunks(data, length, &chunks) ||
        chunks.bmhd.size < 20 ||
        chunks.body.size == 0) {
        return false;
    }

    if (chunks.cmap.size > 0 &&
        (chunks.cmap.size % 3u != 0 || chunks.cmap.size / 3u > 256u)) {
        return false;
    }

    uint16_t rawWidth = read_u16be(chunks.bmhd.data);
    uint16_t rawHeight = read_u16be(chunks.bmhd.data + 2);
    size_t width = (size_t)rawWidth;
    size_t height = (size_t)rawHeight;
    uint8_t depth = chunks.bmhd.data[8];
    uint8_t masking = chunks.bmhd.data[9];
    uint8_t compression = chunks.bmhd.data[10];
    uint16_t transparent = read_u16be(chunks.bmhd.data + 12);
    uint8_t xAspect = chunks.bmhd.data[14];
    uint8_t yAspect = chunks.bmhd.data[15];
    int16_t pageWidth = read_i16be(chunks.bmhd.data + 16);
    int16_t pageHeight = read_i16be(chunks.bmhd.data + 18);

    if (width == 0 || height == 0 || width > IFF_MAX_DIMENSION ||
        height > IFF_MAX_DIMENSION || depth == 0 || depth > 8 ||
        masking > 2 || compression > 1) {
        return false;
    }

    size_t pixelCount;
    if (!checked_multiply(width, height, &pixelCount) || pixelCount > IFF_MAX_PIXELS) {
        return false;
    }

    uint8_t *indices = malloc(pixelCount);
    if (!indices || !decode_indices(&chunks, width, height, depth, masking, compression, indices)) {
        free(indices);
        return false;
    }

    uint8_t palette[256][4];
    for (size_t i = 0; i < 256; i++) {
        palette[i][0] = 0;
        palette[i][1] = 0;
        palette[i][2] = 0;
        palette[i][3] = 255;
    }

    bool hasCMAP = chunks.cmap.size > 0;
    size_t colorCount;
    if (hasCMAP) {
        colorCount = chunks.cmap.size / 3u;
        for (size_t i = 0; i < colorCount; i++) {
            palette[i][0] = chunks.cmap.data[i * 3u];
            palette[i][1] = chunks.cmap.data[i * 3u + 1u];
            palette[i][2] = chunks.cmap.data[i * 3u + 2u];
            palette[i][3] = 255;
        }
    } else {
        colorCount = (size_t)1u << depth;
        uint32_t maxIndex = (uint32_t)(colorCount - 1u);
        for (size_t i = 0; i < colorCount; i++) {
            uint8_t gray = (uint8_t)((i * 255u) / maxIndex);
            palette[i][0] = gray;
            palette[i][1] = gray;
            palette[i][2] = gray;
            palette[i][3] = 255;
        }
    }

    bool hasCAMG = chunks.camg.size >= 4;
    uint32_t mode = hasCAMG ? read_u32be(chunks.camg.data) : 0;
    if ((mode & 0x0080u) && depth == 6 && colorCount <= 32) {
        for (size_t i = 0; i < colorCount; i++) {
            palette[i + 32][0] = palette[i][0] / 2u;
            palette[i + 32][1] = palette[i][1] / 2u;
            palette[i + 32][2] = palette[i][2] / 2u;
            palette[i + 32][3] = 255;
        }
        if (colorCount < 64) colorCount = 64;
    }

    int aspect = pixel_aspect(&chunks);
    size_t outputWidth = aspect < 0 ? width << -aspect : width;
    size_t outputHeight = aspect > 0 ? height << aspect : height;
    size_t outputPixels, outputBytes;
    if (!checked_multiply(outputWidth, outputHeight, &outputPixels) ||
        outputPixels > IFF_MAX_PIXELS || !checked_multiply(outputPixels, 4u, &outputBytes)) {
        free(indices);
        return false;
    }

    uint8_t *rgba = malloc(outputBytes);
    if (!rgba) {
        free(indices);
        return false;
    }

    bool ham = (mode & 0x0800u) && depth >= 5;
    size_t scaleX = aspect < 0 ? (size_t)1u << -aspect : 1u;
    size_t scaleY = aspect > 0 ? (size_t)1u << aspect : 1u;
    for (size_t y = 0; y < height; y++) {
        uint8_t held[3] = { palette[0][0], palette[0][1], palette[0][2] };
        for (size_t x = 0; x < width; x++) {
            uint8_t index = indices[y * width + x];
            uint8_t color[4] = { 0, 0, 0, 255 };
            if (ham) {
                uint8_t dataBits = (uint8_t)(depth - 2u);
                uint8_t command = (uint8_t)(index >> dataBits);
                uint8_t mask = (uint8_t)((1u << dataBits) - 1u);
                uint8_t value = (uint8_t)(index & mask);
                uint8_t expanded = (uint8_t)((value * 255u) / mask);
                if (command == 0 && value < colorCount) memcpy(held, palette[value], 3);
                else if (command == 1) held[2] = expanded;
                else if (command == 2) held[0] = expanded;
                else if (command == 3) held[1] = expanded;
                memcpy(color, held, 3);
            } else if (index < colorCount) {
                memcpy(color, palette[index], 4);
            }
            if (withAlpha && masking == 2u && index == transparent) {
                memset(color, 0, 4);
            }
            for (size_t sy = 0; sy < scaleY; sy++) {
                for (size_t sx = 0; sx < scaleX; sx++) {
                    size_t outputIndex = ((y * scaleY + sy) * outputWidth + x * scaleX + sx) * 4u;
                    memcpy(rgba + outputIndex, color, 4);
                }
            }
        }
    }

    CFDataRef imageData = CFDataCreate(kCFAllocatorDefault, rgba, (CFIndex)outputBytes);
    free(rgba);
    if (!imageData) {
        free(indices);
        return false;
    }

    CGDataProviderRef provider = CGDataProviderCreateWithCFData(imageData);
    CFRelease(imageData);
    if (!provider) {
        free(indices);
        return false;
    }

    CGColorSpaceRef colorSpace = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
    if (!colorSpace) {
        CGDataProviderRelease(provider);
        free(indices);
        return false;
    }

    CGBitmapInfo bitmapInfo = withAlpha
        ? (kCGImageAlphaPremultipliedLast | kCGBitmapByteOrderDefault)
        : (kCGImageAlphaNoneSkipLast | kCGBitmapByteOrderDefault);
    CGImageRef image = CGImageCreate(outputWidth, outputHeight, 8, 32, outputWidth * 4u,
                                     colorSpace, bitmapInfo, provider, NULL, false,
                                     kCGRenderingIntentDefault);
    CGColorSpaceRelease(colorSpace);
    CGDataProviderRelease(provider);
    if (!image) {
        free(indices);
        return false;
    }

    *outImage = image;
    if (outMetadata) {
        outMetadata->width = rawWidth;
        outMetadata->height = rawHeight;
        outMetadata->depth = depth;
        outMetadata->colorCount = (uint16_t)colorCount;
        outMetadata->compression = compression;
        outMetadata->masking = masking;
        outMetadata->transparentColor = transparent;
        outMetadata->xAspect = xAspect;
        outMetadata->yAspect = yAspect;
        outMetadata->pageWidth = pageWidth;
        outMetadata->pageHeight = pageHeight;
        outMetadata->viewMode = mode;
        outMetadata->hasCAMG = hasCAMG;
        outMetadata->formType = chunks.formType;
        outMetadata->hasCMAP = hasCMAP;
    }

    if (includeChunky) {
        *outChunkyData = indices;
        if (outChunkyLength) {
            *outChunkyLength = pixelCount;
        }
    } else {
        free(indices);
    }

    return true;
}

CGImageRef iff_createSafeImageFromData(const uint8_t *data, size_t length, bool withAlpha) {
    CGImageRef image = NULL;
    if (!iff_decodeImageFromData(data, length, withAlpha, false, &image, NULL, NULL, NULL)) {
        return NULL;
    }
    return image;
}

void iff_freeBuffer(void *buffer) {
    free(buffer);
}
