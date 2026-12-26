/* core.*: a small FFI for the Lua half of the API (src/api.lua). It reads and writes engine memory
 * and calls exported game functions by symbol, so most of the PC API is plain Lua over the offsets
 * in game.h / api.lua instead of one C binding per method.
 *
 * Calls: every argument goes in an integer or a float register, never on the stack (at most 8 of
 * each, as AAPCS64 and SysV both allow), so one cast covers every signature we use. A float travels
 * in the low 32 bits of a double register. Signature strings: "<ret><args>", e.g. "bpib" for
 * bool f(void *, int, bool).
 *   args: p pointer (lightuserdata, entity, buffer or nil), i int, u unsigned, b bool, f float,
 *         s const char *, v Vector2 by value (two float registers: an HFA on aarch64),
 *         V const Vector2 & (pointer to a copy)
 *   ret:  _ void, i int, u unsigned, b bool, f float, p pointer (nil if NULL), e entity,
 *         v Vector2 by value, S std::string returned by value (sret),
 *         R any struct returned through x8 (up to 256 bytes), pushed as a new buffer */
#include <stdlib.h>
#include <string.h>

#include "isaaclua.h"
#include "lauxlib.h"
#include "lua.h"
#include "nn.h"
/* the interpreter's own headers: raw reads by a name without the stack (upval_get) */
#include "lobject.h"
#include "lstate.h"
#include "ltable.h"

#define BUF_MT "isaaclua.Buffer"

void *_Znam(size_t);
void _ZdlPv(void *);

typedef struct { u8 b[24]; } Ret24;  /* std::string: returned through x8 / a hidden pointer */
typedef u64 (*CallI)(u64, u64, u64, u64, u64, u64, u64, u64, double, double, double, double, double, double, double, double,
                     u64, u64, u64, u64, u64, u64);
typedef double (*CallF)(u64, u64, u64, u64, u64, u64, u64, u64, double, double, double, double, double, double, double, double,
                     u64, u64, u64, u64, u64, u64);
typedef Vector2 (*CallV)(u64, u64, u64, u64, u64, u64, u64, u64, double, double, double, double, double, double, double, double,
                     u64, u64, u64, u64, u64, u64);
typedef struct { Vector2 a, b; } Ret4f;  // four floats, in s0-s3
typedef Ret4f (*CallW)(u64, u64, u64, u64, u64, u64, u64, u64, double, double, double, double, double, double, double, double,
                     u64, u64, u64, u64, u64, u64);
typedef struct { u64 l, h; } Ret16;  /* bitset128_t (TearFlags): returned in x0:x1 */
typedef Ret16 (*CallB)(u64, u64, u64, u64, u64, u64, u64, u64, double, double, double, double, double, double, double, double,
                     u64, u64, u64, u64, u64, u64);
typedef struct { u8 b[256]; } Ret256;  /* big structs (TearParams...): the callee writes through x8 */
typedef Ret256 (*CallR)(u64, u64, u64, u64, u64, u64, u64, u64, double, double, double, double, double, double, double, double,
                     u64, u64, u64, u64, u64, u64);
typedef Ret24 (*CallS)(u64, u64, u64, u64, u64, u64, u64, u64, double, double, double, double, double, double, double, double,
                     u64, u64, u64, u64, u64, u64);

static double fbits(float f) {
    union { double d; u64 u; } r = {0};
    memcpy(&r.u, &f, 4);
    return r.d;
}
static float bitsf(double d) {
    float f;
    memcpy(&f, &d, 4);
    return f;
}

static void *buf_ptr(void *ud) { return (void *)(((uintptr_t)ud + 15) & ~(uintptr_t)15); }

static const void *s_buf_mt;  // the metatable of core.buf's memory (BUF_MT)
/* any pointer-ish Lua value */
static void *to_ptr(lua_State *L, int i) {
    switch (lua_type(L, i)) {
    case LUA_TNIL: case LUA_TNONE: return NULL;
    case LUA_TLIGHTUSERDATA: return lua_touserdata(L, i);
    case LUA_TUSERDATA: {
        if (lua_getmetatable(L, i)) {
            bool buf = lua_topointer(L, -1) == s_buf_mt;
            lua_pop(L, 1);
            if (buf) return buf_ptr(lua_touserdata(L, i));
        }
        return api_entity_ptr(L, i);
    }
    case LUA_TNUMBER: {  // api.lua's own addresses; a mod's Spawn(..., 1) must not make the game read address 1
        void *p = (void *)(uintptr_t)lua_tointeger(L, i);
        if (!p || isaaclua_mem_ok(p, 8, false)) return p;
    }  // fallthrough
    default:
        luaL_argerror(L, i, lua_pushfstring(L, "object expected, got %s", luaL_typename(L, i)));
        return NULL;
    }
}

static void push_ptr(lua_State *L, void *p) {
    if (p) lua_pushlightuserdata(L, p);
    else lua_pushnil(L);
}

static Vector2 to_vec(lua_State *L, int i) {
    luaL_checktype(L, i, LUA_TTABLE);
    lua_getfield(L, i, "X");
    lua_getfield(L, i, "Y");
    Vector2 v = {(float)luaL_optnumber(L, -2, 0), (float)luaL_optnumber(L, -1, 0)};
    lua_pop(L, 2);
    return v;
}

/* core.sym(name) -> function pointer or nil. Game functions whose callbacks the loader fires from a GOT
 * hook (UseCard -> USE_CARD...) are called through that hook, as PC's Lua API reaches its callbacks too */
const char *const isaaclua_sym_hooked_name[ISAACLUA_SYM_HOOKED] = {
    "_ZN15IsaacRepentance13Entity_Player7UseCardENS_5eCardEj",
    "_ZN15IsaacRepentance13Entity_Player7UsePillENS_11ePillEffectENS_10ePillColorEj",
    "_ZN15IsaacRepentance6Entity10TakeDamageEfmRKNS0_9EntityRefEi",
    "_ZN15IsaacRepentance13Entity_Player10TakeDamageEfmRKNS_6Entity9EntityRefEi",
    "_ZN15IsaacRepentance10Entity_NPC10TakeDamageEfmRKNS_6Entity9EntityRefEi",
    "_ZN15IsaacRepentance15Entity_Familiar10TakeDamageEfmRKNS_6Entity9EntityRefEi",
    "_ZN15IsaacRepentance13Entity_Pickup10TakeDamageEfmRKNS_6Entity9EntityRefEi",
    "_ZN15IsaacRepentance11Entity_Slot10TakeDamageEfmRKNS_6Entity9EntityRefEi",
};
void *isaaclua_sym_hooked[ISAACLUA_SYM_HOOKED];
/* every game function the loader GOT-hooks (hook_got in main.c): Lua calls go through the hook too, so a mod
 * calling Room:SpawnClearAward() gets PRE_SPAWN_CLEAN_AWARD as on PC, where the callback is in the function */
#define ISAACLUA_GOT_HOOKS 256
static const char *s_got_name[ISAACLUA_GOT_HOOKS];
static void *s_got_hook[ISAACLUA_GOT_HOOKS];
static int s_got_n;
void isaaclua_sym_got_hooked(const char *name, void *hook) {
    for (int i = 0; i < s_got_n; i++)
        if (strcmp(s_got_name[i], name) == 0) { s_got_hook[i] = hook; return; }
    if (s_got_n < ISAACLUA_GOT_HOOKS) { s_got_name[s_got_n] = name; s_got_hook[s_got_n++] = hook; }
}
static int c_sym(lua_State *L) {
    const char *name = luaL_checkstring(L, 1);
    for (int i = 0; i < s_got_n; i++)
        if (strcmp(name, s_got_name[i]) == 0) {
            push_ptr(L, s_got_hook[i]);
            return 1;
        }
    for (int i = 0; i < ISAACLUA_SYM_HOOKED; i++)
        if (isaaclua_sym_hooked[i] && strcmp(name, isaaclua_sym_hooked_name[i]) == 0) {
            push_ptr(L, isaaclua_sym_hooked[i]);
            return 1;
        }
    push_ptr(L, api_sym(name));
    return 1;
}

static void push_std_string(lua_State *L, const StdString *s) {
    const u8 *b = (const u8 *)s;
    if (b[0] & 1) lua_pushlstring(L, (const char *)s->w[2], (size_t)s->w[1]);
    else lua_pushlstring(L, (const char *)b + 1, b[0] >> 1);
}

/* A method without its object (sig "?p...", nil): the handle of an entity gone from the room. The engine reads through
 * the null at once (HW 2026-12-22: IsActiveEnemy of a removed entity, a familiar's callback during a room change), PC
 * reads the old memory; here the call is left out and gives an empty value. */
static int call_no_object(lua_State *L, char ret) {
    switch (ret) {
    case '_': return 0;
    case 'f': lua_pushnumber(L, 0); return 1;
    case 'v': api_push_vector(L, (Vector2){0, 0}); return 1;
    case 'S': lua_pushliteral(L, ""); return 1;
    case 'b': lua_pushboolean(L, 0); return 1;
    case 'i': case 'u': lua_pushinteger(L, 0); return 1;
    case 'B': lua_pushinteger(L, 0), lua_pushinteger(L, 0); return 2;
    default: lua_pushnil(L); return 1;
    }
}

/* an argument that does not fit the signature: `what` (the API name) and the line of the mod that made the call */
static int bad_arg(lua_State *L, const char *what, int n, int idx, const char *expected) {
    if (!what) return luaL_argerror(L, idx, lua_pushfstring(L, "%s expected, got %s", expected, luaL_typename(L, idx)));
    luaL_where(L, 1);
    lua_pushfstring(L, "%s: bad argument #%d (%s expected, got %s)", what, n, expected, luaL_typename(L, idx));
    lua_concat(L, 2);
    return lua_error(L);
}
static lua_Integer arg_int(lua_State *L, const char *what, int n, int idx) {
    int ok;
    lua_Integer v = lua_tointegerx(L, idx, &ok);
    if (!ok) bad_arg(L, what, n, idx, lua_isnumber(L, idx) ? "whole number" : "number");
    return v;
}
static float arg_num(lua_State *L, const char *what, int n, int idx) {
    int ok;
    lua_Number v = lua_tonumberx(L, idx, &ok);
    if (!ok) bad_arg(L, what, n, idx, "number");
    return (float)v;
}
static Vector2 arg_vec(lua_State *L, const char *what, int n, int idx) {
    if (!lua_istable(L, idx)) bad_arg(L, what, n, idx, "Vector");
    return to_vec(L, idx);
}
/* Calls fn with the Lua arguments from index `first` on, converted by sig, and pushes the result. what: the API name
 * for errors, or NULL (core.call). */
