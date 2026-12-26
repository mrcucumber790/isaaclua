/* Mod resources: like on PC, files in rom:/mods/<mod>/resources/ (and resources-dlc3/, which wins) replace or
 * add to the game's own.
 *
 * Every file the game opens goes through KAGE::Filesys::IContentManager::GetMountedFilePath(path),
 * which maps a game path ("gfx/foo.pcx") to the real one through the prebuilt romfs index
 * (kage_mount_points.dat) and returns it new[]-allocated, or NULL. We hook it: mod files are found
 * in our own index of the mods' resources/ folders (built at boot), and absolute paths into a mod
 * folder ("rom:/mods/eid/main.lua/../resources/font/x.fnt", as EID builds them) are normalised and
 * used as they are. Everything else goes to the game's lookup unchanged. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "isaaclua.h"
#include "nn.h"

void *_Znam(size_t);

typedef struct {
    char *rel;  // lowercase, '/' separated, relative to resources/
    char *real; // full path with the file's own case
    bool off;   // its mod was switched off in the Mods menu (left out of the hash)
} ModFile;

static ModFile *s_files;
static size_t s_count, s_cap;
static u32 *s_hash;  // open addressing, 1 + index into s_files
static size_t s_hash_cap;

static u32 djb2(const char *s) {
    u32 h = 5381;
    while (*s) h = h * 33 + (u8)*s++;
    return h;
}

static char lower(char c) { return c >= 'A' && c <= 'Z' ? (char)(c + 32) : c; }

/* backslashes -> '/', empty and "." segments dropped, "dir/.." removed. out must hold strlen(in) + 1. */
static void normalise(const char *in, char *out) {
    enum { kMaxSegs = 64 };
    const char *seg[kMaxSegs];
    size_t len[kMaxSegs];
    int ns = 0;
    for (const char *p = in; *p;) {
        const char *s = p;
        while (*p && *p != '/' && *p != '\\') p++;
        size_t l = (size_t)(p - s);
        if (*p) p++;
        if (l == 0 || (l == 1 && s[0] == '.')) continue;
        if (l == 2 && s[0] == '.' && s[1] == '.' && ns > 0 && seg[ns - 1][len[ns - 1] - 1] != ':' &&
            !(len[ns - 1] == 2 && seg[ns - 1][0] == '.' && seg[ns - 1][1] == '.')) {
            ns--;
            continue;
        }
        if (ns == kMaxSegs) break;
        seg[ns] = s, len[ns] = l, ns++;
    }
    size_t n = 0;
    if (in[0] == '/' || in[0] == '\\') out[n++] = '/';
    for (int i = 0; i < ns; i++) {
        if (i) out[n++] = '/';
        memcpy(out + n, seg[i], len[i]);
        n += len[i];
    }
    out[n] = 0;
}

/* nn::fs aborts the whole game on a path it cannot parse (no mount name, like Lua's "./x.so", or an
 * unmounted one such as "sdmc:/"), so every path we open goes through this: normalised into out
 * (cap bytes) and only under rom:/, else NULL. */
const char *modfs_safe_path(const char *in, char *out, size_t cap) {
    size_t n = strlen(in);
    if (n == 0 || n + 1 > cap) return NULL;
    normalise(in, out);
    if (strncmp(out, "rom:/", 5) != 0 || strlen(out) >= 0x300) return NULL;
    for (const char *c = out + 5; *c; c++)
        if (*c == ':' || (unsigned char)*c < 0x20) return NULL;
    return out;
}

static char *dupstr(const char *s) {
    size_t n = strlen(s) + 1;
    char *r = (char *)malloc(n);
    if (r) memcpy(r, s, n);
    return r;
}

static void add_file(const char *rel, const char *real) {
    if (s_count == s_cap) {
        s_cap = s_cap ? s_cap * 2 : 64;
        s_files = (ModFile *)realloc(s_files, s_cap * sizeof *s_files);
    }
    ModFile *f = &s_files[s_count++];
    f->rel = dupstr(rel);
    for (char *c = f->rel; *c; c++) *c = lower(*c);
    f->real = dupstr(real);
    f->off = false;
}

static void build_hash(size_t from) {  // the files from here on are new (0: all anew)
    if (!s_hash || s_hash_cap < s_count * 2 || !from) {
        free(s_hash);
        s_hash_cap = 16;
        while (s_hash_cap < s_count * 2) s_hash_cap *= 2;
        s_hash = (u32 *)calloc(s_hash_cap, sizeof *s_hash);
        from = 0;
    }
    for (size_t i = from; i < s_count; i++) {
        if (s_files[i].off) continue;
        size_t h = djb2(s_files[i].rel) & (s_hash_cap - 1);
        while (s_hash[h]) {
            if (strcmp(s_files[s_hash[h] - 1].rel, s_files[i].rel) == 0) break;  // first mod wins
            h = (h + 1) & (s_hash_cap - 1);
        }
        if (!s_hash[h]) s_hash[h] = (u32)i + 1;
    }
}

