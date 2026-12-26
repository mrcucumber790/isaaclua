/* ------------------------------------------------------------ isaac-repplus: the special daily runs of Repentance+
 *
 * Included after src/repplus_daily.inc. Christmas (25 December, seed effect 54) is a mode of its own in REP+ 1.9.7.22: presents
 * (894.0-5) lie in the rooms of a floor, are carried to the tree of the first room (960.10) and give stats, all six give an item;
 * Isaac does not die in the Cathedral, he calls Krampus and wants a present. This file holds what Lua cannot do (the AI of a present
 * runs in four callbacks, saving it with the room, lifting it, the sums inside EvaluateItems); src/repplus_days.lua has the rest.
 * Addresses of 1.9.7.22: present 0x55bd10, tree 0x55b0d0, Isaac 0x46ce9f / 0x4696fb, placement 0x752f6f, stats 0x771c40. */

enum {
    DAY_XMAS = 54, DAY_CRIME = 80, /* eSeedEffect; 1.7.9b knows neither, so nothing but this code reads them */
    XM_PRESENT = 894, XM_ISAAC_DONE = 99, CR_CAR = 965,
    RD_SEED_EFFECTS = 0xe8, /* DailyChallenge: std::vector<eSeedEffect>, StartDailyChallenge adds them to Seeds */
    XM_AI_INIT = 0, XM_AI_FREE = 3, XM_AI_GIVEN = 0x10,
    kNpc_State = 0xb70, kNpc_Phase = 0xb80, kNpc_Other = 0xb90, kNpc_CollResult = 0xb98, kNpc_Height = 0xbe0, kNpc_Fall = 0xbe4,
    kNpc_I1 = 0xbf0, kNpc_I2 = 0xbf4, kNpc_Splat = 0x1068, kNpc_Immortal = 0x384,
    kEntX_Flags = 0x1b8, kEntX_Visible = 0x1c1, kEntX_Dead = 0x1c3, kEntX_GridColl = 0x1e0, kEntX_Coll = 0x1e4, kEntX_Target = 0x308,
    kEntX_Pos = 0x310, kEntX_Offset = 0x324, kEntX_Vel = 0x334, kEntX_Friction = 0x340, kEntX_Hp = 0x354, kEntX_TimeScale = 0x370,
    kEntX_Rng = 0x3d8, kEntX_Seed = 0x3e8, kEntX_Parent = 0x390, kEntX_Spawner = 0x3a8,
    kEntX_Hits = 8, kEntX_HitSum = 0x20, kEntX_HitFlags = 0x28, /* damage of this frame: vector of 0x40-byte entries, sum, flags */
    kSave_Champion = 0x18, kSave_Hp = 0x44, kSave_Pos = 0x28, kSave_Seed = 0x34, kSave_Rng = 0x38, kDesc_Saved = 0x90,
    kPl_Held = 0x17a0,
    DAY_SEEDS = 0x25d40, /* Game: Seeds */
};
#define XM_HELD (1ull << 57)
#define XM_THROWN (1ull << 58)
#define XM_LIFTED (1ull << 37) /* set with HELD on a poop */
#define XM_WAS_GIVEN (1ull << 42) /* from the saved room: it lies under the tree already */
#define XM_SITE_SOUL_LOCKET 0x280c64u /* EvaluateItems: HasCollectible(686), the sums of the six stats at x29 - 0x60 */
#define DAY_FN_PLAY_MUSIC 0x451834u /* Room::PlayMusic */
#define DAY_FN_PLAY_MUSIC_END 0x451ef8u
#define XM_FN_PUSH_SAVED 0x459264u /* std::vector<EntitySaveState>::push_back */

static struct {
    bool ready, new_level;
    int given[6];
    int music[4]; /* day_track */
    bool boss_music;
    bool police; /* the enemy being made is a policeman */
} s_day;
static bool (*s_day_should_save)(int, u32, u32, int, bool);
static bool (*s_day_save)(void *, u8 *, u8 *, bool);
static void (*s_day_restore)(void *, u8 *, const u8 *);
static bool (*s_day_hold)(void *, void *);
static void (*s_day_throw)(void *, const Vector2 *);
static void (*s_day_ai)(void *);
static void (*s_day_level_init)(void *);
static void (*s_day_set_stage)(void *, int, int);
static void (*s_day_level_stats)(void *);
static void (*s_day_play_sound)(void *, int, float, int, bool, float);
static void (*s_day_set_frame)(void *, const char *, int);
static bool (*s_day_active_enemy)(const void *, bool);
static void (*s_day_boss_death)(void *, void *);
static void *(*s_day_spawn)(void *, u32, u32, const Vector2 *, const Vector2 *, void *, u32, u32, u32);

static bool day_effect(int effect) {
    const u8 *g = game_ptr();
    if (!RP.on || !s_day.ready || !g) return false;
    /* std::set<eSeedEffect>, root = left child of the end node (native.c c_seed_effect) */
    const u8 *n = *(u8 *const *)(g + DAY_SEEDS + 0x60);
    while (n) {
        int v = *(const int *)(n + 0x1c);
        if (v == effect) return true;
        n = *(u8 *const *)(n + (effect < v ? 0 : 8));
    }
    return false;
}