static int call_sig(lua_State *L, void *fn, const char *sig, int first, const char *what) {
    u64 x[14] = {0};  // x0-x7, then 6 on the stack (AAPCS64: 8-byte slots), e.g. Game::BombExplosionEffects
    double d[8] = {0};
    Vector2 vtmp[4];
    int nx = 0, nd = 0, nv = 0, arg = first;
    for (const char *c = sig + 1; *c; c++, arg++) {
        if (nx >= 14 || nd >= 7 || nv >= 4) return luaL_error(L, "core.call: too many arguments (%s)", sig);
        switch (*c) {
        case 'p': {
            int t = lua_type(L, arg);
            if (t != LUA_TNIL && t != LUA_TNONE && t != LUA_TLIGHTUSERDATA && t != LUA_TUSERDATA && t != LUA_TNUMBER)
                return bad_arg(L, what, arg - first + 1, arg, "object");
            x[nx++] = (u64)(uintptr_t)to_ptr(L, arg);
            break;
        }
        case 'i': x[nx++] = (u64)(s64)arg_int(L, what, arg - first + 1, arg); break;
        case 'u': x[nx++] = (u64)(u32)arg_int(L, what, arg - first + 1, arg); break;
        case 'b': x[nx++] = lua_toboolean(L, arg) ? 1 : 0; break;
        case 'f': d[nd++] = fbits(arg_num(L, what, arg - first + 1, arg)); break;
        case 's':
            if (!lua_isstring(L, arg)) return bad_arg(L, what, arg - first + 1, arg, "string");
            x[nx++] = (u64)(uintptr_t)lua_tostring(L, arg);
            break;
        case 'v': {
            Vector2 v = arg_vec(L, what, arg - first + 1, arg);
            d[nd++] = fbits(v.x);
            d[nd++] = fbits(v.y);
            break;
        }
        case 'V':
            vtmp[nv] = arg_vec(L, what, arg - first + 1, arg);
            x[nx++] = (u64)(uintptr_t)&vtmp[nv++];
            break;
        default: return luaL_error(L, "core.call: bad signature %s", sig);
        }
    }
    if (sig[0] && sig[1] == 'p' && !x[0]) return call_no_object(L, sig[0]);
#define ARGS x[0], x[1], x[2], x[3], x[4], x[5], x[6], x[7], d[0], d[1], d[2], d[3], d[4], d[5], d[6], d[7], x[8], x[9], x[10], x[11], x[12], x[13]
    switch (sig[0]) {
    case 'f': lua_pushnumber(L, bitsf(((CallF)fn)(ARGS))); return 1;
    case 'v': {
        Vector2 v = ((CallV)fn)(ARGS);
        api_push_vector(L, v);
        return 1;
    }
    case 'W': {  // two vectors (Weapon::PosVel)
        Ret4f r = ((CallW)fn)(ARGS);
        api_push_vector(L, r.a);
        api_push_vector(L, r.b);
        return 2;
    }
    case 'R': {
        Ret256 r = ((CallR)fn)(ARGS);
        void *b = lua_newuserdata(L, sizeof r + 16);
        memset(b, 0, sizeof r + 16);
        memcpy(buf_ptr(b), &r, sizeof r);
        luaL_setmetatable(L, BUF_MT);
        return 1;
    }
    case 'B': {  /* two integers: the low and high 64 bits */
        Ret16 r = ((CallB)fn)(ARGS);
        lua_pushinteger(L, (lua_Integer)r.l);
        lua_pushinteger(L, (lua_Integer)r.h);
        return 2;
    }
    case 'S': {
        Ret24 r = ((CallS)fn)(ARGS);
        push_std_string(L, (const StdString *)&r);
        if (r.b[0] & 1) _ZdlPv((void *)((const StdString *)&r)->w[2]);
        return 1;
    }
    default: break;
    }
    u64 r = ((CallI)fn)(ARGS);
#undef ARGS
    switch (sig[0]) {
    case '_': return 0;
    case 'i': lua_pushinteger(L, (s32)r); return 1;
    case 'u': lua_pushinteger(L, (u32)r); return 1;
    case 'b': lua_pushboolean(L, (r & 0xff) != 0); return 1;
    case 'p': push_ptr(L, (void *)(uintptr_t)r); return 1;
    case 'e': api_push_entity(L, (u8 *)(uintptr_t)r); return 1;
    default: return luaL_error(L, "core.call: bad return type %s", sig);
    }
}

/* core.call(fn, sig, ...) */
static int c_call(lua_State *L) {
    void *fn = lua_touserdata(L, 1);
    const char *sig = luaL_checkstring(L, 2);
    if (!fn) return luaL_error(L, "core.call: no function (%s)", sig);
    return call_sig(L, fn, sig, 3, NULL);
}

/* core.native(mangled, sig, what, default) -> a function that calls the exported game function `mangled`, or reports
 * `what` once and returns `default` when this build has none. A method (sig "?p...") called with no object returns
 * `default`: mods load at boot, before the Game exists, and on PC the same calls see an empty game. One value always
 * (nil for a void function). In C since 1.0.33: the Lua wrapper around core.call and pcall was 9% of all Lua time
 * with Epiphany, StageAPI and Samael (HW 1.0.24). Upvalues: the four arguments, the function once it is found. */
static int native_fn(lua_State *L) {
    void *fn = lua_touserdata(L, lua_upvalueindex(5));
    if (!fn) {
        lua_pushcfunction(L, c_sym);
        lua_pushvalue(L, lua_upvalueindex(1));
        lua_call(L, 1, 1);
        fn = lua_touserdata(L, -1);
        lua_replace(L, lua_upvalueindex(5));
        if (!fn) {
            api_report_missing(L, lua_tostring(L, lua_upvalueindex(3)));
            lua_pushvalue(L, lua_upvalueindex(4));
            return 1;
        }
    }
    const char *sig = lua_tostring(L, lua_upvalueindex(2));
    if (sig[0] && sig[1] == 'p' && lua_isnoneornil(L, 1)) {
        lua_pushvalue(L, lua_upvalueindex(4));
        return 1;
    }
    int n = call_sig(L, fn, sig, 1, lua_tostring(L, lua_upvalueindex(3)));
    if (n == 0) lua_pushnil(L);
    else if (n > 1) lua_pop(L, n - 1);
    return 1;
}
static int c_native(lua_State *L) {
    luaL_checkstring(L, 1), luaL_checkstring(L, 2), luaL_checkstring(L, 3);
    lua_settop(L, 4);
    lua_pushnil(L);
    lua_pushcclosure(L, native_fn, 5);
    return 1;
}

/* The same for a method of an object {_p = pointer} with one argument more. core.native_method(native, slow): the closure
 * core.native made, called with self._p; a self that has none goes to the Lua function. Its first five upvalues are native's. */
static int slow_call(lua_State *L, int up, int nresults), push_tvalue(lua_State *L, const TValue *v);
static int native_method_fn(lua_State *L) {
    lua_settop(L, 2);
    const TValue *o = L->ci->func + 1, *up = clCvalue(L->ci->func)->upvalue;
    if (ttistable(o)) {
        const TValue *p = luaH_getshortstr(hvalue(o), tsvalue(&up[6]));
        if (ttislightuserdata(p)) {
            setobj2s(L, L->ci->func + 1, p);
            return native_fn(L);
        }
    }
    return slow_call(L, 6, 1);
}
static int c_native_method(lua_State *L) {
    luaL_checktype(L, 1, LUA_TFUNCTION), luaL_checktype(L, 2, LUA_TFUNCTION);
    lua_settop(L, 2);
    if (lua_tocfunction(L, 1) != native_fn) return 1;  // (the slow one)
    for (int i = 1; i <= 5; i++) lua_getupvalue(L, 1, i);
    lua_pushvalue(L, 2);
    lua_pushliteral(L, "_p");
    lua_pushcclosure(L, native_method_fn, 7);
    return 1;
}
static int slow_done(lua_State *L, int status, lua_KContext ctx) { (void)status, (void)ctx; return lua_gettop(L); }
static int slow_call(lua_State *L, int up, int nresults) {  // the function in this upvalue with the same arguments; it may yield
    lua_pushvalue(L, lua_upvalueindex(up));
    lua_insert(L, 1);
    lua_callk(L, lua_gettop(L) - 1, nresults, 0, slow_done);
    return lua_gettop(L);
}
/* core.callback_gate(callbacks, slow) -> Isaac.RunCallback: nil at once when nobody listens to this id (Minimap API asks
 * for every room several times a frame), else the Lua function */
static int callback_gate_fn(lua_State *L) {
    const TValue *t = &clCvalue(L->ci->func)->upvalue[0], *id = L->ci->func + 1;
    if (id >= L->top || ttisnil(luaH_get(hvalue(t), id))) return lua_pushnil(L), 1;
    return slow_call(L, 2, LUA_MULTRET);
}
static int c_callback_gate(lua_State *L) {
    luaL_checktype(L, 1, LUA_TTABLE), luaL_checktype(L, 2, LUA_TFUNCTION);
    lua_settop(L, 2);
    lua_pushcclosure(L, callback_gate_fn, 2);
    return 1;
}
/* core.by_ptr(objects, slow) -> function(entity): objects[its engine pointer], else what the Lua function gives */
static int by_ptr_fn(lua_State *L) {
    if (lua_type(L, 1) != LUA_TNUMBER) {
        TValue k;
        setpvalue(&k, to_ptr(L, 1));
        const TValue *o = pvalue(&k) ? luaH_get(hvalue(&clCvalue(L->ci->func)->upvalue[0]), &k) : luaO_nilobject;
        if (!ttisnil(o)) return push_tvalue(L, o);
    }
    return slow_call(L, 2, 1);
}
static int c_by_ptr(lua_State *L) {
    luaL_checktype(L, 1, LUA_TTABLE), luaL_checktype(L, 2, LUA_TFUNCTION);
    lua_settop(L, 2);
    lua_pushcclosure(L, by_ptr_fn, 2);
    return 1;
}

/* core.native_or(mangled, sig, fallback, nargs) -> a function that calls the exported game function with its first nargs
 * arguments (further ones are dropped, missing ones nil), or `fallback` when this build has none. An entity can be given for a
 * 'p'. Upvalues: the four arguments, the function (nil: not looked up yet, false: none). */
static int native_or_fn(lua_State *L) {
    int n = (int)lua_tointeger(L, lua_upvalueindex(4));
    if (n >= 0) lua_settop(L, n);
    if (lua_isnil(L, lua_upvalueindex(5))) {
        lua_pushcfunction(L, c_sym);
        lua_pushvalue(L, lua_upvalueindex(1));
        lua_call(L, 1, 1);
        if (!lua_touserdata(L, -1)) lua_pop(L, 1), lua_pushboolean(L, 0);
        lua_replace(L, lua_upvalueindex(5));
    }
    void *fn = lua_touserdata(L, lua_upvalueindex(5));
    if (fn) return call_sig(L, fn, lua_tostring(L, lua_upvalueindex(2)), 1, NULL);
    lua_pushvalue(L, lua_upvalueindex(3));
    lua_insert(L, 1);
    lua_call(L, lua_gettop(L) - 1, LUA_MULTRET);
    return lua_gettop(L);
}
static int c_native_or(lua_State *L) {
    luaL_checkstring(L, 1), luaL_checkstring(L, 2), luaL_checktype(L, 3, LUA_TFUNCTION);
    lua_settop(L, 4);
    if (lua_isnil(L, 4)) lua_pushinteger(L, -1), lua_replace(L, 4);
    lua_pushnil(L);
    lua_pushcclosure(L, native_or_fn, 5);
    return 1;
}
/* core.has_flags(offset, slow) -> Entity:HasEntityFlags(flags): any of them set (PC 0x4122f0); flags that are no integer: slow */
static int l_has_flags(lua_State *L) {
    const TValue *f = L->ci->func + 2;
    if (f < L->top && ttisinteger(f)) {
        const u8 *e = (const u8 *)to_ptr(L, 1);
        u64 have = e ? *(const u64 *)(e + lua_tointeger(L, lua_upvalueindex(1))) : 0;
        lua_pushboolean(L, (have & (u64)ivalue(f)) != 0);
        return 1;
    }
    lua_settop(L, 2);
    lua_pushvalue(L, lua_upvalueindex(2));
    lua_insert(L, 1);
    lua_call(L, 2, 1);
    return 1;
}
static int c_has_flags(lua_State *L) {
    luaL_checkinteger(L, 1), luaL_checktype(L, 2, LUA_TFUNCTION);
    lua_settop(L, 2);
    lua_pushcclosure(L, l_has_flags, 2);
    return 1;
}

#ifdef ISAACLUA_HOST_TEST
/* core.call of a method without its object: the function must not run */
static void t_must_not_run(void) { abort(); }
bool native_test_no_object(lua_State *L) {
    lua_pushcfunction(L, c_call);
    lua_pushlightuserdata(L, (void *)t_must_not_run);
    lua_pushliteral(L, "bpb");
    lua_pushnil(L);
    lua_pushboolean(L, 1);
    bool ok = lua_pcall(L, 4, 1, 0) == LUA_OK && lua_isboolean(L, -1) && !lua_toboolean(L, -1);
    lua_pop(L, 1);
    return ok;
}
#endif

/* core.peek(ptr, off, type) -> value (nil if ptr is NULL) */
static int c_has_query_radius(lua_State *L) { lua_pushboolean(L, G.query_radius != NULL); return 1; }

/* core.mem_ok(ptr[, size]) -> true when the bytes are mapped (stale RoomDescriptor pointers at mod load) */
static int c_mem_ok(lua_State *L) {
    u8 *p = (u8 *)to_ptr(L, 1);
    lua_pushboolean(L, p && isaaclua_mem_ok(p, (size_t)luaL_optinteger(L, 2, 8), false));
    return 1;
}

