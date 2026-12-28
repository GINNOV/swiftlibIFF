#include <CoreFoundation/CoreFoundation.h>
#include <CoreGraphics/CoreGraphics.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "safe_iff.h"

static int g_failures = 0;

#define CHECK(cond, msg, ...)                                                     \
    do {                                                                          \
        if (!(cond)) {                                                            \
            fprintf(stderr, "FAIL [%s:%d]: " msg "\n", __func__, __LINE__,        \
                    ##__VA_ARGS__);                                               \
            g_failures++;                                                         \
            return;                                                               \
        }                                                                         \
    } while (0)

typedef struct {
    uint8_t *bytes;
    size_t length;
    size_t capacity;
} ByteBuf;

static void buf_init(ByteBuf *b) {
    b->capacity = 256;
    b->length = 0;
    b->bytes = malloc(b->capacity);
}

static void buf_free(ByteBuf *b) {
    free(b->bytes);
    b->bytes = NULL;
    b->length = 0;
    b->capacity = 0;
}

static void buf_reserve(ByteBuf *b, size_t extra) {
    if (b->length + extra <= b->capacity) return;
    while (b->length + extra > b->capacity) b->capacity *= 2;
    b->bytes = realloc(b->bytes, b->capacity);
}

static void buf_append(ByteBuf *b, const void *data, size_t len) {
    if (len == 0) return;
    buf_reserve(b, len);
    memcpy(b->bytes + b->length, data, len);
    b->length += len;
}

static void buf_push_u8(ByteBuf *b, uint8_t v) {
    buf_append(b, &v, 1);
}

static void buf_push_u16be(ByteBuf *b, uint16_t v) {
    uint8_t tmp[2] = { (uint8_t)(v >> 8), (uint8_t)v };
    buf_append(b, tmp, 2);
}

static void buf_push_i16be(ByteBuf *b, int16_t v) {
    uint16_t raw;
    memcpy(&raw, &v, sizeof(raw));
    buf_push_u16be(b, raw);
}

static void buf_push_u32be(ByteBuf *b, uint32_t v) {
    uint8_t tmp[4] = {
        (uint8_t)(v >> 24),
        (uint8_t)(v >> 16),
        (uint8_t)(v >> 8),
        (uint8_t)v
    };
    buf_append(b, tmp, 4);
}

static void put_u32be(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)(v >> 24);
    p[1] = (uint8_t)(v >> 16);
    p[2] = (uint8_t)(v >> 8);
    p[3] = (uint8_t)v;
}

static void buf_begin_form(ByteBuf *b, const char formType[4]) {
    buf_append(b, "FORM", 4);
    buf_push_u32be(b, 0); /* patched by buf_end_form */
    buf_append(b, formType, 4);
}

static void buf_end_form(ByteBuf *b) {
    put_u32be(b->bytes + 4, (uint32_t)(b->length - 8));
}

static void buf_add_chunk(ByteBuf *b, const char id[4], const uint8_t *payload, size_t size) {
    buf_append(b, id, 4);
    buf_push_u32be(b, (uint32_t)size);
    buf_append(b, payload, size);
    if (size & 1u) buf_push_u8(b, 0);
}

static void buf_add_bmhd(
    ByteBuf *b,
    uint16_t width,
    uint16_t height,
    uint8_t depth,
    uint8_t masking,
    uint8_t compression,
    uint16_t transparentColor,
    uint8_t xAspect,
    uint8_t yAspect,
    int16_t pageWidth,
    int16_t pageHeight
) {
    ByteBuf bmhd;
    buf_init(&bmhd);
    buf_push_u16be(&bmhd, width);
    buf_push_u16be(&bmhd, height);
    buf_push_i16be(&bmhd, 0); /* x */
    buf_push_i16be(&bmhd, 0); /* y */
    buf_push_u8(&bmhd, depth);
    buf_push_u8(&bmhd, masking);
    buf_push_u8(&bmhd, compression);
    buf_push_u8(&bmhd, 0); /* pad1 */
    buf_push_u16be(&bmhd, transparentColor);
    buf_push_u8(&bmhd, xAspect);
    buf_push_u8(&bmhd, yAspect);
    buf_push_i16be(&bmhd, pageWidth);
    buf_push_i16be(&bmhd, pageHeight);
    buf_add_chunk(b, "BMHD", bmhd.bytes, bmhd.length);
    buf_free(&bmhd);
}

static void buf_add_camg(ByteBuf *b, uint32_t viewMode) {
    uint8_t payload[4] = {
        (uint8_t)(viewMode >> 24),
        (uint8_t)(viewMode >> 16),
        (uint8_t)(viewMode >> 8),
        (uint8_t)viewMode
    };
    buf_add_chunk(b, "CAMG", payload, 4);
}

/* Pack planar ILBM scanlines from chunky pixel indices.
 * If maskPlane != NULL, appends 1 interleaved mask plane per scanline.
 */
static void pack_ilbm_body(
    ByteBuf *body,
    const uint8_t *indices,
    size_t width,
    size_t height,
    uint8_t depth,
    const uint8_t *maskPlane,
    bool byterun
) {
    size_t rowBytes = ((width + 15u) / 16u) * 2u;
    uint8_t *planeBuf = calloc(1, rowBytes);
    for (size_t y = 0; y < height; y++) {
        for (uint8_t p = 0; p < depth; p++) {
            memset(planeBuf, 0, rowBytes);
            for (size_t x = 0; x < width; x++) {
                uint8_t idx = indices[y * width + x];
                if ((idx >> p) & 1u) {
                    planeBuf[x / 8u] |= (uint8_t)(1u << (7u - (x % 8u)));
                }
            }
            if (byterun) {
                /* Encode as literal run of rowBytes bytes (rowBytes <= 128 in tests) */
                buf_push_u8(body, (uint8_t)(rowBytes - 1u));
                buf_append(body, planeBuf, rowBytes);
            } else {
                buf_append(body, planeBuf, rowBytes);
            }
        }
        if (maskPlane != NULL) {
            if (byterun) {
                buf_push_u8(body, (uint8_t)(rowBytes - 1u));
                buf_append(body, maskPlane + y * rowBytes, rowBytes);
            } else {
                buf_append(body, maskPlane + y * rowBytes, rowBytes);
            }
        }
    }
    free(planeBuf);
}

