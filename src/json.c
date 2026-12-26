/* json.encode and json.decode in C. A mod that saves its data on every floor (Epiphany's save manager) spent half of that
 * frame in the Lua version (src/api.lua), which stays the reference: whatever is unusual here (wrong text, a value that cannot
 * be encoded, __pairs, very deep nesting) is given to it from the start, upvalue 1, so results, order of the keys and error
 * texts are the same. */
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "isaaclua.h"
#include "lauxlib.h"
#include "lua.h"

enum { kMaxDepth = 100 };

static int in_lua(lua_State *L, int args) {
    lua_settop(L, args);
    lua_pushvalue(L, lua_upvalueindex(1));
    lua_insert(L, 1);
    lua_call(L, args, 1);
    return 1;
}

/* ------------------------------------------------------------------ encode */
/* The text grows in a userdata at stack index 2: an error in a mod's metamethod leaves nothing behind. */
typedef struct { lua_State *L; char *at; size_t n, cap; } Out;
static char *more(Out *o, size_t n) {
    if (o->n + n > o->cap) {
        size_t cap = o->cap * 2 > o->n + n ? o->cap * 2 : o->n + n;
        char *p = lua_newuserdata(o->L, cap);
        memcpy(p, o->at, o->n);
        lua_replace(o->L, 2);
        o->at = p, o->cap = cap;
    }
    return o->at + o->n;
}
static void put(Out *o, const char *s, size_t n) {
    memcpy(more(o, n), s, n);
    o->n += n;
}
static void put_char(Out *o, char c) { *more(o, 1) = c, o->n++; }
static void put_string(Out *o, const char *s, size_t n) {
    char *p = more(o, 6 * n + 2), *start = p;  // at most \u00xx for each byte
    *p++ = '"';
    for (size_t i = 0; i < n; i++) {
        unsigned char c = (unsigned char)s[i];
        if (c >= 32 && c != '"' && c != '\\' && c != 127) { *p++ = (char)c; continue; }
        *p++ = '\\';
        switch (c) {
            case '"': case '\\': *p++ = (char)c; break;
            case '\b': *p++ = 'b'; break;
            case '\f': *p++ = 'f'; break;
            case '\n': *p++ = 'n'; break;
            case '\r': *p++ = 'r'; break;
            case '\t': *p++ = 't'; break;
            default:
                *p++ = 'u', *p++ = '0', *p++ = '0';
                *p++ = "0123456789abcdef"[c >> 4], *p++ = "0123456789abcdef"[c & 15];
        }
    }
    *p++ = '"';
    o->n += (size_t)(p - start);
}
static void put_integer(Out *o, lua_Integer v) {
    char b[24], *p = b + sizeof b;
    lua_Unsigned u = v < 0 ? 0 - (lua_Unsigned)v : (lua_Unsigned)v;
    do *--p = (char)('0' + u % 10); while (u /= 10);
    if (v < 0) *--p = '-';
    put(o, p, (size_t)(b + sizeof b - p));
}
static bool encodable(int type) {
    return type == LUA_TNIL || type == LUA_TBOOLEAN || type == LUA_TNUMBER || type == LUA_TSTRING || type == LUA_TTABLE;
}
static bool encode(Out *o, int depth);
/* The table on the stack top: 1 = an array of *n values, 0 = an object, -1 = for the Lua version. JSON4Lua's isArray, see api.lua. */
static int is_array(lua_State *L, lua_Integer *n) {
    int t = lua_gettop(L);
    *n = 0;
    lua_pushnil(L);
    while (lua_next(L, t)) {
        int stop = 2, type = lua_type(L, -1);
        if (lua_type(L, -2) == LUA_TNUMBER) {
            if (lua_isinteger(L, -2)) {
                lua_Integer k = lua_tointeger(L, -2);
                if (k >= 1) {
                    if (!encodable(type)) stop = 0;
                    else if (k > *n) *n = k;
                    goto next;
                }
            } else {
                double k = lua_tonumber(L, -2);
                if (k >= 1 && k == floor(k)) { stop = -1; goto next; }  // beyond an integer
            }
        } else if (lua_type(L, -2) == LUA_TSTRING) {
            size_t len;
            const char *k = lua_tolstring(L, -2, &len);
            if (len == 1 && *k == 'n') {
                lua_len(L, t);
                if (!lua_compare(L, -2, -1, LUA_OPEQ)) stop = 0;
                lua_pop(L, 1);
                goto next;
            }
        }
        if (encodable(type)) stop = 0;
    next:
        if (stop != 2) {
            lua_pop(L, 2);
            return stop;
        }
        lua_pop(L, 1);
    }
    return 1;
}
static bool encode_table(Out *o, int depth) {
    lua_State *L = o->L;
    int t = lua_gettop(L);
    if (depth > kMaxDepth) return false;
    luaL_checkstack(L, 8, "json.encode");
    if (luaL_getmetafield(L, t, "__pairs") != LUA_TNIL) return false;
    lua_Integer n;
    int array = is_array(L, &n);
    if (array < 0) return false;
    if (array) {
        put_char(o, '[');
        for (lua_Integer i = 1; i <= n; i++) {
            if (i > 1) put_char(o, ',');
            lua_geti(L, t, i);
            if (!encode(o, depth + 1)) return false;
            lua_pop(L, 1);
        }
        put_char(o, ']');
        return true;
    }
    put_char(o, '{');
    bool first = true;
    lua_pushnil(L);
    while (lua_next(L, t)) {
        int kt = lua_type(L, -2);
        if (encodable(kt) && encodable(lua_type(L, -1))) {
            if (!first) put_char(o, ',');
            first = false;
            size_t len;
            if (kt == LUA_TSTRING) {
                const char *k = lua_tolstring(L, -2, &len);
                put_string(o, k, len);
            } else {
                const char *k = luaL_tolstring(L, -2, &len);
                put_string(o, k, len);
                lua_pop(L, 1);
            }
            put_char(o, ':');
            if (!encode(o, depth + 1)) return false;
        }
        lua_pop(L, 1);
    }
    put_char(o, '}');
    return true;
}
static bool encode(Out *o, int depth) {  // the value on the stack top, which stays; false: for the Lua version (any stack)
    lua_State *L = o->L;
    switch (lua_type(L, -1)) {
        case LUA_TNIL: put(o, "null", 4); return true;
        case LUA_TBOOLEAN: lua_toboolean(L, -1) ? put(o, "true", 4) : put(o, "false", 5); return true;
        case LUA_TNUMBER: {
            if (lua_isinteger(L, -1)) return put_integer(o, lua_tointeger(L, -1)), true;
            double v = lua_tonumber(L, -1);
            if (v != v || v == HUGE_VAL || v == -HUGE_VAL) return put(o, "null", 4), true;
            if (v == floor(v) && fabs(v) < 1e15) return put_integer(o, (lua_Integer)v), true;
            char b[40];
            int n = snprintf(b, sizeof b, "%.14g", v);
            put(o, b, (size_t)n);
            return true;
        }
        case LUA_TSTRING: {
            size_t n;
            const char *s = lua_tolstring(L, -1, &n);
            put_string(o, s, n);
            return true;
        }
        case LUA_TTABLE: return encode_table(o, depth);
        default: return false;
    }
}
static int j_encode(lua_State *L) {
    static size_t s_last = 256;  // the last text's length: mods save the same data again and again
    lua_settop(L, 1);
    Out o = {L, NULL, 0, s_last + s_last / 8 + 64};
    if (o.cap > 1 << 20) o.cap = 1 << 20;
    o.at = lua_newuserdata(L, o.cap);
    lua_pushvalue(L, 1);
    if (!encode(&o, 0)) return in_lua(L, 1);
    s_last = o.n;
    lua_pushlstring(L, o.at, o.n);
    return 1;
}