static const char *day_str(const void *str, size_t *n) { /* std::string, libc++ */
    const RpStdStr *l = str;
    bool is_long = *(const u8 *)str & 1;
    *n = is_long ? l->size : *(const u8 *)str >> 1;
    return is_long ? l->data : (const char *)str + 1;
}
static int day_menu(void); /* today's title screen: 0, DAY_XMAS, DAY_CRIME */

/* ---- the look: the game's own drawings with a Christmas version. An animation or a picture is asked for by its file name, so the
 * other name is all it takes, and each keeps its own copy in the caches. Files: resources/gfx/promo/xmas of the mod, laid out as the
 * game's own (names in lower case). */
static bool day_ends(const char *path, size_t n, const char *low) { /* `path` (n long, no extension) ends with `low`, in any case */
    size_t m = strlen(low);
    if (n < m || (n > m && path[n - m - 1] != '/')) return false;
    for (path += n - m; *low; path++, low++)
        if ((*path >= 'A' && *path <= 'Z' ? *path | 32 : *path) != *low) return false;
    return true;
}

/* a picture as the game asks for it, "gfx/....pcx" (isaaclua_png_redirect goes on from here) */
static const char *day_image(const char *path, char *buf, size_t cap) {
    static const char *const kOther[][2] = { /* with another name than the original */
        {"familiar_127_pointyrib", "familiar/familiar_127_pointycandycane"}, {"familiar_minisaac", "familiar/familiar_minisaac_elf"},
        {"familiar_436_milk", "familiar/familiar_436_eggnog"}, {"familiar_other_82_lilchest", "familiar/familiar_other_82_stocking"},
        {"collectibles_150_toughlove", "items/collectibles/collectibles_150_xmaslove"},
        {"collectibles_362_lilchest", "items/collectibles/collectibles_362_stocking"},
        {"collectibles_436_milk", "items/collectibles/collectibles_436_eggnog"},
        {"collectibles_530_deathslist", "items/collectibles/collectibles_530_naughtylist"},
        {"collectibles_544_pointyrib", "items/collectibles/collectibles_544_pointycandycane"},
        {"collectibles_658_giantcell", "items/collectibles/collectibles_658_northpole"}};
    size_t n = path ? strlen(path) : 0;
    if (n < 9 || n > 200 || memcmp(path, "gfx/", 4) || path[n - 4] != '.') return path;
    n -= 4;
    bool title = day_ends(path, n, "ui/main menu/titlemenu") || day_ends(path, n, "ui/main menu/titlemenu_2"),
         logo = day_ends(path, n, "ui/main menu/logo");
    if (title || logo) {
        int menu = day_menu();
        if (menu == DAY_CRIME && logo) return "gfx/promo/crime/ui/title_logo.pcx";
        if (menu != DAY_XMAS) return path;
    } else if (!day_effect(DAY_XMAS)) return path;
    for (size_t i = 0; i < sizeof kOther / sizeof *kOther; i++)
        if (day_ends(path, n, kOther[i][0])) {
            snprintf(buf, cap, "gfx/promo/xmas/%s.pcx", kOther[i][1]);
            return buf;
        }
    if (strstr(path, "promo/") || strstr(path, "grid_poop") || day_ends(path, n, "controls")) return path; /* chosen by code */
    char file[256], tmp[1024];
    int m = snprintf(file, sizeof file, "gfx/promo/xmas/%.*s", (int)(n - 4), path + 4);
    for (char *c = file; *c; c++)
        if (*c >= 'A' && *c <= 'Z') *c |= 32;
    memcpy(file + m, ".png", 5);
    if (!modfs_resolve(file, tmp, sizeof tmp)) return path;
    snprintf(buf, cap, "%.*s.pcx", m, file);
    return buf;
}

/* the crime day's police (0x6c6cd0): the enemy's own animation with a cap on, where there is one */
static const char *day_police(const char *path, size_t n) {
    static char file[160];
    char tmp[1024];
    size_t at = n;
    while (at && path[at - 1] != '/') at--;
    int m = snprintf(file, sizeof file, "gfx/promo/crime/police_sprites/%.*s", (int)(n - at), path + at);
    if (m >= (int)sizeof file) return NULL;
    for (char *c = file; *c; c++)
        if (*c >= 'A' && *c <= 'Z') *c |= 32;
    return modfs_resolve(file, tmp, sizeof tmp) ? file : NULL;
}

