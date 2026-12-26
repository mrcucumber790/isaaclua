/* Mod shaders: the drawing side of src/shaders.lua (content/shaders.xml, MC_GET_SHADER_PARAMS).
 *
 * PC's Game::Render (0x6ce770) pushes one screen-sized render target per mod shader before the room is drawn and
 * takes them off again at the very end of the frame (ModManager::ApplyShaders 0x871d30), drawing each picture
 * through its shader onto the one below. The Switch build has these ModManager functions empty; the two calls
 * below stand where PC's are, and the drawing is what the game itself does for its pixelation effect
 * (Game::Render 0x352d40, Game::CreateSurfaces 0x34c030). A shader that changes nothing has no target: its callback
 * alone runs, at its turn. The same goes for one that changes nothing with the parameters it has just now. Notes: re/mod_shaders.md. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "isaaclua.h"
#include "lauxlib.h"

enum {
    kMaxShaders = 64,
    kMaxTargets = 8,   // the game's stack of render targets warns above 16 and holds up to 6 of its own
    kMaxParams = 16,
    kStdFloats = 14,   // Position 3, Color 4, TexCoord 2, RenderData 4, Scale 1
    kStdAttrs = 5,
    kShaderSize = 0x260,
};
typedef struct { const char *name; u32 format; } VertexAttr;  // KAGE::Graphics::VertexAttributeDescriptor
typedef struct { const char *vertex, *fragment; } ShaderSource;  // KAGE::Graphics::ShaderInitData
typedef struct { void *image, *refs; } ImagePtr;                 // SmartPointer<ImageBase>
typedef struct {
    char *name, *vertex, *fragment;
    bool off;        // its mod is switched off
    bool compiled, failed, pushed;
    bool idle;       // with these parameters the picture comes out as it went in: no pass over the screen
    int nparams, nfloats;
    VertexAttr attrs[kStdAttrs + kMaxParams + 1];
    float params[kMaxParams * 4];  // what the callback gave last
    void *shader;
    ImagePtr surface;
    int w, h;
} ModShader;

static ModShader s_sh[kMaxShaders];
static int s_n, s_ndrawn, s_params_ref = LUA_NOREF;
static bool s_hooked, s_missing;
u8 isaaclua_mod_shaders = 1;  // isaaclua.ini mod_shaders = 0: only the callbacks

/* CreateProceduralImage returns its SmartPointer, a class with a destructor, through x8: a C struct above 16 bytes
 * comes back the same way (the function writes the first two words) */
typedef struct { ImagePtr p; void *unused[2]; } ImageResult;

/* ------------------------------------------------------------ the game's functions */
static struct {
    void *manager, *images;
    void **rep_manager;
    float *width, *height, *scale;
    int *render_w, *render_h;
    void (*present)(void *);
    void (*clear)(void *);
    void (*push)(void);
    void (*pop)(void);
    void (*set_target)(void *, void *image, bool);
    void (*set_shader)(void *, void *shader);
    void (*set_blend)(void *, int);
    void (*free_image)(void *, ImagePtr *);
    void (*shader_ctor)(void *);
    bool (*shader_init)(void *, VertexAttr *, ShaderSource *);
    void (*source_quad)(void *, const float *, const float *, const float *, const float *, int space);
    void (*dest_quad)(void *, const float *, const float *, const float *, const float *);
    void (*color)(ColorStorage *, u32);
    ImageResult (*create_image)(void *, u32 w, u32 h, const char *name, u32, int format, ColorStorage *);
} g;