static bool get_image_rgba(CGImageRef image, uint8_t *out, size_t expectedBytes) {
    CGDataProviderRef provider = CGImageGetDataProvider(image);
    if (!provider) return false;
    CFDataRef data = CGDataProviderCopyData(provider);
    if (!data) return false;
    bool ok = (size_t)CFDataGetLength(data) == expectedBytes;
    if (ok) {
        memcpy(out, CFDataGetBytePtr(data), expectedBytes);
    }
    CFRelease(data);
    return ok;
}

static bool expect_pixel(const uint8_t *rgba, size_t width, size_t x, size_t y,
                         uint8_t r, uint8_t g, uint8_t b, uint8_t a) {
    const uint8_t *p = rgba + (y * width + x) * 4u;
    if (p[0] != r || p[1] != g || p[2] != b || p[3] != a) {
        fprintf(stderr, "  pixel (%zu,%zu): got {%u,%u,%u,%u}, expected {%u,%u,%u,%u}\n",
                x, y, p[0], p[1], p[2], p[3], r, g, b, a);
        return false;
    }
    return true;
}

static void expect_rejected(const uint8_t *data, size_t length, const char *name) {
    CGImageRef image = iff_createSafeImageFromData(data, length, true);
    if (image) {
        CGImageRelease(image);
        fprintf(stderr, "FAIL: malformed input accepted: %s\n", name);
        g_failures++;
    }
}

/* 1. Multi-color bitplane accuracy: 2-plane and 4-plane ILBM */
static void test_multicolor_bitplanes(void) {
    /* 2-plane 4x2 ILBM (uncompressed) */
    {
        const uint8_t cmap[12] = {
            10, 20, 30,
            40, 50, 60,
            70, 80, 90,
            200, 210, 220
        };
        const uint8_t pixels[8] = { 0, 1, 2, 3, 3, 2, 1, 0 };
        ByteBuf iff, body;
        buf_init(&iff);
        buf_init(&body);
        buf_begin_form(&iff, "ILBM");
        buf_add_bmhd(&iff, 4, 2, 2, 0, 0, 0, 1, 1, 320, 200);
        buf_add_chunk(&iff, "CMAP", cmap, sizeof(cmap));
        pack_ilbm_body(&body, pixels, 4, 2, 2, NULL, false);
        buf_add_chunk(&iff, "BODY", body.bytes, body.length);
        buf_end_form(&iff);

        CGImageRef img = iff_createSafeImageFromData(iff.bytes, iff.length, true);
        CHECK(img != NULL, "2-plane ILBM failed to decode");
        uint8_t rgba[4 * 2 * 4];
        CHECK(get_image_rgba(img, rgba, sizeof(rgba)), "2-plane RGBA size mismatch");
        for (size_t i = 0; i < 8; i++) {
            uint8_t idx = pixels[i];
            CHECK(expect_pixel(rgba, 4, i % 4, i / 4,
                               cmap[idx * 3], cmap[idx * 3 + 1], cmap[idx * 3 + 2], 255),
                  "2-plane pixel %zu mismatch", i);
        }
        CGImageRelease(img);
        buf_free(&body);
        buf_free(&iff);
    }

    /* 4-plane 4x2 ILBM (ByteRun1) */
    {
        uint8_t cmap[16 * 3];
        for (size_t i = 0; i < 16; i++) {
            cmap[i * 3 + 0] = (uint8_t)(i * 17);
            cmap[i * 3 + 1] = (uint8_t)(255 - i * 15);
            cmap[i * 3 + 2] = (uint8_t)((i * 37) & 0xFF);
        }
        const uint8_t pixels[8] = { 0, 5, 10, 15, 7, 8, 12, 3 };
        ByteBuf iff, body;
        buf_init(&iff);
        buf_init(&body);
        buf_begin_form(&iff, "ILBM");
        buf_add_bmhd(&iff, 4, 2, 4, 0, 1, 0, 10, 11, 320, 256);
        buf_add_chunk(&iff, "CMAP", cmap, sizeof(cmap));
        pack_ilbm_body(&body, pixels, 4, 2, 4, NULL, true);
        buf_add_chunk(&iff, "BODY", body.bytes, body.length);
        buf_end_form(&iff);

        CGImageRef img = NULL;
        IFFMetadata meta;
        uint8_t *chunky = NULL;
        size_t chunkyLen = 0;
        bool ok = iff_decodeImageFromData(iff.bytes, iff.length, true, true,
                                          &img, &meta, &chunky, &chunkyLen);
        CHECK(ok && img != NULL, "4-plane ByteRun1 ILBM failed");
        CHECK(chunky != NULL && chunkyLen == 8, "4-plane chunky length mismatch");
        CHECK(memcmp(chunky, pixels, 8) == 0, "4-plane chunky content mismatch");
        uint8_t rgba[4 * 2 * 4];
        CHECK(get_image_rgba(img, rgba, sizeof(rgba)), "4-plane RGBA size mismatch");
        for (size_t i = 0; i < 8; i++) {
            uint8_t idx = pixels[i];
            CHECK(expect_pixel(rgba, 4, i % 4, i / 4,
                               cmap[idx * 3], cmap[idx * 3 + 1], cmap[idx * 3 + 2], 255),
                  "4-plane pixel %zu mismatch", i);
        }
        iff_freeBuffer(chunky);
        CGImageRelease(img);
        buf_free(&body);
        buf_free(&iff);
    }
}

