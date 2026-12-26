/* The CPU goes on while the GPU draws.
 *
 * The game draws a frame in several scenes (KAGE::Graphics::Manager::begin_scene / end_scene): the room into a texture, then the
 * screen with the HUD and what mods draw. Without a break the CPU waits until the GPU is through with a scene (nn::gfx::Queue::
 * Sync) before it begins the next one, and, after the last one of a frame, before the next frame: a frame takes the sum of
 * the two (HW 2026-12-24, 1080p: the CPU stood still for half of it). Here a scene is recorded while the GPU still draws the
 * one before; only the one before that has to be complete (settle). So a frame takes about as long as the slower of the two.
 *
 * What the wait protected, and what does it now (n = the scene being recorded, n-1 may be on the GPU, n-2 is complete):
 *  - command buffers: the game has two and takes them in turn, so n uses that of n-2;
 *  - descriptor pools (DescriptorPool: +0x50 first own slot, +0x54 last one used, 0x400 slots): begin_scene starts them
 *    over; here the slots go round, and before a slot of n-1 would be written again the CPU waits for n-1;
 *  - vertices and indices: every image has buffers of its own that end_scene sets to empty; here all go into one large buffer,
 *    round and round, with the same rule;
 *  - uniform buffers (Shader +0x248: vector, +0x5c of each: in use), free again after a frame: two scenes later;
 *  - freed graphics memory (Memory::Manager::FreeGraphicsMemory: a list that begin_scene empties): each piece is given back once
 *    the scene recorded when it was freed is complete;
 *  - a scene that reads a texture an earlier one draws into: a barrier on the GPU at the start of each scene;
 *  - what the CPU writes or reads itself: a texture read back by the CPU, an image copied from CPU memory, a video's frames, the
 *    depth buffer made anew, a shader being deleted: all wait for the GPU, as before.
 * isaaclua.ini gpu_overlap = 1 (the default): only within a frame; 2: the next frame too, which gave nothing on the console (HW
 * 2026-12-25, dock: the same frame rate in every scene) and can only make the controls later; 0: off, the game's original order.
 *
 * Three pictures for the screen: the game asks for two (Manager::Initialize), so a frame that is ready just after the screen
 * was refreshed leaves nothing to draw into until the next refresh: 1 ms too late and 60 frames per second become 30. With a
 * third one the next frame starts at once. nn::gfx has room for four; the game takes the memory for the number in SwapChainInfo
 * (its first byte), 8 MB each in a pool that otherwise holds the depth buffer. isaaclua.ini triple_buffer = 0 turns it off. */
#include "isaaclua.h"
u8 g_gpu_overlap = 1, g_triple_buffer = 1;  // isaaclua.ini
#include "nn.h"
#include <stdlib.h>
#include <string.h>
#ifndef ISAACLUA_HOST_TEST

#define QUEUE "nn3gfx6detail9QueueImplINS0_12ApiVariationINS0_7ApiTypeILi4EEENS0_10ApiVersionILi8EEEEEE"
#define CMDBUF "nn3gfx6detail17CommandBufferImplINS0_12ApiVariationINS0_7ApiTypeILi4EEENS0_10ApiVersionILi8EEEEEE"
#define SYNC "_ZNK2" QUEUE "4SyncEv"
#define PRESENT "_ZN2" QUEUE "7PresentEPNS1_13SwapChainImplIS8_EEi"
#define EXECUTE "_ZN2" QUEUE "14ExecuteCommandEPNS1_17CommandBufferImplIS8_EEPNS1_9FenceImplIS8_EE"
#define INVALIDATE "_ZN2" CMDBUF "16InvalidateMemoryEi"
#define COPY_TO_IMAGE "_ZN2" CMDBUF "17CopyBufferToImageEPNS1_11TextureImplIS8_EEPKNS1_10BufferImplIS8_EERKNS0_23BufferTextureCopyRegionE"
#define SCAN_SIZE "_ZN2nn3gfx6detail13SwapChainImplINS0_12ApiVariationINS0_7ApiTypeILi4EEENS0_10ApiVersionILi8EEEEEE23CalculateScanBufferSizeEPNS1_10DeviceImplIS8_EERKNS0_13SwapChainInfoE"
void nngfx_Sync(void *queue) __asm__(SYNC);
void nngfx_Present(void *queue, void *swapchain, int interval) __asm__(PRESENT);
void nngfx_ExecuteCommand(void *queue, void *cmd, void *fence) __asm__(EXECUTE);
void nngfx_InvalidateMemory(void *cmd, int access) __asm__(INVALIDATE);
void nngfx_CopyBufferToImage(void *cmd, void *image, const void *buffer, const void *region) __asm__(COPY_TO_IMAGE);
size_t nngfx_CalculateScanBufferSize(void *device, void *info) __asm__(SCAN_SIZE);