static void load_engine(void) {
    static const struct { void **to; const char *name; } f[] = {
        {&g.manager, "_ZN4KAGE8Graphics9g_ManagerE"},
        {&g.images, "_ZN4KAGE8Graphics14g_ImageManagerE"},
        {(void **)&g.rep_manager, "_ZN15IsaacRepentance9g_ManagerE"},
        {(void **)&g.width, "_ZN15IsaacRepentance5WIDTHE"},
        {(void **)&g.height, "_ZN15IsaacRepentance6HEIGHTE"},
        {(void **)&g.scale, "_ZN15IsaacRepentance10POINTSCALEE"},
        {(void **)&g.render_w, "_ZN15IsaacRepentance12RENDER_WIDTHE"},
        {(void **)&g.render_h, "_ZN15IsaacRepentance13RENDER_HEIGHTE"},
        {(void **)&g.present, "_ZN4KAGE8Graphics7Manager7PresentEv"},
        {(void **)&g.clear, "_ZN4KAGE8Graphics7Manager5ClearEv"},
        {(void **)&g.push, "_ZN15IsaacRepentance16PushRenderTargetEv"},
        {(void **)&g.pop, "_ZN15IsaacRepentance15PopRenderTargetEv"},
        {(void **)&g.set_target, "_ZN4KAGE8Graphics11ManagerBase22SetRenderTargetTextureEPNS0_9ImageBaseEb"},
        {(void **)&g.set_shader, "_ZN4KAGE8Graphics11ManagerBase9SetShaderEPNS0_10ShaderBaseE"},
        {(void **)&g.set_blend, "_ZN4KAGE8Graphics11ManagerBase12SetBlendModeENS0_9BlendMode10eBlendModeE"},
        {(void **)&g.free_image, "_ZN15IsaacRepentance7Manager9FreeImageEP12SmartPointerIN4KAGE8Graphics9ImageBaseEE"},
        {(void **)&g.shader_ctor, "_ZN4KAGE8Graphics6ShaderC1Ev"},
        {(void **)&g.shader_init, "_ZN4KAGE8Graphics6Shader10InitializeEPNS0_25VertexAttributeDescriptorEPNS0_14ShaderInitDataE"},
        {(void **)&g.source_quad, "_ZN4KAGE8Graphics10SourceQuadC1ERKfS3_S3_S3_NS1_16eCoordinateSpaceE"},
        {(void **)&g.dest_quad, "_ZN4KAGE8Graphics15DestinationQuadC1ERKfS3_S3_S3_"},
        {(void **)&g.color, "_ZN4KAGE8Graphics5ColorC1Ej"},
        {(void **)&g.create_image, "_ZN4KAGE8Graphics12ImageManager21CreateProceduralImageEjjPKcjNS0_9ImageBase12eTexelFormatENS0_5ColorE"},
    };
    for (size_t i = 0; i < sizeof f / sizeof *f; i++) {
        *f[i].to = api_sym(f[i].name);
        if (!*f[i].to && !s_missing) {
            char msg[200];
            snprintf(msg, sizeof msg, "mod shaders are not drawn: no %s", f[i].name);
            overlay_add(msg, OVERLAY_WARN);
            s_missing = true;
        }
    }
}

/* KAGE::Graphics::ImageBase's virtual functions */
static void *vfn(void *obj, int offset) { return *(void **)(*(u8 **)obj + offset); }
static float image_size(void *im, int which) {  // 0 width, 1 height, 2 padded width, 3 padded height
    return (float)((u32 (*)(void *))vfn(im, 0x50 + 8 * which))(im);
}