/* 2. HAM6 & HAM8 across multiple scanlines (held resets to palette[0] each row) */
static void test_ham6_and_ham8_scanline_reset(void) {
    /* HAM6: 4x2 */
    {
        uint8_t cmap[16 * 3];
        memset(cmap, 0, sizeof(cmap));
        /* palette[0] = {10, 20, 30} */
        cmap[0] = 10; cmap[1] = 20; cmap[2] = 30;
        /* palette[1] = {100, 150, 200} */
        cmap[3] = 100; cmap[4] = 150; cmap[5] = 200;

        /* Row 0: set pal[1], mod R=0xF(255), mod G=0x8(136), mod B=0x4(68)
         * Row 1: mod R=0xF(255) -> must start from pal[0] {10,20,30} -> {255,20,30}!
         *        mod G=0x0(0)   -> {255,0,30}
         *        mod B=0xF(255) -> {255,0,255}
         *        set pal[0]     -> {10,20,30}
         */
        const uint8_t pixels[8] = {
            (0u << 4) | 1u,
            (2u << 4) | 0xFu,
            (3u << 4) | 0x8u,
            (1u << 4) | 0x4u,
            (2u << 4) | 0xFu,
            (3u << 4) | 0x0u,
            (1u << 4) | 0xFu,
            (0u << 4) | 0u
        };

        ByteBuf iff, body;
        buf_init(&iff);
        buf_init(&body);
        buf_begin_form(&iff, "ILBM");
        buf_add_bmhd(&iff, 4, 2, 6, 0, 0, 0, 1, 1, 320, 200);
        buf_add_chunk(&iff, "CMAP", cmap, sizeof(cmap));
        buf_add_camg(&iff, 0x00000800u);
        pack_ilbm_body(&body, pixels, 4, 2, 6, NULL, false);
        buf_add_chunk(&iff, "BODY", body.bytes, body.length);
        buf_end_form(&iff);

        CGImageRef img = iff_createSafeImageFromData(iff.bytes, iff.length, true);
        CHECK(img != NULL, "HAM6 failed to decode");
        uint8_t rgba[4 * 2 * 4];
        CHECK(get_image_rgba(img, rgba, sizeof(rgba)), "HAM6 RGBA size mismatch");
        CHECK(expect_pixel(rgba, 4, 0, 0, 100, 150, 200, 255), "HAM6 (0,0)");
        CHECK(expect_pixel(rgba, 4, 1, 0, 255, 150, 200, 255), "HAM6 (1,0)");
        CHECK(expect_pixel(rgba, 4, 2, 0, 255, 136, 200, 255), "HAM6 (2,0)");
        CHECK(expect_pixel(rgba, 4, 3, 0, 255, 136, 68, 255),  "HAM6 (3,0)");
        CHECK(expect_pixel(rgba, 4, 0, 1, 255, 20, 30, 255),   "HAM6 (0,1) held reset");
        CHECK(expect_pixel(rgba, 4, 1, 1, 255, 0, 30, 255),    "HAM6 (1,1)");
        CHECK(expect_pixel(rgba, 4, 2, 1, 255, 0, 255, 255),   "HAM6 (2,1)");
        CHECK(expect_pixel(rgba, 4, 3, 1, 10, 20, 30, 255),    "HAM6 (3,1)");

        CGImageRelease(img);
        buf_free(&body);
        buf_free(&iff);
    }

    /* HAM8: 4x2 */
    {
        uint8_t cmap[64 * 3];
        memset(cmap, 0, sizeof(cmap));
        cmap[0] = 12; cmap[1] = 34; cmap[2] = 56;
        cmap[6] = 200; cmap[7] = 100; cmap[8] = 50; /* palette[2] */

        /* Row 0: set pal[2], mod R=63(255), mod G=0(0), mod B=63(255)
         * Row 1: mod B=0(0) -> must be {12, 34, 0} (reset to pal[0]!)
         *        mod R=63   -> {255, 34, 0}
         *        mod G=63   -> {255, 255, 0}
         *        set pal[2] -> {200, 100, 50}
         */
        const uint8_t pixels[8] = {
            (0u << 6) | 2u,
            (2u << 6) | 63u,
            (3u << 6) | 0u,
            (1u << 6) | 63u,
            (1u << 6) | 0u,
            (2u << 6) | 63u,
            (3u << 6) | 63u,
            (0u << 6) | 2u
        };

        ByteBuf iff, body;
        buf_init(&iff);
        buf_init(&body);
        buf_begin_form(&iff, "ILBM");
        buf_add_bmhd(&iff, 4, 2, 8, 0, 0, 0, 1, 1, 320, 256);
        buf_add_chunk(&iff, "CMAP", cmap, sizeof(cmap));
        buf_add_camg(&iff, 0x00000800u);
        pack_ilbm_body(&body, pixels, 4, 2, 8, NULL, false);
        buf_add_chunk(&iff, "BODY", body.bytes, body.length);
        buf_end_form(&iff);

        CGImageRef img = iff_createSafeImageFromData(iff.bytes, iff.length, true);
        CHECK(img != NULL, "HAM8 failed to decode");
        uint8_t rgba[4 * 2 * 4];
        CHECK(get_image_rgba(img, rgba, sizeof(rgba)), "HAM8 RGBA size mismatch");
        CHECK(expect_pixel(rgba, 4, 0, 0, 200, 100, 50, 255),  "HAM8 (0,0)");
        CHECK(expect_pixel(rgba, 4, 1, 0, 255, 100, 50, 255),  "HAM8 (1,0)");
        CHECK(expect_pixel(rgba, 4, 2, 0, 255, 0, 50, 255),    "HAM8 (2,0)");
        CHECK(expect_pixel(rgba, 4, 3, 0, 255, 0, 255, 255),   "HAM8 (3,0)");
        CHECK(expect_pixel(rgba, 4, 0, 1, 12, 34, 0, 255),     "HAM8 (0,1) held reset");
        CHECK(expect_pixel(rgba, 4, 1, 1, 255, 34, 0, 255),    "HAM8 (1,1)");
        CHECK(expect_pixel(rgba, 4, 2, 1, 255, 255, 0, 255),   "HAM8 (2,1)");
        CHECK(expect_pixel(rgba, 4, 3, 1, 200, 100, 50, 255),  "HAM8 (3,1)");

        CGImageRelease(img);
        buf_free(&body);
        buf_free(&iff);
    }
}

