#pragma once

#include <CoreFoundation/CoreFoundation.h>
#include <CoreGraphics/CoreGraphics.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define IFF_FORM_ILBM ((uint32_t)0x494C424Du) /* 'ILBM' */
#define IFF_FORM_PBM  ((uint32_t)0x50424D20u) /* 'PBM ' */

typedef struct IFFMetadata {
    uint16_t width;
    uint16_t height;
    uint8_t depth;
    uint16_t colorCount;
    uint8_t compression;
    uint8_t masking;
    uint16_t transparentColor;
    uint8_t xAspect;
    uint8_t yAspect;
    int16_t pageWidth;
    int16_t pageHeight;
    uint32_t viewMode;
    bool hasCAMG;
    uint32_t formType;
    bool hasCMAP;
} IFFMetadata;

CGImageRef _Nullable iff_createSafeImageFromData(
    const uint8_t * _Nonnull data,
    size_t length,
    bool withAlpha
) CF_RETURNS_RETAINED;

bool iff_decodeImageFromData(
    const uint8_t * _Nonnull data,
    size_t length,
    bool withAlpha,
    bool includeChunky,
    CGImageRef _Nullable * _Nonnull outImage,
    IFFMetadata * _Nullable outMetadata,
    uint8_t * _Nullable * _Nullable outChunkyData,
    size_t * _Nullable outChunkyLength
);

void iff_freeBuffer(void * _Nullable buffer);

#ifdef __cplusplus
}
#endif