/* ------------------------------------------------------------ core.* */
static char *copy(const char *s) {
    size_t n = strlen(s) + 1;
    char *r = malloc(n);
    if (r) memcpy(r, s, n);
    return r;
}
/* shader_add(name, vertex | nil, fragment | nil, {names}, {sizes}) -> its number, or nil when there are too many */
static int c_shader_add(lua_State *L) {
    const char *name = luaL_checkstring(L, 1);
    luaL_checktype(L, 4, LUA_TTABLE);
    luaL_checktype(L, 5, LUA_TTABLE);
    if (s_n >= kMaxShaders) return 0;
    ModShader *m = &s_sh[s_n];
    memset(m, 0, sizeof *m);
    m->name = copy(name);
    static const VertexAttr std[kStdAttrs] = {{"Position", 5}, {"Color", 6}, {"TexCoord", 7}, {"RenderData", 4}, {"Scale", 1}};
    memcpy(m->attrs, std, sizeof std);
    lua_Integer n = (lua_Integer)lua_rawlen(L, 4);
    if (n <= kMaxParams) {
        for (lua_Integer i = 1; i <= n; i++) {
            lua_rawgeti(L, 4, i);
            lua_rawgeti(L, 5, i);
            m->attrs[kStdAttrs + m->nparams++] = (VertexAttr){copy(luaL_checkstring(L, -2)), (u32)luaL_checkinteger(L, -1)};
            m->nfloats += (int)lua_tointeger(L, -1);
            lua_pop(L, 2);
        }
        if (lua_isstring(L, 2) && lua_isstring(L, 3)) {
            m->vertex = copy(lua_tostring(L, 2)), m->fragment = copy(lua_tostring(L, 3));
            s_ndrawn++;
        }
    }
    lua_pushinteger(L, ++s_n);
    return 1;
}
static int c_shader_enable(lua_State *L) {
    lua_Integer i = luaL_checkinteger(L, 1);
    if (i >= 1 && i <= s_n) s_sh[i - 1].off = !lua_toboolean(L, 2);
    return 0;
}
static int c_shader_native(lua_State *L) {  // whether shader_apply runs the callbacks
    lua_pushboolean(L, s_hooked);
    return 1;
}
void shader_open(lua_State *L) {  // adds the functions to the table on the stack top
    static const luaL_Reg f[] = {{"shader_add", c_shader_add}, {"shader_enable", c_shader_enable},
                                 {"shader_native", c_shader_native}, {NULL, NULL}};
    luaL_setfuncs(L, f, 0);
}
void shader_exports(lua_State *L) {  // the prelude's exports are on the stack top
    lua_getfield(L, -1, "ShaderParams");
    s_params_ref = luaL_ref(L, LUA_REGISTRYINDEX);
}
void shader_hooked(bool on) { s_hooked = on; }

/* ------------------------------------------------------------ game update: compile, make the targets */
static bool wanted(const ModShader *m) { return isaaclua_mod_shaders && m->vertex && m->fragment && !m->off && !m->failed; }
static void compile(ModShader *m) {
    void *raw = malloc(kShaderSize + 16);
    if (!raw) return;
    void *sh = (void *)(((uintptr_t)raw + 15) & ~(uintptr_t)15);
    memset(sh, 0, kShaderSize);
    g.shader_ctor(sh);
    m->shader = sh;  // kept even after a failure (Initialize shuts it down itself; a few hundred bytes, once)
    ShaderSource src = {m->vertex, m->fragment};
    m->compiled = g.shader_init(sh, m->attrs, &src);
    if (m->compiled) return;
    m->failed = true;
    char msg[200];
    snprintf(msg, sizeof msg, "%s: the shader did not compile on Switch, it is not drawn", m->name);
    overlay_add(msg, OVERLAY_ERROR);
}
/* FreeImage gives the memory back at once, while the GPU may still be drawing the frame before from it: a picture that
 * is no longer needed waits a few updates first */
static struct { ImagePtr p; int left; } s_old[kMaxTargets];
static void free_old(void) {
    for (int i = 0; i < kMaxTargets; i++)
        if (s_old[i].p.image && --s_old[i].left <= 0) {
            g.free_image(*g.rep_manager, &s_old[i].p);
            s_old[i].p = (ImagePtr){NULL, NULL};
        }
}
static bool drop_surface(ModShader *m) {  // false: no room to put it aside, try at the next update
    if (!m->surface.image) return true;
    for (int i = 0; i < kMaxTargets; i++)
        if (!s_old[i].p.image) {
            s_old[i].p = m->surface;
            s_old[i].left = 8;
            m->surface = (ImagePtr){NULL, NULL};
            return true;
        }
    return false;
}
/* between frames, never inside Game::Render: one shader per update, so that a slow compile is one short hitch */
void shader_update(void) {
    if (!s_ndrawn || !s_hooked || s_missing) return;
    if (!g.manager) load_engine();
    if (s_missing || !*g.rep_manager) return;
    int w = *g.render_w, h = *g.render_h, targets = 0;
    if (w <= 0 || h <= 0) return;
    free_old();
    for (int i = 0; i < s_n; i++) {
        ModShader *m = &s_sh[i];
        if (!wanted(m) || targets >= kMaxTargets) {
            if (m->surface.image) drop_surface(m);
            continue;
        }
        targets++;
        if (m->surface.image && m->w == w && m->h == h) continue;
        if (!m->compiled) {
            compile(m);
            return;
        }
        if (!drop_surface(m)) return;  // docked and handheld have different sizes
        ColorStorage clear;
        g.color(&clear, 0);
        m->surface = g.create_image(g.images, (u32)w, (u32)h, "Mod Shader Surface", 0, 2, &clear).p;
        if (!m->surface.image) {
            m->failed = true;
            overlay_add("no memory for a mod shader's picture, it is not drawn", OVERLAY_ERROR);
            return;
        }
        ((void (*)(void *, VertexAttr *))vfn(m->surface.image, 0x78))(m->surface.image, m->attrs);
        ((void (*)(void *, int, int))vfn(m->surface.image, 0x88))(m->surface.image, 1, 1);
        m->w = w, m->h = h;
        return;
    }
}