/* 3. EHB (6-plane with 0x0080 CAMG) */
static void test_ehb(void) {
    uint8_t cmap[32 * 3];
    memset(cmap, 0, sizeof(cmap));
    cmap[0] = 20; cmap[1] = 40; cmap[2] = 60;
    cmap[3] = 200; cmap[4] = 100; cmap[5] = 50;

    const uint8_t pixels[4] = { 0, 1, 32, 33 };
    ByteBuf iff, body;
    buf_init(&iff);
    buf_init(&body);
    buf_begin_form(&iff, "ILBM");
    buf_add_bmhd(&iff, 4, 1, 6, 0, 0, 0, 1, 1, 320, 200);
    buf_add_chunk(&iff, "CMAP", cmap, sizeof(cmap));
    buf_add_camg(&iff, 0x00000080u);
    pack_ilbm_body(&body, pixels, 4, 1, 6, NULL, false);
    buf_add_chunk(&iff, "BODY", body.bytes, body.length);
    buf_end_form(&iff);

    CGImageRef img = NULL;
    IFFMetadata meta;
    CHECK(iff_decodeImageFromData(iff.bytes, iff.length, true, false, &img, &meta, NULL, NULL),
          "EHB decode failed");
    CHECK(meta.colorCount == 64, "EHB colorCount should be 64, got %u", meta.colorCount);
    uint8_t rgba[4 * 4];
    CHECK(get_image_rgba(img, rgba, sizeof(rgba)), "EHB RGBA size mismatch");
    CHECK(expect_pixel(rgba, 4, 0, 0, 20, 40, 60, 255),   "EHB pal[0]");
    CHECK(expect_pixel(rgba, 4, 1, 0, 200, 100, 50, 255), "EHB pal[1]");
    CHECK(expect_pixel(rgba, 4, 2, 0, 10, 20, 30, 255),   "EHB pal[32] half");
    CHECK(expect_pixel(rgba, 4, 3, 0, 100, 50, 25, 255),  "EHB pal[33] half");

    CGImageRelease(img);
    buf_free(&body);
    buf_free(&iff);
}

/* 4. masking == 1 (interleaved mask bitplane skipped cleanly) */
static void test_interleaved_mask(void) {
    const uint8_t cmap[12] = {
        1, 2, 3,
        40, 50, 60,
        70, 80, 90,
        240, 250, 255
    };
    const uint8_t pixels[8] = { 0, 1, 2, 3, 3, 1, 2, 0 };
    const uint8_t maskPlane[4] = { 0xFF, 0xAA, 0x55, 0x0F }; /* 2 bytes/row * 2 rows */

    for (int comp = 0; comp <= 1; comp++) {
        ByteBuf iff, body;
        buf_init(&iff);
        buf_init(&body);
        buf_begin_form(&iff, "ILBM");
        buf_add_bmhd(&iff, 4, 2, 2, 1, (uint8_t)comp, 0, 1, 1, 320, 200);
        buf_add_chunk(&iff, "CMAP", cmap, sizeof(cmap));
        pack_ilbm_body(&body, pixels, 4, 2, 2, maskPlane, comp == 1);
        buf_add_chunk(&iff, "BODY", body.bytes, body.length);
        buf_end_form(&iff);

        CGImageRef img = iff_createSafeImageFromData(iff.bytes, iff.length, true);
        CHECK(img != NULL, "masking==1 (comp=%d) failed", comp);
        uint8_t rgba[4 * 2 * 4];
        CHECK(get_image_rgba(img, rgba, sizeof(rgba)), "masking==1 RGBA size mismatch");
        for (size_t i = 0; i < 8; i++) {
            uint8_t idx = pixels[i];
            CHECK(expect_pixel(rgba, 4, i % 4, i / 4,
                               cmap[idx * 3], cmap[idx * 3 + 1], cmap[idx * 3 + 2], 255),
                  "masking==1 (comp=%d) pixel %zu mismatch", comp, i);
        }
        CGImageRelease(img);
        buf_free(&body);
        buf_free(&iff);
    }
}

/* 5. masking == 2 transparent color premultiplication */
static void test_transparent_color_premultiplied(void) {
    const uint8_t cmap[6] = {
        10, 20, 30,
        200, 150, 100
    };
    const uint8_t pixels[2] = { 0, 1 };
    ByteBuf iff, body;
    buf_init(&iff);
    buf_init(&body);
    buf_begin_form(&iff, "ILBM");
    buf_add_bmhd(&iff, 2, 1, 1, 2, 0, 1, 1, 1, 320, 200);
    buf_add_chunk(&iff, "CMAP", cmap, sizeof(cmap));
    pack_ilbm_body(&body, pixels, 2, 1, 1, NULL, false);
    buf_add_chunk(&iff, "BODY", body.bytes, body.length);
    buf_end_form(&iff);

    /* withAlpha == true -> {0, 0, 0, 0} */
    {
        CGImageRef img = iff_createSafeImageFromData(iff.bytes, iff.length, true);
        CHECK(img != NULL, "masking==2 withAlpha=true failed");
        uint8_t rgba[2 * 4];
        CHECK(get_image_rgba(img, rgba, sizeof(rgba)), "masking==2 RGBA size mismatch");
        CHECK(expect_pixel(rgba, 2, 0, 0, 10, 20, 30, 255), "opaque pixel mismatch");
        CHECK(expect_pixel(rgba, 2, 1, 0, 0, 0, 0, 0), "transparent pixel must be {0,0,0,0}");
        CGImageRelease(img);
    }

    /* withAlpha == false -> RGB preserved */
    {
        CGImageRef img = iff_createSafeImageFromData(iff.bytes, iff.length, false);
        CHECK(img != NULL, "masking==2 withAlpha=false failed");
        uint8_t rgba[2 * 4];
        CHECK(get_image_rgba(img, rgba, sizeof(rgba)), "masking==2 no-alpha RGBA size mismatch");
        CHECK(expect_pixel(rgba, 2, 0, 0, 10, 20, 30, 255), "opaque pixel mismatch");
        CHECK(expect_pixel(rgba, 2, 1, 0, 200, 150, 100, 255), "non-alpha transparent pixel RGB");
        CGImageRelease(img);
    }

    buf_free(&body);
    buf_free(&iff);
}