/* ------------------------------------------------------------------ decode */
typedef struct { lua_State *L; const char *p, *end; } In;  // the text has a 0 at `end`
static void blank(In *in) {
    while (*in->p == ' ' || *in->p == '\t' || *in->p == '\r' || *in->p == '\n') in->p++;
}
static int hex4(const char *p) {
    int v = 0;
    for (int i = 0; i < 4; i++) {
        char c = p[i];
        int d = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
        if (d < 0) return -1;
        v = v << 4 | d;
    }
    return v;
}
static bool decode_string(In *in) {  // in->p at the '"'; pushes the string
    const char *s = in->p + 1, *q = memchr(s, '"', (size_t)(in->end - s));
    if (!q) return false;
    if (!memchr(s, '\\', (size_t)(q - s))) {
        lua_pushlstring(in->L, s, (size_t)(q - s));
        in->p = q + 1;
        return true;
    }
    for (q = s; *q != '"'; q++) {  // the end: an escaped quote does not count
        if (q >= in->end || (*q == '\\' && ++q >= in->end)) return false;
    }
    luaL_Buffer b;
    char *start = luaL_buffinitsize(in->L, &b, (size_t)(q - s)), *o = start;  // never longer than the escaped text
    bool ok = true;
    while (s < q) {
        if (*s != '\\') { *o++ = *s++; continue; }
        char e = s[1];
        s += 2;
        switch (e) {
            case 'b': *o++ = '\b'; break;
            case 'f': *o++ = '\f'; break;
            case 'n': *o++ = '\n'; break;
            case 'r': *o++ = '\r'; break;
            case 't': *o++ = '\t'; break;
            case 'u': {
                int c = q - s >= 4 ? hex4(s) : -1;
                if (c < 0) { ok = false, s = q; break; }
                s += 4;
                if (c < 0x80) *o++ = (char)c;
                else if (c < 0x800) *o++ = (char)(0xc0 | c >> 6), *o++ = (char)(0x80 | (c & 63));
                else *o++ = (char)(0xe0 | c >> 12), *o++ = (char)(0x80 | (c >> 6 & 63)), *o++ = (char)(0x80 | (c & 63));
                break;
            }
            default: *o++ = e;
        }
    }
    luaL_pushresultsize(&b, (size_t)(o - start));
    in->p = q + 1;
    return ok;
}
static bool digit(char c) { return c >= '0' && c <= '9'; }
static bool decode_number(In *in) {
    const char *s = in->p, *p = s;  // "^-?%d+%.?%d*[eE]?[-+]?%d*"
    if (*p == '-') p++;
    const char *d = p;
    lua_Integer v = 0;
    while (digit(*p)) v = p - d < 18 ? v * 10 + (*p - '0') : 0, p++;
    if (p == d) return false;
    if (p - d <= 18 && *p != '.' && *p != 'e' && *p != 'E' && *p != '-' && *p != '+') {
        lua_pushinteger(in->L, *s == '-' ? -v : v);
        in->p = p;
        return true;
    }
    if (*p == '.') p++;
    while (digit(*p)) p++;
    if (*p == 'e' || *p == 'E') p++;
    if (*p == '-' || *p == '+') p++;
    while (digit(*p)) p++;
    char b[64];
    size_t n = (size_t)(p - s);
    if (n >= sizeof b) return false;
    memcpy(b, s, n);
    b[n] = 0;
    if (lua_stringtonumber(in->L, b) != n + 1) return false;
    lua_Integer i;
    if (!lua_isinteger(in->L, -1) && lua_numbertointeger(lua_tonumber(in->L, -1), &i) && (lua_Number)i == lua_tonumber(in->L, -1)) {
        lua_pop(in->L, 1);  // math.tointeger
        lua_pushinteger(in->L, i);
    }
    in->p = p;
    return true;
}
static bool word(In *in, const char *w, size_t n) {
    if ((size_t)(in->end - in->p) < n || memcmp(in->p, w, n)) return false;
    in->p += n;
    return true;
}
static bool decode(In *in, int depth) {  // pushes the value; false: for the Lua version (any stack)
    lua_State *L = in->L;
    blank(in);
    switch (*in->p) {
        case '{':
            if (depth > kMaxDepth) return false;
            luaL_checkstack(L, 8, "json.decode");
            lua_createtable(L, 0, 0);
            in->p++, blank(in);
            if (*in->p == '}') return in->p++, true;
            for (;;) {
                blank(in);
                if (*in->p != '"' || !decode_string(in)) return false;
                blank(in);
                if (*in->p != ':') return false;
                in->p++;
                if (!decode(in, depth + 1)) return false;
                lua_rawset(L, -3);
                blank(in);
                char c = *in->p;
                if (c != ',' && c != '}') return false;
                in->p++;
                if (c == '}') return true;
            }
        case '[': {
            if (depth > kMaxDepth) return false;
            luaL_checkstack(L, 8, "json.decode");
            lua_createtable(L, 0, 0);
            in->p++, blank(in);
            if (*in->p == ']') return in->p++, true;
            for (lua_Integer n = 1;;) {
                if (!decode(in, depth + 1)) return false;
                if (lua_isnil(L, -1)) lua_pop(L, 1);  // t[#t + 1] = nil: the next value takes the place
                else lua_rawseti(L, -2, n++);
                blank(in);
                char c = *in->p;
                if (c != ',' && c != ']') return false;
                in->p++;
                if (c == ']') return true;
            }
        }
        case '"': return decode_string(in);
        case 't': if (!word(in, "true", 4)) return false; lua_pushboolean(L, 1); return true;
        case 'f': if (!word(in, "false", 5)) return false; lua_pushboolean(L, 0); return true;
        case 'n': if (!word(in, "null", 4)) return false; lua_pushnil(L); return true;
        default: return decode_number(in);
    }
}
static int j_decode(lua_State *L) {
    lua_settop(L, 1);
    if (lua_type(L, 1) != LUA_TSTRING) return in_lua(L, 1);
    size_t n;
    const char *s = lua_tolstring(L, 1, &n);
    In in = {L, s, s + n};
    return decode(&in, 0) ? 1 : in_lua(L, 1);
}

/* core.json_open(encode, decode), the Lua versions: gives the C ones */
int json_open(lua_State *L) {
    luaL_checktype(L, 1, LUA_TFUNCTION);
    luaL_checktype(L, 2, LUA_TFUNCTION);
    lua_settop(L, 2);
    lua_pushvalue(L, 1);
    lua_pushcclosure(L, j_encode, 1);
    lua_pushvalue(L, 2);
    lua_pushcclosure(L, j_decode, 1);
    return 2;
}
