/* The game's own images (.pcx), decoded faster. The game loads the images of a room anew at every room change, 50 to 150 of
 * them, and 84% of that time (HW profile, 2026-12-24: 130 ms of a 150 ms long frame) was the loop in ImagePcx::Load that
 * writes the picture byte by byte, one color plane after the other. Here a row of all four planes is unpacked first (runs and
 * plain bytes many at a time), then its pixels are written once, 16 at a time, premultiplied on the way as the game does it.
 * The result is the same byte for byte (test/pcx_test.py runs the game's own code on the same files). */
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#include "isaaclua.h"
#include "nn.h"
#if defined(__aarch64__)
#include <arm_neon.h>
#endif

/* ImagePcx (0x4d4160): the file's header is copied to +0x51a, then the sizes */
enum { kPcx_Header = 0x51a, kPcx_Width = 0x59c, kPcx_Height = 0x5a0, kPcx_PadWidth = 0x5a4, kPcx_PadHeight = 0x5a8, kImg_Format = 0x18, kImg_Texels = 0x1c };
enum { kHeader = 0x80 };
/* (__builtin_: the build is -ffreestanding, a plain memcpy of 8 bytes stays a call) */
static inline u64 get64(const u8 *p) { u64 v; __builtin_memcpy(&v, p, 8); return v; }
static inline void put64(u8 *p, u64 v) { __builtin_memcpy(p, &v, 8); }
#define P32(p, o) (*(u32 *)((u8 *)(p) + (o)))

/* The next n bytes of the file unpacked: 0xc0 and up = a run of (byte & 0x3f) times the next byte. A run may go on in the next
 * plane or row. out has 8 bytes of room behind it. Returns false when the file ends too early (the game would read on). */
typedef struct { const u8 *p, *end; u32 run; u8 value; } Rle;
static bool unpack(Rle *s, u8 *out, u32 n) {
    const u8 *p = s->p, *end = s->end;
    u32 run = s->run;
    u8 value = s->value;
    for (;;) {
        if (run) {
            u32 k = run < n ? run : n;
            u64 v = value * 0x0101010101010101ull;
            for (u32 i = 0; i < k; i += 8) put64(out + i, v);  // up to 7 bytes too many: out has room behind it
            out += k, n -= k, run -= k;
        }
        if (!n) break;
        while (n && end - p >= 8) {  // plain bytes: all eight below 0xc0
            u64 v = get64(p), high = v & v << 1 & 0x8080808080808080ull;
            put64(out, v);
            if (high) {
                u32 k = (u32)__builtin_ctzll(high) >> 3;
                if (k > n) k = n;
                p += k, out += k, n -= k;
                break;
            }
            u32 k = n < 8 ? n : 8;
            p += k, out += k, n -= k;
        }
        if (!n) break;
        if (p >= end) return false;
        u8 c = *p++;
        if (c < 0xc0) {
            *out++ = c, n--;
            continue;
        }
        if (p >= end) return false;
        run = c & 0x3f, value = *p++;
    }
    s->p = p, s->run = run, s->value = value;
    return true;
}

/* One row: n pixels from the planes at in, in + step, ...; the first `width` of them premultiplied with lut[alpha][color]
 * (no lut: as they are) */
static void write_row(u8 *out, const u8 *in, u32 step, u32 n, u32 width, const u8 (*lut)[256]) {
    u32 x = 0;
#if defined(__aarch64__)
    for (; x + 16 <= n && x + 16 <= width; x += 16) {
        uint8x16x4_t v = {{vld1q_u8(in + x), vld1q_u8(in + step + x), vld1q_u8(in + 2 * step + x), vld1q_u8(in + 3 * step + x)}};
        if (!lut) { vst4q_u8(out + x * 4, v); continue; }
        uint8x16_t a = v.val[3], full = vceqq_u8(a, vdupq_n_u8(255));
        bool mixed = vminvq_u8(vorrq_u8(full, vceqzq_u8(a))) == 0;  // some alpha between 0 and 255: those through the table
        if (!mixed) for (int c = 0; c < 3; c++) v.val[c] = vandq_u8(v.val[c], full);
        vst4q_u8(out + x * 4, v);
        if (!mixed) continue;
        for (u32 i = x; i < x + 16; i++) {
            u8 *o = out + i * 4, k = o[3];
            if (k == 255) continue;
            const u8 *t = lut[k];
            if (k) o[0] = t[o[0]], o[1] = t[o[1]], o[2] = t[o[2]];
            else o[0] = o[1] = o[2] = 0;
        }
    }
#endif
    for (; x < n; x++) {
        u8 *o = out + x * 4, a = in[3 * step + x];
        o[0] = in[x], o[1] = in[step + x], o[2] = in[2 * step + x], o[3] = a;
        if (!lut || x >= width || a == 255) continue;
        if (a) o[0] = lut[a][o[0]], o[1] = lut[a][o[1]], o[2] = lut[a][o[2]];
        else o[0] = o[1] = o[2] = 0;
    }
}

/* A whole picture of four planes into out (stride * rows_all bytes, stride = pixels of a row in memory * 4): what no row of the
 * file covers is zero. line: 4 * bpl + 64 bytes of room. */
