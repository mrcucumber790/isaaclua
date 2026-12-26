/* Sampling profiler (debug build only): where a frame's time goes on the console, the engine, the SDK and waiting included,
 * not only Lua. A thread above the game's main thread stops it a thousand times a second, notes its pc and the return
 * addresses along the frame pointers (the game, the SDK and isaaclua all keep them), and lets it go on.
 *     core.prof_start([samples = 5000 [, microseconds = 1000]])   from a relay chunk (the game's main thread)
 *     core.prof_get() -> text, or nil while it still runs: "M <address> <size>" for each executable region, then "S <pc> <lr> <caller> ..."
 * tools/prof.py adds the names. */
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>

#include "lua.h"
#include "lauxlib.h"
#include "isaaclua.h"
#include "nn.h"

typedef uint64_t u64;
typedef uint32_t u32;
typedef uint8_t u8;
typedef struct { u64 addr, size; u32 type, attr, perm, ipc_refcount, device_refcount, pad; } MemoryInfo;
u32 qol_svcQueryMemory(MemoryInfo *out, u32 *pageinfo, u64 addr);  // start.s

typedef struct { _Alignas(16) u8 raw[0x400]; } nnos_ThreadType;
u32 nnos_CreateThread(nnos_ThreadType *t, void (*fn)(void *), void *arg, void *stack, size_t size, int prio)
    __asm__("_ZN2nn2os12CreateThreadEPNS0_10ThreadTypeEPFvPvES3_S3_mi");
void nnos_StartThread(nnos_ThreadType *t) __asm__("_ZN2nn2os11StartThreadEPNS0_10ThreadTypeE");
void nnos_SleepThread(int64_t ns) __asm__("_ZN2nn2os11SleepThreadENS_8TimeSpanE");
int nnos_SuspendThread(void *t) __asm__("_ZN2nn2os13SuspendThreadEPNS0_10ThreadTypeE");
int nnos_ResumeThread(void *t) __asm__("_ZN2nn2os12ResumeThreadEPNS0_10ThreadTypeE");
void nnos_GetThreadContext(void *ctx, const void *t)
    __asm__("_ZN2nn2os16GetThreadContextEPNS0_24ThreadContextInfoAarch64EPKNS0_10ThreadTypeE");

enum { DEPTH = 24, HIGHER_PRIO = 8 };  // the game's main thread has 16
static nnos_ThreadType s_thread;
static u8 s_stack[0x4000] __attribute__((aligned(0x1000)));
static void *s_main;            // the thread that asked
static uintptr_t s_lo, s_hi;    // its stack
static u64 (*s_rec)[DEPTH];     // 0 ends a sample
static u32 s_want, s_got, s_us;
static volatile bool s_running;
static bool s_made;