/* 6. CMAP-less grayscale ILBM (1-bit, 4-bit) and PBM (8-bit) */
static void test_cmapless_grayscale(void) {
    /* 1-bit CMAP-less ILBM */
    {
        const uint8_t pixels[2] = { 0, 1 };
        ByteBuf iff, body;
        buf_init(&iff);
        buf_init(&body);
        buf_begin_form(&iff, "ILBM");
        buf_add_bmhd(&iff, 2, 1, 1, 0, 0, 0, 1, 1, 320, 200);
        pack_ilbm_body(&body, pixels, 2, 1, 1, NULL, false);
        buf_add_chunk(&iff, "BODY", body.bytes, body.length);
        buf_end_form(&iff);

        CGImageRef img = NULL;
        IFFMetadata meta;
        CHECK(iff_decodeImageFromData(iff.bytes, iff.length, true, false, &img, &meta, NULL, NULL),
              "1-bit CMAP-less ILBM failed");
        CHECK(!meta.hasCMAP && meta.colorCount == 2, "1-bit grayscale metadata mismatch");
        uint8_t rgba[2 * 4];
        CHECK(get_image_rgba(img, rgba, sizeof(rgba)), "1-bit RGBA size mismatch");
        CHECK(expect_pixel(rgba, 2, 0, 0, 0, 0, 0, 255), "1-bit black");
        CHECK(expect_pixel(rgba, 2, 1, 0, 255, 255, 255, 255), "1-bit white");
        CGImageRelease(img);
        buf_free(&body);
        buf_free(&iff);
    }

    /* 4-bit CMAP-less ILBM */
    {
        const uint8_t pixels[4] = { 0, 5, 10, 15 };
        ByteBuf iff, body;
        buf_init(&iff);
        buf_init(&body);
        buf_begin_form(&iff, "ILBM");
        buf_add_bmhd(&iff, 4, 1, 4, 0, 0, 0, 1, 1, 320, 200);
        pack_ilbm_body(&body, pixels, 4, 1, 4, NULL, false);
        buf_add_chunk(&iff, "BODY", body.bytes, body.length);
        buf_end_form(&iff);

        CGImageRef img = NULL;
        IFFMetadata meta;
        CHECK(iff_decodeImageFromData(iff.bytes, iff.length, true, false, &img, &meta, NULL, NULL),
              "4-bit CMAP-less ILBM failed");
        CHECK(!meta.hasCMAP && meta.colorCount == 16, "4-bit grayscale metadata mismatch");
        uint8_t rgba[4 * 4];
        CHECK(get_image_rgba(img, rgba, sizeof(rgba)), "4-bit RGBA size mismatch");
        CHECK(expect_pixel(rgba, 4, 0, 0, 0, 0, 0, 255), "4-bit gray 0");
        CHECK(expect_pixel(rgba, 4, 1, 0, 85, 85, 85, 255), "4-bit gray 5");
        CHECK(expect_pixel(rgba, 4, 2, 0, 170, 170, 170, 255), "4-bit gray 10");
        CHECK(expect_pixel(rgba, 4, 3, 0, 255, 255, 255, 255), "4-bit gray 15");
        CGImageRelease(img);
        buf_free(&body);
        buf_free(&iff);
    }

    /* 8-bit CMAP-less PBM */
    {
        const uint8_t bodyData[4] = { 0, 64, 128, 255 };
        ByteBuf iff;
        buf_init(&iff);
        buf_begin_form(&iff, "PBM ");
        buf_add_bmhd(&iff, 4, 1, 8, 0, 0, 0, 1, 1, 320, 200);
        buf_add_chunk(&iff, "BODY", bodyData, sizeof(bodyData));
        buf_end_form(&iff);

        CGImageRef img = NULL;
        IFFMetadata meta;
        CHECK(iff_decodeImageFromData(iff.bytes, iff.length, true, false, &img, &meta, NULL, NULL),
              "8-bit CMAP-less PBM failed");
        CHECK(!meta.hasCMAP && meta.colorCount == 256 && meta.formType == IFF_FORM_PBM,
              "8-bit PBM metadata mismatch");
        uint8_t rgba[4 * 4];
        CHECK(get_image_rgba(img, rgba, sizeof(rgba)), "8-bit PBM RGBA size mismatch");
        CHECK(expect_pixel(rgba, 4, 0, 0, 0, 0, 0, 255), "8-bit gray 0");
        CHECK(expect_pixel(rgba, 4, 1, 0, 64, 64, 64, 255), "8-bit gray 64");
        CHECK(expect_pixel(rgba, 4, 2, 0, 128, 128, 128, 255), "8-bit gray 128");
        CHECK(expect_pixel(rgba, 4, 3, 0, 255, 255, 255, 255), "8-bit gray 255");
        CGImageRelease(img);
        buf_free(&iff);
    }
}