/* the type names of core.peek, read by their letters: a chain of strcmp was a third of its time */
enum { T_BAD, T_I32, T_U32, T_F32, T_U8, T_I8, T_B, T_U16, T_I16, T_I64, T_P, T_E, T_STR, T_CSTR, T_VEC };
static int peek_type(const char *t) {
    char c = t[0], d = c ? t[1] : 0;
    switch (c) {
    case 'i': return d == '3' ? T_I32 : d == '8' ? T_I8 : d == '1' ? T_I16 : d == '6' ? T_I64 : T_BAD;
    case 'u': return d == '3' ? T_U32 : d == '8' ? T_U8 : d == '1' ? T_U16 : T_BAD;
    case 'f': return d == '3' ? T_F32 : T_BAD;
    case 'b': return d ? T_BAD : T_B;
    case 'p': return d ? T_BAD : T_P;
    case 'e': return d ? T_BAD : T_E;
    case 's': return d == 't' ? T_STR : T_BAD;
    case 'c': return d == 's' ? T_CSTR : T_BAD;
    case 'v': return d == 'e' ? T_VEC : T_BAD;
    default: return T_BAD;
    }
}
static int c_peek(lua_State *L) {
    u8 *p = (u8 *)to_ptr(L, 1);
    if (!p) return 0;
    p += luaL_optinteger(L, 2, 0);
    const char *t = luaL_checkstring(L, 3);
    if (!isaaclua_mem_ok(p, 8, false)) return luaL_error(L, "core.peek: bad pointer %p (%s)", (void *)p, t);
    switch (peek_type(t)) {
    case T_I32: lua_pushinteger(L, *(s32 *)p); break;
    case T_U32: lua_pushinteger(L, *(u32 *)p); break;
    case T_F32: lua_pushnumber(L, *(float *)p); break;
    case T_U8: lua_pushinteger(L, *p); break;
    case T_I8: lua_pushinteger(L, *(int8_t *)p); break;
    case T_B: lua_pushboolean(L, *p != 0); break;
    case T_U16: lua_pushinteger(L, *(uint16_t *)p); break;
    case T_I16: lua_pushinteger(L, *(int16_t *)p); break;
    case T_I64: lua_pushinteger(L, *(s64 *)p); break;
    case T_P: push_ptr(L, *(void **)p); break;
    case T_E: api_push_entity(L, *(u8 **)p); break;
    case T_STR: {
        size_t n = *p & 1 ? ((size_t *)p)[1] : *p >> 1; /* libc++: a long string says so in its first bit */
        const char *c = *p & 1 ? ((char **)p)[2] : (const char *)p + 1;
        if (!isaaclua_mem_ok(p, 24, false) || (n && (n > 0x100000 || !isaaclua_mem_ok(c, n, false))))
            return luaL_error(L, "core.peek: no string at %p", (void *)p);
        push_std_string(L, (const StdString *)p);
        break;
    }
    case T_CSTR: lua_pushstring(L, *(const char **)p); break;
    case T_VEC: api_push_vector(L, *(Vector2 *)p); break;
    default: return luaL_error(L, "core.peek: bad type %s", t);
    }
    return 1;
}

/* core.poke(ptr, off, type, value) */
static int c_poke(lua_State *L) {
    u8 *p = (u8 *)to_ptr(L, 1);
    if (!p) return 0;
    p += luaL_optinteger(L, 2, 0);
    const char *t = luaL_checkstring(L, 3);
    if (t[0] == 'i' && t[1] == '3' && isaaclua_mem_ok(p, 8, true)) return *(u32 *)p = (u32)luaL_checkinteger(L, 4), 0;  // most
    if (!isaaclua_mem_ok(p, 8, true)) return luaL_error(L, "core.poke: bad pointer %p (%s)", (void *)p, t);
    if (!strcmp(t, "i32") || !strcmp(t, "u32")) *(u32 *)p = (u32)luaL_checkinteger(L, 4);
    else if (!strcmp(t, "f32")) *(float *)p = (float)luaL_checknumber(L, 4);
    else if (!strcmp(t, "u8") || !strcmp(t, "i8")) *p = (u8)luaL_checkinteger(L, 4);
    else if (!strcmp(t, "b")) *p = lua_toboolean(L, 4) ? 1 : 0;
    else if (!strcmp(t, "u16") || !strcmp(t, "i16")) *(uint16_t *)p = (uint16_t)luaL_checkinteger(L, 4);
    else if (!strcmp(t, "vec")) *(Vector2 *)p = to_vec(L, 4);
    else if (!strcmp(t, "i64")) *(u64 *)p = (u64)luaL_checkinteger(L, 4);
    else if (!strcmp(t, "p")) *(void **)p = to_ptr(L, 4);
    else return luaL_error(L, "core.poke: bad type %s", t);
    return 0;
}

/* core.offset(ptr, n) -> ptr + n (nil stays nil) */
static int c_offset(lua_State *L) {
    u8 *p = (u8 *)to_ptr(L, 1);
    push_ptr(L, p ? p + luaL_checkinteger(L, 2) : NULL);
    return 1;
}

/* core.buf(size) -> zeroed 16-aligned scratch memory owned by Lua; core.ptr(x) -> its address */
static int c_buf(lua_State *L) {
    size_t n = (size_t)luaL_checkinteger(L, 1);
    void *b = lua_newuserdata(L, n + 16);
    memset(b, 0, n + 16);
    luaL_setmetatable(L, BUF_MT);
    return 1;
}
static int c_ptr(lua_State *L) {
    if (lua_type(L, 1) == LUA_TNUMBER && lua_tointeger(L, 1)) return luaL_argerror(L, 1, "object expected, got number");  // (a mod's argument)
    push_ptr(L, to_ptr(L, 1));
    return 1;
}

static int c_entity(lua_State *L) {  // core.entity(ptr) -> Entity or nil
    api_push_entity(L, (u8 *)to_ptr(L, 1));
    return 1;
}
static int c_game(lua_State *L) {
    push_ptr(L, game_ptr());
    return 1;
}
static int c_room(lua_State *L) {
    push_ptr(L, room_ptr());
    return 1;
}
/* core.grid_at(i) -> the room's GridEntity* at index i, nil when empty or outside the grid (Room::GetGridEntity) */
static int c_grid_at(lua_State *L) {
    u8 *r = room_ptr();
    lua_Integer i = luaL_checkinteger(L, 1);
    if (!r || i < 0 || i >= (lua_Integer)(*(s32 *)(r + 0x14)) * (*(s32 *)(r + 0x18))) return 0;
    push_ptr(L, *(u8 **)(r + 0x30 + 8 * i));
    return 1;
}
/* core.grid_desc(p) -> GridEntityDesc as a table (GridEntity +8: Type, Variant, State, SpawnCount, SpawnSeed,
 * VarData, Initialized, VariableSeed): StageAPI reads grid.Desc for every grid cell every update */
static int c_grid_desc(lua_State *L) {
    const u8 *p = (const u8 *)to_ptr(L, 1);
    if (!p) return 0;
    lua_createtable(L, 0, 8);
    static const char *const kI[] = {"Type", "Variant", "State", "SpawnCount"};
    for (int i = 0; i < 4; i++) {
        lua_pushinteger(L, *(const s32 *)(p + 8 + 4 * i));
        lua_setfield(L, -2, kI[i]);
    }
    lua_pushinteger(L, *(const u32 *)(p + 0x18));
    lua_setfield(L, -2, "SpawnSeed");
    lua_pushinteger(L, *(const s32 *)(p + 0x1c));
    lua_setfield(L, -2, "VarData");
    lua_pushboolean(L, p[0x20] != 0);
    lua_setfield(L, -2, "Initialized");
    lua_pushinteger(L, *(const u32 *)(p + 0x24));
    lua_setfield(L, -2, "VariableSeed");
    return 1;
}
static int c_manager(lua_State *L) {
    push_ptr(L, manager_ptr());
    return 1;
}
/* the running C function's upvalue i, a table: its value under the name k (no metamethods) */
static const TValue *upval_get(lua_State *L, int i, const TValue *k) {
    return luaH_getshortstr(hvalue(&clCvalue(L->ci->func)->upvalue[i - 1]), tsvalue(k));
}
static int push_tvalue(lua_State *L, const TValue *v) {
    setobj2s(L, L->top, v);
    L->top++;
    return 1;
}
/* The item config in C: mods walk all items every frame (Epiphany:GetItemDict: 38% of the Lua time in the heavy run,
 * HW 2026-12-22). core.config_get(getter, offset, cache, wrap, mask) -> function(self, id): the engine's ItemConfig
 * getter and the proxy of its result (made by wrap on the first time, kept in cache by pointer) */
typedef void *(*ConfigGet)(void *config, int id);
static int l_config_get(lua_State *L) {
    const TValue *up = clCvalue(L->ci->func)->upvalue, *arg = L->ci->func + 2;
    int id = (int)((arg < L->top && ttisinteger(arg) ? ivalue(arg) : luaL_checkinteger(L, 2)) & ivalue(&up[4]));
    u8 *m = manager_ptr();
    if (!m) return 0;
    void *p = ((ConfigGet)pvalue(&up[0]))(m + ivalue(&up[1]), id);
    if (!p) {
        lua_pushnil(L);
        return 1;
    }
    /* by id first: an array read, checked against the pointer (the lists could be made anew) */
    const TValue *w = luaH_getint(hvalue(&up[5]), id);
    if (ttistable(w)) {
        const TValue *q = luaH_getshortstr(hvalue(w), tsvalue(&up[6]));
        if (ttislightuserdata(q) && pvalue(q) == p) return push_tvalue(L, w);
    }
    if (lua_rawgetp(L, lua_upvalueindex(3), p) == LUA_TNIL) {
        lua_pushvalue(L, lua_upvalueindex(4));
        lua_pushlightuserdata(L, p);
        lua_call(L, 1, 1);
    }
    if (id >= 0 && lua_istable(L, -1)) {
        lua_pushvalue(L, -1);
        lua_rawseti(L, lua_upvalueindex(6), id);
    }
    return 1;
}
static int c_config_get(lua_State *L) {
    luaL_checktype(L, 1, LUA_TLIGHTUSERDATA);
    lua_pushinteger(L, luaL_checkinteger(L, 2)), lua_replace(L, 2);
    lua_pushinteger(L, luaL_checkinteger(L, 5)), lua_replace(L, 5);
    lua_settop(L, 5);
    lua_newtable(L);
    lua_pushliteral(L, "_p");
    lua_pushcclosure(L, l_config_get, 7);
    return 1;
}
/* core.config_index(methods, fields, slow) -> __index of a proxy {_p = pointer}: a field that is a number is read here
 * (offset << 4 | type), the others and unknown names by slow(t, k) */
enum { CF_I32, CF_U32, CF_I16, CF_U8, CF_B, CF_I64 };
static int push_field(lua_State *L, const u8 *p, lua_Integer f) {
    p += f >> 4;
    switch (f & 15) {
    case CF_I32: lua_pushinteger(L, *(const s32 *)p); return 1;
    case CF_U32: lua_pushinteger(L, *(const u32 *)p); return 1;
    case CF_I16: lua_pushinteger(L, *(const int16_t *)p); return 1;
    case CF_U8: lua_pushinteger(L, *p); return 1;
    case CF_B: lua_pushboolean(L, *p != 0); return 1;
    default: lua_pushinteger(L, *(const s64 *)p); return 1;
    }
}
static int l_config_index(lua_State *L) {
    const TValue *o = L->ci->func + 1, *k = o + 1;
    if (k < L->top && ttistable(o) && ttisshrstring(k)) {
        const TValue *v = upval_get(L, 1, k);
        if (!ttisnil(v)) return push_tvalue(L, v);
        v = upval_get(L, 2, k);
        if (ttisinteger(v)) {
            lua_Integer f = ivalue(v);
            v = luaH_getshortstr(hvalue(o), tsvalue(&clCvalue(L->ci->func)->upvalue[3]));
            if (ttisnil(v)) return 0;
            const u8 *p = ttislightuserdata(v) ? pvalue(v) : NULL;  // a buffer (the empty RoomDescriptor): slow
            if (p && isaaclua_mem_ok(p + (f >> 4), 8, false)) return push_field(L, p, f);  // else slow decides
        }
        lua_settop(L, 2);
        lua_pushvalue(L, lua_upvalueindex(3));
        lua_insert(L, 1);
        lua_call(L, 2, 1);
        return 1;
    }
    lua_pushvalue(L, 2);
    if (lua_rawget(L, lua_upvalueindex(1)) != LUA_TNIL) return 1;
    lua_pushvalue(L, 2);
    if (lua_rawget(L, lua_upvalueindex(2)) == LUA_TNUMBER) {
        lua_Integer f = lua_tointeger(L, -1);
        lua_pushvalue(L, lua_upvalueindex(4));
        lua_rawget(L, 1);
        const u8 *p = lua_touserdata(L, -1);
        if (!p) return 0;
        if (isaaclua_mem_ok(p + (f >> 4), 8, false)) return push_field(L, p, f);  // else slow decides
    }
    lua_settop(L, 2);
    lua_pushvalue(L, lua_upvalueindex(3));
    lua_insert(L, 1);
    lua_call(L, 2, 1);
    return 1;
}
static int c_config_index(lua_State *L) {
    luaL_checktype(L, 1, LUA_TTABLE);
    luaL_checktype(L, 2, LUA_TTABLE);
    lua_settop(L, 3);
    lua_pushliteral(L, "_p");
    lua_pushcclosure(L, l_config_index, 4);
    return 1;
}

