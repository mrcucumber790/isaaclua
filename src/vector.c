/* Vector in C: the constructor, the operators and the short methods. A Vector stays the table {X, Y} with the metatable of
 * src/prelude.lua, so everything written in Lua goes on working with it. Mods make hundreds of vectors a frame, and as Lua
 * functions the operators were about 7% of all Lua time (Epiphany, StageAPI and Samael on a computer).
 * An operand that is not a plain {X = number, Y = number} goes to the prelude's Lua function, upvalue 1: same results and
 * same error texts. */
#include <math.h>

#include "isaaclua.h"
#include "lauxlib.h"
#include "lgc.h"
#include "lobject.h"
#include "lstate.h"
#include "lstring.h"
#include "ltable.h"
#include "lua.h"

static Table *s_mt;           // the instances' metatable
static TValue s_kx, s_ky;     // "X", "Y": all three kept in the registry (s_keep)
static char s_keep;

static const TValue *arg(lua_State *L, int i) {
    const TValue *o = L->ci->func + i;
    return o < L->top ? o : luaO_nilobject;
}
/* {X = x, Y = y} on the stack top, laid out as the Lua constructor does */
static void push(lua_State *L, const TValue *x, const TValue *y) {
    TValue vx, vy;
    setobj(L, &vx, x);
    setobj(L, &vy, y);
    Table *t = luaH_new(L);
    sethvalue(L, L->top, t);
    L->top++;  // LUA_MINSTACK is enough for the callers
    luaH_resize(L, t, 0, 2);
    TValue *v = luaH_newkey(L, t, &s_kx);
    setobj2t(L, v, &vx);
    luaC_barrierback(L, t, &vx);
    v = luaH_newkey(L, t, &s_ky);
    setobj2t(L, v, &vy);
    luaC_barrierback(L, t, &vy);
    t->metatable = s_mt;
    luaC_objbarrier(L, t, s_mt);
    luaC_checkGC(L);
}
bool vector_push(lua_State *L, float x, float y) {
    if (!s_mt) return false;
    TValue vx, vy;
    setfltvalue(&vx, x);
    setfltvalue(&vy, y);
    push(L, &vx, &vy);
    return true;
}
static bool xy(const TValue *o, TValue *x, TValue *y) {
    if (!ttistable(o)) return false;
    Table *t = hvalue(o);
    const TValue *a = luaH_getshortstr(t, tsvalue(&s_kx)), *b = luaH_getshortstr(t, tsvalue(&s_ky));
    if (!ttisnumber(a) || !ttisnumber(b)) return false;
    *x = *a, *y = *b;
    return true;
}
bool vector_read(lua_State *L, int idx, float *x, float *y) {  // an argument that is a plain {X = number, Y = number}
    TValue a, b;
    if (!s_mt || !xy(arg(L, idx), &a, &b)) return false;
    *x = ttisfloat(&a) ? (float)fltvalue(&a) : (float)ivalue(&a);
    *y = ttisfloat(&b) ? (float)fltvalue(&b) : (float)ivalue(&b);
    return true;
}
static double num(const TValue *v) { return ttisfloat(v) ? fltvalue(v) : (double)ivalue(v); }
static void arith(lua_State *L, int op, const TValue *a, const TValue *b, TValue *r) {
    if (ttisfloat(a) && ttisfloat(b)) {
        double x = fltvalue(a), y = fltvalue(b), z;
        switch (op) {
        case LUA_OPADD: z = x + y; break;
        case LUA_OPSUB: z = x - y; break;
        case LUA_OPMUL: z = x * y; break;
        default: z = x / y; break;
        }
        setfltvalue(r, z);
    } else
        luaO_arith(L, op, a, b, r);  // integers stay integers, as in Lua
}
static int slow(lua_State *L) {  // the prelude's function with the same arguments
    int n = lua_gettop(L);
    lua_pushvalue(L, lua_upvalueindex(1));
    lua_insert(L, 1);
    lua_call(L, n, 1);
    return 1;
}