void *nvnBootstrapLoader(const char *name);

#define U64(p, o) (*(u64 *)((u8 *)(p) + (o)))
#define U32(p, o) (*(u32 *)((u8 *)(p) + (o)))
enum {
    kRet_BeginSync = 0x4f38c4, kRet_EndSync = 0x4f3ba4,  // after the calls of Queue::Sync in begin_scene / end_scene
    kMgr_Target = 0x20, kMgr_Queue = 0x3a38, kMgr_Cmd = 0x3a30, kMgr_Textures = 0x5b58,  // Textures: the first of the two pools
    kMgr_ScanInfo = 0x3688, kMgr_SwapChain = 0x3060, kMgr_Device = 0x48,
    kImg_CpuCopy = 0x12,
    kPool_Base = 0x50, kPool_Last = 0x54, kPool_Slots = 0x400,
    kBuf_Size = 0x58, kBuf_Used = 0x60,
    kShader_Uniforms = 0x248, kUniform_InUse = 0x5c,
    kMem_FreedLock = 0x440,
    kMaxShaders = 64,
};

#ifndef kVertexRing  // the test has a small one, too
#define kVertexRing (4 << 20)
#endif

/* the scenes sent to the GPU so far, and how many of them are known to be complete */
static u32 s_sent, s_done;
static u8 s_fence[4][64] __attribute__((aligned(16)));  // NVNsync, that of scene n: n & 3
static bool s_ready;     // all of this is in use (from the first frame of the game on)
static bool s_full;      // the scene just sent has to be complete before anything else
static bool s_uploaded;  // the scene being recorded copies an image from CPU memory
static uintptr_t s_base;
static void *s_queue;

u32 g_overlap_stat[4];  // scenes the CPU did not wait for, full waits, pool or vertex buffer full, (debug) us waited

static void (*s_sync)(void *), (*s_present)(void *, void *, int), (*s_copy)(void *, void *, const void *, const void *);
static void (*s_execute)(void *, void *, void *);
static void (*s_free)(void *, void *), (*s_free_delayed)(void *), (*s_free_depth)(void *, void *);
static void (*s_pool_begin)(void *), (*s_verify)(void *, size_t), (*s_apply)(void *, const void *, size_t, size_t, u64 *);
static u32 (*s_pool_bind)(void *, void *);
static void (*s_uniforms_reset)(void *), (*s_shader_shutdown)(void *);
static u64 (*s_video_frame)(void *, void *, void *);
static void (*s_lock)(void *, u32), (*s_unlock)(void *);
static void (*s_barrier)(void *nvn_cmd, int bits);
static void (*s_fence_sync)(void *nvn_queue, void *sync, int condition, int flags);
static int (*s_sync_wait)(void *sync, u64 ns);

/* ---- uniform buffers: after a frame its buffers are marked with the frame's parity instead of being free, and are free once the
 * frame's last scene is complete (at the latest before the frame after next ends) */
static struct { void *shaders[kMaxShaders]; int n; u32 scene; } s_held[2];
static int s_parity;
static void uniforms_mark(void *shader, u8 from, u8 to) {
    for (u8 **p = (u8 **)U64(shader, kShader_Uniforms), **e = (u8 **)U64(shader, kShader_Uniforms + 8); p != e; p++)
        if ((*p)[kUniform_InUse] == from) (*p)[kUniform_InUse] = to;
}
static void uniforms_release(int k) {
    for (int i = 0; i < s_held[k].n; i++) uniforms_mark(s_held[k].shaders[i], (u8)(2 + k), 0);
    s_held[k].n = 0;
}