/* core.field_get(offset << 4 | type) -> function(self): that field of a proxy {_p = pointer} */
static int l_field_get(lua_State *L) {
    luaL_checktype(L, 1, LUA_TTABLE);
    lua_pushvalue(L, lua_upvalueindex(2));
    lua_rawget(L, 1);
    const u8 *p = lua_touserdata(L, -1);
    lua_Integer f = lua_tointeger(L, lua_upvalueindex(1));
    if (!p) return 0;
    if (!isaaclua_mem_ok(p + (f >> 4), 8, false)) return luaL_error(L, "field_get: bad pointer %p", (const void *)p);
    return push_field(L, p, f);
}
static int c_field_get(lua_State *L) {
    luaL_checkinteger(L, 1);
    lua_settop(L, 1);
    lua_pushliteral(L, "_p");
    lua_pushcclosure(L, l_field_get, 2);
    return 1;
}
/* core.grid_get(cache, metatable) -> Room:GetGridEntity(i): the proxy {_p, _i} of the grid entity, one per engine object
 * (mods walk the whole grid every update) */
static int l_grid_get(lua_State *L) {
    u8 *r = room_ptr();
    lua_Integer i = luaL_checkinteger(L, 2);
    void *g = r && i >= 0 && i < (lua_Integer)(*(s32 *)(r + 0x14)) * (*(s32 *)(r + 0x18)) ? *(void **)(r + 0x30 + 8 * i) : NULL;
    if (!g) {
        lua_pushnil(L);
        return 1;
    }
    if (lua_rawgetp(L, lua_upvalueindex(1), g) == LUA_TTABLE) {
        lua_pushvalue(L, lua_upvalueindex(4));
        lua_rawget(L, -2);
        bool same = lua_isinteger(L, -1) && lua_tointeger(L, -1) == i;
        lua_pop(L, 1);
        if (same) return 1;
    }
    lua_createtable(L, 0, 2);
    lua_pushvalue(L, lua_upvalueindex(3));
    lua_pushlightuserdata(L, g);
    lua_rawset(L, -3);
    lua_pushvalue(L, lua_upvalueindex(4));
    lua_pushinteger(L, i);
    lua_rawset(L, -3);
    lua_pushvalue(L, lua_upvalueindex(2));
    lua_setmetatable(L, -2);
    lua_pushvalue(L, -1);
    lua_rawsetp(L, lua_upvalueindex(1), g);
    return 1;
}
static int c_grid_get(lua_State *L) {
    luaL_checktype(L, 1, LUA_TTABLE);
    luaL_checktype(L, 2, LUA_TTABLE);
    lua_settop(L, 2);
    lua_pushliteral(L, "_p");
    lua_pushliteral(L, "_i");
    lua_pushcclosure(L, l_grid_get, 4);
    return 1;
}

/* core.class_index(class, next) -> __index of the Level and Room objects: the class's own methods, then `next` (the
 * object's old __index: function, table or nil) */
static int l_class_index(lua_State *L) {
    const TValue *k = L->ci->func + 2;
    if (k < L->top && ttisshrstring(k)) {
        const TValue *v = upval_get(L, 1, k);
        if (!ttisnil(v)) return push_tvalue(L, v);
    }
    lua_settop(L, 2);
    lua_pushvalue(L, 2);
    if (lua_rawget(L, lua_upvalueindex(1)) != LUA_TNIL) return 1;
    lua_settop(L, 2);
    if (lua_isfunction(L, lua_upvalueindex(2))) {
        lua_pushvalue(L, lua_upvalueindex(2));
        lua_insert(L, 1);
        lua_call(L, 2, 1);
        return 1;
    }
    if (lua_isnil(L, lua_upvalueindex(2))) return 0;
    lua_gettable(L, lua_upvalueindex(2));
    return 1;
}
static int c_class_index(lua_State *L) {
    luaL_checktype(L, 1, LUA_TTABLE);
    lua_settop(L, 2);
    lua_pushcclosure(L, l_class_index, 2);
    return 1;
}
/* core.box_index(methods) -> __index of the small API classes (c_box): a method, else a field of the object's own table */
static int l_box_index(lua_State *L) {
    lua_settop(L, 2);
    const TValue *k = L->ci->func + 2;
    if (ttisshrstring(k)) {
        const TValue *v = upval_get(L, 1, k);
        if (!ttisnil(v)) return push_tvalue(L, v);
    }
    lua_pushvalue(L, 2);
    if (lua_rawget(L, lua_upvalueindex(1)) != LUA_TNIL) return 1;
    if (lua_getuservalue(L, 1) != LUA_TTABLE) return 0;
    lua_pushvalue(L, 2);
    lua_gettable(L, -2);
    return 1;
}
static int c_box_index(lua_State *L) {
    luaL_checktype(L, 1, LUA_TTABLE);
    lua_settop(L, 1);
    lua_pushcclosure(L, l_box_index, 1);
    return 1;
}
/* lvm.c luaV_finishget: a method (or a plain number field) of the config, Level, Room and small API objects, answered without
 * the call of their __index above. The same first steps; false = not one of them, or it needs the whole function. */
bool isaaclua_fast_index_obj(lua_State *L, const TValue *o, const TValue *key, const TValue *tm, StkId val) {
    lua_CFunction f = clCvalue(tm)->f;
    if ((f != l_config_index && f != l_class_index && f != l_box_index) || !ttisshrstring(key) || L->hookmask) return false;
    const TValue *up = clCvalue(tm)->upvalue, *v = luaH_getshortstr(hvalue(&up[0]), tsvalue(key));
    if (!ttisnil(v)) {
        setobj2s(L, val, v);
        return true;
    }
    if (f != l_config_index || !ttistable(o)) return false;
    v = luaH_getshortstr(hvalue(&up[1]), tsvalue(key));
    if (!ttisinteger(v)) return false;
    lua_Integer n = ivalue(v);
    v = luaH_getshortstr(hvalue(o), tsvalue(&up[3]));
    if (!ttislightuserdata(v)) return false;
    const u8 *p = (const u8 *)pvalue(v) + (n >> 4);
    if (!pvalue(v) || !isaaclua_mem_ok(p, 8, false)) return false;
    switch (n & 15) {
    case CF_I32: setivalue(val, *(const s32 *)p); break;
    case CF_U32: setivalue(val, *(const u32 *)p); break;
    case CF_I16: setivalue(val, *(const int16_t *)p); break;
    case CF_U8: setivalue(val, *p); break;
    case CF_B: setbvalue(val, *p != 0); break;
    default: setivalue(val, *(const s64 *)p); break;
    }
    return true;
}
/* core.wrapper(metatable, empty, size) -> function(p): the proxy {_p = p}, nil for no pointer, {_p = empty} when `size` bytes at
 * p are not mapped (RoomDescriptor) */
static int l_wrap(lua_State *L) {
    lua_settop(L, 1);
    void *p = to_ptr(L, 1);
    if (!p) return lua_pushnil(L), 1;
    lua_createtable(L, 0, 1);
    lua_pushvalue(L, lua_upvalueindex(4));
    if (isaaclua_mem_ok(p, (size_t)lua_tointeger(L, lua_upvalueindex(3)), false)) lua_pushvalue(L, 1);
    else lua_pushvalue(L, lua_upvalueindex(2));
    lua_rawset(L, -3);
    lua_pushvalue(L, lua_upvalueindex(1));
    lua_setmetatable(L, -2);
    return 1;
}
static int c_wrapper(lua_State *L) {
    luaL_checktype(L, 1, LUA_TTABLE);
    luaL_checkinteger(L, 3);
    lua_settop(L, 3);
    lua_pushliteral(L, "_p");
    lua_pushcclosure(L, l_wrap, 4);
    return 1;
}
/* core.rng(shift table, Lua Next, Lua RandomInt, Lua RandomFloat) -> the three in C. An RNG is {seed, shift}, or {addr} for one of
 * the engine's: 16 bytes {seed, shift1, shift2, shift3} (api.lua engine_rng). Anything else goes to the Lua function. */
static bool rng_step(lua_State *L, u32 *out) {
    const TValue *up = clCvalue(L->ci->func)->upvalue, *o = L->ci->func + 1;
    if (o >= L->top || !ttistable(o)) return false;
    Table *t = hvalue(o);
    const TValue *a = luaH_getshortstr(t, tsvalue(&up[2]));
    if (ttislightuserdata(a)) {
        u32 *r = pvalue(a);
        if (!isaaclua_mem_ok(r, 16, true) || !r[1]) return false;  // no shifts: an RNG the game has not set up
        u32 x = r[0];
        x ^= x >> (r[1] & 31), x ^= x << (r[2] & 31), x ^= x >> (r[3] & 31);
        *out = r[0] = x;
        return true;
    }
    const TValue *seed = luaH_getshortstr(t, tsvalue(&up[3])), *shift = luaH_getshortstr(t, tsvalue(&up[4]));
    if (!ttisinteger(seed) || !ttisinteger(shift) || ivalue(seed) < 0 || ivalue(seed) > 0xffffffffll) return false;
    Table *shifts = hvalue(&up[0]);
    lua_Integer n = (lua_Integer)luaH_getn(shifts), i = ivalue(shift) % n;
    const TValue *s = luaH_getint(shifts, (i < 0 ? i + n : i) + 1);
    if (!ttistable(s)) return false;
    u32 x = (u32)ivalue(seed);
    x ^= x >> ivalue(luaH_getint(hvalue(s), 1)), x ^= x << ivalue(luaH_getint(hvalue(s), 2)), x ^= x >> ivalue(luaH_getint(hvalue(s), 3));
    TValue *w = (TValue *)seed;
    setivalue(w, x);
    *out = x;
    return true;
}
static int rng_slow(lua_State *L) {
    int n = lua_gettop(L);
    lua_pushvalue(L, lua_upvalueindex(2));
    lua_insert(L, 1);
    lua_call(L, n, 1);
    return 1;
}
static int l_rng_next(lua_State *L) {
    u32 x;
    if (!rng_step(L, &x)) return rng_slow(L);
    lua_pushinteger(L, x);
    return 1;
}
static int l_rng_int(lua_State *L) {
    const TValue *m = L->ci->func + 2;
    u32 x;
    if (m >= L->top || !ttisinteger(m)) return rng_slow(L);
    lua_Integer max = ivalue(m);
    if (max <= 0) return lua_pushinteger(L, 0), 1;
    if (!rng_step(L, &x)) return rng_slow(L);
    lua_pushinteger(L, (lua_Integer)x % max);
    return 1;
}
static int l_rng_float(lua_State *L) {
    u32 x;
    if (!rng_step(L, &x)) return rng_slow(L);
    lua_pushnumber(L, x * 2.3283061589829401E-10);
    return 1;
}
static int c_rng(lua_State *L) {
    static const lua_CFunction fn[3] = {l_rng_next, l_rng_int, l_rng_float};
    luaL_checktype(L, 1, LUA_TTABLE);
    lua_settop(L, 4);
    for (int i = 0; i < 3; i++) {
        lua_pushvalue(L, 1);
        lua_pushvalue(L, 2 + i);
        lua_pushliteral(L, "addr");
        lua_pushliteral(L, "seed");
        lua_pushliteral(L, "shift");
        lua_pushcclosure(L, fn[i], 5);
    }
    return 3;
}
/* core.restart(): what holding R does in Game::Update: Manager::RestartGame(a copy of the game's Seeds,
 * false, false). Seeds is passed by value, so by pointer to a temporary that we construct and destroy. */