bool pcx_decode(const u8 *data, u32 size, u8 *out, u32 pad_width, u32 pad_height, u32 width, u32 height, u32 bpl, const u8 (*lut)[256], u8 *line) {
    Rle s = {data, data + size, 0, 0};
    size_t stride = (size_t)pad_width * 4;
    bool whole = true;
    u32 y = 0;
    for (; y < height; y++) {
        u8 *row = out + y * stride;
        if (!unpack(&s, line, bpl * 4)) { whole = false; break; }
        write_row(row, line, bpl, bpl, width, lut);
        memset(row + bpl * 4, 0, stride - bpl * 4);
    }
    memset(out + y * stride, 0, (pad_height - y) * stride);
    return whole;
}

#ifndef ISAACLUA_PCX_TEST
typedef bool (*PcxLoad)(u8 *image, const u8 *file, u32 size, const char *path);
static PcxLoad s_orig;
static struct {
    void *memory;
    u8 *(*alloc)(void *memory, size_t size);
    void (*free)(void *memory, void *p);
    bool (*load)(u8 *image, const char *path);          // ImageBase::Load
    bool (*set_texels)(u8 *image, void **texels);       // ImagePlatformBase::SetTexelData, takes the memory over
    const u8 *graphics;                                  // +0x2b images are premultiplied, +0x2c with the sRGB table
    const u8 *simple, *srgb, *npot;
    const u32 *max, *min;
} s;

static u32 padded(u32 n) {
    u32 m = *s.min;
    if (*s.npot) return (n + m - 1) / m * m;
    while (m < n) m <<= 1;
    return m;
}

#ifdef ISAACLUA_DEBUG
bool g_fast_pcx = true;  // core.fast_pcx(false): the game's own code again, to compare in the same rooms
#else
enum { g_fast_pcx = true };
#endif
bool pcx_load(u8 *image, const u8 *file, u32 size, const char *path) {
    if (!g_fast_pcx || !file || size <= kHeader || file[0x41] != 4 || !s.graphics[0x2b]) return s_orig(image, file, size, path);
    unsigned short x0, y0, x1, y1, bpl;
    memcpy(&x0, file + 4, 2), memcpy(&y0, file + 6, 2), memcpy(&x1, file + 8, 2), memcpy(&y1, file + 10, 2), memcpy(&bpl, file + 0x42, 2);
    u32 width = (u32)x1 - x0 + 1, height = (u32)y1 - y0 + 1;
    if (x1 < x0 || y1 < y0 || width > *s.max || height > *s.max || !*s.min) return s_orig(image, file, size, path);
    u32 w = padded(width), h = padded(height);
    if (bpl < width || bpl > w || bpl >= 0x4000) return s_orig(image, file, size, path);
    void *texels = s.alloc(s.memory, (size_t)w * h * 4);
    u8 *line = texels ? malloc(bpl * 4 + 64) : NULL;
    if (!line) {
        if (texels) s.free(s.memory, texels);
        return s_orig(image, file, size, path);
    }
    /* +0x40 of the header: the colors in the file are premultiplied already (the game's own files) */
    const u8(*lut)[256] = file[0x40] ? NULL : (const u8(*)[256])(s.graphics[0x2c] ? s.srgb : s.simple);
    bool whole = pcx_decode(file + kHeader, size - kHeader, texels, w, h, width, height, bpl, lut, line);
    free(line);
    if (!whole) {
        s.free(s.memory, texels);
        return s_orig(image, file, size, path);
    }
    memcpy(image + kPcx_Header, file, kHeader);
    P32(image, kPcx_Width) = width, P32(image, kPcx_Height) = height;
    P32(image, kPcx_PadWidth) = w, P32(image, kPcx_PadHeight) = h;
    if (!s.load(image, path)) {
        s.free(s.memory, texels);
        return false;
    }
    P32(image, kImg_Format) = 2;
    return s.set_texels(image, &texels);
}

/* main.c: true if everything is there; `orig` = the game's function, for what is not handled here */
bool pcx_install(void *orig, void *(*find)(const char *name)) {
    s_orig = (PcxLoad)orig;
    const struct { void *to; const char *name; } kNames[] = {
        {&s.memory, "_ZN4KAGE6Memory9g_ManagerE"},
        {&s.alloc, "_ZN4KAGE6Memory11ManagerBase19AllocateTexelBufferEm"},
        {&s.free, "_ZN4KAGE6Memory11ManagerBase15FreeTexelBufferEPv"},
        {&s.load, "_ZN4KAGE8Graphics9ImageBase4LoadEPKc"},
        {&s.set_texels, "_ZN4KAGE8Graphics17ImagePlatformBase12SetTexelDataEPPv"},
        {&s.graphics, "_ZN4KAGE8Graphics9g_ManagerE"},
        {&s.simple, "PremultipliedSimpleLookup"},
        {&s.srgb, "PremultipliedSRGBLookup"},
        {&s.npot, "_ZN4KAGE8Graphics9ImageBase23s_NPOTTexturesSupportedE"},
        {&s.max, "_ZN4KAGE8Graphics9ImageBase23s_MaximumImageDimensionE"},
        {&s.min, "_ZN4KAGE8Graphics9ImageBase23s_MinimumImageDimensionE"},
    };
    for (size_t i = 0; i < sizeof kNames / sizeof *kNames; i++) {
        void *p = find(kNames[i].name);
        if (!p) return false;
        memcpy(kNames[i].to, &p, sizeof p);
    }
    return orig != NULL;
}
#endif