/* ---- waiting */
static void done(u32 scene) {
    s_done = scene;
    for (int k = 0; k < 2; k++)
        if (s_held[k].n && (s32)(scene - s_held[k].scene) >= 0) uniforms_release(k);
}
static void wait_all(void) {
    s_sync(s_queue);
    done(s_sent);
    s_full = false;
}
/* scene n - 1 of n sent (or n itself) is complete afterwards. Its commands have been flushed: end_scene and begin_scene flush
 * the queue before each Sync */
static void wait_scene(u32 scene) {
    if ((s32)(s_done - scene) >= 0) return;
#ifdef ISAACLUA_DEBUG
    s64 t = nnosGetSystemTick();
#endif
    int r = s_sync_wait(s_fence[scene & 3], 1000000000);
    if (r <= 1) done(scene);  // already, or now
    else wait_all();
#ifdef ISAACLUA_DEBUG
    g_overlap_stat[3] += (u32)((nnosGetSystemTick() - t) * 10 / 192);
#endif
}

static void scene_sync(void) {
    if (s_full || !g_gpu_overlap) {
#ifdef ISAACLUA_DEBUG
        s64 t = nnosGetSystemTick();
#endif
        if (s_full) g_overlap_stat[1]++;
        wait_all();
#ifdef ISAACLUA_DEBUG
        g_overlap_stat[3] += (u32)((nnosGetSystemTick() - t) * 10 / 192);
#endif
    } else if (s_sent - s_done > 1) wait_scene(s_sent - 1), g_overlap_stat[0]++;
}
static void hk_sync(void *queue) {
    uintptr_t ret = (uintptr_t)__builtin_return_address(0) - s_base;
    if (s_ready && (ret == kRet_BeginSync || ret == kRet_EndSync)) return scene_sync();
    s_sync(queue);
    if (s_ready) done(s_sent), s_full = false;
}

/* ---- descriptor slots and vertices: counted on and on, the place is the rest of the division by the size. *_start[n & 3]: the
 * count when the recording of scene n began */
static struct { u32 used, start[4]; } s_slots[2];  // textures, samplers
static u8 s_vertices[0x70];  // a GraphicsBufferObjectNX
static u64 s_vertex_used, s_vertex_start[4];

/* the oldest scene that may still be read: the one on the GPU, or that being recorded */
static u32 oldest(void) { return s_done + 1; }

static void hk_execute(void *queue, void *cmd, void *fence) {
    s_execute(queue, cmd, fence);
    if (!s_ready) return;
    s_sent++;
    s_fence_sync((void *)U64(queue, 8), s_fence[s_sent & 3], 0, 1);  // all commands complete; flags as in nn::gfx
    u8 *target = (u8 *)U64((u8 *)queue - kMgr_Queue, kMgr_Target);
    if (s_uploaded || (target && target[kImg_CpuCopy])) s_full = true;
    s_uploaded = false;
    u32 next = (s_sent + 1) & 3;
    for (int k = 0; k < 2; k++) s_slots[k].start[next] = s_slots[k].used;
    s_vertex_start[next] = s_vertex_used;
}
static void hk_present(void *queue, void *swapchain, int interval) {
    s_present(queue, swapchain, interval);
    if (g_gpu_overlap < 2) s_full = true;
}
static void hk_copy(void *cmd, void *image, const void *buffer, const void *region) {
    s_uploaded = true;
    s_copy(cmd, image, buffer, region);
}

/* begin_scene, after the command buffer was begun: the two pools, one after the other */
static void hk_pool_begin(void *pool) {
    s_pool_begin(pool);
    if (s_ready && pool == (u8 *)s_queue - kMgr_Queue + kMgr_Textures)
        s_barrier((void *)U64(U64((u8 *)s_queue - kMgr_Queue, kMgr_Cmd), 0xb0), 2 | 0x10);  // ORDER_FRAGMENTS, INVALIDATE_TEXTURE
}
static u32 hk_pool_bind(void *pool, void *view) {
    if (!s_ready) return s_pool_bind(pool, view);
    int k = pool != (u8 *)s_queue - kMgr_Queue + kMgr_Textures;
    if (s_done != s_sent && s_slots[k].used + 1 - s_slots[k].start[oldest() & 3] > kPool_Slots) {
        g_overlap_stat[2]++;
        wait_scene(s_sent);
    }
    U32(pool, kPool_Last) = U32(pool, kPool_Base) + s_slots[k].used++ % kPool_Slots - 1;  // Bind takes the next one
    return s_pool_bind(pool, view);
}