/* ANM2::Load (rp_hk_anm_load): snowballs for tears, baubles for Christmas Love's teeth, and what is left of both */
static const char *day_anm(const void *str) {
    static const char *const kOther[][2] = {
        {"002.000_tear.anm2", "gfx/promo/xmas/002.000_snowball tear.anm2"}, {"002.002_tooth tear.anm2", "gfx/promo/xmas/002.002_ornament tear.anm2"},
        {"1000.012_tear poofa.anm2", "gfx/promo/xmas/1000.207_snowball poof.anm2"}, {"1000.013_tear poofb.anm2", "gfx/promo/xmas/1000.207_snowball poof.anm2"},
        {"1000.035_tooth particle.anm2", "gfx/promo/xmas/1000.208_ornament particle.anm2"}};
    size_t n;
    const char *path = day_str(str, &n);
    if (day_ends(path, n, "main menu/titlemenu.anm2")) return day_menu() == DAY_XMAS ? "gfx/ui/main menu/repplus_xmas_title.anm2" : NULL;
    if (s_day.police && path) return day_police(path, n);
    if (!day_effect(DAY_XMAS)) return NULL;
    for (size_t i = 0; path && i < sizeof kOther / sizeof *kOther; i++)
        if (day_ends(path, n, kOther[i][0])) return kOther[i][1];
    return NULL;
}

/* Init of a daily: the seed effects 1.7.9b does not have */
static void day_seed_effects(u8 *dc, int special) {
    int effect = special == 19 ? DAY_XMAS : special == 53 ? DAY_CRIME : 0;
    int **v = (int **)(dc + RD_SEED_EFFECTS);
    if (!effect || !s_day.ready) return;
    size_t n = v[0] ? (size_t)(v[1] - v[0]) : 0;
    for (size_t i = 0; i < n; i++)
        if (v[0][i] == effect) return;
    if (v[1] == v[2]) { /* full: the game frees the old block with its own allocator, so it is only left behind if there was one */
        int *b = nn_new((n + 1) * sizeof *b);
        for (size_t i = 0; i < n; i++) b[i] = v[0][i];
        v[0] = b, v[1] = b + n, v[2] = b + n + 1;
    }
    *v[1]++ = effect;
}

#define EF(e, o) (*(float *)((u8 *)(e) + (o)))
#define EI(e, o) (*(int *)((u8 *)(e) + (o)))
#define EQ(e, o) (*(u64 *)((u8 *)(e) + (o)))
#define EP(e, o) (*(u8 **)((u8 *)(e) + (o)))

/* TryHoldEntity and ThrowHeldEntity know of the things an NPC can be only the poops (245); a present is lifted like one */
static bool xm_as_poop(u8 *e) {
    if (!e || EI(e, kEnt_Type) != XM_PRESENT) return false;
    EI(e, kEnt_Type) = 245;
    return true;
}
static bool day_hk_hold(void *player, void *ent) {
    bool present = xm_as_poop(ent), r = s_day_hold(player, ent);
    if (present) EI(ent, kEnt_Type) = XM_PRESENT;
    return r;
}
static void day_hk_throw(void *player, const Vector2 *vel) {
    u8 *held = EP(player, kPl_Held);
    bool present = xm_as_poop(held);
    s_day_throw(player, vel);
    if (present) EI(held, kEnt_Type) = XM_PRESENT;
}

static void xm_sound(u8 *e, int id) { s_day_play_sound(e, id, 1.0f, 2, false, 1.0f); }
static void xm_hurt(u8 *e, float amount, u8 *by) {
    struct { int type, variant, spawner_type, spawner_variant; float x, y, vx, vy; u32 flags; void *ent; } ref = {0};
    if (by) {
        ref.type = EI(by, kEnt_Type), ref.variant = EI(by, kEnt_Variant), ref.x = EF(by, kEntX_Pos), ref.y = EF(by, kEntX_Pos + 4);
        ref.vx = EF(by, kEntX_Vel), ref.vy = EF(by, kEntX_Vel + 4), ref.ent = by;
    }
    ((bool (*)(void *, float, u64, const void *, int))(*(void ***)e)[9])(e, amount, 0, &ref, by ? 30 : 0);
}

static void xm_collide(u8 *e) {
    u8 *o = EP(e, kNpc_Other);
    if (EI(e, kNpc_State) == XM_AI_GIVEN || !o) { EI(e, kNpc_CollResult) = 0; return; }
    if (EI(o, kEnt_Type) == 1) {
        if (EI(e, kNpc_I2) > 0 || (EQ(e, kEntX_Flags) & XM_THROWN)) EI(e, kNpc_I2) = 5;
        else if (day_hk_hold(o, e)) return;
        EI(e, kNpc_CollResult) = 0;
        return;
    }
    if (!s_day_active_enemy(o, false)) return;
    xm_hurt(e, 10.0f, NULL);
    if (!(EQ(e, kEntX_Flags) & XM_THROWN)) return;
    xm_hurt(o, 25.0f, EP(e, kEntX_Spawner) ? EP(e, kEntX_Spawner) : e);
    EF(o, kEntX_Vel) += EF(e, kEntX_Vel) * 0.5f, EF(o, kEntX_Vel + 4) += EF(e, kEntX_Vel + 4) * 0.5f;
}