/* ------------------------------------------------------------ Game::Render */
/* before the room is drawn: everything goes into the shaders' targets from here on */
void shader_push(void) {
    if (!s_ndrawn || !g.manager || s_missing) return;
    for (int i = 0; i < s_n; i++) {
        ModShader *m = &s_sh[i];
        if (m->pushed || m->idle || !wanted(m) || !m->compiled || !m->surface.image || m->w != *g.render_w || m->h != *g.render_h) continue;
        g.push();
        g.set_target(g.manager, m->surface.image, true);
        m->pushed = true;
    }
}
static void fill(const ModShader *m, float *v) {
    float data[4];
    for (int k = 0; k < 4; k++) data[k] = image_size(m->surface.image, k);
    for (int c = 0; c < 4; c++, v += kStdFloats + m->nfloats) {
        memcpy(v + 9, data, sizeof data);
        v[13] = *g.scale;
        memcpy(v + kStdFloats, m->params, (size_t)m->nfloats * sizeof(float));
    }
}
static float *draw(ModShader *m) {
    static const float zero = 0.0f, one = 1.0f;
    _Alignas(16) u8 src[0x80], dst[0x80];
    ColorStorage white;
    g.present(g.manager);
    g.pop();
    m->pushed = false;
    g.clear(g.manager);
    g.set_blend(g.manager, 0);
    g.set_shader(g.manager, m->shader);
    g.source_quad(src, &zero, &zero, &one, &one, 1);
    g.dest_quad(dst, &zero, &zero, g.width, g.height);
    g.color(&white, 0xffffffffu);
    void *im = m->surface.image;
    return ((float *(*)(void *, void *, void *, ColorStorage *))vfn(im, 0x40))(im, src, dst, &white);
}
static void read_params(lua_State *L, int i) {
    ModShader *m = &s_sh[i];
    int top = lua_gettop(L);
    lua_rawgeti(L, LUA_REGISTRYINDEX, s_params_ref);
    lua_pushinteger(L, i + 1);
    if (lua_pcall(L, 1, 1 + m->nfloats, 0) == LUA_OK) {
        m->idle = lua_toboolean(L, top + 1);  // from the next frame on: this one's targets are already in use
        for (int k = 0; k < m->nfloats; k++)
            if (lua_isnumber(L, top + 2 + k)) m->params[k] = (float)lua_tonumber(L, top + 2 + k);
    }
    lua_settop(L, top);
}
/* at the end of the frame, last target first. The callback runs after its picture is drawn, as on PC (a mod draws
 * over the HUD from it); the vertices hold the last parameters meanwhile, should its drawing flush the queue */
void shader_apply(lua_State *L) {
    if (!L || s_params_ref == LUA_NOREF) return;
    for (int i = s_n - 1; i >= 0; i--) {
        ModShader *m = &s_sh[i];
        if (m->off && !m->pushed) continue;
        float *v = m->pushed ? draw(m) : NULL;
        if (v) fill(m, v);
        g_in_render = true;
        read_params(L, i);
        g_in_render = false;
        if (v) fill(m, v);
    }
}
/* the end of Game::Render: nothing may stay on the stack, whatever way the frame went */
void shader_frame_end(void) {
    for (int i = s_n - 1; i >= 0; i--)
        if (s_sh[i].pushed) {
            float *v = draw(&s_sh[i]);
            if (v) fill(&s_sh[i], v);
        }
}