/* an image's buffers for the coming batches: not needed any more */
static void hk_verify(void *buffer, size_t size) {
    if (!s_ready) s_verify(buffer, size);
}
static void hk_apply(void *buffer, const void *data, size_t count, size_t stride, u64 *address) {
    if (!s_ready) return s_apply(buffer, data, count, stride, address);
    size_t n = count * stride;
    for (;;) {
        u64 size = U64(s_vertices, kBuf_Size), at = (s_vertex_used + 63) & ~(u64)63;
        if (at % size + n > size) at += size - at % size;  // in one piece
        if (at + n - s_vertex_start[oldest() & 3] <= size) {
            U64(s_vertices, kBuf_Used) = at % size;
            s_vertex_used = at + n;
            break;
        }
        g_overlap_stat[2]++;
        if (s_done != s_sent) {
            wait_scene(s_sent);
            continue;
        }
        /* one scene fills it: a larger one. The old one's memory is freed like any other, after this scene */
        while (size < 2 * n || size < 2 * U64(s_vertices, kBuf_Size)) size *= 2;
        s_verify(s_vertices, size);
        s_vertex_used = 0;
        memset(s_vertex_start, 0, sizeof s_vertex_start);
    }
    s_apply(s_vertices, data, count, stride, address);
}

/* end_scene of the last scene of a frame, for every shader used in it */
static void hk_uniforms_reset(void *shader) {
    if (!s_ready) return s_uniforms_reset(shader);
    static u32 frame_scene;
    if (frame_scene != s_sent) {  // the first shader of this frame
        frame_scene = s_sent;
        s_parity ^= 1;
        if (s_held[s_parity].n) {  // not reached: its scene is at least two back
            wait_all();
            uniforms_release(s_parity);
        }
        s_held[s_parity].scene = s_sent;
    }
    if (s_held[s_parity].n == kMaxShaders) {
        wait_all();
        return s_uniforms_reset(shader);
    }
    uniforms_mark(shader, 1, (u8)(2 + s_parity));
    s_held[s_parity].shaders[s_held[s_parity].n++] = shader;
}
static void hk_shader_shutdown(void *shader) {
    if (s_ready) {
        wait_all();
        uniforms_release(0), uniforms_release(1);
    }
    s_shader_shutdown(shader);
}

/* ---- freed memory. Other threads load and free images, too: under the lock of the game's own list */
typedef struct { void *p; u32 scene; } Freed;
static Freed *s_freed;
static size_t s_freed_n, s_freed_cap;
static void hk_free(void *memory, void *p) {
    if (!s_ready) return s_free(memory, p);
    if (!p) return;
    u8 *lock = (u8 *)memory + kMem_FreedLock;
    s_lock(lock, 0xffffffffu);
    if (s_freed_n == s_freed_cap) {
        size_t cap = s_freed_cap ? s_freed_cap * 2 : 1024;
        Freed *a = realloc(s_freed, cap * sizeof *a);
        if (a) s_freed = a, s_freed_cap = cap;
    }
    bool kept = s_freed_n < s_freed_cap;
    if (kept) s_freed[s_freed_n++] = (Freed){p, s_sent + 1};
    s_unlock(lock);
    if (!kept) s_full = true, s_free(memory, p);
}
static void hk_free_delayed(void *memory) {
    if (!s_ready) return s_free_delayed(memory);
    static void *now[256];
    size_t n, k;
    bool any = s_done == s_sent;
    do {
        s_lock((u8 *)memory + kMem_FreedLock, 0xffffffffu);
        for (n = 0; n < s_freed_n && n < 256 && (s32)(s_done - s_freed[n].scene) >= 0; n++) now[n] = s_freed[n].p;
        s_freed_n -= n;
        memmove(s_freed, s_freed + n, s_freed_n * sizeof *s_freed);
        s_unlock((u8 *)memory + kMem_FreedLock);
        for (k = 0; k < n; k++) s_free(memory, now[k]), any = true;
    } while (n == 256);
    if (any) s_free_delayed(memory);  // the game's list: only what was put in above
}
static void hk_free_depth(void *memory, void *p) {  // begin_scene, a larger target: freed at once
    if (s_ready) wait_all();
    s_free_depth(memory, p);
}
static u64 hk_video_frame(void *decoder, void *frame, void *format) {  // written into the images the last frame showed
    if (s_ready) wait_all();
    return s_video_frame(decoder, frame, format);
}