static const ModFile *find(const char *rel_lower) {
    if (!s_hash) return NULL;
    size_t h = djb2(rel_lower) & (s_hash_cap - 1);
    while (s_hash[h]) {
        const ModFile *f = &s_files[s_hash[h] - 1];
        if (strcmp(f->rel, rel_lower) == 0) return f;
        h = (h + 1) & (s_hash_cap - 1);
    }
    return NULL;
}

/* The folders below rom:/mods/ as they were read once: rom:/ does not change while the game runs, and each look costs a call
 * into the system's file service. require() asks for a module in every mod in turn, and before this each miss was an open that
 * failed plus the folders on the way read again, an entry at a time (39 mods: 1100 times over at the start). */
typedef struct {
    char *path;   // full path, no trailing '/'
    char *names;  // for each entry 'd' (folder) or 'f', its name, 0
    u32 count;
} Listing;
static Listing *s_dirs;
static size_t s_ndirs, s_dirs_cap;
static u32 *s_dirs_hash;  // open addressing, 1 + index into s_dirs
static size_t s_dirs_hash_cap;
static bool s_dirs_busy;  // the game opens files on other threads too: whoever comes second reads for itself instead of waiting

static bool read_dir(const char *dir, Listing *out) {  // a folder that is not there: no entries
    char safe[1024];
    out->names = NULL, out->count = 0;
    if (!modfs_safe_path(dir, safe, sizeof safe)) return true;
    nnfs_DirectoryHandle d;
    if (nnfs_OpenDirectory(&d, safe, NNFS_DIR_DIRECTORIES | NNFS_DIR_FILES) != 0) return true;
    enum { kBatch = 48 };
    nnfs_DirectoryEntry *ents = (nnfs_DirectoryEntry *)malloc(kBatch * sizeof *ents);
    size_t len = 0, cap = 0;
    bool ok = ents != NULL;
    s64 n = 0;
    while (ok && nnfs_ReadDirectory(&n, ents, d, kBatch) == 0 && n > 0)
        for (s64 i = 0; ok && i < n; i++) {
            size_t l = strlen(ents[i].name) + 1;
            if (len + l + 1 > cap) {
                cap = (len + l + 1) * 2;
                char *m = (char *)realloc(out->names, cap);
                if (!m) { ok = false; break; }
                out->names = m;
            }
            out->names[len] = ents[i].type == 0 ? 'd' : 'f';
            memcpy(out->names + len + 1, ents[i].name, l);
            len += l + 1, out->count++;
        }
    nnfs_CloseDirectory(d);
    free(ents);
    if (!ok) free(out->names), out->names = NULL, out->count = 0;
    return ok;
}
/* the folder's listing: kept (hold s_dirs_busy), NULL without memory */
static const Listing *dir_listing(const char *dir) {
    size_t h = djb2(dir);
    if (s_dirs_hash_cap)
        for (size_t k = h & (s_dirs_hash_cap - 1); s_dirs_hash[k]; k = (k + 1) & (s_dirs_hash_cap - 1))
            if (strcmp(s_dirs[s_dirs_hash[k] - 1].path, dir) == 0) return &s_dirs[s_dirs_hash[k] - 1];
    if (s_ndirs == s_dirs_cap) {
        size_t cap = s_dirs_cap ? s_dirs_cap * 2 : 128;
        Listing *m = (Listing *)realloc(s_dirs, cap * sizeof *m);
        if (!m) return NULL;
        s_dirs = m;
        u32 *t = (u32 *)calloc(cap * 2, sizeof *t);
        if (!t) return NULL;
        for (size_t i = 0; i < s_ndirs; i++) {
            size_t k = djb2(s_dirs[i].path) & (cap * 2 - 1);
            while (t[k]) k = (k + 1) & (cap * 2 - 1);
            t[k] = (u32)i + 1;
        }
        free(s_dirs_hash);
        s_dirs_hash = t, s_dirs_hash_cap = cap * 2, s_dirs_cap = cap;
    }
    Listing *l = &s_dirs[s_ndirs];
    if (!(l->path = dupstr(dir))) return NULL;
    if (!read_dir(dir, l)) {
        free(l->path);
        return NULL;
    }
    size_t k = h & (s_dirs_hash_cap - 1);
    while (s_dirs_hash[k]) k = (k + 1) & (s_dirs_hash_cap - 1);
    s_dirs_hash[k] = (u32)++s_ndirs;
    return l;
}
static bool eq_ci(const char *a, const char *b) {
    for (; *a && *b; a++, b++)
        if (lower(*a) != lower(*b)) return false;
    return !*a && !*b;
}
/* the entry `name` of a listing, its own spelling first, else in any case (PC's file system ignores case) */
static const char *in_listing(const Listing *l, const char *name, bool folder) {
    const char *ci = NULL, *e = l->names;
    for (u32 i = 0; i < l->count; i++, e += strlen(e) + 1) {
        if (*e != (folder ? 'd' : 'f')) continue;
        if (strcmp(e + 1, name) == 0) return e + 1;
        if (!ci && eq_ci(e + 1, name)) ci = e + 1;
    }
    return ci;
}
/* A file or folder below rom:/mods/ (`path` normalised) in any case: the game asks for "content/gfx/CharacterMenu.anm2", the mod
 * ships "charactermenu.anm2". out = its real path, or false. */