/* 7. Odd-width PBM (uncompressed and ByteRun1) with even-byte row padding */
static void test_odd_width_pbm(void) {
    const uint8_t cmap[12] = {
        0, 0, 0,
        255, 0, 0,
        0, 255, 0,
        0, 0, 255
    };
    const uint8_t expectedChunky[6] = { 1, 2, 3, 3, 2, 1 };

    /* Uncompressed 3x2 PBM: each row is 4 bytes (3 pixels + 1 pad byte) */
    {
        const uint8_t rawBody[8] = {
            1, 2, 3, 0xFF,
            3, 2, 1, 0xEE
        };
        ByteBuf iff;
        buf_init(&iff);
        buf_begin_form(&iff, "PBM ");
        buf_add_bmhd(&iff, 3, 2, 8, 0, 0, 0, 5, 6, 320, 200);
        buf_add_chunk(&iff, "CMAP", cmap, sizeof(cmap));
        buf_add_chunk(&iff, "BODY", rawBody, sizeof(rawBody));
        buf_end_form(&iff);

        CGImageRef img = NULL;
        IFFMetadata meta;
        uint8_t *chunky = NULL;
        size_t chunkyLen = 0;
        CHECK(iff_decodeImageFromData(iff.bytes, iff.length, true, true,
                                      &img, &meta, &chunky, &chunkyLen),
              "Uncompressed odd-width PBM failed");
        CHECK(chunkyLen == 6 && memcmp(chunky, expectedChunky, 6) == 0,
              "Uncompressed odd-width PBM chunky mismatch");
        uint8_t rgba[3 * 2 * 4];
        CHECK(get_image_rgba(img, rgba, sizeof(rgba)), "Uncompressed odd PBM RGBA size");
        CHECK(expect_pixel(rgba, 3, 0, 0, 255, 0, 0, 255), "PBM (0,0)");
        CHECK(expect_pixel(rgba, 3, 1, 0, 0, 255, 0, 255), "PBM (1,0)");
        CHECK(expect_pixel(rgba, 3, 2, 0, 0, 0, 255, 255), "PBM (2,0)");
        CHECK(expect_pixel(rgba, 3, 0, 1, 0, 0, 255, 255), "PBM (0,1)");
        CHECK(expect_pixel(rgba, 3, 1, 1, 0, 255, 0, 255), "PBM (1,1)");
        CHECK(expect_pixel(rgba, 3, 2, 1, 255, 0, 0, 255), "PBM (2,1)");
        iff_freeBuffer(chunky);
        CGImageRelease(img);
        buf_free(&iff);
    }

    /* ByteRun1 3x2 PBM: each row unpacks to 4 bytes (paddedWidth = 4) */
    {
        /* Row 0: literal 4 bytes: [1, 2, 3, 0xFF]
         * Row 1: literal 3 bytes [3, 2, 1] + repeat 1 byte 0xEE (control=0 -> literal 1 byte)
         */
        const uint8_t rleBody[] = {
            3, 1, 2, 3, 0xFF,
            2, 3, 2, 1, 0, 0xEE
        };
        ByteBuf iff;
        buf_init(&iff);
        buf_begin_form(&iff, "PBM ");
        buf_add_bmhd(&iff, 3, 2, 8, 0, 1, 0, 5, 6, 320, 200);
        buf_add_chunk(&iff, "CMAP", cmap, sizeof(cmap));
        buf_add_chunk(&iff, "BODY", rleBody, sizeof(rleBody));
        buf_end_form(&iff);

        CGImageRef img = NULL;
        uint8_t *chunky = NULL;
        size_t chunkyLen = 0;
        CHECK(iff_decodeImageFromData(iff.bytes, iff.length, true, true,
                                      &img, NULL, &chunky, &chunkyLen),
              "ByteRun1 odd-width PBM failed");
        CHECK(chunkyLen == 6 && memcmp(chunky, expectedChunky, 6) == 0,
              "ByteRun1 odd-width PBM chunky mismatch");
        uint8_t rgba[3 * 2 * 4];
        CHECK(get_image_rgba(img, rgba, sizeof(rgba)), "ByteRun1 odd PBM RGBA size");
        CHECK(expect_pixel(rgba, 3, 0, 1, 0, 0, 255, 255), "RLE PBM (0,1)");
        CHECK(expect_pixel(rgba, 3, 2, 1, 255, 0, 0, 255), "RLE PBM (2,1)");
        iff_freeBuffer(chunky);
        CGImageRelease(img);
        buf_free(&iff);
    }
}