/* Manager::Initialize, the only caller: the info stays in the Manager and is used again whenever the swap chain is made
 * (docked / handheld), with the memory of this size */
static size_t (*s_scan_size)(void *, void *);
static size_t hk_scan_size(void *device, void *info) {
    s_queue = (u8 *)info - kMgr_ScanInfo + kMgr_Queue;
    if (g_triple_buffer && *(u8 *)info == 2) *(u8 *)info = 3;
    return s_scan_size(device, info);
}

static const struct { const char *name; void *hook, *orig, *real; } kHooks[] = {
    {SYNC, (void *)hk_sync, &s_sync, (void *)nngfx_Sync},
    {EXECUTE, (void *)hk_execute, &s_execute, (void *)nngfx_ExecuteCommand},
    {PRESENT, (void *)hk_present, &s_present, (void *)nngfx_Present},
    {COPY_TO_IMAGE, (void *)hk_copy, &s_copy, (void *)nngfx_CopyBufferToImage},
    {SCAN_SIZE, (void *)hk_scan_size, &s_scan_size, (void *)nngfx_CalculateScanBufferSize},
    {"_ZN4KAGE6Memory7Manager18FreeGraphicsMemoryEPv", (void *)hk_free, &s_free, NULL},
    {"_ZN4KAGE6Memory7Manager21free_delayed_deallocsEv", (void *)hk_free_delayed, &s_free_delayed, NULL},
    {"_ZN4KAGE6Memory7Manager29FreeNonCoherentGraphicsMemoryEPv", (void *)hk_free_depth, &s_free_depth, NULL},
    {"_ZN4KAGE8Graphics14DescriptorPool5BeginEv", (void *)hk_pool_begin, &s_pool_begin, NULL},
    {"_ZN4KAGE8Graphics14DescriptorPool4BindEPv", (void *)hk_pool_bind, &s_pool_bind, NULL},
    {"_ZN4KAGE8Graphics22GraphicsBufferObjectNX10VerifySizeEm", (void *)hk_verify, &s_verify, NULL},
    {"_ZN4KAGE8Graphics22GraphicsBufferObjectNX9ApplyDataEPvmmPN2nn3gfx10GpuAddressE", (void *)hk_apply, &s_apply, NULL},
    {"_ZN4KAGE8Graphics6Shader21reset_uniform_buffersEv", (void *)hk_uniforms_reset, &s_uniforms_reset, NULL},
    {"_ZN4KAGE8Graphics6Shader8ShutdownEv", (void *)hk_shader_shutdown, &s_shader_shutdown, NULL},
    {"_ZN4KAGE6System17AudioVideoDecoder18RetrieveVideoFrameERNS1_9FrameDataEPNS_8Graphics25VertexAttributeDescriptorE",
     (void *)hk_video_frame, &s_video_frame, NULL},
};

typedef void *(*NvnGet)(void *device, const char *name);
static NvnGet nvn_get(void **device) {
    *device = (void *)U64((u8 *)s_queue - kMgr_Queue, kMgr_Device);
    return *device ? (NvnGet)nvnBootstrapLoader("nvnDeviceGetProcAddress") : NULL;
}
#ifdef ISAACLUA_DEBUG
/* core.swap_buffers([n]): 2 or 3 pictures in use from now on, to compare the two in the same scene. -> in use, made */
void overlap_swap_buffers(int n, int *used, int *made) {
    if (!s_queue) return;
    void *window = (void *)U64((u8 *)s_queue - kMgr_Queue, kMgr_SwapChain + 8), *device;
    NvnGet get = nvn_get(&device);
    if (!get || !window) return;
    void (*set)(void *, int) = (void (*)(void *, int))get(device, "nvnWindowSetNumActiveTextures");
    int (*active)(void *) = (int (*)(void *))get(device, "nvnWindowGetNumActiveTextures");
    int (*count)(void *) = (int (*)(void *))get(device, "nvnWindowGetNumTextures");
    if (!set || !active || !count) return;
    *made = count(window);
    if (n >= 2 && n <= *made) set(window, n);
    *used = active(window);
}
#endif