static int v_new(lua_State *L) {  // vec(x, y)
    push(L, arg(L, 1), arg(L, 2));
    return 1;
}
static int v_call(lua_State *L) {  // Vector(x, y): x or 0, y or 0
    TValue zero;
    setivalue(&zero, 0);
    const TValue *x = arg(L, 2), *y = arg(L, 3);
    push(L, l_isfalse(x) ? &zero : x, l_isfalse(y) ? &zero : y);
    return 1;
}
static int binary(lua_State *L, int op) {
    TValue ax, ay, bx, by, rx, ry;
    const TValue *a = arg(L, 1), *b = arg(L, 2);
    bool scalar = op == LUA_OPMUL || op == LUA_OPDIV;
    if (scalar && ttisnumber(b)) bx = by = *b;
    else if (!xy(b, &bx, &by)) return slow(L);
    if (op == LUA_OPMUL && ttisnumber(a) && !ttisnumber(b)) ax = ay = *a;
    else if (!xy(a, &ax, &ay)) return slow(L);
    arith(L, op, &ax, &bx, &rx);
    arith(L, op, &ay, &by, &ry);
    push(L, &rx, &ry);
    return 1;
}
static int v_add(lua_State *L) { return binary(L, LUA_OPADD); }
static int v_sub(lua_State *L) { return binary(L, LUA_OPSUB); }
static int v_mul(lua_State *L) { return binary(L, LUA_OPMUL); }
static int v_div(lua_State *L) { return binary(L, LUA_OPDIV); }
static int v_unm(lua_State *L) {
    TValue x, y, rx, ry;
    if (!xy(arg(L, 1), &x, &y)) return slow(L);
    luaO_arith(L, LUA_OPUNM, &x, &x, &rx);
    luaO_arith(L, LUA_OPUNM, &y, &y, &ry);
    push(L, &rx, &ry);
    return 1;
}
/* x * x + y * y of self, or of self - o */
static bool square(lua_State *L, bool diff, TValue *r) {
    TValue x, y, ox, oy, a, b;
    if (!xy(arg(L, 1), &x, &y)) return false;
    if (diff) {
        if (!xy(arg(L, 2), &ox, &oy)) return false;
        arith(L, LUA_OPSUB, &x, &ox, &x);
        arith(L, LUA_OPSUB, &y, &oy, &y);
    }
    arith(L, LUA_OPMUL, &x, &x, &a);
    arith(L, LUA_OPMUL, &y, &y, &b);
    arith(L, LUA_OPADD, &a, &b, r);
    return true;
}
static int push_number(lua_State *L, const TValue *v) {
    setobj2s(L, L->top, v);
    L->top++;
    return 1;
}
static int v_length(lua_State *L) {
    TValue r;
    if (!square(L, false, &r)) return slow(L);
    lua_pushnumber(L, sqrt(num(&r)));
    return 1;
}
static int v_length2(lua_State *L) {
    TValue r;
    return square(L, false, &r) ? push_number(L, &r) : slow(L);
}
static int v_distance(lua_State *L) {
    TValue r;
    if (!square(L, true, &r)) return slow(L);
    lua_pushnumber(L, sqrt(num(&r)));
    return 1;
}
static int v_distance2(lua_State *L) {
    TValue r;
    return square(L, true, &r) ? push_number(L, &r) : slow(L);
}