/* before the hits of the frame are taken off: the flight, and at most 15 damage (35 of an explosion) every 15 frames */
static void xm_before_hits(u8 *e) {
    if (EQ(e, kEntX_Flags) & XM_THROWN) {
        float h = EF(e, kNpc_Height) + EF(e, kNpc_Fall) * EF(e, kEntX_TimeScale), fall = EF(e, kNpc_Fall) + 1.8f;
        EF(e, kNpc_Height) = h, EF(e, kNpc_Fall) = fall;
        EI(e, kEntX_GridColl) = h < -26.0f ? 3 : fall < -3.0f ? 6 : 5;
        if (h >= 0) {
            EQ(e, kEntX_Flags) &= ~XM_THROWN;
            xm_sound(e, 249);
            if (fall > 8.0f) xm_hurt(e, 10.0f, NULL);
            EF(e, kNpc_Height) = EF(e, kNpc_Fall) = h = 0;
            EI(e, kEntX_GridColl) = 5, EI(e, kEntX_Coll) = 4;
        }
        EF(e, kEntX_Offset) = h;
    }
    float sum = EF(e, kEntX_HitSum);
    if (!(sum > 0)) return;
    if (EI(e, kNpc_I1) > 0 || EI(e, kNpc_State) == XM_AI_GIVEN) {
        EP(e, kEntX_Hits + 8) = EP(e, kEntX_Hits);
        EF(e, kEntX_HitSum) = 0, EQ(e, kEntX_HitFlags) = 0;
        return;
    }
    if (((u8 *)e)[kNpc_Immortal]) return;
    u64 flags = EQ(e, kEntX_HitFlags) & ~(1ull << 25); /* DAMAGE_COUNTDOWN and the like do not scale it twice */
    EQ(e, kEntX_HitFlags) = flags;
    if (flags) {
        float cap = flags & 4 ? 35.0f : 15.0f;
        EF(e, kEntX_HitSum) = cap;
        for (u8 *h = EP(e, kEntX_Hits); h < EP(e, kEntX_Hits + 8); h += 0x40) *(float *)h *= cap / sum;
    }
    EI(e, kNpc_I1) = 15;
    xm_sound(e, 491), xm_sound(e, 500);
}

static void xm_update(u8 *e) {
    u64 *flags = &EQ(e, kEntX_Flags);
    if (e[kEntX_Dead]) {
        e[kEntX_Dead] = 0;
        ((VoidFn)(*(void ***)e)[11])(e); /* Remove */
        xm_sound(e, 462);
        if (!e[kNpc_Immortal]) {
            const Vector2 *pos = (const Vector2 *)(e + kEntX_Pos), still = {0, 0};
            s_day_spawn(game_ptr(), 5, 50, pos, &still, e, 0, (u32)EI(e, kEntX_Rng) ^ 0x5bd1e995u, 0);
        }
        return;
    }
    int state = EI(e, kNpc_State), kind = EI(e, kEnt_Variant);
    if (state == XM_AI_INIT) {
        EI(e, kNpc_State) = XM_AI_FREE;
        s_day_set_frame(e + kEnt_Sprite, "Idle1", kind);
        *flags = (*flags & ~4ull) | 0x250011ull | 0x200800000000ull;
        EI(e, kNpc_Splat) = 7;
        EF(e, kNpc_Height) = EF(e, kNpc_Fall) = 0;
        EI(e, kNpc_I1) = EI(e, kNpc_I2) = 0;
        if (EF(e, kEntX_Hp) >= 9999.0f) e[kNpc_Immortal] = 1;
        return; /* XM_WAS_GIVEN is read by the Lua part, which knows the tree */
    }
    if (state == XM_AI_FREE) {
        if (EI(e, kNpc_I1) > 0) EI(e, kNpc_I1)--;
        if (EI(e, kNpc_I2) > 0) EI(e, kNpc_I2)--;
        float hp = EF(e, kEntX_Hp);
        s_day_set_frame(e + kEnt_Sprite, hp <= 33.0f ? "Idle3" : hp <= 66.0f ? "Idle2" : "Idle1", kind);
        if (!(*flags & XM_THROWN)) EF(e, kEntX_Friction) *= 0.9f;
        return;
    }
    if (state != XM_AI_GIVEN) return;
    if (*flags & XM_THROWN) {
        *flags &= ~XM_THROWN;
        EF(e, kNpc_Height) = EF(e, kNpc_Fall) = EF(e, kEntX_Offset) = 0;
    }
    float *to = &EF(e, kEntX_Target);
    if (to[0] == 0 && to[1] == 0) to[0] = EF(e, kEntX_Pos), to[1] = EF(e, kEntX_Pos + 4);
    EF(e, kEntX_Friction) *= 0.85f;
    EI(e, kEntX_Coll) = 0;
    float x = (to[0] - EF(e, kEntX_Pos)) * 0.25f, y = (to[1] - EF(e, kEntX_Pos + 4)) * 0.25f, l = x * x + y * y;
    if (l > 196.0f) l = 14.0f / __builtin_sqrtf(l), x *= l, y *= l;
    EF(e, kEntX_Vel) = x, EF(e, kEntX_Vel + 4) = y;
}