/* nvnCommandBufferBarrier, from the end of CommandBuffer::InvalidateMemory: adrp x8, p; ldr x0, [x0, #0xb0]; ldr x8, [x8, #o];
 * ldr x2, [x8]; br x2 (it has no way to ask for ORDER_FRAGMENTS) */
static bool find_barrier(void) {
    const u32 *c = (const u32 *)(uintptr_t)nngfx_InvalidateMemory + 11;
    if ((c[0] & 0x9f00001f) != 0x90000008 || c[1] != 0xf9405800 || (c[2] & 0xffc003ff) != 0xf9400108 || c[3] != 0xf9400102 ||
        c[4] != 0xd61f0040) return false;
    s64 page = (s64)(((u64)(c[0] >> 5 & 0x7ffff) << 2 | (c[0] >> 29 & 3)) << 43) >> 31;
    void ***slot = (void ***)(((uintptr_t)c & ~(uintptr_t)0xfff) + (uintptr_t)page + (c[2] >> 10 & 0xfff) * 8);
    s_barrier = (void (*)(void *, int))**slot;
    return s_barrier != NULL;
}

/* main.c, once Repentance.nro is there: hook(name, hook, real) puts the hook in and returns what was called before; find(name) =
 * a function of the game */
static bool s_hooked;
bool overlap_install(uintptr_t base, void *(*hook)(const char *name, void *fn, void *real), void *(*find)(const char *name)) {
    s_base = base;
    bool ok = true;
    for (size_t i = 0; i < sizeof kHooks / sizeof *kHooks; i++) {
        void *prev = hook(kHooks[i].name, kHooks[i].hook, kHooks[i].real);
        *(void **)kHooks[i].orig = prev;
        ok = ok && prev;
    }
    s_lock = (void (*)(void *, u32))find("_ZN4KAGE6System5Mutex4LockEj");
    s_unlock = (void (*)(void *))find("_ZN4KAGE6System5Mutex6UnlockEv");
    return s_hooked = ok && s_lock && s_unlock;
}
/* nvn's functions are there when the game has started the GPU: at the first frame (main.c hk_game_render). A scene may be
 * under way, with descriptors taken the old way: everything before it is complete, and its own slots are left alone */
void overlap_start(void) {
    if (!s_hooked) return;
    s_hooked = false;  // once
    if (!g_gpu_overlap || !s_queue || !find_barrier()) return;
    void *device;
    NvnGet get = nvn_get(&device);
    if (!get) return;
    bool (*init)(void *, void *) = (bool (*)(void *, void *))get(device, "nvnSyncInitialize");
    s_fence_sync = (void (*)(void *, void *, int, int))get(device, "nvnQueueFenceSync");
    s_sync_wait = (int (*)(void *, u64))get(device, "nvnSyncWait");
    if (!init || !s_fence_sync || !s_sync_wait) return;
    for (int i = 0; i < 4; i++)
        if (!init(s_fence[i], device)) return;
    U32(s_vertices, 0) = 4 | 8;  // nn::gfx::GpuAccess: vertices, indices
    s_verify(s_vertices, kVertexRing);
    if (!U64(s_vertices, kBuf_Size)) return;
    for (int k = 0; k < 2; k++) {
        u8 *pool = (u8 *)s_queue - kMgr_Queue + kMgr_Textures + k * 0x58;
        s_slots[k].used = U32(pool, kPool_Last) + 1 - U32(pool, kPool_Base);
    }
    s_full = true;  // what was freed or drawn the old way until now
    s_ready = true;
}
#endif
