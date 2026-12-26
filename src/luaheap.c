/* Lua's own heap (isaaclua.ini lua_heap, on by default).
 *
 * Lua and the game share one malloc on Switch. Crash 1.0.2 (re/crash_1.0.2_hudrender.md) was a stray 8-byte write
 * (a nearly-zero Vector2) into memory a game object had freed and Lua had got back from malloc: a mod's _ENV
 * then pointed nowhere. Here Lua takes memory from malloc in big chunks and never hands it back, and the game
 * never gets Lua's freed blocks back either: a late write into a freed game object lands in game memory again,
 * as it does without mods.
 *
 * Size classes, no headers: Lua passes the old block size to its allocator (lua_Alloc osize), so the class of a
 * block is known when it is freed or resized. 16..512 bytes in steps of 16, then four classes per power of two
 * up to 256 KB. A free block of a class keeps the next free one in its first 8 bytes. Bigger blocks (huge tables
 * and strings, few and long-lived) go to malloc directly.
 *
 * Spare chunks: in a run the heap still grows, and a chunk fresh from malloc is memory the game has just freed. A late
 * write of the game into it (0.0, 0.0: an entity's velocity) then hits Lua again (crash 2026-12-25: the function slot
 * of a running CallInfo was 0). So chunks are taken ahead, filled with a pattern, and wait: the oldest is used first,
 * and what was written into it meanwhile is reported (errors.log) and does no harm. */
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "isaaclua.h"

enum { kSmallStep = 16, kSmallMax = 512, kBigMax = 256 << 10, kChunk = 1 << 20 };
#define NSMALL (kSmallMax / kSmallStep)           // 32 classes: 16..512
#define NCLASS (NSMALL + 4 * 9)                    // + 4 per power of two, 512..256K (9 doublings)

static void *s_free[NCLASS];
static uint8_t *s_cur;      // the chunk blocks are cut from
static size_t s_cur_left;
static size_t s_chunk_bytes, s_used_bytes;

static int size_class(size_t n, size_t *rounded) {
    if (n <= kSmallMax) {
        size_t c = (n + kSmallStep - 1) / kSmallStep;
        if (c == 0) c = 1;
        *rounded = c * kSmallStep;
        return (int)c - 1;
    }
    /* (512, 1024]: 640, 768, 896, 1024; (1024, 2048]: 1280 ... */
    size_t base = kSmallMax;
    int cls = NSMALL;
    while (n > base * 2) base *= 2, cls += 4;
    size_t step = base / 4, k = (n - base + step - 1) / step;  // 1..4
    *rounded = base + k * step;
    return cls + (int)k - 1;
}

/* the class sizes, in order (filled on first use) */
static size_t s_size[NCLASS];
static void init_sizes(void) {
    for (int c = 0; c < NCLASS; c++) {
        size_t r;
        size_t n = c < NSMALL ? (size_t)(c + 1) * kSmallStep : 0;
        if (!n) {  // the class's own size: base * (1 + k/4)
            int i = c - NSMALL;
            size_t base = (size_t)kSmallMax << (i / 4);
            n = base + (size_t)(i % 4 + 1) * (base / 4);
        }
        size_class(n, &r);
        s_size[c] = r;
    }
}

enum { kSpares = 16 };  // MB
static const uint64_t kSparePattern = 0xb1a5edc0ffee5afeULL;
static struct { uint64_t *mem; uint32_t born; } s_spare[kSpares];  // a ring, the oldest at s_spare_first
static int s_spare_first, s_spares;
static uint32_t s_ticks;
static struct { void *at; uint64_t value; uint32_t age; int count; } s_hit;  // the last write found in a spare chunk

/* Once per game update, on the Lua thread. room: there is plenty of free memory; if not, the spares go back */
void isaaclua_heap_tick(bool room) {
    s_ticks++;
    if (!room) {
        while (s_spares) free(s_spare[(s_spare_first + --s_spares) % kSpares].mem);
        return;
    }
    if (s_spares == kSpares) return;
    uint64_t *m = (uint64_t *)malloc(kChunk);  // one per update: filling it takes about 0.1 ms
    if (!m) return;
    for (size_t i = 0; i < kChunk / 8; i++) m[i] = kSparePattern;
    int k = (s_spare_first + s_spares++) % kSpares;
    s_spare[k].mem = m, s_spare[k].born = s_ticks;
}