typedef void (*SeedsCopyFn)(void *, const void *);
typedef void (*SeedsDtorFn)(void *);
typedef void (*RestartFn)(void *, void *, bool, bool);
static int c_restart(lua_State *L) {
    SeedsCopyFn copy = (SeedsCopyFn)api_sym("_ZN15IsaacRepentance5SeedsC1ERKS0_");
    SeedsDtorFn dtor = (SeedsDtorFn)api_sym("_ZN15IsaacRepentance5SeedsD1Ev");
    RestartFn restart = (RestartFn)api_sym("_ZN15IsaacRepentance7Manager11RestartGameENS_5SeedsEbb");
    u8 *g = game_ptr(), *m = manager_ptr();
    if (!copy || !dtor || !restart || !g || !m) return lua_pushboolean(L, 0), 1;
    static u8 tmp[0x400] __attribute__((aligned(16)));  // Seeds is about 0x70 bytes
    copy(tmp, g + 0x25d40);
    restart(m, tmp, false, false);
    dtor(tmp);
    lua_pushboolean(L, 1);
    return 1;
}
/* core.level_init(): Level::Init on the game's level (Game+0), through main.c's hook */
static int c_level_init(lua_State *L) {
    u8 *g = game_ptr();
    if (g) isaaclua_level_init(g);
    lua_pushboolean(L, g != NULL);
    return 1;
}
/* core.spawn(type, variant, subtype, pos, vel, spawner, seed) -> entity: Game::SpawnEx(type, variant,
 * &pos, &vel, spawner, subtype, seed, 0). Its ninth argument goes on the stack, which core.call does not do. */
typedef u8 *(*SpawnExFn)(void *, u32, u32, const Vector2 *, const Vector2 *, void *, u32, u32, u32);
static int c_spawn(lua_State *L) {
    static SpawnExFn spawn;
    if (!spawn) spawn = (SpawnExFn)api_sym("_ZN15IsaacRepentance4Game7SpawnExENS_11eEntityTypeEjRKN4KAGE4Math7Vector2ES6_PNS_6EntityEjjj");
    u8 *g = game_ptr();
    if (!spawn || !g) return 0;
    Vector2 pos = to_vec(L, 4), vel = lua_istable(L, 5) ? to_vec(L, 5) : (Vector2){0, 0};
    u8 *e = spawn(g, (u32)luaL_checkinteger(L, 1), (u32)luaL_optinteger(L, 2, 0), &pos, &vel,
                  lua_isnoneornil(L, 6) ? NULL : api_entity_ptr(L, 6), (u32)luaL_optinteger(L, 3, 0),
                  (u32)luaL_optinteger(L, 7, 1), 0);
    api_push_entity(L, e);
    return 1;
}
extern bool g_perf;
static int c_tick(lua_State *L) {  // core.tick() -> raw system ticks (perf counters)
    lua_pushinteger(L, nnosGetSystemTick());
    return 1;
}
static int c_perf(lua_State *L) {  // core.perf() -> isaaclua.ini "perf = 1"; core.perf(on) switches it (debug console)
    if (lua_gettop(L) >= 1) g_perf = lua_toboolean(L, 1);
    lua_pushboolean(L, g_perf);
    return 1;
}
const char *perf_line(void);
static int c_perf_line(lua_State *L) {  // core.perf_line() -> the timings line the overlay shows
    lua_pushstring(L, perf_line());
    return 1;
}
extern int g_autotest;
void autotest_log(const char *line, bool flush);
int overlay_errors(void);
static int c_autotest(lua_State *L) {  // core.autotest() -> isaaclua.ini "autotest" minutes (0: off)
    lua_pushinteger(L, g_autotest);
    return 1;
}
static int c_autolog(lua_State *L) {  // core.autolog(line, flush)
    autotest_log(luaL_checkstring(L, 1), lua_toboolean(L, 2));
    return 0;
}
static int c_errors(lua_State *L) {  // core.errors() -> errors shown since launch
    lua_pushinteger(L, overlay_errors());
    return 1;
}
#ifdef ISAACLUA_DEBUG
extern bool g_autotest_shots;
static int c_autotest_shots(lua_State *L) {  // core.autotest_shots() -> isaaclua.ini "autotest_shots" (default on)
    lua_pushboolean(L, g_autotest_shots);
    return 1;
}
int kb_button_bit(const char *s);
void remote_press(u32 mask, int frames);
static int c_remote_press(lua_State *L) {  // core.remote_press("A" / "A+B", frames): pad buttons held down
    char buf[64];
    snprintf(buf, sizeof buf, "%s", luaL_checkstring(L, 1));
    u32 mask = 0;
    for (char *t = buf, *e; *t; t = e) {
        e = t + strcspn(t, "+ ");
        if (*e) *e++ = 0;
        if (!*t) continue;
        int b = kb_button_bit(t);
        if (b < 0) return luaL_error(L, "unknown button %s", t);
        mask |= 1u << b;
    }
    remote_press(mask, (int)luaL_optinteger(L, 2, 6));
    return 0;
}
static int c_screenshot(lua_State *L) {  // core.screenshot() -> 0 or the nn::Result: what is on screen to the album
    static bool inited;
    if (!inited) inited = true, nnalbum_Initialize();
    lua_pushinteger(L, nnalbum_SaveCurrentScreenshot(0));  // no "saved" notice on screen
    return 1;
}
#endif
#ifdef ISAACLUA_DEBUG
int autotest_batch(const char **names, int *count);
void autotest_next(const char *result);
static int c_autotest_batch(lua_State *L) {  // core.autotest_batch() -> batch (1..), batches, its mods (0: no batches)
    const char *names;
    int n, b = autotest_batch(&names, &n);
    lua_pushinteger(L, b);
    lua_pushinteger(L, n);
    lua_pushstring(L, names);
    return 3;
}
static int c_autotest_next(lua_State *L) {  // core.autotest_next(result): this batch is done, the next one
    autotest_next(luaL_checkstring(L, 1));
    return 0;
}
#endif
static int c_memfree(lua_State *L) {  // core.memfree() -> the largest block malloc gives now, in MB
    int lo = 0, hi = 4096;
    while (lo < hi) {
        int mid = (lo + hi + 1) / 2;
        /* volatile: -fhosted takes a malloc whose block nobody uses for one that always works (1.0.67-1.0.121 said 4096) */
        void *volatile p = malloc((size_t)mid << 20);
        if (p) free(p), lo = mid;
        else hi = mid - 1;
    }
    lua_pushinteger(L, lo);
    return 1;
}
static u64 svc_info(u32 id) {  // svcGetInfo(id, current process, 0); 0 on error
#ifndef __aarch64__
    (void)id;
    return 0;  // host tests
#else
    register u64 x0 __asm__("x0") = 0, x1 __asm__("x1") = id, x2 __asm__("x2") = 0xffff8001, x3 __asm__("x3") = 0;
    __asm__ volatile("svc 0x29" : "+r"(x0), "+r"(x1) , "+r"(x2), "+r"(x3) :: "memory", "cc", "x4", "x5", "x6", "x7", "x8", "x9",
                     "x10", "x11", "x12", "x13", "x14", "x15", "x16", "x17");  // the kernel clears them all (HW 2026-12-26)
    return x0 ? 0 : x1;
#endif
}
/* core.meminfo() -> MB the system gives this process in total, MB of it in use (svcGetInfo 6 and 7); the game
 * (nninitStartup) takes all of it at launch: malloc heap = all - 32 MB, nn::init allocator = 32 MB. */
static int c_meminfo(lua_State *L) {
    lua_pushinteger(L, (lua_Integer)(svc_info(6) >> 20));
    lua_pushinteger(L, (lua_Integer)(svc_info(7) >> 20));
    return 2;
}
/* core.memtotal() -> MB malloc gives in all now (16 MB blocks, then 4 and 1 MB ones, freed at once): the heap is
 * fragmented, so the largest block (memfree) says little about how much is left. The smaller holes stay for the game's
 * other threads, which may ask for memory meanwhile. */
static int c_memtotal(lua_State *L) {
    void **head = NULL;
    size_t kb = 0;
    for (size_t sz = 16 << 20; sz >= (1 << 20); sz >>= 2)
        for (void **p; kb < (4u << 20) && (p = malloc(sz)); kb += sz >> 10) *p = head, head = p;
    while (head) {
        void **n = *head;
        free(head);
        head = n;
    }
    lua_pushinteger(L, (lua_Integer)(kb >> 10));
    return 1;
}
static int c_missing(lua_State *L) {  // core.missing(what): one "not on Switch yet" line per name
    api_report_missing(L, luaL_checkstring(L, 1));
    return 0;
}
/* type() for mods: grid and mod entities are Lua tables here, userdata on PC (Da Rules tells its own wrappers by
 * type() == "table"). In C: Fiend Folio's CustomHealthAPI calls type() so often that the Lua version was 12%
 * of all Lua time (HW 0.99.42). Upvalue 1: the set of metatables that answer "userdata". */
static int c_type_impl(lua_State *L) {
    luaL_checkany(L, 1);
    int t = lua_type(L, 1);
    if (t == LUA_TTABLE && lua_getmetatable(L, 1)) {
        if (lua_rawget(L, lua_upvalueindex(1)) != LUA_TNIL) {
            lua_pushliteral(L, "userdata");
            return 1;
        }
        lua_pop(L, 1);
    }
    lua_pushstring(L, lua_typename(L, t));
    return 1;
}
static int c_make_type(lua_State *L) {  // core.make_type(set of metatables) -> type function
    luaL_checktype(L, 1, LUA_TTABLE);
    lua_pushvalue(L, 1);
    lua_pushcclosure(L, c_type_impl, 1);
    return 1;
}
static int c_ms(lua_State *L) {  // core.ms() -> milliseconds since boot
    s64 f = nnosGetSystemTickFrequency();
    lua_pushinteger(L, f ? nnosGetSystemTick() / (f / 1000) : 0);
    return 1;
}

static int c_resolve(lua_State *L) {  // core.resolve(path) -> real path of a mod file, or nil
    char buf[1024];
    const char *r = modfs_resolve(luaL_checkstring(L, 1), buf, sizeof buf);
    if (r) lua_pushstring(L, r);
    else lua_pushnil(L);
    return 1;
}

/* core.language() -> Options.Language: isaaclua.ini, else the game's (Manager::GetLanguageCode) */
static int c_language(lua_State *L) {
    if (g_mod_language[0]) {
        lua_pushstring(L, g_mod_language);
        return 1;
    }
    const char *(*code)(void *) = (const char *(*)(void *))api_sym("_ZN15IsaacRepentance7Manager15GetLanguageCodeEv");
    const char *c = code && manager_ptr() ? code(manager_ptr()) : NULL;
    lua_pushstring(L, c && c[0] && strcmp(c, "XX") != 0 ? c : "en");
    return 1;
}

/* core.ui_scale(k): draw the running mod's sprites and text k times smaller around the screen centre */
/* core.ui_scale("pc"): the running mod sees PC's 480x270 screen (isaaclua.ini pc_screen = 1, sprite.c g_ui_pc) */
static int c_ui_scale(lua_State *L) {
    if (lua_type(L, 1) == LUA_TSTRING) {
        g_ui_pc = true, g_ui_scale = 1.0f;
        return 0;
    }
    g_ui_pc = false;
    g_ui_scale = (float)luaL_optnumber(L, 1, 1.0);
    return 0;
}
/* run_list(m, ...): the loop of Run (c_run below) over the callbacks that match,
 * m = {function, mod, flags, scale, ...}. Each is called as fn(mod, ...) in a pcall; an error goes to on_error(mod, text)
 * and the others still run. Gives the first result that is not nil; after that only the loader's own (flag 1) run.
 * scale: the mod draws on PC's 480x270 ("pc") or k times smaller, put back afterwards, as callbacks nest.
 * In C since 1.0.34: with Epiphany, StageAPI and Samael a frame runs hundreds to thousands of callbacks, most of them
 * only a check and a return, and the Lua loop around them was 15% of all Lua time (HW 1.0.24). */