static bool find_ci(const char *path, bool folder, char *out, size_t cap) {
    if (strncmp(path, "rom:/mods/", 10) != 0 || cap < 16) return false;
    bool mine = !__atomic_exchange_n(&s_dirs_busy, true, __ATOMIC_ACQUIRE), ok = path[10] != 0;
    memcpy(out, "rom:/mods", 10);
    size_t o = 9;
    for (const char *p = path + 10; ok && *p;) {
        const char *q = strchr(p, '/');
        size_t l = q ? (size_t)(q - p) : strlen(p);
        char seg[300];
        if (l >= sizeof seg) { ok = false; break; }
        memcpy(seg, p, l);
        seg[l] = 0;
        Listing own = {0};
        const Listing *d = mine ? dir_listing(out) : read_dir(out, &own) ? &own : NULL;
        const char *e = d ? in_listing(d, seg, q ? true : folder) : NULL;
        if (!e || o + strlen(e) + 2 > cap) ok = false;
        else o += (size_t)snprintf(out + o, cap - o, "/%s", e);
        free(own.names);
        p = q ? q + 1 : p + l;
    }
    if (mine) __atomic_store_n(&s_dirs_busy, false, __ATOMIC_RELEASE);
    return ok;
}
/* a file of a mod by the path a mod's Lua gives, for fopen and require() */
bool modfs_find(const char *path, char *out, size_t cap) {
    char n[1024];
    if (strlen(path) >= sizeof n) return false;
    normalise(path, n);
    return find_ci(n, false, out, cap);
}

/* depth-first walk of dir (full path, no trailing '/'); rel = path below resources/ so far */
static void scan(const char *dir, const char *rel, int depth) {
    char safe[1024];
    if (depth > 12 || !modfs_safe_path(dir, safe, sizeof safe)) return;
    nnfs_DirectoryHandle d;
    if (nnfs_OpenDirectory(&d, safe, NNFS_DIR_DIRECTORIES | NNFS_DIR_FILES) != 0) return;
    enum { kBatch = 32 };
    nnfs_DirectoryEntry *ents = (nnfs_DirectoryEntry *)malloc(kBatch * sizeof *ents);
    size_t total = 0, cap = 0;
    nnfs_DirectoryEntry *all = NULL;
    s64 n = 0;
    while (ents && nnfs_ReadDirectory(&n, ents, d, kBatch) == 0 && n > 0) {  // read all before recursing
        if (total + (size_t)n > cap) {
            cap = (total + (size_t)n) * 2;
            all = (nnfs_DirectoryEntry *)realloc(all, cap * sizeof *all);
        }
        memcpy(all + total, ents, (size_t)n * sizeof *ents);
        total += (size_t)n;
    }
    nnfs_CloseDirectory(d);
    free(ents);
    char path[800], sub[600];
    for (size_t i = 0; i < total; i++) {
        snprintf(path, sizeof path, "%s/%s", dir, all[i].name);
        snprintf(sub, sizeof sub, "%s%s%s", rel, *rel ? "/" : "", all[i].name);
        if (all[i].type == 0) scan(path, sub, depth + 1);
        else add_file(sub, path);
    }
    free(all);
}

void modfs_add_mod(const char *mod_dir) {  // "rom:/mods/<name>/"
    char dir[700];
    size_t before = s_count;
    /* as on PC Repentance: resources-dlc3/ first (the first file of a path wins), then resources/ */
    static const char *const kSub[] = {"resources-dlc3", "resources"};
    for (int i = 0; i < 2; i++) {
        char want[700];
        snprintf(want, sizeof want, "%s%s", mod_dir, kSub[i]);
        if (find_ci(want, true, dir, sizeof dir)) scan(dir, "", 0);  // ("Resources/" too)
    }
    if (s_count != before) build_hash(before);
}

/* the Mods menu switched a mod while the game runs: its files stop (or start) replacing the game's for what
 * is loaded from now on (the game keeps what it already read, as sprites in its caches). A mod first switched
 * on now is scanned now; its files come after the mods scanned at the start. */