/* Isaac of the Cathedral at 0 HP (0x46ce9f): he stays, as the player's own Isaac; Lua goes on from there */
static void xm_isaac_beaten(u8 *e) {
    u8 *g = game_ptr(), *room = EP(g, RP_ROOM);
    e[kEntX_Dead] = 0, e[kNpc_Immortal] = 1;
    EF(e, kEntX_Hp) = 0;
    EI(e, kEnt_SubType) = XM_ISAAC_DONE;
    EI(e, kNpc_I1) = 0, EI(e, kNpc_State) = 3;
    EQ(e, kEntX_Flags) |= 0x11;
    if (!e[kEntX_Visible]) {
        e[kEntX_Visible] = 1;
        EI(e, kEntX_Coll) = 4;
    }
    s_day_boss_death(room, e);
    EI(e, kNpc_Splat) |= 4;
}

static bool s_day_shop_greed; /* the crime day's room is a shop */
static void (*s_day_greed)(void *);
static void day_hk_greed(void *npc) { /* there Greed has a shotgun: src/repplus_crime.lua moves him */
    if (RP.on && s_day_shop_greed && !EI((u8 *)npc, kNpc_Phase) && day_effect(DAY_CRIME)) return;
    s_day_greed(npc);
}
static void day_hk_ai(void *npc) {
    u8 *e = npc;
    int type = EI(e, kEnt_Type);
    if (type == 960 && EI(e, kEnt_Variant) == 10 && RP.on) return; /* the Christmas tree: src/repplus_days.lua */
    if (type == CR_CAR && EI(e, kEnt_Variant) == 1 && RP.on) { /* the crime day's car: src/repplus_crime.lua */
        if (EI(e, kNpc_Phase) == 3) EI(e, kNpc_CollResult) = 0;
        return;
    }
    if (type != XM_PRESENT && type != 102) { s_day_ai(npc); return; }
    if (type == XM_PRESENT) {
        if (!RP.on || !s_day.ready) { s_day_ai(npc); return; }
        int phase = EI(e, kNpc_Phase);
        if (phase == 3) xm_collide(e);
        else if (phase == 1) xm_before_hits(e);
        else if (phase == 2) {
            if (EQ(e, kEntX_Flags) & XM_THROWN)
                EF(e, kEntX_Offset) = EF(e, kNpc_Height) + EF(e, kNpc_Fall) * EF(e, kEntX_TimeScale) * 0.5f;
        } else xm_update(e);
        return;
    }
    if (EI(e, kEnt_Variant) != 0 || !day_effect(DAY_XMAS)) { s_day_ai(npc); return; }
    if (EI(e, kEnt_SubType) == XM_ISAAC_DONE) { /* the fight is over for him */
        if (EI(e, kNpc_Phase) == 3) EI(e, kNpc_CollResult) = 0;
        e[kEntX_Dead] = 0;
        return;
    }
    if (EI(e, kNpc_Phase) == 0 && e[kEntX_Dead]) { xm_isaac_beaten(e); return; }
    s_day_ai(npc);
}

/* Room::PlayMusic (0x7f9f35: Basement, Isaac) and the music of a boss (0x82f130). The number of the track playing goes back to the
 * old one for PlayMusic, or it would start it again in every room. */
typedef void (*DayMusicFn)(void *, int);
typedef void (*DayMusicTimeFn)(void *, int, float);
typedef int (*DayMusicIdFn)(const void *);
static DayMusicFn s_day_music_play, s_day_music_queue;
static DayMusicTimeFn s_day_music_fade;
static DayMusicIdFn s_day_music_now, s_day_music_next;
static void (*s_day_boss_music)(void *);
static bool day_from_play_music(uintptr_t lr) { return lr - RP.base - DAY_FN_PLAY_MUSIC < DAY_FN_PLAY_MUSIC_END - DAY_FN_PLAY_MUSIC; }
/* the number of a Christmas track, content/music.xml of the mod; 0 without it. Music entries: vector at Manager+0x36440, 0x70 each,
 * std::string name +8 (loader 0x425210) */