/* 8. Metadata checks: byte-swapped pageWidth/pageHeight, CAMG, aspect, chunkyData */
static void test_metadata_and_api(void) {
    const uint8_t cmap[6] = { 1, 2, 3, 4, 5, 6 };
    const uint8_t pixels[4] = { 0, 1, 1, 0 };

    /* With CAMG == 0x00000000 and negative signed pageHeight */
    {
        ByteBuf iff, body;
        buf_init(&iff);
        buf_init(&body);
        buf_begin_form(&iff, "ILBM");
        buf_add_bmhd(&iff, 2, 2, 1, 2, 0, 1, 10, 11, 640, -16);
        buf_add_chunk(&iff, "CMAP", cmap, sizeof(cmap));
        buf_add_camg(&iff, 0x00000000u);
        pack_ilbm_body(&body, pixels, 2, 2, 1, NULL, false);
        buf_add_chunk(&iff, "BODY", body.bytes, body.length);
        buf_end_form(&iff);

        CGImageRef img = NULL;
        IFFMetadata meta;
        uint8_t *chunky = NULL;
        size_t chunkyLen = 0;
        CHECK(iff_decodeImageFromData(iff.bytes, iff.length, true, true,
                                      &img, &meta, &chunky, &chunkyLen),
              "metadata decode failed");
        CHECK(meta.width == 2 && meta.height == 2, "dimensions");
        CHECK(meta.depth == 1 && meta.colorCount == 2, "depth/colors");
        CHECK(meta.compression == 0 && meta.masking == 2 && meta.transparentColor == 1, "flags");
        CHECK(meta.xAspect == 10 && meta.yAspect == 11, "aspect");
        CHECK(meta.pageWidth == 640 && meta.pageHeight == -16,
              "pageWidth/pageHeight swapped mismatch: %d x %d", meta.pageWidth, meta.pageHeight);
        CHECK(meta.hasCAMG && meta.viewMode == 0x00000000u, "zero CAMG must set hasCAMG=true");
        CHECK(meta.formType == IFF_FORM_ILBM && meta.hasCMAP, "formType/hasCMAP");
        CHECK(chunkyLen == 4 && memcmp(chunky, pixels, 4) == 0, "chunkyData mismatch");
        iff_freeBuffer(chunky);
        CGImageRelease(img);
        buf_free(&body);
        buf_free(&iff);
    }

    /* Without CAMG */
    {
        ByteBuf iff, body;
        buf_init(&iff);
        buf_init(&body);
        buf_begin_form(&iff, "ILBM");
        buf_add_bmhd(&iff, 2, 1, 1, 0, 0, 0, 1, 1, 320, 256);
        buf_add_chunk(&iff, "CMAP", cmap, sizeof(cmap));
        pack_ilbm_body(&body, pixels, 2, 1, 1, NULL, false);
        buf_add_chunk(&iff, "BODY", body.bytes, body.length);
        buf_end_form(&iff);

        CGImageRef img = NULL;
        IFFMetadata meta;
        CHECK(iff_decodeImageFromData(iff.bytes, iff.length, true, false,
                                      &img, &meta, NULL, NULL),
              "no-CAMG decode failed");
        CHECK(!meta.hasCAMG && meta.viewMode == 0, "absent CAMG must set hasCAMG=false");
        CHECK(meta.pageWidth == 320 && meta.pageHeight == 256, "page dimensions");
        CGImageRelease(img);

        /* Defensive API checks: includeChunky=true with NULL outChunkyData */
        CGImageRef img2 = NULL;
        CHECK(!iff_decodeImageFromData(iff.bytes, iff.length, true, true,
                                       &img2, NULL, NULL, NULL),
              "includeChunky with NULL outChunkyData must fail");
        CHECK(img2 == NULL, "outImage must remain NULL on failure");

        buf_free(&body);
        buf_free(&iff);
    }
}