void modfs_set_mod_off(const char *mod_dir, bool off) {
    size_t n = strlen(mod_dir), found = 0;
    for (size_t i = 0; i < s_count; i++)
        if (strncmp(s_files[i].real, mod_dir, n) == 0) s_files[i].off = off, found++;
    if (!found && !off) modfs_add_mod(mod_dir);
    else build_hash(0);
}

/* forget every mod's files (the switches became known after the first scan: modfs_add_mod again for the mods on) */
void modfs_reset(void) {
    for (size_t i = 0; i < s_count; i++) free(s_files[i].rel), free(s_files[i].real);
    s_count = 0;
    free(s_hash);
    s_hash = NULL, s_hash_cap = 0;
}
size_t modfs_count(void) { return s_count; }

static bool file_exists(const char *path) {
    char safe[1024];
    nnfs_FileHandle f;
    if (!modfs_safe_path(path, safe, sizeof safe) || nnfs_OpenFile(&f, safe, NNFS_OPEN_READ) != 0) return false;
    nnfs_CloseFile(f);
    return true;
}

static char *game_dup(const char *s) {  // new[] copy: the game frees the result with delete[]
    size_t n = strlen(s) + 1;
    char *r = (char *)_Znam(n);
    memcpy(r, s, n);
    return r;
}

/* the real path of a mod file for the game path p, or NULL (then the game looks it up itself) */
/* our own anm2 for the main menu (main.c menu_anm2_write): a game path to a file in the save data */
static const char kMenuAnm2Path[] = "gfx/ui/main menu/isaaclua_menu.anm2";
static const char *s_menu_anm2;
void modfs_set_menu_anm2(const char *real) { s_menu_anm2 = real; }

const char *modfs_resolve(const char *p, char *buf, size_t cap) {
    size_t n = strlen(p);
    if (n == 0 || n + 1 > cap) return NULL;
    normalise(p, buf);
    if (s_menu_anm2 && (eq_ci(buf, kMenuAnm2Path) || (strncmp(buf, "resources/", 10) == 0 && eq_ci(buf + 10, kMenuAnm2Path))))
        return s_menu_anm2;
    if (strncmp(buf, "rom:/mods/", 10) == 0) {
        if (file_exists(buf)) return buf;
        char real[1024];
        if (!find_ci(buf, false, real, sizeof real) || strlen(real) + 1 > cap) return NULL;
        return strcpy(buf, real);
    }
    if (!s_count) return NULL;
    for (char *c = buf; *c; c++) *c = lower(*c);
    const char *rel = buf;
    if (strncmp(rel, "resources/", 10) == 0) rel += 10;
    const ModFile *f = find(rel);
    return f ? f->real : NULL;
}

typedef char *(*GetMountedFn)(void *cm, const char *path);
static GetMountedFn s_orig_mounted;

#ifdef ISAACLUA_DEBUG
enum { kMiss = 32 };
static char s_miss[kMiss][256];
static u8 s_miss_ready[kMiss];
static unsigned s_miss_w, s_miss_r;
const char *modfs_take_missing(void) {  // main thread: the next missing path, or NULL
    unsigned i = s_miss_r % kMiss;
    if (!__atomic_load_n(&s_miss_ready[i], __ATOMIC_ACQUIRE)) return NULL;
    static char out[256];
    memcpy(out, s_miss[i], sizeof out);
    __atomic_store_n(&s_miss_ready[i], 0, __ATOMIC_RELAXED);
    s_miss_r++;
    return out;
}
#endif
static char *hk_get_mounted(void *cm, const char *path) {
    if (path) {
        char buf[1024];
        const char *r = modfs_resolve(path, buf, sizeof buf);
        if (r) return game_dup(r);
    }
#ifdef ISAACLUA_DEBUG
    /* the debug build: a file neither a mod nor the game has (a sprite that stays empty, a sound that is
     * silent) goes to errors.log and autotest.log. Files can be opened off the main thread: the path waits
     * here until modfs_take_missing (main thread). */
    char *r = s_orig_mounted(cm, path);
    if (!r && path) {
        unsigned i = __atomic_fetch_add(&s_miss_w, 1, __ATOMIC_RELAXED) % kMiss;
        snprintf(s_miss[i], sizeof s_miss[i], "%s", path);
        __atomic_store_n(&s_miss_ready[i], 1, __ATOMIC_RELEASE);
    }
    return r;
#else
    return s_orig_mounted(cm, path);
#endif
}

void *modfs_hook(void *orig) {  // returns our hook; orig = what the GOT slot held
    s_orig_mounted = (GetMountedFn)orig;
    return (void *)hk_get_mounted;
}