enum { kRunInternal = 1, kRunFourWay = 2 };
static bool s_four_way;
u32 g_callback_id;  // the mod callback running now, numbered as they start (0: none), for api.c input_once
static int run_list(lua_State *L) {
    int argc = lua_gettop(L) - 1, n = (int)lua_rawlen(L, 1);
    luaL_checkstack(L, argc + 10, "callback arguments");
    int res = argc + 2;
    static u32 s_started;
    bool have = false;
    lua_pushnil(L);                          // res: the result
    lua_pushvalue(L, lua_upvalueindex(1));  // res + 1: the message handler
    for (int i = 1; i + 3 <= n; i += 4) {
        lua_rawgeti(L, 1, i + 2);
        int flags = (int)lua_tointeger(L, -1);
        lua_pop(L, 1);
        if (have && !(flags & kRunInternal)) continue;
        bool pc = g_ui_pc, four = s_four_way;
        float k = g_ui_scale;
        u32 outer = g_callback_id;
        int t = lua_rawgeti(L, 1, i + 3);
        g_ui_pc = t == LUA_TSTRING;
        g_ui_scale = t == LUA_TNUMBER ? (float)lua_tonumber(L, -1) : 1.0f;
        lua_pop(L, 1);
        s_four_way = (flags & kRunFourWay) != 0;
        if (!++s_started) s_started = 1;
        g_callback_id = s_started;
        s64 t0 = g_perf ? nnosGetSystemTick() : 0;
        lua_rawgeti(L, 1, i);
        if (lua_rawgeti(L, 1, i + 1) == LUA_TBOOLEAN) lua_pop(L, 1), lua_pushnil(L);  // false: no mod
        for (int a = 2; a <= argc + 1; a++) lua_pushvalue(L, a);
        bool ok = lua_pcall(L, argc + 1, 1, res + 1) == LUA_OK;
        g_ui_pc = pc, g_ui_scale = k, s_four_way = four, g_callback_id = outer;
        if (t0 && g_perf) {
            lua_pushvalue(L, lua_upvalueindex(3));
            if (lua_rawgeti(L, 1, i + 1) == LUA_TBOOLEAN) lua_pop(L, 1), lua_pushnil(L);
            lua_pushinteger(L, nnosGetSystemTick() - t0);
            lua_call(L, 2, 0);
        }
        if (!ok) {
            lua_pushvalue(L, lua_upvalueindex(2));
            if (lua_rawgeti(L, 1, i + 1) == LUA_TBOOLEAN) lua_pop(L, 1), lua_pushnil(L);
            lua_pushvalue(L, -3);
            lua_call(L, 2, 0);
        } else if (!have && !(flags & kRunInternal) && !lua_isnil(L, -1)) {
            lua_copy(L, -1, res);
            have = true;
        }
        lua_settop(L, res + 1);
    }
    lua_pushvalue(L, res);
    return 1;
}
/* core.make_run(traceback, on_error, on_ticks, callbacks, by_key, matching, NIL_KEY) -> Run(id, key, ...): the callbacks of
 * `id` that match `key`. by_key[list][phase + 1][key] is their list once prelude.lua's matching(id, list, key) has worked it out;
 * POST_RENDER (2) runs in phases and always asks. */
static int c_run(lua_State *L) {
    const TValue *up = clCvalue(L->ci->func)->upvalue, *id = L->ci->func + 1;
    if (lua_gettop(L) < 2) lua_settop(L, 2);
    id = L->ci->func + 1;
    const TValue *list = ttisinteger(id) ? luaH_getint(hvalue(&up[3]), ivalue(id)) : luaH_get(hvalue(&up[3]), id);
    if (!ttistable(list)) return 0;
    const TValue *m = luaO_nilobject;
    if (!(ttisinteger(id) && ivalue(id) == 2)) {
        const TValue *c = luaH_get(hvalue(&up[4]), list);
        if (ttistable(c)) c = luaH_getint(hvalue(c), 1);
        const TValue *key = L->ci->func + 2;
        if (ttisnil(key)) key = &up[6];
        if (ttistable(c)) m = ttisinteger(key) ? luaH_getint(hvalue(c), ivalue(key)) : luaH_get(hvalue(c), key);
    }
    if (ttistable(m)) {
        setobj2s(L, L->ci->func + 2, m);
    } else {
        lua_pushvalue(L, lua_upvalueindex(6));
        lua_pushvalue(L, 1);
        lua_pushvalue(L, 2);
        lua_call(L, 2, 1);
        lua_replace(L, 2);
    }
    lua_remove(L, 1);
    return run_list(L);
}
static int c_make_run(lua_State *L) {
    luaL_checktype(L, 4, LUA_TTABLE);
    luaL_checktype(L, 5, LUA_TTABLE);
    lua_settop(L, 7);
    lua_pushcclosure(L, c_run, 7);
    return 1;
}
/* core.four_way(): the running callback's mod reads the movement keys as four directions */
static int c_four_way(lua_State *L) { lua_pushboolean(L, s_four_way); return 1; }
/* core.pc_screen() -> isaaclua.ini pc_screen = 1; core.ui_pc() -> the running mod sees 480x270 now */
static int c_pc_screen(lua_State *L) { lua_pushboolean(L, g_pc_screen); return 1; }
static int c_ui_pc(lua_State *L) { lua_pushboolean(L, g_ui_pc); return 1; }
/* core.ui_unscale(x, y): a real screen position or offset in the running mod's screen space */
static int c_ui_unscale(lua_State *L) {
    lua_pushnumber(L, ui_unscale_x((float)luaL_checknumber(L, 1)));
    lua_pushnumber(L, ui_unscale_y((float)luaL_checknumber(L, 2)));
    return 2;
}
/* core.menu_scale() -> isaaclua.ini "menu_scale", else what fits a PC 480x270 menu on this screen */
static int c_menu_scale(lua_State *L) {
    float w = G.width ? *G.width : 480.0f, h = G.height ? *G.height : 270.0f, k = 0.95f * (w / 480 < h / 270 ? w / 480 : h / 270);
    lua_pushnumber(L, g_menu_scale > 0 ? g_menu_scale : k < 1 ? k : 1);
    return 1;
}

/* ------------------------------------------------------------ mod save data
 * The game mounts its own save data as "sdmc" (KAGE::Filesys::SaveDataManager, once a user is picked;
 * before that, touching "sdmc:/" aborts the game). Mod:SaveData goes to sdmc:/isaaclua/<mod name>.dat
 * and is committed straight away, so it survives the game being closed. */
#define SAVE_MOUNT "sdmc"
/* A file name in the save data can't be long: nn::fs aborts the game on a longer one (2002-6003, path too long;
 * mods with long names crashed at boot reading their data). Names up to kSaveName characters stay as they are,
 * longer ones are cut and get a hash of the whole name so two such mods don't share a file. */
enum { kSaveName = 56 };
static bool save_path(char *out, size_t n, const char *name) {
    int k = snprintf(out, n, SAVE_MOUNT ":/isaaclua/"), start = k;
    if (n < (size_t)start + kSaveName + 5) return false;
    uint32_t hash = 2166136261u;
    for (const char *c = name; *c; c++) {
        hash = (hash ^ (unsigned char)*c) * 16777619u;
        bool ok = (*c >= 'a' && *c <= 'z') || (*c >= 'A' && *c <= 'Z') || (*c >= '0' && *c <= '9') || *c == '-' ||
                  *c == '_' || *c == ' ' || *c == '.';
        if (k - start < kSaveName + 1) out[k++] = ok ? *c : '_';
    }
    if (k - start > kSaveName) k = start + kSaveName - 9 + snprintf(out + start + kSaveName - 9, 10, "_%08x", (unsigned)hash);
    memcpy(out + k, ".dat", 5);
    return true;
}
static int c_save_ready(lua_State *L) {
    lua_pushboolean(L, nnfs_IsMounted(SAVE_MOUNT));
    return 1;
}
/* Mod:SaveData is not written at once: writing and committing the save data takes about 0.1 s on the console,
 * and mods that save every few seconds (or every room) made the game stutter. The data waits here and is written
 * together, one commit, kSaveDelayMs after the first change (isaaclua_save_flush, every frame); reads see it at once.
 * Since 1.0.102-s7 a thread of its own does that, below the main thread's priority, so the game goes on meanwhile.
 * The game writes its own saves into the same place, and a commit while a file is open for writing is an error: its
 * calls (save_hooks) wait until the thread is done, and the thread is not started between the game's first write and its
 * commit. */
enum { kPendMax = 64, kSaveDelayMs = 5000 };
typedef struct { char path[160]; char *data; size_t len; bool del; } SaveItem;
static SaveItem s_pend[kPendMax], s_job[kPendMax];  // waiting; what the thread writes
static int s_npend, s_njob;
static s64 s_pend_since;
enum { SAVE_IDLE, SAVE_RUNNING, SAVE_DONE };
static int s_job_state;      // RUNNING -> DONE by the thread, the rest by the main thread
static bool s_job_ok;
static bool s_game_saving;   // the game wrote to its save data and did not commit yet
#define LOAD(v) __atomic_load_n(&(v), __ATOMIC_SEQ_CST)
#define STORE(v, x) __atomic_store_n(&(v), x, __ATOMIC_SEQ_CST)
void isaaclua_save_wait(void) {  // until the thread leaves the save data alone; any thread
    while (LOAD(s_job_state) == SAVE_RUNNING) nnosSleepThread(500000);
}
static s64 now_ms(void) {
    s64 f = nnosGetSystemTickFrequency();
    return f ? nnosGetSystemTick() / (f / 1000) : 0;
}
static SaveItem *item_find(SaveItem *list, int n, const char *p) {
    for (int i = 0; i < n; i++)
        if (strcmp(list[i].path, p) == 0) return &list[i];
    return NULL;
}
/* What the mods' files hold, as hashes: a mod saving the same data again (many do at every room or floor) writes nothing.
 * Known from the last read or write in this launch; main thread only. */