/* 9. Malformed and adversarial inputs */
static void test_malformed_inputs(void) {
    /* Truncated FORM headers */
    const uint8_t tiny[4] = { 'F', 'O', 'R', 'M' };
    expect_rejected(tiny, 0, "empty input");
    expect_rejected(tiny, 4, "4-byte FORM header");

    const uint8_t wrongMagic[12] = { 'R','I','F','F', 0,0,0,4, 'I','L','B','M' };
    expect_rejected(wrongMagic, sizeof(wrongMagic), "non-FORM magic");

    const uint8_t badFormType[12] = { 'F','O','R','M', 0,0,0,4, 'A','C','B','M' };
    expect_rejected(badFormType, sizeof(badFormType), "unsupported form type");

    /* Signed-int & huge chunk sizes */
    const uint32_t badSizes[] = { 0xFFFFFFF8u, 0xFFFFFFFFu, 0x7FFFFFFFu };
    for (size_t i = 0; i < sizeof(badSizes) / sizeof(badSizes[0]); i++) {
        uint8_t badChunk[20] = {
            'F','O','R','M', 0,0,0,12, 'I','L','B','M',
            'B','M','H','D', 0,0,0,0
        };
        put_u32be(badChunk + 16, badSizes[i]);
        expect_rejected(badChunk, sizeof(badChunk), "huge sub-chunk size");

        uint8_t badForm[12] = { 'F','O','R','M', 0,0,0,0, 'I','L','B','M' };
        put_u32be(badForm + 4, badSizes[i]);
        expect_rejected(badForm, sizeof(badForm), "huge FORM declaredSize");
    }

    /* Truncated BMHD (< 20 bytes) */
    {
        uint8_t shortBmhd[10] = {0};
        uint8_t body[2] = {0};
        ByteBuf iff;
        buf_init(&iff);
        buf_begin_form(&iff, "ILBM");
        buf_add_chunk(&iff, "BMHD", shortBmhd, sizeof(shortBmhd));
        buf_add_chunk(&iff, "BODY", body, sizeof(body));
        buf_end_form(&iff);
        expect_rejected(iff.bytes, iff.length, "truncated BMHD");
        buf_free(&iff);
    }

    /* Truncated uncompressed ILBM BODY */
    {
        uint8_t body[1] = { 0x80 };
        ByteBuf iff;
        buf_init(&iff);
        buf_begin_form(&iff, "ILBM");
        buf_add_bmhd(&iff, 1, 1, 1, 0, 0, 0, 1, 1, 320, 200);
        buf_add_chunk(&iff, "BODY", body, sizeof(body));
        buf_end_form(&iff);
        expect_rejected(iff.bytes, iff.length, "truncated uncompressed ILBM BODY");
        buf_free(&iff);
    }

    /* Truncated odd-width uncompressed PBM BODY (missing row pad bytes) */
    {
        uint8_t body[6] = { 1, 2, 3, 4, 5, 6 }; /* needs 8 bytes for 3x2 */
        ByteBuf iff;
        buf_init(&iff);
        buf_begin_form(&iff, "PBM ");
        buf_add_bmhd(&iff, 3, 2, 8, 0, 0, 0, 1, 1, 320, 200);
        buf_add_chunk(&iff, "BODY", body, sizeof(body));
        buf_end_form(&iff);
        expect_rejected(iff.bytes, iff.length, "truncated odd-width PBM BODY");
        buf_free(&iff);
    }

    /* ByteRun1 row-overflow attempts (ILBM literal & repeat, PBM repeat, NOP exhaustion) */
    {
        /* ILBM 1x1 depth=1 -> rowBytes=2; literal count=3 (control=2) overflows row */
        uint8_t overflowLit[] = { 2, 0xAA, 0xBB, 0xCC };
        ByteBuf iff;
        buf_init(&iff);
        buf_begin_form(&iff, "ILBM");
        buf_add_bmhd(&iff, 1, 1, 1, 0, 1, 0, 1, 1, 320, 200);
        buf_add_chunk(&iff, "BODY", overflowLit, sizeof(overflowLit));
        buf_end_form(&iff);
        expect_rejected(iff.bytes, iff.length, "ByteRun1 ILBM literal row overflow");
        buf_free(&iff);

        /* ILBM repeat count=4 (control=-3 = 0xFD) overflows 2-byte row */
        uint8_t overflowRep[] = { 0xFD, 0xAA };
        buf_init(&iff);
        buf_begin_form(&iff, "ILBM");
        buf_add_bmhd(&iff, 1, 1, 1, 0, 1, 0, 1, 1, 320, 200);
        buf_add_chunk(&iff, "BODY", overflowRep, sizeof(overflowRep));
        buf_end_form(&iff);
        expect_rejected(iff.bytes, iff.length, "ByteRun1 ILBM repeat row overflow");
        buf_free(&iff);

        /* PBM 3x1 -> paddedWidth=4; repeat count=5 (control=-4 = 0xFC) overflows row */
        uint8_t pbmOverflow[] = { 0xFC, 0x01 };
        buf_init(&iff);
        buf_begin_form(&iff, "PBM ");
        buf_add_bmhd(&iff, 3, 1, 8, 0, 1, 0, 1, 1, 320, 200);
        buf_add_chunk(&iff, "BODY", pbmOverflow, sizeof(pbmOverflow));
        buf_end_form(&iff);
        expect_rejected(iff.bytes, iff.length, "ByteRun1 PBM row overflow");
        buf_free(&iff);

        /* ByteRun1 NOP (0x80) only -> runs out of input */
        uint8_t nopOnly[] = { 0x80, 0x80, 0x80, 0x80 };
        buf_init(&iff);
        buf_begin_form(&iff, "ILBM");
        buf_add_bmhd(&iff, 1, 1, 1, 0, 1, 0, 1, 1, 320, 200);
        buf_add_chunk(&iff, "BODY", nopOnly, sizeof(nopOnly));
        buf_end_form(&iff);
        expect_rejected(iff.bytes, iff.length, "ByteRun1 NOP exhaustion");
        buf_free(&iff);
    }

    /* CMAP > 256 colors (771 bytes = 257 colors) and CMAP % 3 != 0 (5 bytes) */
    {
        uint8_t hugeCmap[771];
        memset(hugeCmap, 0, sizeof(hugeCmap));
        uint8_t body[2] = { 0, 0 };
        ByteBuf iff;
        buf_init(&iff);
        buf_begin_form(&iff, "ILBM");
        buf_add_bmhd(&iff, 1, 1, 1, 0, 0, 0, 1, 1, 320, 200);
        buf_add_chunk(&iff, "CMAP", hugeCmap, sizeof(hugeCmap));
        buf_add_chunk(&iff, "BODY", body, sizeof(body));
        buf_end_form(&iff);
        expect_rejected(iff.bytes, iff.length, "CMAP over 256 colors (771 bytes)");
        buf_free(&iff);

        uint8_t oddCmap[5] = { 1, 2, 3, 4, 5 };
        buf_init(&iff);
        buf_begin_form(&iff, "ILBM");
        buf_add_bmhd(&iff, 1, 1, 1, 0, 0, 0, 1, 1, 320, 200);
        buf_add_chunk(&iff, "CMAP", oddCmap, sizeof(oddCmap));
        buf_add_chunk(&iff, "BODY", body, sizeof(body));
        buf_end_form(&iff);
        expect_rejected(iff.bytes, iff.length, "CMAP size not multiple of 3");
        buf_free(&iff);
    }

    /* Invalid depths: 0 and 24 */
    {
        const uint8_t badDepths[] = { 0, 9, 24 };
        uint8_t body[4] = { 0 };
        for (size_t i = 0; i < sizeof(badDepths); i++) {
            ByteBuf iff;
            buf_init(&iff);
            buf_begin_form(&iff, "ILBM");
            buf_add_bmhd(&iff, 1, 1, badDepths[i], 0, 0, 0, 1, 1, 320, 200);
            buf_add_chunk(&iff, "BODY", body, sizeof(body));
            buf_end_form(&iff);
            expect_rejected(iff.bytes, iff.length, "invalid depth");
            buf_free(&iff);
        }
    }

    /* Dimension multiplication overflows (32768x32768, 65535x65535, 0x10) */
    {
        const uint16_t dims[][2] = {
            { 0, 10 },
            { 10, 0 },
            { 32768, 32768 },
            { 65535, 65535 }
        };
        uint8_t body[4] = { 0 };
        for (size_t i = 0; i < sizeof(dims) / sizeof(dims[0]); i++) {
            ByteBuf iff;
            buf_init(&iff);
            buf_begin_form(&iff, "ILBM");
            buf_add_bmhd(&iff, dims[i][0], dims[i][1], 1, 0, 0, 0, 1, 1, 320, 200);
            buf_add_chunk(&iff, "BODY", body, sizeof(body));
            buf_end_form(&iff);
            expect_rejected(iff.bytes, iff.length, "invalid or overflowing dimensions");
            buf_free(&iff);
        }
    }
}

int main(void) {
    test_multicolor_bitplanes();
    test_ham6_and_ham8_scanline_reset();
    test_ehb();
    test_interleaved_mask();
    test_transparent_color_premultiplied();
    test_cmapless_grayscale();
    test_odd_width_pbm();
    test_metadata_and_api();
    test_malformed_inputs();

    if (g_failures == 0) {
        puts("PASS: all CSafeIFF ASan/UBSan safety and accuracy tests passed");
        return 0;
    }
    fprintf(stderr, "FAILED: %d assertion(s) failed\n", g_failures);
    return 1;
}