enum { DAY_TITLE, DAY_BASEMENT, DAY_BOSS, DAY_ISAAC };
static int day_track(int which) {
    static const char *const kName[] = {"Title Screen (Christmas)", "Basement (Christmas)", "Boss (Christmas)", "Boss (Cathedral - Christmas)"};
    int *id = &s_day.music[which];
    if (*id) return *id;
    const u8 *m = manager_ptr();
    const u8 *b = m ? *(u8 *const *)(m + 0x36440) : NULL, *e = m ? *(u8 *const *)(m + 0x36448) : NULL;
    if (!b || b == e) return 0;
    for (int i = 0; b + 0x70 <= e; b += 0x70, i++) {
        size_t n;
        const char *name = day_str(b + 8, &n);
        if (n == strlen(kName[which]) && !memcmp(name, kName[which], n)) *id = i; /* the mods' tracks come after the game's, later */
    }
    return *id;
}
static int day_music(int id, uintptr_t lr) {
    int as = id;
    if (id == 63) return day_menu() == DAY_XMAS && (as = day_track(DAY_TITLE)) > 0 ? as : id;
    if (!s_day.boss_music && ((id != 1 && id != 22) || !day_from_play_music(lr))) return id;
    if (!day_effect(DAY_XMAS)) return id;
    as = day_track(s_day.boss_music ? DAY_BOSS : id == 1 ? DAY_BASEMENT : DAY_ISAAC);
    return as > 0 ? as : id;
}
static int day_music_back(int id, uintptr_t lr) {
    if (id <= 63) return id;
    if (id == s_day.music[DAY_TITLE]) return 63;
    if (!day_from_play_music(lr)) return id;
    return id == s_day.music[DAY_BASEMENT] ? 1 : id == s_day.music[DAY_ISAAC] ? 22 : id;
}
#define DAY_LR ((uintptr_t)__builtin_return_address(0))
static void day_hk_music_play(void *m, int id) { s_day_music_play(m, day_music(id, DAY_LR)); }
static void day_hk_music_queue(void *m, int id) { s_day_music_queue(m, day_music(id, DAY_LR)); }
static void day_hk_music_fade(void *m, int id, float t) { s_day_music_fade(m, day_music(id, DAY_LR), t); }
static int day_hk_music_now(const void *m) { return day_music_back(s_day_music_now(m), DAY_LR); }
static int day_hk_music_next(const void *m) { return day_music_back(s_day_music_next(m), DAY_LR); }
static void day_hk_boss_music(void *room) {
    s_day.boss_music = true;
    s_day_boss_music(room);
    s_day.boss_music = false;
}

/* the controls painted on the first floor: repplus_days.lua lays REP+'s "collect, place" there */
static void (*s_day_controls)(void *);
static void day_hk_controls(void *backdrop) {
    if (!day_effect(DAY_XMAS)) s_day_controls(backdrop);
}

static bool day_hk_should_save(int type, u32 variant, u32 subtype, int spawner, bool cleared) {
    if (RP.on && type == XM_PRESENT) return true;
    if (RP.on && type == CR_CAR && variant == 1) return true;
    if (RP.on && type == 102 && subtype == XM_ISAAC_DONE) return cleared;
    return s_day_should_save(type, variant, subtype, spawner, cleared);
}
/* the room keeps the HP of a present, below zero when it lies under the tree */
static bool day_hk_save(void *room, u8 *ent, u8 *state, bool b) {
    bool r = s_day_save(room, ent, state, b);
    if (r && EI(ent, kEnt_Type) == XM_PRESENT) {
        float hp = ent[kNpc_Immortal] ? 9999.0f : EF(ent, kEntX_Hp) > 1.0f ? EF(ent, kEntX_Hp) : 1.0f;
        EF(state, kSave_Hp) = EI(ent, kNpc_State) == XM_AI_GIVEN ? -hp : hp;
        EI(state, kSave_Champion) = -1;
    } else if (r && EI(ent, kEnt_Type) == CR_CAR && EI(ent, kEnt_Variant) == 1) {
        if (EI(ent, kNpc_I1)) return false; /* it leaves with the player who drives it */
        EF(state, kSave_Hp) = EF(ent, kEntX_Hp);
        EI(state, kSave_Champion) = -1;
    }
    return r;
}
static void day_hk_restore(void *room, u8 *ent, const u8 *state) {
    s_day_restore(room, ent, state);
    if (!ent) return;
    float hp = EF(state, kSave_Hp);
    if (EI(ent, kEnt_Type) == CR_CAR && EI(ent, kEnt_Variant) == 1 && hp > 0) EF(ent, kEntX_Hp) = hp;
    if (EI(ent, kEnt_Type) != XM_PRESENT) return;
    if (hp < 0) hp = -hp, EQ(ent, kEntX_Flags) |= XM_WAS_GIVEN;
    EF(ent, kEntX_Hp) = hp > 0 ? hp : 100.0f;
}

/* prices of the crime day (0x824c33): four times as much, twice in Greed Mode, 99 at most; one is meant to steal */
static int day_price(int price) { /* asked by rp_hk_shop_price */
    if (price <= 0 || !day_effect(DAY_CRIME)) return price;
    const u8 *g = game_ptr();
    price *= *(const int *)(g + 0x2f0028) > 1 ? 2 : 4; /* Difficulty */
    return price > 99 ? 99 : price;
}