static void *take_spare(void) {
    if (!s_spares) return NULL;
    uint64_t *m = s_spare[s_spare_first].mem;
    uint32_t age = s_ticks - s_spare[s_spare_first].born;
    s_spare_first = (s_spare_first + 1) % kSpares, s_spares--;
    for (size_t i = 0; i < kChunk / 8; i++)
        if (m[i] != kSparePattern) {
            if (!s_hit.count++) s_hit.at = &m[i], s_hit.value = m[i], s_hit.age = age;
        }
    return m;
}

/* what was written into a spare chunk since the last call: how many 8-byte words (0: nothing), the first one, its value,
 * and for how many updates the chunk had been waiting */
int isaaclua_heap_late_write(void **at, uint64_t *value, uint32_t *age) {
    int n = s_hit.count;
    if (n) *at = s_hit.at, *value = s_hit.value, *age = s_hit.age, s_hit.count = 0;
    return n;
}

static void *carve(size_t sz) {
    if (s_cur_left < sz) {
        /* the rest of the old chunk goes to the free lists, biggest class that fits first */
        for (int c = NCLASS - 1; c >= 0 && s_cur_left >= kSmallStep; c--)
            while (s_size[c] <= s_cur_left) {
                *(void **)s_cur = s_free[c];
                s_free[c] = s_cur;
                s_cur += s_size[c], s_cur_left -= s_size[c];
            }
        size_t want = sz > kChunk / 8 ? sz * 8 : kChunk;  // big classes: room for a few blocks
        uint8_t *m = want == kChunk ? (uint8_t *)take_spare() : NULL;
        if (!m) m = (uint8_t *)malloc(want);
        if (!m) isaaclua_heap_tick(false), m = (uint8_t *)malloc(want);  // the spares may make room for a bigger one
        if (!m) return NULL;
        s_cur = m, s_cur_left = want, s_chunk_bytes += want;
    }
    void *p = s_cur;
    s_cur += sz, s_cur_left -= sz;
    return p;
}

static void *heap_alloc(size_t n) {
    if (n > kBigMax) return malloc(n);
    if (!s_size[0]) init_sizes();
    size_t r;
    int c = size_class(n, &r);
    void *p = s_free[c];
    if (p) s_free[c] = *(void **)p;
    else if (!(p = carve(r)) && !(p = malloc(r))) return NULL;  // no 1 MB left: a block of its own, kept here too
    s_used_bytes += r;
    return p;
}

static void heap_free(void *p, size_t n) {
    if (!p) return;
    if (n > kBigMax) {
        free(p);
        return;
    }
    size_t r;
    int c = size_class(n, &r);
    *(void **)p = s_free[c];
    s_free[c] = p;
    s_used_bytes -= r;
}

/* lua_Alloc */
void *isaaclua_heap_alloc(void *ud, void *ptr, size_t osize, size_t nsize) {
    (void)ud;
    if (nsize == 0) {
        heap_free(ptr, osize);
        return NULL;
    }
    if (!ptr) return heap_alloc(nsize);  // osize is then a type tag, not a size
    if (osize > kBigMax && nsize > kBigMax) return realloc(ptr, nsize);
    size_t ro, rn;
    if (osize <= kBigMax && nsize <= kBigMax && size_class(osize, &ro) == size_class(nsize, &rn)) return ptr;
    void *q = heap_alloc(nsize);
    if (!q) return NULL;  // Lua keeps the old block and collects garbage, then tries again
    memcpy(q, ptr, osize < nsize ? osize : nsize);
    heap_free(ptr, osize);
    return q;
}

/* MB taken from malloc for small and middle blocks, and how much of it Lua uses now */
void isaaclua_heap_stats(size_t *chunks, size_t *used) {
    *chunks = s_chunk_bytes, *used = s_used_bytes;
}

#ifdef ISAACLUA_HOST_TEST
#include <stdio.h>
void *isaaclua_heap_test_spare(int i) { return i < s_spares ? s_spare[(s_spare_first + i) % kSpares].mem : NULL; }
void isaaclua_heap_dump(void) {  // free blocks by size
    for (int c = 0; c < NCLASS; c++) {
        size_t n = 0;
        for (void *p = s_free[c]; p; p = *(void **)p) n++;
        if (n * s_size[c] >= 1 << 20) printf("    %zu B: %zu free, %zu MB\n", s_size[c], n, n * s_size[c] >> 20);
    }
}
#endif