enum { kKnownMax = 256 };
static struct { u64 path, data; size_t len; } s_known[kKnownMax];
static int s_nknown;
static u64 fnv(const char *s, size_t n) {
    u64 h = 14695981039346656037ull;
    for (size_t i = 0; i < n; i++) h = (h ^ (u8)s[i]) * 1099511628211ull;
    return h;
}
static void known_set(const char *p, const char *data, size_t len) {  // data NULL: not known
    u64 path = fnv(p, strlen(p));
    int i = 0;
    while (i < s_nknown && s_known[i].path != path) i++;
    if (!data) {
        if (i < s_nknown) s_known[i] = s_known[--s_nknown];
        return;
    }
    if (i == kKnownMax) return;
    if (i == s_nknown) s_nknown++;
    s_known[i].path = path, s_known[i].data = fnv(data, len), s_known[i].len = len;
}
static bool known_same(const char *p, const char *data, size_t len) {
    u64 path = fnv(p, strlen(p));
    for (int i = 0; i < s_nknown; i++)
        if (s_known[i].path == path) return s_known[i].len == len && s_known[i].data == fnv(data, len);
    return false;
}
void isaaclua_save_forget(void) { s_nknown = 0; }  // somebody else changes the files (remote.c)
static bool save_put(const char *p, const char *data, size_t len) {
    if (nnfs_CreateDirectory(SAVE_MOUNT ":/isaaclua") == 0) nnfs_CommitSaveData(SAVE_MOUNT);  // fails when it exists
    nnfs_DeleteFile(p);
    if (!data) return true;
    bool ok = false;
    nnfs_FileHandle h;
    if (nnfs_CreateFile(p, (int64_t)len) == 0 && nnfs_OpenFile(&h, p, NNFS_OPEN_WRITE) == 0) {
        nnfs_WriteOption opt = {1};
        ok = len == 0 || nnfs_WriteFile(h, 0, data, len, &opt) == 0;
        nnfs_CloseFile(h);
    }
    return ok;
}
static void save_job(void *arg) {
    (void)arg;
    bool ok = true;
    for (int i = 0; i < s_njob; i++) ok = save_put(s_job[i].path, s_job[i].del ? NULL : s_job[i].data, s_job[i].len) && ok;
    s_job_ok = nnfs_CommitSaveData(SAVE_MOUNT) == 0 && ok;
    STORE(s_job_state, SAVE_DONE);
}
static u8 s_save_thread[0x200] __attribute__((aligned(16))), s_save_stack[0x8000] __attribute__((aligned(0x1000)));
static bool s_save_thread_made;
static void save_reap(void) {  // the thread is done: main thread only
    if (LOAD(s_job_state) != SAVE_DONE) return;
    if (s_save_thread_made) nnosWaitThread(s_save_thread), nnosDestroyThread(s_save_thread), s_save_thread_made = false;
    for (int i = 0; i < s_njob; i++) {
        known_set(s_job[i].path, s_job_ok && !s_job[i].del ? s_job[i].data : NULL, s_job[i].len);
        free(s_job[i].data);
    }
    s_njob = 0;
    if (!s_job_ok) overlay_add("could not save the mods' data (Mod:SaveData)", OVERLAY_WARN);
    STORE(s_job_state, SAVE_IDLE);
}
/* writes what waits, once it has waited kSaveDelayMs (force: now); main thread, every frame */
void isaaclua_save_flush(bool force) {
    save_reap();
    s64 waited = now_ms() - s_pend_since;
    if (!s_npend || (!force && waited < kSaveDelayMs) || !nnfs_IsMounted(SAVE_MOUNT)) return;
    if (force) isaaclua_save_wait(), save_reap();
    if (LOAD(s_job_state) != SAVE_IDLE) return;
    STORE(s_job_state, SAVE_RUNNING);
    bool here = LOAD(s_game_saving);
    if (here && !force && waited < 2 * kSaveDelayMs) {  // next frame; if the commit never comes, right here as before s7
        STORE(s_job_state, SAVE_IDLE);
        return;
    }
    memcpy(s_job, s_pend, sizeof *s_pend * (size_t)s_npend);
    s_njob = s_npend, s_npend = 0;
    if (!here) {
        int prio = nnosGetThreadPriority(nnosGetCurrentThread()) + 4;
        s_save_thread_made = nnosCreateThread(s_save_thread, save_job, NULL, s_save_stack, sizeof s_save_stack, prio > 31 ? 31 : prio) == 0;
    }
    if (s_save_thread_made) nnosStartThread(s_save_thread);
    else save_job(NULL), save_reap();
}
/* the game's own calls on its save data ("sdmc:/..."): see above */
static bool in_save(const char *path) { return path && strncmp(path, SAVE_MOUNT ":", sizeof SAVE_MOUNT) == 0; }
static bool game_writes(const char *path) {  // -> was it writing already
    if (!in_save(path)) return true;
    bool was = LOAD(s_game_saving);
    STORE(s_game_saving, true);
    isaaclua_save_wait();
    return was;
}
static uint32_t hk_open_file(nnfs_FileHandle *out, const char *path, int mode) {
    bool save = in_save(path), was = true;
    if (mode & NNFS_OPEN_WRITE) was = game_writes(path);
    else if (save) isaaclua_save_wait();
    uint32_t r = nnfs_OpenFile(out, path, mode);
    if (r && !was) STORE(s_game_saving, false);
    return r;
}
static uint32_t hk_create_file(const char *path, int64_t size) {
    bool was = game_writes(path);
    uint32_t r = nnfs_CreateFile(path, size);
    if (r && !was) STORE(s_game_saving, false);
    return r;
}
static uint32_t hk_delete_file(const char *path) {
    bool was = game_writes(path);
    uint32_t r = nnfs_DeleteFile(path);
    if (r && !was) STORE(s_game_saving, false);
    return r;
}
static uint32_t hk_create_directory(const char *path) {
    if (in_save(path)) isaaclua_save_wait();
    return nnfs_CreateDirectory(path);
}
static uint32_t hk_commit(const char *mount) {
    isaaclua_save_wait();
    uint32_t r = nnfs_CommitSaveData(mount);
    if (strcmp(mount, SAVE_MOUNT) == 0) STORE(s_game_saving, false);
    return r;
}
static void hk_unmount(const char *mount) {
    isaaclua_save_wait();
    nnfs_Unmount(mount);
}
void isaaclua_save_hooks(void *(*hook)(const char *name, void *fn, void *real)) {
    hook("_ZN2nn2fs8OpenFileEPNS0_10FileHandleEPKci", (void *)hk_open_file, (void *)nnfs_OpenFile);
    hook("_ZN2nn2fs10CreateFileEPKcl", (void *)hk_create_file, (void *)nnfs_CreateFile);
    hook("_ZN2nn2fs10DeleteFileEPKc", (void *)hk_delete_file, (void *)nnfs_DeleteFile);
    hook("_ZN2nn2fs15CreateDirectoryEPKc", (void *)hk_create_directory, (void *)nnfs_CreateDirectory);
    hook("_ZN2nn2fs14CommitSaveDataEPKc", (void *)hk_commit, (void *)nnfs_CommitSaveData);
    hook("_ZN2nn2fs7UnmountEPKc", (void *)hk_unmount, (void *)nnfs_Unmount);
}
static int c_save_read(lua_State *L) {  // core.save_read(name) -> string, or nil
    char p[160];
    nnfs_FileHandle h;
    int64_t size = 0;
    if (!nnfs_IsMounted(SAVE_MOUNT) || !save_path(p, sizeof p, luaL_checkstring(L, 1))) return 0;
    SaveItem *w = item_find(s_pend, s_npend, p);
    if (!w) w = item_find(s_job, s_njob, p);
    if (w) {
        if (w->del) return 0;
        lua_pushlstring(L, w->data, w->len);
        return 1;
    }
    if (nnfs_OpenFile(&h, p, NNFS_OPEN_READ) != 0) return 0;
    char *buf = NULL;
    size_t got = 0;
    if (nnfs_GetFileSize(&size, h) == 0 && size >= 0 && size < (16 << 20) && (buf = malloc((size_t)size + 1)) &&
        (size == 0 || nnfs_ReadFile(&got, h, 0, buf, (size_t)size) == 0))
        lua_pushlstring(L, buf, (size_t)size), known_set(p, buf, (size_t)size);
    else
        lua_pushnil(L);
    free(buf);
    nnfs_CloseFile(h);
    return 1;
}
/* A file of the isaaclua save folder (sdmc:/isaaclua/<file>), for the C side: NULL until the save data is
 * mounted or when the file is missing; the caller frees it */
static char *save_read(const char *mount, const char *file) {
    isaaclua_save_wait();
    char p[160];
    nnfs_FileHandle h;
    int64_t size = 0;
    snprintf(p, sizeof p, "%s:/isaaclua/%s", mount, file);
    if (!nnfs_IsMounted(mount) || nnfs_OpenFile(&h, p, NNFS_OPEN_READ) != 0) return NULL;
    char *buf = NULL;
    size_t got = 0;
    if (nnfs_GetFileSize(&size, h) == 0 && size >= 0 && size < (1 << 20) && (buf = malloc((size_t)size + 1))) {
        if (size && nnfs_ReadFile(&got, h, 0, buf, (size_t)size) != 0) size = 0;
        buf[size] = 0;
    }
    nnfs_CloseFile(h);
    return buf;
}
char *isaaclua_save_load(const char *file) { return save_read(SAVE_MOUNT, file); }
/* The same file before the game mounts its save data (it reads the mods' content/ before that): the save of
 * the user the system picked at launch (KAGE::System::Manager::Initialize: OpenPreselectedUser, its Uid at
 * KAGE::System::g_Manager +120, as SaveDataManager::Initialize mounts it), mounted under another name and
 * unmounted again. NULL when there is no user yet or no save data. */
static const nnacc_Uid *early_uid(void);
bool isaaclua_save_ready_early(void) {  // the user is known (or the game mounted its save): early reads work
    return nnfs_IsMounted(SAVE_MOUNT) || early_uid() != NULL;
}
void nnacc_Initialize(void) __asm__("_ZN2nn7account10InitializeEv");
uint32_t nnacc_ListAllUsers(int *count, nnacc_Uid *out, int max) __asm__("_ZN2nn7account12ListAllUsersEPiPNS0_3UidEi");
/* the user whose save data the game uses: the one KAGE's manager picked, or, before it picks one (the mods'
 * resources are scanned that early), the console's only user; NULL when there are several and none is picked */
static const nnacc_Uid *early_uid(void) {
    u8 *km = (u8 *)api_sym("_ZN4KAGE6System9g_ManagerE");
    const nnacc_Uid *uid = km ? (const nnacc_Uid *)(km + 120) : NULL;
    if (uid && (uid->hi | uid->lo)) return uid;
    static nnacc_Uid only;
    static int tried;
    if (!tried) {
        tried = 1;
        nnacc_Uid all[8];
        int n = 0;
        nnacc_Initialize();
        if (nnacc_ListAllUsers(&n, all, 8) == 0 && n == 1) only = all[0];
    }
    return (only.hi | only.lo) ? &only : NULL;
}
char *isaaclua_save_load_early(const char *file) {
    if (nnfs_IsMounted(SAVE_MOUNT)) return save_read(SAVE_MOUNT, file);
    const nnacc_Uid *uid = early_uid();
    if (!uid || nnfs_IsMounted("ilboot")) return NULL;
    if (nnfs_MountSaveData("ilboot", uid) != 0) return NULL;
    char *r = save_read("ilboot", file);
    nnfs_Unmount("ilboot");
    return r;
}
static bool save_store_at(const char *mount, const char *file, const char *data, size_t len) {
    char p[160], dir[64];
    snprintf(p, sizeof p, "%s:/isaaclua/%s", mount, file);
    snprintf(dir, sizeof dir, "%s:/isaaclua", mount);
    if (!nnfs_IsMounted(mount)) return false;
    isaaclua_save_wait();
    nnfs_CreateDirectory(dir);
    nnfs_DeleteFile(p);
    bool ok = false;
    nnfs_FileHandle h;
    if (nnfs_CreateFile(p, (int64_t)len) == 0 && nnfs_OpenFile(&h, p, NNFS_OPEN_WRITE) == 0) {
        nnfs_WriteOption opt = {1};
        ok = len == 0 || nnfs_WriteFile(h, 0, data, len, &opt) == 0;
        nnfs_CloseFile(h);
    }
    return nnfs_CommitSaveData(mount) == 0 && ok;
}
bool isaaclua_save_store(const char *file, const char *data, size_t len) {
    return save_store_at(SAVE_MOUNT, file, data, len);
}
/* writing before the game mounts its save data, as isaaclua_save_load_early reads (debug build: the autotest
 * notes which mods it is about to load, so a crash while loading them is known at the next start) */
bool isaaclua_save_store_early(const char *file, const char *data, size_t len) {
    if (nnfs_IsMounted(SAVE_MOUNT)) return isaaclua_save_store(file, data, len);
    const nnacc_Uid *uid = early_uid();
    if (!uid || nnfs_IsMounted("ilboot")) return false;
    if (nnfs_MountSaveData("ilboot", uid) != 0) return false;
    bool ok = save_store_at("ilboot", file, data, len);
    nnfs_Unmount("ilboot");
    return ok;
}
static bool save_later(const char *p, const char *data, size_t len) {
    SaveItem *w = item_find(s_pend, s_npend, p);
    if (!w && data && !item_find(s_job, s_njob, p) && known_same(p, data, len)) return true;
    if (!w && s_npend == kPendMax) isaaclua_save_flush(true);
    char *copy = data ? malloc(len ? len : 1) : NULL;
    if (data && !copy) return false;
    if (copy && len) memcpy(copy, data, len);
    if (!w) {
        if (s_npend == 0) s_pend_since = now_ms();
        w = &s_pend[s_npend++];
        snprintf(w->path, sizeof w->path, "%s", p);
        w->data = NULL;
    }
    free(w->data);
    w->data = copy, w->len = len, w->del = data == NULL;
    return true;
}
bool isaaclua_save_later(const char *file, const char *data, size_t len) {  // sdmc:/isaaclua/<file>, by the thread
    char p[160];
    snprintf(p, sizeof p, SAVE_MOUNT ":/isaaclua/%s", file);
    return save_later(p, data, len);
}
static int c_save_write(lua_State *L) {  // core.save_write(name, data or nil) -> ok (written a few seconds later)
    char p[160];
    size_t len = 0;
    const char *data = lua_isnil(L, 2) ? NULL : luaL_checklstring(L, 2, &len);
    if (!nnfs_IsMounted(SAVE_MOUNT) || !save_path(p, sizeof p, luaL_checkstring(L, 1))) return 0;
    lua_pushboolean(L, save_later(p, data, len));
    return 1;
}

/* core.touch() -> x, y of the first finger on the touchscreen in screen units and the finger count, or nothing. The game
 * initialises the touchscreen itself (KAGE::Input::DeviceTouchscreen); mods get it as the PC mouse. */
static int c_touch(lua_State *L) {
    float mx, my;
    int mb;
    if (kb_mouse(&mx, &my, &mb)) {  // the cursor (stick) instead of the touchscreen; count = button
        lua_pushnumber(L, mx);
        lua_pushnumber(L, my);
        lua_pushinteger(L, mb);
        return 3;
    }
    nnhid_TouchScreenState16 st;
    memset(&st, 0, sizeof st);
    nnhid_GetTouchScreenState16(&st);
    if (st.count <= 0) return 0;
    float w = G.width ? *G.width : 480.0f, h = G.height ? *G.height : 270.0f;
    lua_pushnumber(L, st.touches[0].x * w / 1280.0f);
    lua_pushnumber(L, st.touches[0].y * h / 720.0f);
    lua_pushinteger(L, st.count);
    return 3;
}