static void day_hk_level_init(void *level) {
    s_day_level_init(level);
    s_day.new_level = true;
}
/* the first two floors are the Basement (0x753b40 on), not the Cellar or the Burning Basement */
static void day_hk_set_stage(void *level, int stage, int type) {
    if ((stage == 1 || stage == 2) && type > 0 && type < 4 && day_effect(DAY_XMAS)) type = 0;
    s_day_set_stage(level, stage, type);
}
/* REP+ gives nothing extra on Christmas any more, 1.7.9b's list has A Lump of Coal and A Quarter for it */
static void day_hk_level_stats(void *player) {
    u8 *g = game_ptr();
    int *special = g && rd_on() ? (int *)(g + RD_GAME_DATE + RD_SPECIAL) : NULL;
    bool xmas = special && *(u32 *)(g + RD_GAME_DATE) && *special == 19;
    if (xmas) *special = 0;
    s_day_level_stats(player);
    if (xmas) *special = 19;
}

/* asked by rp_has_collectible_c on every HasCollectible of the game: its answer is not changed */
static void day_stats(uintptr_t lr, const u8 *fp) {
    if (lr != RP.base + XM_SITE_SOUL_LOCKET || !day_effect(DAY_XMAS)) return;
    static const float each[6] = {0.5f, 0.35f, 0.4f, 0.5f, 0.5f, 0.5f};
    float *sum = (float *)(fp - 0x60);
    for (int i = 0; i < 6; i++) sum[i] += (float)s_day.given[i] * each[i];
}

/* C.repplus_day(): which day's mode is on, "xmas", "crime" or nil. With a command:
 *  ("level") -> true once after a floor was made; ("given", n0..n5): presents brought to the trees of this run;
 *  ("put", RoomDescriptor, type, variant, subtype, seed, hp): an entity that waits in a room not entered yet;
 *  ("drop", player): the held thing falls down where the player stands;
 *  ("police", on): enemies made now wear a policeman's cap */
static int core_repplus_day(lua_State *l) {
    const char *op = lua_isstring(l, 1) ? lua_tostring(l, 1) : NULL;
    if (!op) {
        if (day_effect(DAY_XMAS)) lua_pushliteral(l, "xmas");
        else if (day_effect(DAY_CRIME)) lua_pushliteral(l, "crime");
        else lua_pushnil(l);
        return 1;
    }
    if (!s_day.ready) return 0;
    if (!strcmp(op, "shop")) {
        s_day_shop_greed = lua_toboolean(L, 2);
        return 0;
    }
    if (!strcmp(op, "level")) {
        lua_pushboolean(l, s_day.new_level);
        s_day.new_level = false;
        return 1;
    }
    if (!strcmp(op, "given")) {
        for (int i = 0; i < 6; i++) s_day.given[i] = (int)luaL_optinteger(l, i + 2, 0);
        return 0;
    }
    if (!strcmp(op, "police")) {
        s_day.police = lua_toboolean(l, 2);
        return 0;
    }
    if (!strcmp(op, "drop") && lua_islightuserdata(l, 2)) {
        u8 *p = lua_touserdata(l, 2), *held = EP(p, kPl_Held);
        static const Vector2 still = {0, 0};
        if (held) {
            day_hk_throw(p, &still);
            EQ(held, kEntX_Flags) &= ~(XM_HELD | XM_LIFTED);
        }
        return 0;
    }
    if (!strcmp(op, "put") && lua_islightuserdata(l, 2)) {
        _Alignas(8) u8 st[0x78] = {0};
        EI(st, 0) = (int)luaL_checkinteger(l, 3), EI(st, 4) = (int)luaL_checkinteger(l, 4), EI(st, 8) = (int)luaL_checkinteger(l, 5);
        EI(st, kSave_Seed) = EI(st, kSave_Rng) = (int)(u32)luaL_checkinteger(l, 6);
        EF(st, kSave_Hp) = (float)luaL_checknumber(l, 7);
        EI(st, kSave_Champion) = -1;
        *(short *)(st + 0x20) = -1; /* no grid cell of the room's layout */
#ifndef ISAACLUA_HOST_TEST
        ((void (*)(void *, const void *))(RP.base + XM_FN_PUSH_SAVED))((u8 *)lua_touserdata(l, 2) + kDesc_Saved, st);
#endif
        return 0;
    }
    return luaL_error(l, "repplus_day: %s", op);
}

/* asked before a mod's Lua runs: the mod is on if its files are there */
static int day_menu(void) {
    static int have;
    char tmp[1024];
    if (!have) have = modfs_resolve("gfx/promo/xmas/ui/main menu/logo.png", tmp, sizeof tmp) ? 1 : -1;
    if (have < 0) return 0;
    u32 date = rd_today();
    return date % 10000 == 1225 ? DAY_XMAS : date == 20261119 ? DAY_CRIME : 0;
}