/* ---- Color: {R, G, B, A, RO, GO, BO} with the prelude's metatable. The map alone makes a color for every room and icon it draws. */
static Table *s_color_mt;
static TValue s_kc[7];
static char s_color_keep;
static void color_new(lua_State *L, const TValue *const *c) {  // on the stack top (LUA_MINSTACK is enough, as above)
    TValue v[7];
    for (int i = 0; i < 7; i++) setobj(L, &v[i], c[i]);
    Table *t = luaH_new(L);
    sethvalue(L, L->top, t);
    L->top++;
    luaH_resize(L, t, 0, 7);
    for (int i = 0; i < 7; i++) {
        setobj2t(L, luaH_newkey(L, t, &s_kc[i]), &v[i]);
        luaC_barrierback(L, t, &v[i]);
    }
    t->metatable = s_color_mt;
    luaC_objbarrier(L, t, s_color_mt);
    luaC_checkGC(L);
}
static int col_call(lua_State *L) {  // Color(r, g, b, a, ro, go, bo): r or 1 ... ro or 0
    TValue zero, one;
    setivalue(&zero, 0);
    setivalue(&one, 1);
    const TValue *c[7];
    for (int i = 0; i < 7; i++) {
        c[i] = arg(L, i + 2);
        if (l_isfalse(c[i])) c[i] = i < 4 ? &one : &zero;
    }
    color_new(L, c);
    return 1;
}
bool color_push(lua_State *L, const float *c) {
    if (!s_color_mt) return false;
    TValue v[7];
    const TValue *p[7];
    for (int i = 0; i < 7; i++) {
        setfltvalue(&v[i], c[i]);
        p[i] = &v[i];
    }
    color_new(L, p);
    return true;
}
bool color_read(lua_State *L, int idx, float *c) {  // an argument with the seven numbers of its own
    const TValue *o = arg(L, idx);
    if (!s_color_mt || !ttistable(o)) return false;
    for (int i = 0; i < 7; i++) {
        const TValue *v = luaH_getshortstr(hvalue(o), tsvalue(&s_kc[i]));
        if (!ttisnumber(v)) return false;
        c[i] = ttisfloat(v) ? (float)fltvalue(v) : (float)ivalue(v);
    }
    return true;
}
/* core.color_open(metatable, Color's metatable): Color(...) in C */
int color_open(lua_State *L) {
    luaL_checktype(L, 1, LUA_TTABLE);
    luaL_checktype(L, 2, LUA_TTABLE);
    lua_settop(L, 2);
    lua_createtable(L, 8, 0);
    static const char *const names[] = {"R", "G", "B", "A", "RO", "GO", "BO"};
    for (int i = 0; i < 7; i++) {
        lua_pushstring(L, names[i]);
        setobj(L, &s_kc[i], L->top - 1);
        lua_rawseti(L, 3, i + 1);
    }
    lua_pushvalue(L, 1);
    lua_rawseti(L, 3, 8);
    lua_rawsetp(L, LUA_REGISTRYINDEX, &s_color_keep);
    s_color_mt = (Table *)lua_topointer(L, 1);
    lua_pushcfunction(L, col_call);
    lua_setfield(L, 2, "__call");
    return 0;
}

/* core.vector_open(metatable, Vector's metatable): puts the C functions over the prelude's; gives vec(x, y) */
int vector_open(lua_State *L) {
    luaL_checktype(L, 1, LUA_TTABLE);
    luaL_checktype(L, 2, LUA_TTABLE);
    lua_settop(L, 2);
    lua_createtable(L, 3, 0);
    lua_pushvalue(L, 1);
    lua_rawseti(L, 3, 1);
    lua_pushliteral(L, "X");
    setobj(L, &s_kx, L->top - 1);
    lua_rawseti(L, 3, 2);
    lua_pushliteral(L, "Y");
    setobj(L, &s_ky, L->top - 1);
    lua_rawseti(L, 3, 3);
    lua_rawsetp(L, LUA_REGISTRYINDEX, &s_keep);
    s_mt = (Table *)lua_topointer(L, 1);
    static const luaL_Reg f[] = {{"__add", v_add}, {"__sub", v_sub}, {"__mul", v_mul}, {"__div", v_div}, {"__unm", v_unm},
                                 {"Length", v_length}, {"LengthSquared", v_length2}, {"Distance", v_distance},
                                 {"DistanceSquared", v_distance2}};
    for (size_t i = 0; i < sizeof f / sizeof *f; i++) {
        lua_getfield(L, 1, f[i].name);
        lua_pushcclosure(L, f[i].func, 1);
        lua_setfield(L, 1, f[i].name);
    }
    lua_pushcfunction(L, v_call);
    lua_setfield(L, 2, "__call");
    lua_pushcfunction(L, v_new);
    return 1;
}