extern char api_ext_key[3];
void api_ext_changed(void);
int api_ent_dispatch(lua_State *L);
int vector_open(lua_State *L);  // vector.c
int color_open(lua_State *L);   // vector.c
int json_open(lua_State *L);    // json.c
/* core.entity_ext(methods, getters, setters): Entity keys implemented in Lua */
static int c_entity_ext(lua_State *L) {
    static const char *const kTabs[] = {"isaaclua.entmeth", "isaaclua.entget", "isaaclua.entset"};
    for (int i = 0; i < 3; i++) {
        luaL_checktype(L, i + 1, LUA_TTABLE);
        lua_pushvalue(L, i + 1);
        lua_setfield(L, LUA_REGISTRYINDEX, kTabs[i]);
        lua_pushvalue(L, i + 1);
        lua_rawsetp(L, LUA_REGISTRYINDEX, &api_ext_key[i]);  // api.c ext_lookup
    }
    api_ext_changed();
    return 0;
}

/* core.box(mt, fields) -> a userdata with metatable mt holding the table fields (PC API classes are
 * userdata, and IsaacScript checks that); core.unbox(u) -> fields */
static int c_box(lua_State *L) {
    luaL_checktype(L, 1, LUA_TTABLE);
    luaL_checktype(L, 2, LUA_TTABLE);
    lua_newuserdata(L, 0);
    lua_pushvalue(L, 2);
    lua_setuservalue(L, -2);
    lua_pushvalue(L, 1);
    lua_setmetatable(L, -2);
    return 1;
}
static int c_unbox(lua_State *L) {
    if (lua_type(L, 1) != LUA_TUSERDATA) return lua_pushnil(L), 1;
    lua_getuservalue(L, 1);
    return 1;
}

/* core.seed_effect(seeds, effect, add): Seeds::AddSeedEffect / RemoveSeedEffect by number (the game's own take
 * a seed code). std::set<eSeedEffect> at Seeds+0x58 {begin node, root (end node's left), size}; nodes {left,
 * right, parent, black, value +0x1c}: the same steps as the game's AddSeedEffect, with the SDK's libc++ */
typedef struct TreeNode { struct TreeNode *left, *right, *parent; u8 black; s32 value; } TreeNode;
void tree_balance_after_insert(TreeNode *root, TreeNode *x) __asm__("_ZNSt3__127__tree_balance_after_insertIPNS_16__tree_node_baseIPvEEEEvT_S5_");
void tree_remove(TreeNode *root, TreeNode *z) __asm__("_ZNSt3__113__tree_removeIPNS_16__tree_node_baseIPvEEEEvT_S5_");
void *cxx_new(u64 n) __asm__("_Znwm");
void cxx_delete(void *p) __asm__("_ZdlPv");
static int c_seed_effect(lua_State *L) {
    u8 *s = (u8 *)to_ptr(L, 1);
    s32 v = (s32)luaL_checkinteger(L, 2);
    bool add = lua_toboolean(L, 3);
    if (!s) return lua_pushboolean(L, 0), 1;
    TreeNode **begin = (TreeNode **)(s + 0x58), *end = (TreeNode *)(s + 0x60);
    if (!*begin) return lua_pushboolean(L, 0), 1;  // not a constructed set (an empty one begins at its end node)
    u64 *size = (u64 *)(s + 0x68);
    TreeNode *parent = end, **child = &end->left, *n = end->left;
    while (n) {
        if (v < n->value) parent = n, child = &n->left, n = n->left;
        else if (n->value < v) parent = n, child = &n->right, n = n->right;
        else break;
    }
    if (add) {
        if (n) return lua_pushboolean(L, 0), 1;
        n = (TreeNode *)cxx_new(sizeof(TreeNode));
        n->left = n->right = NULL, n->parent = parent, n->value = v;
        *child = n;
        if ((*begin)->left) *begin = (*begin)->left;
        tree_balance_after_insert(end->left, n);
        ++*size;
    } else {
        if (!n) return lua_pushboolean(L, 0), 1;
        if (*begin == n) {  // the next node in order
            TreeNode *x = n;
            if (x->right) for (x = x->right; x->left; x = x->left) {}
            else { while (x->parent->left != x) x = x->parent; x = x->parent; }
            *begin = x;
        }
        --*size;
        tree_remove(end->left, n);
        cxx_delete(n);
    }
    lua_pushboolean(L, 1);
    return 1;
}

/* ------------------------------------------------------------ debug console (console.lua) */

/* core.quad(x, y, w, h, r, g, b, a): a plain rectangle, the way Console::Render draws its own (0x4c0dc) */
static int c_quad(lua_State *L) {
    static bool tried;
    static void (*ctor)(void *, const float *, const float *, const float *, const float *);
    static void (*fill)(void *, const void *, const ColorStorage *);
    static void **shapes;  // KAGE::Graphics::ShapeRenderer: starts with its image, NULL before Initialize
    if (!tried) {
        tried = true;
        ctor = (void (*)(void *, const float *, const float *, const float *, const float *))api_sym("_ZN4KAGE8Graphics15DestinationQuadC1ERKfS3_S3_S3_");
        fill = (void (*)(void *, const void *, const ColorStorage *))api_sym("_ZN4KAGE8Graphics13ShapeRenderer8FillQuadERKNS0_15DestinationQuadERKNS0_5ColorE");
        shapes = (void **)api_sym("_ZN4KAGE8Graphics15g_ShapeRendererE");
    }
    float v[8], quad[8];
    for (int i = 0; i < 8; i++) v[i] = (float)luaL_checknumber(L, i + 1);
    if (!ctor || !fill || !shapes || !*shapes || !G.color_ctor || !g_in_render) return 0;
    float right = v[0] + v[2], bottom = v[1] + v[3];
    ColorStorage c;
    G.color_ctor(&c, v[4], v[5], v[6], v[7]);
    ctor(quad, &v[0], &v[1], &right, &bottom);
    fill(shapes, quad, &c);
    return 0;
}

/* core.kb_console([on]) -> is the console's keyboard on, the y where it starts */
static int c_kb_console(lua_State *L) {
    if (!lua_isnoneornil(L, 1)) kb_console(lua_toboolean(L, 1));
    lua_pushboolean(L, kb_console_open());
    lua_pushnumber(L, kb_console_top());
    return 2;
}

/* core.syskb(text): asks for the Switch's own keyboard with this text in it (opened by the next update, outside the
 * drawing); core.syskb() -> the line typed there, once; false after Cancel; nothing while there is no answer. */
static struct {
    int state;  // 1 asked, 2 answered, 3 cancelled
    char text[1024];
} s_syskb;
static int c_syskb(lua_State *L) {
    if (!lua_isnoneornil(L, 1)) {
        snprintf(s_syskb.text, sizeof s_syskb.text, "%s", luaL_checkstring(L, 1));
        s_syskb.state = 1;
        return 0;
    }
    int state = s_syskb.state;
    if (state < 2) return 0;
    s_syskb.state = 0;
    if (state == 3) lua_pushboolean(L, 0);
    else lua_pushstring(L, s_syskb.text);
    return 1;
}
static void syskb_done(const s32 *text, void *user) {  // wchar_t is 32 bits here; NULL: cancelled
    (void)user;
    s_syskb.state = text ? 2 : 3;
    size_t n = 0;
    for (; text && *text && n + 5 < sizeof s_syskb.text; text++) {
        u32 c = (u32)*text;
        char *o = s_syskb.text + n;
        if (c < 0x80) o[0] = (char)c, n += 1;
        else if (c < 0x800) o[0] = (char)(0xc0 | c >> 6), o[1] = (char)(0x80 | (c & 63)), n += 2;
        else o[0] = (char)(0xe0 | (c >> 12 & 15)), o[1] = (char)(0x80 | (c >> 6 & 63)), o[2] = (char)(0x80 | (c & 63)), n += 3;
    }
    s_syskb.text[n] = 0;
}
void syskb_update(void) {
    if (s_syskb.state != 1) return;
    /* KAGE::System::VirtualKeyboardParams, as Console::ShowKeyboard fills it (0x3d530) */
    struct { u32 type; const s32 *text; u32 max; void *unused; void (*done)(const s32 *, void *); void *user; const char *guide; } p;
    static s32 text[256];
    size_t n = 0;
    for (const u8 *s = (const u8 *)s_syskb.text; *s && n < 255; n++) {
        u32 c = *s++;
        int more = c >= 0xe0 ? 2 : c >= 0xc0 ? 1 : 0;
        if (more) c &= more == 2 ? 15 : 31;
        while (more-- && (*s & 0xc0) == 0x80) c = c << 6 | (*s++ & 63);
        text[n] = (s32)c;
    }
    text[n] = 0;
    s_syskb.state = 3;
    void (*open)(void *, const void *, u32) = (void (*)(void *, const void *, u32))api_sym("_ZN4KAGE6System7Manager19OpenVirtualKeyboardERKNS0_21VirtualKeyboardParamsEj");
    void *mgr = api_sym("_ZN4KAGE6System9g_ManagerE");
    if (!open || !mgr) return;
    memset(&p, 0, sizeof p);
    p.text = text, p.max = 64, p.done = syskb_done, p.guide = "giveitem c1, spawn 5.100.1, goto s.boss.1010, stage 6, help";
    open(mgr, &p, ~0u);  // returns when the keyboard is closed
    kb_resume();
}

void native_open(lua_State *L) {  // adds the functions to the table on the stack top
    luaL_newmetatable(L, BUF_MT);
    s_buf_mt = lua_topointer(L, -1);
    lua_pop(L, 1);
    static const luaL_Reg f[] = {
        {"sym", c_sym},       {"call", c_call},       {"native", c_native}, {"native_or", c_native_or}, {"has_flags", c_has_flags}, {"make_run", c_make_run}, {"four_way", c_four_way},       {"peek", c_peek}, {"mem_ok", c_mem_ok},       {"poke", c_poke},
        {"offset", c_offset}, {"buf", c_buf},         {"ptr", c_ptr},         {"entity", c_entity},
        {"gameptr", c_game}, {"managerptr", c_manager}, {"config_get", c_config_get}, {"config_index", c_config_index}, {"field_get", c_field_get}, {"class_index", c_class_index}, {"box_index", c_box_index}, {"wrapper", c_wrapper}, {"rng", c_rng}, {"grid_get", c_grid_get}, {"roomptr", c_room}, {"grid_at", c_grid_at}, {"grid_desc", c_grid_desc}, {"missing", c_missing}, {"ms", c_ms}, {"make_type", c_make_type}, {"ent_dispatch", api_ent_dispatch}, {"vector_open", vector_open}, {"color_open", color_open}, {"native_method", c_native_method}, {"callback_gate", c_callback_gate}, {"by_ptr", c_by_ptr}, {"json_open", json_open}, {"has_query_radius", c_has_query_radius}, {"tick", c_tick}, {"spawn", c_spawn}, {"perf", c_perf}, {"perf_line", c_perf_line},       {"entity_ext", c_entity_ext}, {"ent_field", api_ent_field}, {"ent_last", api_ent_last}, {"resolve", c_resolve}, {"language", c_language}, {"ui_scale", c_ui_scale}, {"pc_screen", c_pc_screen}, {"ui_pc", c_ui_pc}, {"ui_unscale", c_ui_unscale}, {"save_ready", c_save_ready}, {"touch", c_touch}, {"quad", c_quad}, {"kb_console", c_kb_console}, {"syskb", c_syskb}, {"save_read", c_save_read}, {"save_write", c_save_write}, {"menu_scale", c_menu_scale},
        {"box", c_box}, {"unbox", c_unbox}, {"seed_effect", c_seed_effect}, {"restart", c_restart}, {"level_init", c_level_init},
        {"autotest", c_autotest}, {"autolog", c_autolog}, {"errors", c_errors}, {"memfree", c_memfree}, {"meminfo", c_meminfo}, {"memtotal", c_memtotal},
        {NULL, NULL},
    };
    luaL_setfuncs(L, f, 0);
    shader_open(L);
#ifdef ISAACLUA_DEBUG
    lua_pushcfunction(L, c_screenshot);
    lua_setfield(L, -2, "screenshot");
    lua_pushcfunction(L, c_remote_press);
    lua_setfield(L, -2, "remote_press");
    lua_pushcfunction(L, c_autotest_shots);
    lua_setfield(L, -2, "autotest_shots");
    lua_pushcfunction(L, c_autotest_batch);
    lua_setfield(L, -2, "autotest_batch");
    lua_pushcfunction(L, c_autotest_next);
    lua_setfield(L, -2, "autotest_next");
#endif
}