static void rp_days_install(const ModView *v) {
#ifndef ISAACLUA_HOST_TEST
#define DAY_SYM(f, t, name) f = (t)api_sym(name)
    DAY_SYM(s_day_play_sound, void (*)(void *, int, float, int, bool, float), "_ZN15IsaacRepentance6Entity9PlaySoundENS_12eSoundEffectEfibf");
    DAY_SYM(s_day_set_frame, void (*)(void *, const char *, int), "_ZN15IsaacRepentance4ANM28SetFrameEPKci");
    DAY_SYM(s_day_active_enemy, bool (*)(const void *, bool), "_ZNK15IsaacRepentance6Entity13IsActiveEnemyEb");
    DAY_SYM(s_day_boss_death, void (*)(void *, void *), "_ZN15IsaacRepentance4Room16TriggerBossDeathEPNS_10Entity_NPCE");
    DAY_SYM(s_day_spawn, void *(*)(void *, u32, u32, const Vector2 *, const Vector2 *, void *, u32, u32, u32),
            "_ZN15IsaacRepentance4Game7SpawnExENS_11eEntityTypeEjRKN4KAGE4Math7Vector2ES6_PNS_6EntityEjjj");
    if (!rd_on() && !s_rd_ready) return;
    if (!s_day_play_sound || !s_day_set_frame || !s_day_active_enemy || !s_day_boss_death || !s_day_spawn) {
        plugin_log("[isaac-repplus] special daily runs: symbols missing, they stay ordinary");
        return;
    }
#define DAY_HOOK(f, t, name, fn) f = (t)hook_got(v, name, (void *)fn)
    DAY_HOOK(s_day_should_save, bool (*)(int, u32, u32, int, bool), "_ZN15IsaacRepentance4Room16ShouldSaveEntityENS_11eEntityTypeEjjS1_b", day_hk_should_save);
    DAY_HOOK(s_day_save, bool (*)(void *, u8 *, u8 *, bool), "_ZN15IsaacRepentance4Room11save_entityEPNS_6EntityERNS_15EntitySaveStateEb", day_hk_save);
    DAY_HOOK(s_day_restore, void (*)(void *, u8 *, const u8 *), "_ZN15IsaacRepentance4Room14restore_entityEPNS_6EntityERKNS_15EntitySaveStateE", day_hk_restore);
    DAY_HOOK(s_day_hold, bool (*)(void *, void *), "_ZN15IsaacRepentance13Entity_Player13TryHoldEntityEPNS_6EntityE", day_hk_hold);
    DAY_HOOK(s_day_throw, void (*)(void *, const Vector2 *), "_ZN15IsaacRepentance13Entity_Player15ThrowHeldEntityERKN4KAGE4Math7Vector2E", day_hk_throw);
    DAY_HOOK(s_day_greed, void (*)(void *), "_ZN15IsaacRepentance10Entity_NPC8ai_greedEv", day_hk_greed);
    DAY_HOOK(s_day_ai, void (*)(void *), "_ZN15IsaacRepentance10Entity_NPC9update_aiEv", day_hk_ai);
    DAY_HOOK(s_day_level_init, void (*)(void *), "_ZN15IsaacRepentance5Level4InitEv", day_hk_level_init);
    DAY_HOOK(s_day_set_stage, void (*)(void *, int, int), "_ZN15IsaacRepentance5Level8SetStageENS_11eLevelStageENS_10eStageTypeE", day_hk_set_stage);
    DAY_HOOK(s_day_level_stats, void (*)(void *), "_ZN15IsaacRepentance13Entity_Player22InitPostLevelInitStatsEv", day_hk_level_stats);
    DAY_HOOK(s_day_music_play, DayMusicFn, "_ZN15IsaacRepentance5Music4PlayENS_6eMusicE", day_hk_music_play);
    DAY_HOOK(s_day_music_queue, DayMusicFn, "_ZN15IsaacRepentance5Music5QueueENS_6eMusicE", day_hk_music_queue);
    DAY_HOOK(s_day_music_fade, DayMusicTimeFn, "_ZN15IsaacRepentance5Music9CrossfadeENS_6eMusicEf", day_hk_music_fade);
    DAY_HOOK(s_day_music_now, DayMusicIdFn, "_ZNK15IsaacRepentance5Music17GetCurrentMusicIDEv", day_hk_music_now);
    DAY_HOOK(s_day_music_next, DayMusicIdFn, "_ZNK15IsaacRepentance5Music16GetQueuedMusicIDEv", day_hk_music_next);
    DAY_HOOK(s_day_boss_music, void (*)(void *), "_ZN15IsaacRepentance4Room13PlayBossMusicEv", day_hk_boss_music);
    DAY_HOOK(s_day_controls, void (*)(void *), "_ZN15IsaacRepentance8Backdrop19pre_render_controlsEv", day_hk_controls);
    if (!s_day_controls) plugin_log("[isaac-repplus] special daily runs: the controls' GOT slot not found");
    if (!s_day_music_play || !s_day_music_queue || !s_day_music_fade || !s_day_music_now || !s_day_music_next || !s_day_boss_music)
        plugin_log("[isaac-repplus] special daily runs: music GOT slots not found");
    s_day.ready = s_day_should_save && s_day_save && s_day_restore && s_day_hold && s_day_throw && s_day_ai && s_day_level_init &&
                  s_day_set_stage && s_day_level_stats;
    plugin_log(s_day.ready ? "[isaac-repplus] special daily runs ready" : "[isaac-repplus] special daily runs: GOT slots not found");
#else
    (void)v;
#endif
}