static void sample(u64 *out) {
    static _Alignas(16) u64 ctx[0x400 / 8];  // x0-x28, fp, lr, sp, pc, ...
    if (nnos_SuspendThread(s_main) < 0) return;
    nnos_GetThreadContext(ctx, s_main);
    int n = 0;
    out[n++] = ctx[32], out[n++] = ctx[30];
    for (u64 fp = ctx[29], last = 0; n < DEPTH && fp > last && fp >= s_lo && fp + 16 <= s_hi && !(fp & 7);) {
        u64 ret = ((const u64 *)fp)[1];
        if (!ret) break;
        out[n++] = ret;
        last = fp, fp = *(const u64 *)fp;
    }
    if (n < DEPTH) out[n] = 0;
    nnos_ResumeThread(s_main);
}
static void prof_thread(void *arg) {
    (void)arg;
    for (;;) {
        if (!s_running) {
            nnos_SleepThread(50 * 1000 * 1000);
            continue;
        }
        sample(s_rec[s_got]);
        if (++s_got >= s_want) s_running = false;
        nnos_SleepThread((int64_t)s_us * 1000);
    }
}
static int c_prof_start(lua_State *L) {
    if (s_running) return luaL_error(L, "still running");
    u32 want = (u32)luaL_optinteger(L, 1, 5000);
    s_us = (u32)luaL_optinteger(L, 2, 1000);
    if (want < 1 || want > 20000 || s_us < 200) return luaL_error(L, "1-20000 samples, 200 us or more apart");
    free(s_rec);
    s_got = 0, s_want = want;
    if (!(s_rec = calloc(want, sizeof *s_rec))) return luaL_error(L, "out of memory");
    MemoryInfo mi;
    u32 pi;
    if (qol_svcQueryMemory(&mi, &pi, (u64)(uintptr_t)&mi) != 0) return luaL_error(L, "no stack");
    s_lo = mi.addr, s_hi = mi.addr + mi.size;
    s_main = nnosGetCurrentThread();
    if (!s_made) {
        if (nnos_CreateThread(&s_thread, prof_thread, NULL, s_stack, sizeof s_stack, HIGHER_PRIO) != 0) return luaL_error(L, "no thread");
        s_made = true;
        nnos_StartThread(&s_thread);
    }
    s_running = true;
    return 0;
}
static int c_prof_get(lua_State *L) {
    if (s_running || !s_rec) return 0;
    luaL_Buffer b;
    luaL_buffinit(L, &b);
    char t[64];
    MemoryInfo mi;
    u32 pi;
    for (u64 a = 0; qol_svcQueryMemory(&mi, &pi, a) == 0 && mi.addr + mi.size > a; a = mi.addr + mi.size)
        if (mi.perm & 4) luaL_addlstring(&b, t, (size_t)snprintf(t, sizeof t, "M %lx %lx\n", (unsigned long)mi.addr, (unsigned long)mi.size));
    for (u32 i = 0; i < s_got; i++) {
        luaL_addchar(&b, 'S');
        for (int k = 0; k < DEPTH && s_rec[i][k]; k++)
            luaL_addlstring(&b, t, (size_t)snprintf(t, sizeof t, " %lx", (unsigned long)s_rec[i][k]));
        luaL_addchar(&b, '\n');
    }
    luaL_pushresult(&b);
    return 1;
}
/* core.cpu_boost(true): nn::oe's boost for loading: CPU 1785 MHz in place of 1020, GPU 77 MHz. An experiment: what of it is
 * worth having in play, too. core.cpu_boost(false): back */
void nnoe_Initialize(void) __asm__("_ZN2nn2oe10InitializeEv");  // does nothing the second time
void nnoe_SetCpuBoostMode(int mode) __asm__("_ZN2nn2oe15SetCpuBoostModeENS0_12CpuBoostModeE");
static int c_cpu_boost(lua_State *L) {
    nnoe_Initialize();
    nnoe_SetCpuBoostMode(lua_toboolean(L, 1));
    return 0;
}
/* core.gpu_overlap([on]) -> on, scenes sent without a wait, waits kept, descriptor pool full, microseconds waited in
 * Queue::Sync since the last call (overlap.c) */
extern u8 g_gpu_overlap;
extern u32 g_overlap_stat[4];
static int c_gpu_overlap(lua_State *L) {
    if (lua_isboolean(L, 1)) g_gpu_overlap = lua_toboolean(L, 1) ? 2 : 0;
    else if (lua_isinteger(L, 1)) g_gpu_overlap = (u8)lua_tointeger(L, 1);  // 0 off, 1 within a frame, 2 always
    lua_pushinteger(L, g_gpu_overlap);
    for (int i = 0; i < 4; i++) lua_pushinteger(L, g_overlap_stat[i]), g_overlap_stat[i] = 0;
    return 5;
}
extern bool g_fast_pcx;
static int c_fast_pcx(lua_State *L) { return g_fast_pcx = lua_toboolean(L, 1), 0; }  // core.fast_pcx(bool), pcx.c
void overlap_swap_buffers(int n, int *used, int *made);
static int c_swap_buffers(lua_State *L) {  // core.swap_buffers([n]) -> in use, made (overlap.c)
    int used = 0, made = 0;
    overlap_swap_buffers((int)luaL_optinteger(L, 1, 0), &used, &made);
    lua_pushinteger(L, used);
    lua_pushinteger(L, made);
    return 2;
}
void prof_open(lua_State *L) {  // into the table on the stack top (core)
    lua_pushcfunction(L, c_prof_start);
    lua_setfield(L, -2, "prof_start");
    lua_pushcfunction(L, c_prof_get);
    lua_setfield(L, -2, "prof_get");
    lua_pushcfunction(L, c_cpu_boost);
    lua_setfield(L, -2, "cpu_boost");
    lua_pushcfunction(L, c_gpu_overlap);
    lua_setfield(L, -2, "gpu_overlap");
    lua_pushcfunction(L, c_fast_pcx);
    lua_setfield(L, -2, "fast_pcx");
    lua_pushcfunction(L, c_swap_buffers);
    lua_setfield(L, -2, "swap_buffers");
}
