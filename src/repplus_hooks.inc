/* ------------------------------------------------------------ isaac-repplus: native call-site hooks
 *
 * Appended to isaaclua's src/main.c by isaac-repplus/build.sh (the isaaclua tree itself is not edited).
 * Repentance+ changes that sit in the middle of Entity_Player::EvaluateItems (a running sum, later fed
 * through a non-linear formula or multiplied) cannot be redone from MC_EVALUATE_CACHE. Every call from
 * Repentance.nro to one of its exported functions goes through its PLT/GOT, so the function called right
 * after the place where REP+ inserted its code is hooked, and the hook, when it returns to exactly that
 * call site (LR), adds what REP+ adds there. Other callers only pay a compare.
 *
 * Sites (Switch EvaluateItems 0x280804, build 91c73fdd; REP+ = PC isaac-ng.exe of REP+, func 0x7638e0):
 *  - tears: the "tears up" sum is [sp+0x190] from 0x2815e0 until it is read at 0x2817f0 for
 *    16 - 6*sqrt(1.3*x + 1). REP+ drops 1.7.9b's Odd Mushroom (Thin) +1 from it; only additions
 *    follow until the formula, on Switch too, so that is undone at the return of
 *    TemporaryEffects::HasEffect(625) (0x281790 -> 0x281794), the last call before it. (REP+'s Odd Mushroom,
 *    Equality! and 2Spooky bonuses, 0x764fd7..0x7650d4, go to the shots per second: rp_equality_c.)
 *  - shot speed: REP+ adds 2Spooky (0x767bcc..0x767c16) after Cancer's (trinket 27) +0.5 and before the
 *    multipliers (item 5, 149, ...); Switch has the same order: added at the return of
 *    HasCollectible(5) (0x28406c -> 0x284070), after Cancer's sum is stored to Player+0x1838. */

#define RP_SITE_TEARS 0x281794u
#define RP_SITE_SHOTSPEED 0x284070u
#define RP_SP_TEARS_UP 0x190

/* repplus_daily.inc */
static bool rd_no_trapdoor(uintptr_t lr);
static bool rd_sure_portal(uintptr_t offset);
static void rd_goal_icon(void *anm, uintptr_t offset);

typedef bool (*RpHasFn)(void *, int, bool);
typedef int (*RpNumFn)(void *, int, bool);
typedef bool (*RpTeHasFn)(void *, int);
typedef int (*RpTeNumFn)(void *, int);
typedef int (*RpMultFn)(void *, int);
static struct {
    uintptr_t base;
    bool on;  // set from the Lua layer (C.repplus): the isaac-repplus mod is enabled
    RpHasFn has;            // Entity_Player::HasCollectible (what the GOT led to before)
    RpTeHasFn te_has;       // TemporaryEffects::HasEffect(collectible) (same)
    RpNumFn num;            // Entity_Player::NumCollectibleHeld
    RpTeNumFn te_num;       // TemporaryEffects::GetEffectNum(collectible)
    RpTeHasFn te_has_trinket;  // TemporaryEffects::HasEffect(trinket)
    RpMultFn mult;          // Entity_Player::GetTrinketMultiplier
    u32 tears_calls, ss_calls, blood_calls, linger_calls, megablast_calls, superball_calls, leash_calls, epi_calls, penny_calls, ph_calls, ithurts_calls, bridge_calls, void_calls, bum_calls, gold_calls, pocket_calls, gulp_calls, deal_calls, tear_calls, coin_calls, magnet_calls, callus_calls, clip_calls, head_calls, eq_calls, crown_calls, skull_calls, rocket_calls, bomb_calls, necro_calls, infamy_calls, adopt_calls, dim_calls, sale_calls, jar_calls;
} RP;

/* what REP+ adds to the tears-up sum that 1.7.9b does not */
static float rp_tears_up(void *p, void *te) {
    float d = 0.0f;
    /* Odd Mushroom (Thin): 1.7.9b puts it in this sum twice, +1 when held or active (0x2815fc) and its held
     * + effect count in the item count chain (0x2812dc..0x2812f8, worth 0.7 each here: HW 1 copy = +1.7);
     * REP+ has neither before the formula (its chain 0x764580 goes from 370 straight to 341) and adds its
     * bonus to the shots per second after it instead (rp_equality_c below) */
    if (RP.has(p, 120, false) || RP.te_has(te, 120))
        d -= 1.0f + 0.7f * (float)(RP.num(p, 120, false) + RP.te_num(te, 120));
    return d;
}

static u32 *s_rp_astral_flags;  // Astral Projection in Boss Rush (below)
static u32 s_rp_detonator_young;
static int (*s_rp_ent_frames)(void *);
static bool s_rp_no_dash; /* rp_hk_update_effects: a room transition is running */
HIDDEN __attribute__((used)) bool rp_te_has_effect_c(void *te, int id, uintptr_t sp, uintptr_t lr, void *player) {
    bool r = RP.te_has(te, id);
    /* The dashes of Mars (593) and of Recall's soul (714), see rp_hk_update_effects */
    if (s_rp_no_dash && (lr == RP.base + 0x2d17f8u || lr == RP.base + 0x2d1938u)) return false;
    if (s_rp_astral_flags && lr == RP.base + 0x2a83b4u) {  // RP_SITE_ASTRAL_TE
        *s_rp_astral_flags |= 1u;
        s_rp_astral_flags = NULL;
    }
    if (RP.on && lr == RP.base + RP_SITE_TEARS) {
        *(float *)(sp + RP_SP_TEARS_UP) += rp_tears_up(player, te);
        RP.tears_calls++;
    }
    /* Remote Detonator (137) + Expansion Pack, REP+ 1.9.7.19 ("Mr. Boom instantly explodes and hurts the
     * player"): Entity_Bomb::Update takes the detonator's effect as "blow up now" (1.7.9b PC 0x67cb13, REP+
     * 1.9.7.16 0x6a4532 / 0x6a4714), so the Mr. Boom that Expansion Pack drops while the detonator is used went
     * off at once. 1.9.7.20 (0x6aaf0e .. 0x6aaf4c) ignores the effect for a bomb that is not older than one
     * frame. Switch Entity_Bomb::Update: both effect checks return to 0x7c8e0 / 0x7c914, x19 = the bomb. */
    if (r && RP.on && id == 137 && player && s_rp_ent_frames &&
        (lr == RP.base + 0x7c8e0u || lr == RP.base + 0x7c914u) && s_rp_ent_frames(player) <= 1) {
        s_rp_detonator_young++;
        return false;
    }
    return r;
}

/* Blood Rights (186), REP+ 0x775db7 / 0x7658f0:
 *  - Entity_Player::TakeDamage counts hits (Player+0x16f4, the Bloody Lust / Bloody Gust counter) also
 *    for a Blood Rights holder: the HasCollectible(695) check that guards the count (returns to 0x2a61dc)
 *    answers true for one;
 *  - EvaluateItems, after Bloody Gust and before the G FUEL weapon multiplier: while Blood Rights' effect
 *    is on, + clamp(count, 0, 999)*0.15 + 0.33 to the shots per second (s9 there), unless the flag that
 *    also turns Bloody Gust off is set ([sp+0x84]; REP+ Player+0x1519). Added by the hook of
 *    GetGFuelWeaponType, the next call (returns to 0x282168). */
#define RP_SITE_BLOODHIT 0x2a61dcu
#define RP_SITE_BLOODSPS 0x282168u
#define RP_PL_BLOOD_HITS 0x16f4
typedef int (*RpIntFn)(void *);
static __attribute__((used)) RpIntFn s_rp_gfuel;

HIDDEN __attribute__((used)) float rp_gfuel_c(void *p, uintptr_t lr, uintptr_t caller_sp, void *te) {
    if (!RP.on || lr != RP.base + RP_SITE_BLOODSPS) return 0.0f;
    if (*(u32 *)(caller_sp + 0x84) != 0 || !RP.te_has(te, 186)) return 0.0f;
    float n = (float)*(int16_t *)((u8 *)p + RP_PL_BLOOD_HITS);
    if (n < 0.0f) n = 0.0f;
    if (n > 999.0f) n = 999.0f;
    RP.blood_calls++;
    return n * 0.15f + 0.33f;
}

/* Equality (103), REP+ Entity_Player::Update 0x7834d2 / EvaluateItems 0x76502a: while the player holds it with
 * as many coins as bombs and keys, + 2*multiplier to the shots per second (fire delay cache; REP+ keeps a trinket
 * effect 103 for it and re-evaluates when it changes, done in repplus.lua). Switch EvaluateItems has the shots
 * per second (before the weapon multipliers) in s8 and TemporaryEffects in x25 when GetGFuelWeaponType returns
 * to 0x281bc8. */
#define RP_SITE_EQUALITY 0x281bc8u
static __attribute__((used)) uintptr_t s_rp_eq_site = (uintptr_t)-1;
HIDDEN __attribute__((used)) float rp_equality_c(u8 *p, void *te) {
    if (!RP.on || !p || !RP.mult) return 0.0f;
    float d = 0.0f;
    /* REP+ 0x764fbd..0x7650d4 adds these to the shots per second ([ebp-0x47c] = 30/(delay+1), set at
     * 0x764cad right after the 16 - 6*sqrt(1.3x+1) formula), not to the tears-up sum:
     *  Odd Mushroom (Thin): +1 + 0.7*(held + effect); 2Spooky: +0.5 per copy */
    if (te && (RP.has(p, 120, false) || RP.te_has(te, 120)))
        d += 1.0f + 0.7f * (float)(RP.num(p, 120, false) + RP.te_num(te, 120));
    d += 0.5f * (float)RP.num(p, 554, false);
    s32 c = *(s32 *)(p + kPlayer_Coins), b = *(s32 *)(p + kPlayer_Bombs), k = *(s32 *)(p + kPlayer_Keys);
    if (c != b || c != k) return d;
    int m = RP.mult(p, 103);
    if (m <= 0) return d;
    RP.eq_calls++;
    return d + 2.0f * (float)m;
}

/* Epiphora (368), REP+ 0x780448 / 0x76575f: the firing counter (Switch Player+0x1d1c) counts to 180 and
 * the tears multiplier is 1 + counter/180, re-evaluated every frame it grows (smooth), instead of 1.7.9b's
 * 1 + floor(counter/90)/3 up to 270, evaluated every 90 frames. EvaluateItems' HasCollectible(368) (returns
 * to 0x281fd4) is answered false by the stub, which multiplies the shots per second (s10 there) itself;
 * control_shooting's one (returns to 0x2b38fc) re-evaluates while the counter is in 1..179. */
#define RP_SITE_EPI_EVAL 0x281fd4u
#define RP_SITE_EPI_SHOOT 0x2b38fcu
#define RP_PL_EPI_CTR 0x1d1c
static __attribute__((used)) uintptr_t s_rp_epi_site = (uintptr_t)-1;
static VoidFn s_rp_eval_items;

HIDDEN __attribute__((used)) float rp_epi_mult_c(void *p, int id) {
    if (!RP.on || id != 368) return -1.0f;
    if (!RP.has(p, 368, false)) return 0.0f;
    int c = *(int32_t *)((u8 *)p + RP_PL_EPI_CTR);
    if (c < 0) c = 0;
    if (c > 180) c = 180;
    RP.epi_calls++;
    return 1.0f + (float)c / 180.0f;
}

/* It Hurts (560), Entity_Player::TakeDamage (Switch HasCollectible returns to 0x2a68ec; REP+ 0x7763dd): in greed
 * and greedier (Game difficulty >= 2) the tear burst comes only 3 times, counted in a byte REP+ adds to the
 * player (+0x2ed0, zeroed only in the player's constructor 0x757c4a). Kept here by player pointer and InitSeed. */
#define RP_SITE_IT_HURTS 0x2a68ecu
static struct { void *p; u32 seed; u8 n; } s_rp_ithurts[8];
static bool rp_it_hurts_allowed(void *p) {
    u8 *g = game_ptr();
    if (!g || *(u32 *)(g + 0x2f0028) < 2) return true;
    u32 seed = *(u32 *)((u8 *)p + kEnt_InitSeed);
    int slot = -1;
    for (int i = 0; i < 8; i++)
        if (s_rp_ithurts[i].p == p) { slot = i; break; }
    if (slot < 0) {
        for (int i = 0; i < 8 && slot < 0; i++)
            if (!s_rp_ithurts[i].p) slot = i;
        if (slot < 0) slot = 0;
        s_rp_ithurts[slot].p = p, s_rp_ithurts[slot].seed = seed, s_rp_ithurts[slot].n = 0;
    }
    if (s_rp_ithurts[slot].seed != seed) s_rp_ithurts[slot].seed = seed, s_rp_ithurts[slot].n = 0;
    if (s_rp_ithurts[slot].n >= 3) return false;
    s_rp_ithurts[slot].n++;
    RP.ithurts_calls++;
    return true;
}

/* Callus (trinket 14), REP+ GridEntity::hurt_func 0x70a454 and Entity_Player::TakeDamage 0x7740ac:
 *  - multiplier > 1: spikes (grid type 8) in a sacrifice room (13) hurt half as much, not in greed modes;
 *    Switch hurt_func passes the grid type as the source's variant (type 0), so it is done before
 *    ENTITY_TAKE_DMG in take_dmg (main.c);
 *  - multiplier > 2: damage is cut like The Wafer (Switch: HasCollectible(108) returns to 0x2a475c). */
#define RP_SITE_WAFER 0x2a475cu
/* Walnut (108), REP+ Entity_Player::TakeDamage 0x773358: when it breaks, each of its drops (trinket, heart,
 * key, coin) comes multiplier times instead of once (Switch Game::SpawnEx returns to the four LRs below,
 * spawner = the player; copies are made in hk_spawn_ex, main.c). */
static int rp_pm_trinket_mult(int id);
static int rp_spawn_extra(uintptr_t lr, void *spawner, u32 type, u32 var) {
    if (!RP.on || !RP.mult) return 0;
    uintptr_t o = lr - RP.base;
    /* Golden Poker Chip (76) or Poker Chip + Mom's Box: REP+ Entity_Slot::Update pays its pickups through
     * one helper (0x665a30) with a count of min(GetTrinketMultiplier(76), 3) (0x65f0c1) where 1.7.9b spawns
     * one: hearts, coins, keys, bombs, pills, batteries, cards (5.10/20/30/40/70/90/300). Switch: Game::SpawnEx
     * returns inside Entity_Slot::Update 0x32905c..0x32e5c0. */
    if (type == 5 && o >= 0x32905cu && o < 0x32e5c0u &&
        (var == 10 || var == 20 || var == 30 || var == 40 || var == 70 || var == 90 || var == 300)) {
        int m = rp_pm_trinket_mult(76);
        if (m > 3) m = 3;
        return m > 1 ? m - 1 : 0;
    }
    if (!spawner) return 0;
    if (o == 0xb7088u) return *(const u32 *)((const u8 *)spawner + 0x3c) == 102; /* Super Bum, see rp_throw_blue_spider_c */
    if (o != 0x2a3ac0u && o != 0x2a3b14u && o != 0x2a3b68u && o != 0x2a3bc4u) return 0;
    if (ENT_I32(spawner, kEnt_Type) != 1) return 0;
    int m = RP.mult(spawner, 108);
    if (m <= 1) return 0;
    RP.callus_calls++;
    return m - 1;
}
static float rp_player_dmg(void *p, float amount, u64 flags, const void *ref) {
    (void)flags;
    if (!RP.on || !RP.mult || !ref || *(const s32 *)ref != 0 || ((const s32 *)ref)[1] != 8) return amount;
    u8 *g = game_ptr(), *r = room_ptr();
    if (!g || !r || *(u32 *)(g + 0x2f0028) >= 2 || *(s32 *)(r + 0x10) != 13) return amount;
    if (RP.mult(p, 14) <= 1) return amount;
    RP.callus_calls++;
    return amount * 0.5f;
}

/* Astral Projection (677) in Boss Rush (REP+ wiki: 1.7.9b never triggers it there). Entity_Player::TakeDamage
 * only starts it while the room's descriptor is not cleared (desc+0x50 bit 0), and the Boss Rush room stays
 * "cleared" during its waves. Switch: HasCollectible(677) returns to 0x2a8384, then the flag is tested and,
 * when clear, TemporaryEffects::HasEffect(677) returns to 0x2a83b4. While the Boss Rush ambush runs
 * (room type 17, Ambush at Game+0x26faa8, running byte +0x38) the bit is dropped between the two calls. */
#define RP_SITE_ASTRAL_HAS 0x2a8384u
#define RP_SITE_ASTRAL_TE 0x2a83b4u
static u32 s_rp_astral_calls;
static void rp_astral_boss_rush(void) {
    u8 *g = game_ptr(), *r = room_ptr();
    if (!g || !r || *(s32 *)(r + 0x10) != 17 || !*(g + 0x26fae0)) return;
    u8 *d = *(u8 **)(r + 8);
    if (!d || !(*(u32 *)(d + 0x50) & 1)) return;
    s_rp_astral_flags = (u32 *)(d + 0x50);
    *s_rp_astral_flags &= ~1u;
    s_rp_astral_calls++;
}

/* A co-op ghost (Player+0x284c) has no items but the quest ones (tag 1 << 15) in local co-op: REP+ HasCollectible 0x778b5f,
 * NumCollectibleHeld 0x77912d. The quest items come from Lua (C.repplus_quest). */
#define RP_COOP_GHOST 0x284c
static u8 s_rp_quest[128];
static int core_repplus_quest(lua_State *l) {
    lua_Integer id = luaL_checkinteger(l, 1);
    if (id > 0 && id < (lua_Integer)sizeof s_rp_quest * 8) s_rp_quest[id >> 3] |= (u8)(1u << (id & 7));
    return 0;
}
static bool rp_is_ghost(const void *p) { return RP.on && p && !*(const int *)((const u8 *)p + 0x3c) && ((const u8 *)p)[RP_COOP_GHOST]; }
static bool rp_ghost_without(const void *p, int id) {
    return rp_is_ghost(p) && !(id > 0 && id < (int)sizeof s_rp_quest * 8 && s_rp_quest[id >> 3] >> (id & 7) & 1);
}

HIDDEN __attribute__((used)) bool rp_has_collectible_c(void *p, int id, bool only_real, uintptr_t lr) {
    if (id == 686) day_stats(lr, *(const u8 *const *)__builtin_frame_address(0)); /* the presents of Christmas, repplus_days.inc */
    if (rp_ghost_without(p, id)) return false;
    /* GetHeartLimit, Magdalene with Birthright (619): during the Mother's Shadow sequence (curse mist) the items do not count and
     * the limit fell from 18 hearts to 12 for good. REP+ 0x7d9c93 (note of 1.9.7.22) asks for the real item in the mist. */
    if (id == 619 && lr == RP.base + 0x27e6ecu && RP.on && *((const u8 *)p + 0x27e0)) return RP.has(p, 619, true);
    if (RP.on && id == 677 && lr == RP.base + RP_SITE_ASTRAL_HAS) {
        bool h = RP.has(p, 677, only_real);
        if (h) rp_astral_boss_rush();
        return h;
    }
    /* Ipecac (149) or Haemolacria (531) with Monstro's Lung (229): REP+ EvaluateItems 0x7685a5 leaves the tears without the falling
     * acceleration of 0.8 and the range x0.8 (Cricket's Body's x0.8 is behind the same check). The burst then gets its own high arc,
     * rp_tear_fall_c. Switch EvaluateItems asks for the three items one after another. */
    if (RP.on && ((id == 149 && lr == RP.base + 0x28483cu) || (id == 531 && lr == RP.base + 0x284850u)) && RP.has(p, 229, false))
        return false;
    if (RP.on && id == 224 && lr == RP.base + 0x2850d4u && RP.has(p, 229, false) && (RP.has(p, 149, false) || RP.has(p, 531, false)))
        return false;
    /* Black Powder (420), REP+ Entity_Player::GetBombScale 0x781263: it gives the Mr. Mega (106) bomb scale 1.5
     * (bigger explosion, 185 damage). Switch checks Mr. Mega for the scale in GetBombScale (returns to 0x2ba370)
     * and inlined in control_bombs (0x2ba9b8) and FireBomb (0x2e4330); those checks only pick the scale. */
    if (RP.on && id == 106 && (lr == RP.base + 0x2ba370u || lr == RP.base + 0x2ba9b8u || lr == RP.base + 0x2e4330u)) {
        if (RP.has(p, 106, only_real)) return true;
        if (RP.has(p, 420, false)) { RP.bomb_calls++; return true; }
        return false;
    }
    if (RP.on && lr == RP.base + RP_SITE_WAFER && id == 108) {
        if (RP.has(p, 108, only_real)) return true;
        if (RP.mult && RP.mult(p, 14) > 2) { RP.callus_calls++; return true; }
        return false;
    }
    if (RP.on && lr == RP.base + RP_SITE_IT_HURTS && id == 560)
        return RP.has(p, 560, only_real) && rp_it_hurts_allowed(p);
    if (RP.on && lr == RP.base + RP_SITE_EPI_SHOOT && id == 368) {
        bool r = RP.has(p, 368, only_real);
        int c = *(int32_t *)((u8 *)p + RP_PL_EPI_CTR);
        if (r && c > 0 && c < 180 && s_rp_eval_items) {
            *(u32 *)((u8 *)p + 0x1958) |= 2;  // fire delay
            s_rp_eval_items(p);
        }
        return r;
    }
    if (RP.on && lr == RP.base + RP_SITE_BLOODHIT && id == 695)
        return RP.has(p, 695, only_real) || RP.has(p, 186, only_real);
    if (RP.on && lr == RP.base + RP_SITE_SHOTSPEED) {
        /* 2Spooky (REP+ 0x767bf4): +0.2 shot speed per copy */
        *(float *)((u8 *)p + kPlayer_ShotSpeed) += 0.2f * (float)RP.num(p, 554, false);
        /* Ludovico Technique (REP+ 0x7679cb): +0.2 shot speed per copy, same accumulator */
        *(float *)((u8 *)p + kPlayer_ShotSpeed) += 0.2f * (float)RP.num(p, 329, false);
        RP.ss_calls++;
    }
    return RP.has(p, id, only_real);
}

/* Tonsil (trinket 97) and Bag Lunch (105) in Entity_Player::TakeDamage (Switch 0x2a73a0..0x2a7448;
 * REP+ 0x776ba7..0x776c63, Player::Init 0x7563b6, tonsil reset 0x7da020):
 *  - the hit counter (Player+0x16f8) is set to RandomInt(7)+6 (REP+) instead of RandomInt(9)+12, at
 *    Player::Init (RNG::Random returns to 0x279354) and after each tonsil (returns to 0x2a7404): the
 *    game adds 12 to what Random returns, so the hook returns Random(7)-6;
 *  - tonsils given (Player+0x16fa) go up to GetTrinketMultiplier(97)+1 instead of 2 before the trinket
 *    is removed: 1.7.9b only adds one while the count is <= 1, so the count is read at the start
 *    (GetTrinketMultiplier returns to 0x2a73ac), the missing one is added at the reset, and
 *    TryRemoveTrinket (returns to 0x2a7424) is skipped while the count is below the cap;
 *  - Bag Lunch spawns its item at 1/20, 1/10 with multiplier 2, 1/7 with 3 (REP+) instead of 1/50
 *    (Random returns to 0x2a7448); Wish Bone (104) the same (REP+ 0x776da4, Switch 0x2a7590). */
#define RP_SITE_TONSIL_INIT 0x279354u
#define RP_SITE_TONSIL_MULT 0x2a73acu
#define RP_SITE_TONSIL_RESET 0x2a7404u
#define RP_SITE_TONSIL_REMOVE 0x2a7424u
#define RP_SITE_BAGLUNCH 0x2a7448u
#define RP_SITE_WISHBONE 0x2a7590u
#define RP_PL_TONSIL_CTR 0x16f8
#define RP_PL_TONSIL_NUM 0x16fa
#define RP_PL_CACHE_FLAGS 0x1958
typedef u32 (*RpRandFn)(void *, u32);
typedef bool (*RpRemoveTrinketFn)(void *, int);
static RpRandFn s_rp_random;
static RpMultFn s_rp_mult_got;
static RpRemoveTrinketFn s_rp_remove_trinket;
static void *s_rp_tonsil_p;
static int s_rp_tonsil_before;

/* Purple Heart (trinket 5), champion loot, Entity_NPC::deathspawn_champion (Switch RNG::Random(3) returns to
 * 0x10bbb8; REP+ 0x6bf44f..0x6bf4c5): in hard mode 1.7.9b drops the loot when Random(3) == 0; REP+ drops it when
 * Random(100) < chance, 33, at least 50 / 66 / 75 with Purple Heart multiplier 1 / 2 / 3+. */
#define RP_SITE_CHAMP_LOOT 0x10bbb8u
/* Keeper's Bargain (171), REP+ shop price 0x815665 / 0x8156de: 1.7.9b prices a devil deal in coins when
 * RNG(seed, 77).Random(2) == 0 for a Keeper's Bargain owner (Switch Room::GetShopItemPrice, returns to
 * 0x4866a4); REP+ always does at multiplier 2+ (it reads the first owner's, here PlayerManager's). */
#define RP_SITE_KEEPER_DEAL 0x4866a4u
/* Used Diaper (93), REP+ Entity_Player::HasCollectible 0x770ccf: Skatole (9) counts as held when the room's
 * RNG(seed).Random(100) < 33; Switch HasCollectible (Random(100) returns to 0x27d6e4) when <= 14. */
#define RP_SITE_DIAPER 0x27d6e4u
static __attribute__((used)) void *s_rp_pm_mult;
static int rp_pm_trinket_mult(int id) {
    u8 *g = game_ptr();
    if (!g || !s_rp_pm_mult) return 0;
    return ((int (*)(void *, int))s_rp_pm_mult)(g + 0x25c40, id);
}
/* Myosotis (137), REP+ 0x802f32: carries 4/6/8 pickups for multiplier 1/2/3. Switch Room::Update 0x46d9b8..
 * 0x46d9d4 takes w22 = min(pickups kept, 4), then builds RNG(seed, 3) (RNG::RNG returns to 0x46d9ec) and spawns
 * w22 of them (the picks are a partial shuffle with Random(w22..1), positions Random(4) of 4 spots near the door,
 * freed by FindFreePickupSpawnPosition). The kept vector's begin/end are the caller's [sp+0x788]/[sp+0x790]
 * (0x78 bytes each); the RNG::RNG stub sets x22 from this. -1 keeps the game's count. */
#define RP_SITE_MYOSOTIS 0x46d9ecu
static __attribute__((used)) uintptr_t s_rp_myo_site = (uintptr_t)-1;
static __attribute__((used)) void *s_rp_rng_ctor;
HIDDEN __attribute__((used)) int rp_myosotis_c(u8 *csp) {
    if (!RP.on) return -1;
    int m = rp_pm_trinket_mult(137);
    if (m < 2) return -1;
    u8 *b = *(u8 **)(csp + 0x788), *e = *(u8 **)(csp + 0x790);
    if (!b || e < b) return -1;
    long n = (e - b) / 0x78, cap = m >= 3 ? 8 : 6;
    return (int)(n < cap ? n : cap);
}


/* Devil deal chance, golden Number Magnet (174) / Rosary Bead (7), REP+ Room::GetDevilRoomChance 0x7f983c..0x7f98e7:
 * with the multiplier m of the first owner, Number Magnet adds 0.10 / 0.15 / 0.20 for m 1 / 2 / 3 (none above),
 * Rosary Bead 0.05 / 0.10 for m 2 / 3. Switch (0x466568) adds 0.10 for any Number Magnet and nothing for Rosary
 * Bead; the sum is s9 when PlayerManager::FirstCollectibleOwner(669) returns to 0x4665a0, so the difference
 * is added to s9 there. */
#define RP_SITE_DEAL_CHANCE 0x4665a0u
static __attribute__((used)) uintptr_t s_rp_deal_site = (uintptr_t)-1;
static __attribute__((used)) void *s_rp_first_coll;
static void *(*s_rp_first_trinket)(void *, int, void **, bool);
/* Planetariums on Womb/Utero (raw stage 9-10), REP+ planetarium chance 0x74df40: 1.7.9b gives 0 past stage 8
 * (and past 6 without Telescope Lens); REP+ allows stages 9-10 when the Telescope Lens owner has a golden one
 * or Mom's Box (0x74dfae..0x74e004). Switch Level::GetPlanetariumChance (0x3d58bc) keeps the raw stage in w23
 * (callee-saved) only for the two compares right after FirstTrinketOwner(152) returns (0x3d591c): the hook
 * gives back 8 there for such a stage, so the rest of the function runs with the real stage (w22). */
#define RP_SITE_PLANET_LENS 0x3d591cu
static __attribute__((used)) uintptr_t s_rp_planet_site = (uintptr_t)-1;
static __attribute__((used)) void *s_rp_first_trinket_got;
static u32 s_rp_planet_calls;
HIDDEN __attribute__((used)) u64 rp_planet_stage_c(void *owner, u64 stage) {
    if (!RP.on || !owner || stage < 9 || stage > 10) return stage;
    if (RP.mult(owner, 152) < 2 && !RP.has(owner, 439, false)) return stage;
    s_rp_planet_calls++;
    return 8;
}
/* golden Adoption Papers (184), REP+ shop price 0x816664: a shop slot of type 18 (Adoption Papers' familiar) costs
 * 2/3 of its price in 1.7.9b and REP+ below multiplier 2, and a flat 6 at 2+. Switch Room::TryGetShopDiscount
 * (room x20, slot w19, price w21, all callee-saved) does price * 2 / 3 right after FirstTrinketOwner(184) returns
 * to 0x486a98: the hook sets the price to 9 there (9 * 2 / 3 = 6). */
#define RP_SITE_ADOPT 0x486a98u
static __attribute__((used)) uintptr_t s_rp_adopt_site = (uintptr_t)-1;
HIDDEN __attribute__((used)) u64 rp_adopt_price_c(void *owner, u8 *room, u64 slot, u64 price) {
    if (!RP.on || !owner || !room || RP.mult(owner, 184) < 2) return price;
    u8 *types = *(u8 **)(room + 8);
    if (!types || *(uint16_t *)(types + (int32_t)slot * 2 + 0xd8) != 0x12) return price;
    RP.adopt_calls++;
    return 9;
}
/* Keeper's Bargain at multiplier 3+, REP+ shop price 0x816705: in a devil room (type 14) one deal in 3 (RNG of the
 * room seed and the slot, Random(3) == 0) gets one more Steam Sale (the price is divided by count + 1). Switch
 * Room::TryGetShopDiscount takes the count from PlayerManager::GetNumCollectibles(64) (returns to 0x486ae4;
 * room x20, slot w19 callee-saved); the hook adds 1 there. The 1-in-3 pick is a hash of the room's spawn seed
 * (descriptor +0x68) and the slot, so it stays the same for every price update. */
#define RP_SITE_KEEPER_SALE 0x486ae4u
static __attribute__((used)) uintptr_t s_rp_sale_site = (uintptr_t)-1;
static __attribute__((used)) void *s_rp_num_coll_got;
HIDDEN __attribute__((used)) u64 rp_keeper_sale_c(u64 count, u8 *room, u64 slot) {
    if (!RP.on || !room || *(int32_t *)(room + 0x10) != 14 || rp_pm_trinket_mult(171) < 3) return count;
    u8 *desc = *(u8 **)(room + 8);
    if (!desc) return count;
    u32 h = (*(u32 *)(desc + 0x68) ^ ((u32)slot + 1u) * 0x9e3779b9u) * 0x85ebca6bu;
    h ^= h >> 13;
    if (h % 3u != 0) return count;
    RP.sale_calls++;
    return (u32)count + 1u;
}
/* Necromancer powered Necronomicon icon, REP+ 0x8428de..0x84295f: the HUD active slot of item 35 loads
 * gfx/ui/hud_NecronomiconPowered.png when the Necromancer counter is 3+ and the slot is powered. Switch
 * HUD::PlayerHUD::Update builds the slot's image path and calls Manager::LoadImage (returns to 0x3a1274) with
 * the player in x20 and the item in w26 (both callee-saved): the hook swaps the path there. The Lua side
 * calls HUD::InvalidateActiveItem when the form turns on or off so the slot reloads its image. */
#define RP_SITE_HUD_ACTIVE_IMG 0x3a1274u
static __attribute__((used)) uintptr_t s_rp_hud_img_site = (uintptr_t)-1;
static __attribute__((used)) void *s_rp_load_image_got;
HIDDEN __attribute__((used)) const char *rp_hud_img_c(const char *path, void *p, u64 item) {
    if (!RP.on || !p || (u32)item != 35 || !RP.mult) return path;
    if (!RP.has(p, 35, false) || !RP.has(p, 262, false) || RP.mult(p, 48) < 1) return path;
    for (int s = 0; s < 3; s++)  /* only a powered slot (VarData 1, see rp_hk_max_charge) */
        if (*(int32_t *)((u8 *)p + 0x1964 + s * 0x1c) == 35 && *(int32_t *)((u8 *)p + 0x1964 + s * 0x1c + 0x18) == 1)
            return "gfx/ui/hud_NecronomiconPowered.png";
    return path;
}
/* Modeling Clay (166) and Error (75) in the Extra HUD, REP+ HistoryHUD recompute 0x83b74a..0x83b7e4: a trinket
 * entry of the player's history shows what the trinket is in this room: Error the trinket it copies (one
 * xorshift 2/7/25 step of the room's spawn seed, % 189 + 1, golden bit kept; the same roll as
 * GetTrinketMultiplier 0x29b3dc), Modeling Clay the collectible it gives (REP+ Player+0x1fb8, Switch
 * Player+0x2730 set by TriggerNewRoom_TemporaryEffects 0x2f4f80). Switch HUD::HistoryHUD::Recompute(int, bool)
 * calls ItemConfig::GetTrinket for such an entry (returns to 0x3b0a04) with the player in x23 (callee-saved);
 * the hook gives back the other item's config there. The Lua side invalidates the history on every new room. */
#define RP_SITE_HISTORY_TRINKET 0x3b0a04u
static __attribute__((used)) uintptr_t s_rp_hist_site = (uintptr_t)-1;
static __attribute__((used)) void *s_rp_get_trinket_got;
static void *(*s_rp_get_collectible)(void *, int);
HIDDEN __attribute__((used)) void *rp_hist_item_c(void *cfg, u64 id, u8 *p) {
    void *(*orig)(void *, int) = (void *(*)(void *, int))s_rp_get_trinket_got;
    u32 t = (u32)id & 0x7fff;
    if (!RP.on || !p || (t != 75 && t != 166)) return orig(cfg, (int)id);
    if (t == 166) {
        int item = *(int32_t *)(p + 0x2730);
        void *c = item > 0 && s_rp_get_collectible ? s_rp_get_collectible(cfg, item) : NULL;
        return c ? c : orig(cfg, (int)id);
    }
    u8 *r = room_ptr(), *desc = r ? *(u8 **)(r + 8) : NULL;
    u32 x = desc ? *(u32 *)(desc + 0x68) : 0;
    if (!x) return orig(cfg, (int)id);
    x ^= x >> 2; x ^= x << 7; x ^= x >> 25;
    void *c = orig(cfg, (int)((x % 189u + 1u) | ((u32)id & 0x8000u)));
    return c ? c : orig(cfg, (int)id);
}
/* Doctor's Remote (47) with Car Battery, REP+ Weapon_Rockets::Fire 0xa0950f: for a weapon with no slot (the
 * Doctor's Remote one: sign bit of its slot index, Switch Weapon+0x3c, REP+ Weapon+0x34) the multishot count is
 * doubled when the owner has Car Battery, so a second missile follows the first. Switch Weapon_Rockets::Fire
 * calls Weapon::GetMultiShotParams (returns to 0x4bac50) with the weapon in x19 and its owner player in x26;
 * the params come back through x8 with the count as an s16 at +0. */
#define RP_SITE_ROCKET_PARAMS 0x4bac50u
static __attribute__((used)) uintptr_t s_rp_rocket_site = (uintptr_t)-1;
static __attribute__((used)) void *s_rp_multishot_got;
HIDDEN __attribute__((used)) void rp_rocket_params_c(void *w, void *p, int16_t *out) {
    if (!RP.on || !w || !p || !out) return;
    if (*(s32 *)((u8 *)w + 0x3c) >= 0 || !RP.has(p, 356, false)) return;
    out[0] = (int16_t)(out[0] * 2);
    RP.rocket_calls++;
}
HIDDEN __attribute__((used)) float rp_deal_bonus_c(void) {
    u8 *g = game_ptr();
    if (!RP.on || !g || !s_rp_first_trinket) return 0.0f;
    float d = 0.0f;
    void *p = s_rp_first_trinket(g + 0x25c40, 174, NULL, true);
    if (p) {
        int m = RP.mult(p, 174);
        d += m == 2 ? 0.05f : m == 3 ? 0.10f : m > 3 ? -0.10f : 0.0f;
    }
    p = s_rp_first_trinket(g + 0x25c40, 7, NULL, true);
    if (p) {
        int m = RP.mult(p, 7);
        d += m == 2 ? 0.05f : m == 3 ? 0.10f : 0.0f;
    }
    if (d != 0.0f) RP.deal_calls++;
    return d;
}


/* Golden Broken Magnet (6) / Super Magnet (68), REP+ 0x6edaab / 0x6edb38: with multiplier 2+ the player pulls
 * pickups as with Magneto (53). Switch Entity_Pickup::update_magnet_effect asks
 * PlayerManager::FirstCollectibleOwner(53) first (returns to 0x27037c): with no Magneto owner, a player with a
 * golden one of them is answered. */
#define RP_SITE_MAGNETO 0x27037cu
HIDDEN __attribute__((used)) void *rp_first_coll_c(void *pm, int id, void **rng, bool b, uintptr_t lr) {
    void *r = ((void *(*)(void *, int, void **, bool))s_rp_first_coll)(pm, id, rng, b);
    if (!r && RP.on && id == 53 && lr == RP.base + RP_SITE_MAGNETO) {
        for (int i = 0; i < 8; i++) {
            void *p = api_player(i);
            if (!p) break;
            if (RP.mult(p, 6) > 1 || RP.mult(p, 68) > 1) { RP.magnet_calls++; return p; }
        }
    }
    /* Golden crowns, REP+ 0x7065dc / 0x73e66c / 0x7f3f59: Wicked Crown (161) in Sheol (stage 10 type 0),
     * Holy Crown (155) in the Cathedral (10 type 1), Bloody Crown (111) in the Womb (7, 8) with multiplier
     * > 1 act as More Options there (FirstCollectibleOwner(414) returns to 0x3d6db4 Level::load_room,
     * 0x45d1fc Room::Init, 0x42a460 NightmareScene::Show). */
    if (!r && RP.on && id == 414 && (lr == RP.base + 0x3d6db4u || lr == RP.base + 0x45d1fcu ||
                                     lr == RP.base + 0x42a460u)) {
        u8 *g = game_ptr();
        int t = -1;
        if (g) {
            s32 st = *(s32 *)(g + kGame_Stage), ty = *(s32 *)(g + 4);
            if (st == 10 && ty == 0) t = 161;
            else if (st == 10 && ty == 1) t = 155;
            else if (st == 7 || st == 8) t = 111;
        }
        for (int i = 0; t > 0 && i < 8; i++) {
            void *p = api_player(i);
            if (!p) break;
            if (RP.mult(p, t) > 1) { RP.crown_calls++; return p; }
        }
    }
    return r;
}
#define RP_SITE_VOID_PORTAL 0x459190u
/* Golden Key at a Key Master, Golden Bomb at a Bomb Bum (REP+ 10). Entity_Slot::handle_collision rolls
 * RNG::Random(100) on the slot's RNG (+0x3d8) after taking the key or bomb: Key Master pays when < 35
 * (Switch 0x32f9ac), Bomb Bum picks prize 1/2/3 for < 25/35/40 (0x32f9fc). REP+ 0x66336f..0x663504: with a
 * golden key the Key Master always pays, takes the golden key (Entity_Player::RemoveGoldenKey) and marks the
 * slot; with a golden bomb the Bomb Bum gives prize 3 with no roll and takes the golden bomb. The marked Key
 * Master's prize (Slot::Update) takes the Random(8) == 0 branch (0x32abd0, REP+ 0x66145b) and skips its
 * Paper Clip roll (0x32bcd4, REP+ 0x6616b9), which clears the mark. The slot's golden key/bomb sprite
 * layers need REP+'s own slot anm2, which is not shipped. */
#define RP_SITE_KM_PAY 0x32f9b0u
#define RP_SITE_BB_PAY 0x32fa00u
#define RP_SITE_KM_PRIZE 0x32abd4u
#define RP_SITE_KM_CLIP 0x32bcd8u
#define RP_PL_GOLDEN_KEY 0x16d8
#define RP_PL_GOLDEN_BOMB 0x16d9
static __attribute__((used)) void *s_rp_rm_gold_key, *s_rp_rm_gold_bomb;
/* REP+ 0x66337c..0x6634a4: on every payment the slot sprite's layer 2 (Coin) is shown without and layer 3
 * (Gold, only in REP+'s 006.007_Key Master.anm2 / 006.009_Bomb Bum.anm2, shipped in the mod) with the
 * golden key / bomb. ANM2::GetLayer -> LayerState, visible byte +0x7c (HUD::ShowItemText 0x3ab47c). */
static void *(*s_rp_anm_get_layer)(void *, int);
/* ANM2 layer count u32 +0xb0 (sprite.c kAnm_LayerCount) */
static void rp_slot_gold_layers(void *slot, int gold) {
    u8 *anm = (u8 *)slot + kEnt_Sprite;
    if (!s_rp_anm_get_layer || *(u32 *)(anm + 0xb0) < 4) return;
    u8 *l2 = (u8 *)s_rp_anm_get_layer(anm, 2), *l3 = (u8 *)s_rp_anm_get_layer(anm, 3);
    if (l2) l2[0x7c] = !gold;
    if (l3) l3[0x7c] = gold != 0;
}
static void *s_rp_gold_slot[8];
static int rp_gold_slot(void *slot, int set, int clear) {
    for (int i = 0; i < 8; i++)
        if (s_rp_gold_slot[i] == slot) {
            if (clear) s_rp_gold_slot[i] = 0;
            return 1;
        }
    if (set)
        for (int i = 0; i < 8; i++)
            if (!s_rp_gold_slot[i]) { s_rp_gold_slot[i] = slot; break; }
    return 0;
}
static int rp_is_player(void *e) {
    return e && *(int32_t *)((u8 *)e + 0x38) == 1 && *(int32_t *)((u8 *)e + 0x3c) == 0;
}
/* Jar of Wisps (685), REP+ UseActiveItem 0x5c3910..0x5c39f8: each wisp is, with RandomFloat < 0.67 (0xbaa3ac), a
 * random entry (index RandomInt(n - 1) + 1) of the list of active items that have a wisp (ItemConfig type 3, wisp
 * config count >= 1), else the Book of Virtues wisp (584). 1.7.9b (Switch 0x314944) rolls any collectible id
 * (RNG::Random(n - 1) + 1) and falls back to 584 unless it is an active item with a wisp, so almost all wisps are
 * plain. The hook returns id - 1 for the caller's + 1; the caller's own checks (valid, active, wisp, Book of
 * Belial -> 292) stay. */
#define RP_SITE_JAR_WISP 0x314948u
typedef float (*RpRngFloatFn)(void *);
static RpRngFloatFn s_rp_rng_random;
static u32 rp_jar_wisp(void *rng, u32 max) {
    u8 *mgr = manager_ptr();
    void ***v = mgr ? (void ***)(mgr + 0x36538) : NULL;
    if (!v || !s_rp_rng_random || s_rp_rng_random(rng) >= 0.67f) { s_rp_random(rng, max); return 583u; }
    static uint16_t list[1024];
    u32 n = 0, cnt = (u32)(v[1] - v[0]);
    for (u32 i = 0; i < cnt && n < 1024; i++) {
        u8 *it = (u8 *)v[0][i];
        if (!it || *(u32 *)it != 3) continue;
        u8 *w = *(u8 **)(it + 0xd8);
        if (w && *(int16_t *)(w + 0x194) >= 1) list[n++] = (uint16_t)*(u32 *)(it + 4);
    }
    if (n < 2) { s_rp_random(rng, max); return 583u; }
    RP.jar_calls++;
    return (u32)list[s_rp_random(rng, n - 1) + 1] - 1u;
}
HIDDEN __attribute__((used)) u32 rp_random_c(void *rng, u32 max, uintptr_t lr, void *player, void **sp) {
    if (RP.on) {
        uintptr_t o = lr - RP.base;
        if (o == RP_SITE_JAR_WISP) return rp_jar_wisp(rng, max);
        /* Missing No. (258), "rerolls stats twice" (REP+ 1.9.7.19): AddCollectible (0x2972a4) uses the D4, whose RerollAllCollectibles
         * already adds Random(3) - 1 to each of the six stat counters of a holder, and then adds six more rolls itself. 1 = "+0" here
         * after the D4 (x19 = the "is a clone" byte that skips it). The roll of RerollAllCollectibles stays: it is the one a new floor
         * gives. (1.9.7.20's exe has neither roll left, 0x76ac84 / 0x5ce860, so stats never change there; the note's one roll is kept.) */
        /* the call site first: elsewhere x19 is not a pointer (0x24 in Backdrop::pre_render_floor, HW crash 2026-12-22) */
        if (max == 3 && (o == 0x2972b0u || o == 0x2972ccu || o == 0x2972e8u || o == 0x297304u || o == 0x297320u || o == 0x29733cu) &&
            player && !*(const u8 *)player) {
            s_rp_random(rng, max);
            return 1u;
        }
        /* Donation Machine: does a coin jam it? 1.7.9b (PC 0x63dd62, Switch 0x32e47c): Random(2000) < 3n, n = coins given on this
         * floor. REP+ (0x668681 .. 0x6686e5): Random(3000) < 3 * (3n - min(3n, k)), k = the payer's Karma (85) multiplier.
         * x19 = the slot, its Target (+0x3a0) = the payer. The caller compares with 3n: 0 = jam, the largest number = no jam. */
        if (o == 0x32e480u && max == 2000 && player && G.g_Game && *G.g_Game && s_rp_mult_got) {
            u8 *g = (u8 *)*G.g_Game, *payer = *(u8 **)((u8 *)player + 0x3a0);
            if (!payer) {
                u8 ***v = (u8 ***)(g + 0x25c50);
                payer = v[1] > v[0] ? *v[0] : NULL;
            }
            int n = 3 * *(int *)(g + 0x26fa74), k = payer && *(u32 *)(payer + 0x38) == 1 ? s_rp_mult_got(payer, 85) : 0;
            if (n <= 0) return s_rp_random(rng, max);
            return (int)s_rp_random(rng, 3000) < 3 * (n - (k < n ? k : n)) ? 0u : 0xffffffffu;
        }
        /* Keeper / T.Keeper turn heart pickups into blue flies (Entity_Pickup::Update 0x26cff4: picks one of
         * them with RNG::Random(n) from a list at caller sp+0x48, x19 = the pickup, then Remove + AddBlueFlies;
         * a null pick skips all that). REP+ 0x6e436d leaves Gold Hearts (subtype 7, +0x40 here) alone, so
         * they can be touched and break into coins (repplus.lua). */
        if (o == 0x26d018u && player && *(const int32_t *)((u8 *)player + 0x40) == 7 && sp) {
            void **list = (void **)sp[0x48 / 8];
            if (list) { list[0] = NULL; return 0; }
        }
        /* Void portal after The Lamb, ??? and Mega Satan (REP+ 10): 1.7.9b Room::SpawnClearAward rolls
         * RNG::Random(5) == 0 (20%) after their big chest (0x459184), REP+ 0x7fcd95 spawns it with no roll; the
         * other checks (no trophy, Void reachable: Level::IsStageAvailable(12)) stay as they are. */
        if (o == RP_SITE_VOID_PORTAL && max == 5) {
            RP.void_calls++;
            return 0u;
        }
        if (rd_sure_portal(o)) return 0u;
        if ((o == RP_SITE_KM_PAY || o == RP_SITE_BB_PAY) && max == 100 && rp_is_player(player))
            rp_slot_gold_layers((u8 *)rng - 0x3d8, *((u8 *)player + (o == RP_SITE_KM_PAY ? RP_PL_GOLDEN_KEY : RP_PL_GOLDEN_BOMB)));
        if (o == RP_SITE_KM_PAY && max == 100 && rp_is_player(player) && s_rp_rm_gold_key &&
            *((u8 *)player + RP_PL_GOLDEN_KEY)) {
            s_rp_random(rng, max);
            ((void (*)(void *))s_rp_rm_gold_key)(player);
            rp_gold_slot((u8 *)rng - 0x3d8, 1, 0);
            RP.gold_calls++;
            return 0u;
        }
        if (o == RP_SITE_BB_PAY && max == 100 && rp_is_player(player) && s_rp_rm_gold_bomb &&
            *((u8 *)player + RP_PL_GOLDEN_BOMB)) {
            ((void (*)(void *))s_rp_rm_gold_bomb)(player);
            RP.gold_calls++;
            return 36u;
        }
        if (o == RP_SITE_KM_PRIZE && max == 8 && rp_gold_slot((u8 *)rng - 0x3d8, 0, 0)) {
            s_rp_random(rng, max);
            return 0u;
        }
        if (o == RP_SITE_KM_CLIP && max == 2 && rp_gold_slot((u8 *)rng - 0x3d8, 0, 1)) return 1u;
        if (o == RP_SITE_CHAMP_LOOT && max == 3) {
            int m = rp_pm_trinket_mult(5);
            u32 chance = m >= 3 ? 75u : m == 2 ? 66u : m == 1 ? 50u : 33u;
            RP.ph_calls++;
            return s_rp_random(rng, 100) < chance ? 0u : 1u;
        }
        if (o == RP_SITE_DIAPER && max == 100) return s_rp_random(rng, max) < 33u ? 0u : 99u;
        if (o == RP_SITE_KEEPER_DEAL && max == 2 && rp_pm_trinket_mult(171) >= 2) {
            s_rp_random(rng, max);
            return 0u;
        }
        if (o == RP_SITE_TONSIL_INIT && max == 9) return s_rp_random(rng, 7) - 6u;
        if (o == RP_SITE_TONSIL_RESET && max == 9) {
            int16_t *num = (int16_t *)((u8 *)player + RP_PL_TONSIL_NUM);
            /* 1.7.9b added one only while the count was <= 1; REP+ adds one while it is below the cap */
            if (player == s_rp_tonsil_p && s_rp_tonsil_before > 1 && *num < RP.mult(player, 97) + 1) {
                (*num)++;
                *(u32 *)((u8 *)player + RP_PL_CACHE_FLAGS) |= 0x200;
                if (s_rp_eval_items) s_rp_eval_items(player);
            }
            s_rp_tonsil_p = NULL;
            return s_rp_random(rng, 7) - 6u;
        }
        if ((o == RP_SITE_BAGLUNCH || o == RP_SITE_WISHBONE) && max == 50) {
            int m = RP.mult(player, o == RP_SITE_BAGLUNCH ? 105 : 104);
            return s_rp_random(rng, m == 2 ? 10u : m == 3 ? 7u : 20u);
        }
    }
    return s_rp_random(rng, max);
}

/* Broken Ankh (28), REP+ Entity_Player::TriggerDeath 0x7a1e23: revive chance 22/33/50% by multiplier 1/2/3+
 * instead of 1.7.9b's 20% (Switch tests trinket RNG 28's seed % 5 == 0 inline after GetTrinketMultiplier
 * returns to 0x2e53bc; the hook rolls REP+'s chance and moves the seed to the matching residue). */
#define RP_SITE_BROKEN_ANKH 0x2e53bcu
static u32 (*s_rp_free_random_fn)(u32);
/* golden Dim Bulb (101), REP+ EvaluateItems 0x76493c..0x76fa93: while the primary active item has no charge
 * (Switch [sp+0x68] = Player+0x1968 == 0) REP+ adds each bonus times the multiplier, 1.7.9b once. The Switch
 * adds follow GetTrinketMultiplier(101) returning to these sites (caller sp, x20, x21, x23 callee-saved);
 * the hook adds the other (multiplier - 1) bonuses. */
#define RP_SITE_DIM_TEARS 0x281614u   /* tears-up sum [sp+0x190] +0.5 */
#define RP_SITE_DIM_DMG 0x282574u     /* damage-up sum [x23] +1.5 */
#define RP_SITE_DIM_SS 0x283ec4u      /* shot speed [x20] +0.3 */
#define RP_SITE_DIM_RANGE 0x284720u   /* range [x21] +60 */
#define RP_SITE_DIM_SPEED 0x285350u   /* speed [x20] +0.5 */
#define RP_SITE_DIM_LUCK 0x28b138u    /* luck Player+0x1950 +2 */
static void rp_dim_bulb(void *p, int m, uintptr_t o, uintptr_t sp, float *x20, float *x21, float *x23) {
    if (m < 2 || *(u32 *)(sp + 0x68) != 1) return;
    float k = (float)(m - 1);
    if (o == RP_SITE_DIM_TEARS) *(float *)(sp + RP_SP_TEARS_UP) += 0.5f * k;
    else if (o == RP_SITE_DIM_DMG && x23) *x23 += 1.5f * k;
    else if (o == RP_SITE_DIM_SS && x20) *x20 += 0.3f * k;
    else if (o == RP_SITE_DIM_RANGE && x21) *x21 += 60.0f * k;
    else if (o == RP_SITE_DIM_SPEED && x20) *x20 += 0.5f * k;
    else if (o == RP_SITE_DIM_LUCK) *(float *)((u8 *)p + 0x1950) += 2.0f * k;
    else return;
    RP.dim_calls++;
}
HIDDEN __attribute__((used)) int rp_trinket_mult_c(void *p, int id, uintptr_t lr, uintptr_t sp, float *x20, float *x21,
                                                    float *x23) {
    int r = s_rp_mult_got(p, id);
    /* Found Soul (180) in the curse mist: see rp_hk_num_held. The trinkets are put away to +0x2824 there */
    if (id == 180 && lr == RP.base + 0x28a6acu && RP.on && r < 1 && *((const u8 *)p + 0x27e0) &&
        ((*(const u32 *)((const u8 *)p + 0x2824) & 0x7fff) == 180 || (*(const u32 *)((const u8 *)p + 0x2828) & 0x7fff) == 180))
        return 1;
    /* Mom's Toenail (16): REP+ has no timed stomp (1.7.9b PC 0x75d1a1 IsFrameIntervalOf(600 / multiplier), not in
     * the REP+ exe; wiki "Removed in Repentance+"). Switch Entity_Player::update_effects asks the multiplier
     * first at 0x2cdd40 (returns to 0x2cdd44) and skips the stomp when it is < 1. The drop stomp is repplus.lua. */
    if (RP.on && id == 16 && lr == RP.base + 0x2cdd44u) return 0;
    if (RP.on && id == 101 && r >= 2) rp_dim_bulb(p, r, lr - RP.base, sp, x20, x21, x23);
    /* Black Feather (80), REP+ EvaluateItems 0x766872..0x766925 (patch 1.9.7.4): The Mark (79) and The Pact (80)
     * count as evil items too. Switch adds (evil count + Black Lipstick + Daemon's Tail) * 0.5 * multiplier to
     * the damage-up sum (Player+0x1844) after GetTrinketMultiplier(80) returns to 0x28306c; add theirs first */
    if (RP.on && id == 80 && r > 0 && lr == RP.base + 0x28306cu) {
        int n = RP.num(p, 79, false) + RP.num(p, 80, false);
        if (n > 0) *(float *)((u8 *)p + 0x1844) += 0.5f * (float)n * (float)r;
    }
    if (RP.on && r > 0 && id == 28 && lr == RP.base + RP_SITE_BROKEN_ANKH && s_rp_free_random_fn) {
        u8 *rngs = *(u8 **)((u8 *)p + 0x1bc8), *rngs_end = *(u8 **)((u8 *)p + 0x1bd0);
        if (rngs && rngs_end - rngs > 0x1c0) {
            u32 *seed = (u32 *)(rngs + 0x1c0);
            int chance = r == 1 ? 22 : r == 2 ? 33 : 50;
            bool win = s_rp_free_random_fn(100) < (u32)chance;
            u32 v = *seed;
            if (win) v = v - v % 5u, v = v ? v : 5u;
            else if (v % 5u == 0) v += 1u;
            *seed = v;
            RP.skull_calls++;
        }
    }
    /* Perfection (145): the hit that takes the held one also takes the one on the floor (REP+ 1.9.7.22, TakeDamage 0x78307a):
     * the game state flags 53 (dropped, set in repplus.lua) and 54 (gone). GetTrinketMultiplier(145) at 0x2a5930. */
    if (RP.on && id == 145 && lr == RP.base + 0x2a5934u && game_ptr()) {
        u64 *f = (u64 *)((u8 *)game_ptr() + 0x26fa50);
        if (*f >> 53 & 1) *f |= 1ull << 54;
    }
    if (RP.on && lr == RP.base + RP_SITE_TONSIL_MULT) {
        s_rp_tonsil_p = p;
        s_rp_tonsil_before = *(int16_t *)((u8 *)p + RP_PL_TONSIL_NUM);
    }
    return r;
}

/* D4 / D100 / Dice Room / Missing No. (Entity_Player::RerollAllCollectibles, Switch calls CanRerollCollectible at
 * 0x31cb24 and 0x31cb58): REP+'s CanRerollCollectible(item, clicker) (0x7ce620, flag 0 there, 1 for Clicker) also
 * keeps the character's own starting passives: Cain Lucky Foot, Eve Dead Bird / Whore of Babylon, Samson Bloody
 * Lust, Lazarus Anemic, The Lost Holy Mantle, Lilith Incubus / Cambion Conception, Bethany Book of Virtues. */
typedef bool (*RpCanRerollFn)(void *, int);
static RpCanRerollFn s_rp_can_reroll;
/* Clicker (482) in UseActiveItem: 1.7.9b removes the newest rerollable collectible (walks the item history back,
 * CanRerollCollectible at 0x317548, the first yes is removed); REP+ 1.9.7.11 does it only half the time. One roll
 * per use: a "keep" answers no for the rest of that walk (same player, within 10 ms). */
static u32 (*s_rp_clicker_u32)(void);
static void *s_rp_clicker_p;
static s64 s_rp_clicker_tick;
HIDDEN __attribute__((used)) bool rp_can_reroll_c(void *p, int id, uintptr_t lr) {
    bool r = s_rp_can_reroll(p, id);
    if (r && RP.on && lr == RP.base + 0x31754cu && s_rp_clicker_u32) {
        s64 now = nnosGetSystemTick(), f = nnosGetSystemTickFrequency();
        if (p == s_rp_clicker_p && f && (now - s_rp_clicker_tick) < f / 100) return false;
        if (s_rp_clicker_u32() & 1) { s_rp_clicker_p = p; s_rp_clicker_tick = now; return false; }
        s_rp_clicker_p = NULL;
        return true;
    }
    if (!r || !RP.on || (lr != RP.base + 0x31cb28u && lr != RP.base + 0x31cb5cu)) return r;
    switch (*(int32_t *)((u8 *)p + kPlayer_Type)) {
    case 2: return id != 46;
    case 5: return id != 117 && id != 122;
    case 6: return id != 157;
    case 8: return id != 214;
    case 10: return id != 313;
    case 13: return id != 360 && id != 412;
    case 18: return id != 584;
    default: return r;
    }
}

HIDDEN __attribute__((used)) bool rp_remove_trinket_c(void *p, int id, uintptr_t lr) {
    if (RP.on && lr == RP.base + RP_SITE_TONSIL_REMOVE && id == 97 &&
        *(int16_t *)((u8 *)p + RP_PL_TONSIL_NUM) < RP.mult(p, 97) + 1)
        return false;
    return s_rp_remove_trinket(p, id);
}

/* Super Ball (trinket 99), Entity_Player::GetTearHitParams (Switch 0x2aed84; REP+ 0x7c16fe): the bounce
 * chance is 1/n with n = 10 (5 with multiplier 2, 3 with multiplier 3) minus int(luck*0.5), always at n <= 0
 * (REP+), instead of 1/10. 1.7.9b's roll is IsaacRepentance::Random(10) (returns to 0x2aeda0, 0 = bounce),
 * player in x20. */
#define RP_SITE_SUPERBALL 0x2aeda0u
typedef u32 (*RpFreeRandFn)(u32);
static RpFreeRandFn s_rp_free_random;

/* Golden tear trinkets in the same function (REP+ 0x7bfc65..0x7c1967). 1.7.9b rolls Random(n), 0 = the effect:
 * Pinky Eye (30, LR 0x2ad8f8) and Push Pin (31, 0x2ada08) n = max(10 - int(luck*0.5), 1); REP+ rolls a percent:
 * < 10 / 20 / 33 (multiplier 1 / 2 / 3+) + int(luck*5). Chewed Pen (130, 0x2adc88) n = max(10 / 5 / 3 -
 * int(luck*0.5), 1). Black Tooth (95, 0x2aee78) n = 33 / 16 / 11 - int(luck), Jaw Breaker (129, 0x2aef30)
 * n = 10 / 5 / 3 - int(luck), always at n <= 0 (as 1.7.9b's Random(0)). */
#define RP_SITE_PINKY 0x2ad8f8u
#define RP_SITE_PUSHPIN 0x2ada08u
#define RP_SITE_CHEWED 0x2adc88u
#define RP_SITE_BLACKTOOTH 0x2aee78u
#define RP_SITE_JAWBREAKER 0x2aef30u
static int rp_tear_roll(u32 off, void *player, u32 *out) {
    float luck = *(float *)((u8 *)player + kPlayer_Luck);
    int id = off == RP_SITE_PINKY ? 30 : off == RP_SITE_PUSHPIN ? 31 : off == RP_SITE_CHEWED ? 130
           : off == RP_SITE_BLACKTOOTH ? 95 : off == RP_SITE_JAWBREAKER ? 129 : 0;
    if (!id) return 0;
    int m = RP.mult(player, id);
    if (m < 1) return 0;
    RP.tear_calls++;
    if (id == 30 || id == 31) {
        int p = (m == 2 ? 20 : m >= 3 ? 33 : 10) + (int)(luck * 5.0f);
        *out = (int)s_rp_free_random(100) < p ? 0u : 1u;
        return 1;
    }
    int n;
    if (id == 130) {
        n = (m == 2 ? 5 : m >= 3 ? 3 : 10) - (int)(luck * 0.5f);
        if (n < 1) n = 1;
    } else {
        n = (id == 95 ? (m == 2 ? 16 : m >= 3 ? 11 : 33) : (m == 2 ? 5 : m >= 3 ? 3 : 10)) - (int)luck;
        if (n <= 0) { *out = 0; return 1; }
    }
    *out = s_rp_free_random((u32)n) == 0 ? 0u : 1u;
    return 1;
}

/* Red Patch (40), REP+ Entity_Player::TakeDamage 0x774bf5: the rage chance is Random(100) < base + int(luck*5)
 * (greed modes: luck*2.5), base 20/33/50 by multiplier 1/2/3+ (greed 10/20/30), instead of 1.7.9b's
 * Random(max(5 - int(luck*s8), 1)) == 0 (Switch: Random returns to 0x2a518c, player in x19). */
#define RP_SITE_RED_PATCH 0x2a518cu
/* God's Flesh (398), REP+ Entity_Player::GetTearHitParams 0x7c1503: shrinking tears when Random() % 5 == 0 (20%)
 * instead of 1.7.9b's Random(10) == 0 (Switch: returns to 0x2aebd0). */
#define RP_SITE_GODS_FLESH 0x2aebd0u
/* Infamy (242), Entity_Projectile::handle_collision (Switch Random(2) returns to 0x32818c; REP+ 0x65be49..0x65be7f):
 * 1.7.9b blocks the projectile when Random(2) == 0; REP+ rolls Random(4) in greed and greedier (Game difficulty
 * >= 2) and on a block plays SOUND_INFAMY_DEFLECT (863); the count of blocks tells Lua to play it. */
#define RP_SITE_INFAMY 0x32818cu
/* Stone Eye (201, Entity_NPC::ai_stone_eye): 1.7.9b starts its laser on any frame with IsaacRepentance::Random(3)
 * == 0 (returns to 0x1ad2d8, x19 = the NPC) from the moment it wakes; REP+ 1.9.7.4 has it turn a full circle first
 * (it turns 2 degrees a frame, 180 frames), so it cannot fire straight at a player entering from the bottom door. */
/* Technology 2 with Mom's Eye (55) or Loki's Horns (87): Weapon::Fire (0x4a7958) keeps the main beam at 0.13 of the damage and rolls
 * the extra beams (backwards, both sides) on every update, each with the full damage. REP+ (0x9f3edf, 0x9f3faa, 0x9f4003, 0x9f4049,
 * note of 1.9.7.4) gives them 0.13 too and rolls only on updates on which the main beam deals damage (Weapon+0x10). */
#define RP_SITE_TECH2_EYE 0x4a7e14u
#define RP_SITE_TECH2_HORNS 0x4a7e4cu
static bool (*s_rp_laser_tick)(const void *);
static void *(*s_rp_weapon_tech)(void *, const void *, u32, const void *, bool, bool, float);
static bool rp_tech2_skip(uintptr_t lr, const u8 *weapon) {
    u32 at = (u32)(lr - RP.base);
    if ((at != RP_SITE_TECH2_EYE && at != RP_SITE_TECH2_HORNS) || !RP.on || !s_rp_laser_tick) return false;
    const void *beam = *(void *const *)(weapon + 0x10);
    return beam && !s_rp_laser_tick(beam);
}
static void *rp_hk_weapon_tech(void *weapon, const void *pos, u32 offset, const void *dir, bool left, bool one_hit, float mult) {
    u32 at = (u32)((uintptr_t)__builtin_return_address(0) - RP.base);
    if (RP.on && (at == 0x4a7ea4u || at == 0x4a7f20u || at == 0x4a7f80u)) mult = 0.13f;
    return s_rp_weapon_tech(weapon, pos, offset, dir, left, one_hit, mult);
}

/* The Parasite + Tech X (note of 1.9.7.13): when a laser hits a wall, Entity_Laser::trigger_collision of 1.7.9b throws tears only for
 * TEAR_QUADSPLIT (Cricket's Body, 4 tears 90 degrees apart) and just removes TEAR_SPLIT (The Parasite) from their flags, so a ring gives
 * nothing with The Parasite. REP+ .16 (0x96ea56) takes both: The Parasite 2 tears 180 degrees apart, both items 6 tears 60 apart. The tears
 * are the game's own (Switch 0xf687c): half damage, 0.6 scale, height -11.875, speed 10. Laser: flags +0x418, kept flags +0x428, damage
 * +0x35c, scale +0x508, spawner +0x3a8, one-hit +0x44c. */
#define RP_TEAR_SPLIT (1ull << 6)
#define RP_TEAR_QUADSPLIT (1ull << 18)
typedef struct { float v[16]; } RpColorBuf;  // over 16 bytes: returned through x8 like the game's color class
typedef u32 (*RpU32Fn)(void);
static RpU32Fn s_rp_random_u32;
static void (*s_rp_laser_hit)(void *, const Vector2 *, const Vector2 *, float);
static bool (*s_rp_scaled_frame)(const void *, float, float);
static Vector2 (*s_rp_clamped_pos)(const void *, const Vector2 *, float, float, float, float);
static Vector2 (*s_rp_unit_vector)(void);
static RpColorBuf (*s_rp_laser_tear_color)(const void *);
static void *(*s_rp_laser_spawn)(void *, u32, u32, const Vector2 *, const Vector2 *, void *, u32, u32, u32);
static void (*s_rp_tear_height)(void *, float);
static void (*s_rp_tear_scale)(void *, float);
static void (*s_rp_tear_flags)(void *, u64, u64);
static void rp_laser_split(u8 *l, const Vector2 *pos, const Vector2 *dir, bool quad) {
    u8 *g = game_ptr();
    if (!g || !*(void **)(g + 0x21550)) return;
    Vector2 at = s_rp_clamped_pos(*(void **)(g + 0x21550), pos, 1, 1, 1, 1), v = s_rp_unit_vector();
    at.x -= dir->x * 4, at.y -= dir->y * 4;
    v.x *= 10, v.y *= 10;
    RpColorBuf color = s_rp_laser_tear_color(l);
    /* the game's own mask: SPLIT, QUADSPLIT and the shapes a small tear cannot have */
    u64 lo = (*(u64 *)(l + 0x418) | 1ull << 1) & ~(RP_TEAR_SPLIT | RP_TEAR_QUADSPLIT | 1ull << 51 | 7ull << 59);
    u64 hi = *(u64 *)(l + 0x420) & ~(1ull << (114 - 64) | 1ull << (127 - 64));
    int n = quad ? 6 : 2;
    float c = quad ? 0.5f : -1.0f, s = quad ? 0.8660254f : 0.0f;  // turn by 60 or 180 degrees
    for (int i = 0; i < n; i++) {
        u8 *t = s_rp_laser_spawn(g, 2, 0, &at, &v, *(void **)(l + 0x3a8), 0, s_rp_random_u32(), 0);
        if (!t) return;
        void **vt = *(void ***)t;
        s_rp_tear_height(t, -11.875f);
        s_rp_tear_flags(t, lo, hi);
        ((void (*)(void *, float))vt[0x80 / 8])(t, *(float *)(l + 0x35c) * 0.5f);
        s_rp_tear_scale(t, *(float *)(l + 0x508) * 0.6f);
        ((void (*)(void *, const void *, int, int, bool, bool))vt[0x78 / 8])(t, &color, -1, 255, false, true);
        ((void (*)(void *))vt[0x20 / 8])(t);
        v = (Vector2){v.x * c - v.y * s, v.x * s + v.y * c};
    }
}
static void rp_hk_laser_hit(void *laser, const Vector2 *pos, const Vector2 *dir, float dist) {
    u8 *l = laser;
    u64 *flags = (u64 *)(l + 0x418), quad = *flags & RP_TEAR_QUADSPLIT;
    if (!RP.on || !(*flags & RP_TEAR_SPLIT) || (!l[0x44c] && !s_rp_scaled_frame(l, 4, 0))) {
        s_rp_laser_hit(laser, pos, dir, dist);
        return;
    }
    rp_laser_split(l, pos, dir, quad != 0);
    *flags &= ~quad;  // its 4 tears are among the 6
    s_rp_laser_hit(laser, pos, dir, dist);
    *flags |= quad;
    *(u64 *)(l + 0x428) &= ~RP_TEAR_QUADSPLIT;
}

/* Brimstone + Gello (note of 1.9.7.13): with nobody left to aim at, Entity_Familiar::ai_umbilical_baby hands its weapon the target (0, 0),
 * which Weapon::Fire reads as "no target" and ends the beam early. REP+ (0x4323ef) gives it Gello's own position then, and (0x432372)
 * looks for a new enemy on every frame while Gello has none, not on every 8th. Switch calls: 0xde870 and 0xde890; Target +0x3a0. */
static u64 (*s_rp_pick_target)(void *, float, int, u32, const Vector2 *, float);
static u64 (*s_rp_aim_marked)(void *, Vector2 *, u32 *, Vector2 *);
static u64 rp_hk_pick_target(void *fam, float dist, int frames, u32 flags, const Vector2 *dir, float cone) {
    if ((uintptr_t)__builtin_return_address(0) == RP.base + 0xde874u && RP.on && !*(void **)((u8 *)fam + 0x3a0)) frames = 0;
    return s_rp_pick_target(fam, dist, frames, flags, dir, cone);
}
static u64 rp_hk_aim_marked(void *fam, Vector2 *dir, u32 *facing, Vector2 *target) {
    bool gello = (uintptr_t)__builtin_return_address(0) == RP.base + 0xde894u;
    u64 r = s_rp_aim_marked(fam, dir, facing, target);
    if (gello && RP.on && target && target->x == 0 && target->y == 0) *target = *(const Vector2 *)((u8 *)fam + 0x310);
    return r;
}

HIDDEN __attribute__((used)) u32 rp_free_random_c(u32 max, uintptr_t lr, void *player, u8 *x19) {
    if (rp_tech2_skip(lr, x19)) return 1;  // not 0 = no extra beam
    if (RP.on && max == 3 && lr == RP.base + 0x1ad2d8u && x19 && s_rp_ent_frames && s_rp_ent_frames(x19) < 180)
        return 1;
    if (RP.on && max == 2 && lr == RP.base + RP_SITE_INFAMY) {
        u8 *g = game_ptr();
        u32 r = s_rp_free_random(g && *(u32 *)(g + 0x2f0028) >= 2 ? 4 : 2);
        if (r == 0) RP.infamy_calls++;
        return r;
    }
    if (RP.on && x19 && lr == RP.base + RP_SITE_RED_PATCH && RP.mult) {
        u8 *g = game_ptr();
        bool greed = g && *(u32 *)(g + 0x2f0028) >= 2;
        int m = RP.mult(x19, 40);
        int base = m >= 3 ? (greed ? 30 : 50) : m == 2 ? (greed ? 20 : 33) : (greed ? 10 : 20);
        float luck = *(float *)(x19 + kPlayer_Luck);
        RP.tear_calls++;
        return s_rp_free_random(100) < (u32)(base + (int)(luck * (greed ? 2.5f : 5.0f))) ? 0u : 1u;
    }
    if (RP.on && max == 10 && lr == RP.base + RP_SITE_GODS_FLESH) return s_rp_free_random(5);
    if (RP.on && player && lr - RP.base >= RP_SITE_PINKY && lr - RP.base <= RP_SITE_JAWBREAKER) {
        u32 r;
        if (rp_tear_roll((u32)(lr - RP.base), player, &r)) return r;
    }
    if (RP.on && max == 10 && lr == RP.base + RP_SITE_SUPERBALL && player) {
        int m = RP.mult(player, 99);
        int n = (m == 2 ? 5 : m == 3 ? 3 : 10) - (int)(*(float *)((u8 *)player + kPlayer_Luck) * 0.5f);
        RP.superball_calls++;
        if (n <= 0) return 0;
        return s_rp_free_random((u32)n) == 0 ? 0u : 1u;
    }
    return s_rp_free_random(max);
}

/* Blessed Penny (trinket 131), Entity_Pickup::handle_collision (Switch 0x2737bc; REP+ 0x6eae42): 1.7.9b spawns a half soul heart
 * when RNG::Random() >= 0.8334^value (s9, value = the coin's worth); REP+ spawns it when Random() <= a chance
 * from a table by trinket multiplier (1: 0.17/0.30/0.60/0.83, 2: 0.25/0.40/0.70/0.90, 3: 0.30/0.50/0.75/1.0 for
 * worth 1/2/5/10, other worths the first; other multipliers the first row). The worth is read back from s9,
 * the player is at [x29 - 0x18]. */
#define RP_SITE_CURSED_PENNY 0x2737c0u
#define RP_SITE_BURNT_PENNY 0x27359cu
#define RP_SITE_FLAT_PENNY 0x27362cu
#define RP_SITE_BLOODY_PENNY 0x2736c0u

HIDDEN __attribute__((used)) float rp_rng_random_c(void *rng, uintptr_t lr, u8 *fp, float thr) {
    if (RP.on && lr == RP.base + RP_SITE_CURSED_PENNY && fp) {
        void *player = *(void **)(fp - 0x18);
        if (player) {
            static const float kChance[3][4] = {{0.17f, 0.30f, 0.60f, 0.83f}, {0.25f, 0.40f, 0.70f, 0.90f},
                                                {0.30f, 0.50f, 0.75f, 1.0f}};
            static const float kThr[4] = {0.8334f, 0.6946f, 0.4024f, 0.1619f};  // 0.8334^1, ^2, ^5, ^10
            int m = RP.mult(player, 131), row = m == 2 ? 1 : m == 3 ? 2 : 0, col = 0;
            for (int i = 0; i < 4; i++)
                if (thr > kThr[i] - 0.01f && thr < kThr[i] + 0.01f) col = i;
            RP.penny_calls++;
            return s_rp_rng_random(rng) <= kChance[row][col] ? 2.0f : -1.0f;  // >= s9 spawns the heart
        }
    }
    /* Burnt (50), Flat (51), Bloody Penny (49), REP+ 0x6eab6f / 0x6eac4b / 0x6ead1d: the chance threshold
     * (1.7.9b: Random() >= 0.75^worth, Switch LRs below) is lowered by 0.25 per multiplier above 1; the same as
     * adding that to the roll */
    if (RP.on && fp && (lr == RP.base + RP_SITE_BURNT_PENNY || lr == RP.base + RP_SITE_FLAT_PENNY ||
                        lr == RP.base + RP_SITE_BLOODY_PENNY)) {
        void *player = *(void **)(fp - 0x18);
        int id = lr == RP.base + RP_SITE_BURNT_PENNY ? 50 : lr == RP.base + RP_SITE_FLAT_PENNY ? 51 : 49;
        float r = s_rp_rng_random(rng);
        int m = player ? RP.mult(player, id) : 1;
        if (m > 1) { RP.coin_calls++; r += 0.25f * (float)(m - 1); }
        return r;
    }
    return s_rp_rng_random(rng);
}

/* Counterfeit Penny (52), REP+ 0x6eae35: the extra coin is AddCoins(multiplier) instead of AddCoins(1)
 * (Switch Entity_Pickup::handle_collision, AddCoins returns to 0x273788). */
#define RP_SITE_COUNTERFEIT 0x273788u
typedef void (*RpAddCoinsFn)(void *, int);
static RpAddCoinsFn s_rp_add_coins;
HIDDEN __attribute__((used)) void rp_add_coins_c(void *p, int n, uintptr_t lr) {
    if (RP.on && p && n == 1 && lr == RP.base + RP_SITE_COUNTERFEIT) {
        int m = RP.mult(p, 52);
        if (m > 1) { RP.coin_calls++; n = m; }
    }
    s_rp_add_coins(p, n);
}

/* Paper Clip (19), REP+ GridEntity_Lock::TryUnlock 0x711e10 and GridEntity_Door::TryUnlock 0x710db5: with
 * multiplier >= 2 key blocks open without a key, with >= 3 also locked doors (variant 1 or 2), instead of
 * Entity_Player::TryUseKey (Switch: returns to 0x3877e4 in the lock, 0x385428 in the door, door in x19,
 * GridEntity variant at +0xc). */
#define RP_SITE_LOCK_KEY 0x3877e4u
#define RP_SITE_LOCK_KEY_UPD 0x387784u  /* GridEntity_Lock::Update: the player-touch unlock is inlined there */
#define RP_SITE_DOOR_KEY 0x385428u
#define RP_SITE_MEGA_KEY 0x274298u  /* Mega Chest (5.57): every key it asks for is free with Paper Clip (REP+ 1.9.7.22, 0x6f6e91) */
typedef bool (*RpUseKeyFn)(void *);
static RpUseKeyFn s_rp_use_key;
HIDDEN __attribute__((used)) bool rp_use_key_c(void *p, uintptr_t lr, u8 *x19) {
    if (RP.on && p && RP.mult) {
        if ((lr == RP.base + RP_SITE_LOCK_KEY || lr == RP.base + RP_SITE_LOCK_KEY_UPD) && RP.mult(p, 19) >= 2) { RP.clip_calls++; return true; }
        if (lr == RP.base + RP_SITE_DOOR_KEY && x19) {
            s32 var = *(s32 *)(x19 + 0xc);
            if ((var == 1 || var == 2) && RP.mult(p, 19) >= 3) { RP.clip_calls++; return true; }
        }
        if (lr == RP.base + RP_SITE_MEGA_KEY && RP.mult(p, 19) >= 1) { RP.clip_calls++; return true; }
    }
    return s_rp_use_key(p);
}

/* Isaac's Head (54), REP+ Entity_Familiar fire 0x639dd6: Isaac's Head (familiar 3.12) tears do the player's
 * damage with multiplier 2 and 1.5x the player's damage with 3+, instead of 3.5. Switch Entity_Familiar::
 * fire_projectiles keeps it in s13 (callee-saved) until HasTrinket(127) returns to 0xb0b00, familiar in x19.
 * The Soul (57), REP+ Entity_Player::EvaluateItems 0x76efbd: min(multiplier, 3) Blue Baby's Souls (3.13)
 * instead of one (Switch check_familiar returns to 0x28a53c). */
/* golden Lost Cork (106), REP+ Entity_Effect::Update 0x5e82f8..0x5e84c3 / 0x5eb319 / 0x5f128d: the player's creep
 * grows by the owner's multiplier m (1..3; none above): x1.65 / 1.9 / 2.15 instead of a flat 1.65, and the size
 * of a small one (< 0.99) +1 / +1.25 / +1.5 instead of +1. Switch Entity_Effect::Update checks
 * HasTrinket(106) for the creeps 22-26, 44-46, 53, 54, 56, 92, 94, 169 on their first update (returns to
 * 0x85db0, size in s8, effect x19, both callee-saved: Scale +0x470 x1.65 when the size is >= 2.1, else size +1
 * below 0.99, else size x1.65) and for 32, 37, 78, 90 (returns to 0x85e18: Scale x1.65). The hook answers
 * false there and does REP+'s step itself. */
#define RP_SITE_CORK_SIZE 0x85db0u
#define RP_SITE_CORK_SCALE 0x85e18u
static __attribute__((used)) uintptr_t s_rp_cork1_site = (uintptr_t)-1, s_rp_cork2_site = (uintptr_t)-1;
static u32 s_rp_cork_calls;
static float rp_cork_mul(int m) { return m == 3 ? 2.15f : m == 2 ? 1.9f : 1.65f; }
HIDDEN __attribute__((used)) float rp_cork1_c(u8 *p, u8 *eff, float size) {
    if (!RP.on || !p || !eff || !RP.mult) return -1.0f;
    int m = RP.mult(p, 106);
    if (m < 2) return -1.0f;
    s_rp_cork_calls++;
    if (m > 3) return size;
    if (size >= 2.1f) { *(float *)(eff + 0x470) *= rp_cork_mul(m); return size; }
    if (size < 0.99f) return size + (m == 3 ? 1.5f : 1.25f);
    return size * rp_cork_mul(m);
}
HIDDEN __attribute__((used)) u64 rp_cork2_c(u8 *p, u8 *eff) {
    if (!RP.on || !p || !eff || !RP.mult) return 0;
    int m = RP.mult(p, 106);
    if (m < 2) return 0;
    s_rp_cork_calls++;
    if (m <= 3) *(float *)(eff + 0x470) *= rp_cork_mul(m);
    return 1;
}
#define RP_SITE_HEAD_DMG 0xb0b00u
#define RP_SITE_SOUL_FAM 0x28a53cu
static __attribute__((used)) uintptr_t s_rp_head_site = (uintptr_t)-1;
static __attribute__((used)) void *s_rp_has_trinket;
HIDDEN __attribute__((used)) float rp_head_dmg_c(u8 *fam) {
    if (!RP.on || !fam || !RP.mult || ENT_I32(fam, kEnt_Variant) != 12) return -1.0f;
    u8 *p = *(u8 **)(fam + 0x400);
    if (!p) return -1.0f;
    int m = RP.mult(p, 54);
    if (m < 2) return -1.0f;
    RP.head_calls++;
    float d = *(float *)(p + kPlayer_Damage);
    return m >= 3 ? d * 1.5f : d;
}
typedef u64 (*RpCheckFamFn)(void *, u32, int, void *, const void *, int);
static RpCheckFamFn s_rp_check_fam;
HIDDEN __attribute__((used)) u64 rp_check_fam_c(void *p, u32 var, int count, void *rng, const void *item, int sub,
                                                 uintptr_t lr) {
    if (RP.on && p && var == 13 && count == 1 && lr == RP.base + RP_SITE_SOUL_FAM && RP.mult) {
        int m = RP.mult(p, 57);
        if (m > 1) { RP.head_calls++; count = m < 3 ? m : 3; }
    }
    return s_rp_check_fam(p, var, count, rng, item, sub);
}

/* Cursed Skull (43), REP+ Entity_Player::TakeDamage 0x7785d5: with multiplier >= 2 the teleport goes to a random
 * room of a special type (shop, treasure, miniboss, secret, super secret, arcade, library, sacrifice,
 * Isaac's, barren, chest, dice, planetarium) through REP+ 0x7ce2b0 instead of Game::MoveToRandomRoom
 * (Switch: returns to 0x2a8774). Not done: the x3 health threshold of 2. */
#define RP_SITE_CURSED_SKULL 0x2a8774u
typedef void (*RpMoveRandFn)(void *, bool, u32, void *);
typedef void (*RpTransFn)(void *, int, int, int, void *, int);
static RpMoveRandFn s_rp_move_random;
static RpTransFn s_rp_transition;
HIDDEN __attribute__((used)) void rp_move_random_c(u8 *g, bool b, u32 seed, void *p, uintptr_t lr) {
    if (RP.on && g && p && lr == RP.base + RP_SITE_CURSED_SKULL && RP.mult && RP.mult(p, 43) >= 2 && s_rp_transition) {
        static const u8 ok[25] = {[2] = 1, [4] = 1, [6] = 1, [7] = 1, [8] = 1, [9] = 1, [11] = 1, [12] = 1, [13] = 1,
                                  [18] = 1, [19] = 1, [20] = 1, [21] = 1, [24] = 1};
        s32 cur = *(s32 *)(g + 0x21558), n = *(s32 *)(g + 0x21510), idx[64], k = 0;
        for (s32 i = 0; i < n && i < 512 && k < 64; i++) {
            u8 *d = g + 0x18 + 0x100 * i, *data = *(u8 **)(d + 0x10);
            if (!data) continue;
            s32 t = *(s32 *)(data + 8), gi = *(s32 *)d;
            if (t > 0 && t < 25 && ok[t] && gi != cur && gi >= 0) idx[k++] = gi;
        }
        if (k > 0) {
            RP.skull_calls++;
            s_rp_transition(g, idx[seed % (u32)k], -1, 3, p, -1);
            return;
        }
    }
    s_rp_move_random(g, b, seed, p);
}

/* Purple Heart (trinket 5), Entity_NPC::load_entity_config (Switch 0x108a9c; REP+ 0x6bbbeb): the champion chance
 * is multiplied by 3 * multiplier in REP+ instead of 2 * multiplier. 1.7.9b computes s8 *= 2 * PlayerManager::
 * GetTrinketMultiplier(5) right after the call (returns to 0x108aa0): the stub multiplies s8 by 1.5 there. */
#define RP_SITE_PURPLE_HEART 0x108aa0u
static __attribute__((used)) uintptr_t s_rp_ph_site = (uintptr_t)-1;

HIDDEN __attribute__((used)) float rp_ph_factor_c(void) {
    if (!RP.on) return 1.0f;
    RP.ph_calls++;
    return 1.5f;
}

/* Child Leash (trinket 89) and Hive Mind, Entity_Familiar::GetMultiplier (Switch 0xaac80; REP+ 0x60dfba): REP+ adds
 * 0.25 per trinket multiplier to the base (1, 2 with BFFS!) before the Tainted Bethany x0.75 and hologram
 * x0.25 factors. The whole function is hooked: those factors are recomputed to scale the added part. */
typedef float (*RpFamMultFn)(void *);
typedef bool (*RpPlayerBoolFn)(void *);
static RpFamMultFn s_rp_fam_mult;
static RpPlayerBoolFn s_rp_is_hologram;

static float rp_hk_fam_mult(void *fam) {
    float r = s_rp_fam_mult(fam);
    if (!RP.on || !fam) return r;
    u8 *p = *(u8 **)((u8 *)fam + 0x400);
    if (!p) return r;
    /* Hive Mind (248) and Abyss locusts (REP+ 0x60dfa0 checks variant 231 by number): 1.7.9b already returns 2
     * for them through the locust's EntityConfig flags (HW: locust hit 3.5 -> 4.38 with Hive Mind, hooks off,
     * same as BFFS!), so nothing is added here */
    int m = RP.mult(p, 89);
    if (m <= 0) return r;
    float f = *(int32_t *)(p + 0x1738) == 36 ? 0.75f : 1.0f;
    if (s_rp_is_hologram && s_rp_is_hologram(p)) f *= 0.25f;
    RP.leash_calls++;
    return r + 0.25f * (float)m * f;
}

/* Tick (trinket 53): 1.7.9b lets a held Tick be swapped only for Match Stick (41); REP+ also for A Lighter
 * (135) (REP+ 0x771a30). Entity_Player::TryHoldTrinket (Switch 0x2a1ee8, from Pickup::handle_collision) uses
 * the new trinket only for that check, so A Lighter is asked about as Match Stick. */
typedef bool (*RpHoldTrinketFn)(void *, u32);
static RpHoldTrinketFn s_rp_try_hold_trinket;

static bool rp_hk_try_hold_trinket(void *p, u32 id) {
    if (RP.on && (id & 0x7fffu) == 135) return s_rp_try_hold_trinket(p, 41u | (id & 0x8000u));
    return s_rp_try_hold_trinket(p, id);
}

/* Flip (711): REP+'s items.xml charges it 6 rooms, Tainted Lazarus (types 29 and 38) keeps 4 (REP+
 * GetActiveMaxCharge(item, var) 0x7915fc). The Switch item version is only called directly, so the slot
 * version Entity_Player::GetActiveMaxCharge(int) (HUD, room clear, use, NeedsCharge...) is hooked. */
typedef int (*RpSlotChargeFn)(void *, int);
static RpSlotChargeFn s_rp_slot_max_charge;

static int rp_hk_slot_max_charge(void *p, int slot) {
    int r = s_rp_slot_max_charge(p, slot);
    if (RP.on && p && slot >= 0 && slot < 4 && *(int32_t *)((u8 *)p + 0x1964 + slot * 0x1c) == 711) {
        int t = *(int32_t *)((u8 *)p + 0x1738);
        if (t == 29 || t == 38) return 4;
    }
    return r;
}

/* Linger Bean (447), Entity_Player::update_effects (Switch 0x2d4f34; REP+ 0x79e4eb): the cloud comes when
 * the firing counter (Player+0x1d68) is 0 or 1 mod 240 (REP+) instead of mod 450. The modulo is inline, so
 * the hook of StageTransition::IsActive, the call right after HasCollectible(447) (returns to 0x2d4f5c),
 * answers true there (the game then skips its own spawn) and spawns the cloud itself on REP+'s frames,
 * as the game's block does (0x2d4f60..0x2d5034): EFFECT 105 at the player, no velocity, spawner the
 * player; SubType 1 with trinket 134 (1.9.7.22 0x7ad007), which repplus.lua shows twice as large; then the entity's vtable slot 4. */
/* Bomb rocks make bridges (REP+ 10). Game::BombDamage destroys each grid in range with Room::DestroyGrid
 * and, when that returns true for a solid grid, calls Room::TryMakeBridge on the pit one tile further along
 * the blast (0x355a84..0x355b10). A bomb rock's Destroy only arms it (state 1 -> 3, explodes on its next
 * update) and returns false (GridEntity_Rock::Destroy 0x38fcf0..0x38fd2c), so in Repentance it never bridged
 * (checked on the console: a rock bridges, a bomb rock does not). With REP+ on, arming a bomb rock at that
 * site counts as destroying it, so the same bridge code runs. */
/* Destroying a Devil Beggar, Key Master or Bomb Bum gives the +35% devil deal chance (REP+ 10). 1.7.9b
 * Entity_Slot::TakeDamage, after Entity::BloodExplode (0x330808), sets Level state flag 0 (STATE_BUM_KILLED,
 * read by Room::GetDevilRoomChance 0x466458: +0.35) for beggars 4, 18 and 13, flag 1 for the Devil Beggar
 * (5) and nothing for 7 and 9; REP+ 0x665507 sets flag 0 for 4, 5, 18, 7, 9 and 13. Flag 1 is still set
 * for 5 here (REP+ no longer does; nothing in the deal chances reads it). */
#define RP_SITE_SLOT_BLOOD 0x33080cu
#define RP_GAME_LEVEL_FLAGS 0x215f0u
typedef void (*RpVoidFn)(void *);
static RpVoidFn s_rp_blood_explode;
HIDDEN __attribute__((used)) void rp_blood_explode_c(void *e, uintptr_t lr) {
    if (RP.on && lr == RP.base + RP_SITE_SLOT_BLOOD && e && game_ptr()) {
        int32_t v = *(int32_t *)((u8 *)e + 0x3c);
        if (v == 5 || v == 7 || v == 9) {
            *(uint64_t *)((u8 *)game_ptr() + RP_GAME_LEVEL_FLAGS) |= 1u;
            RP.bum_calls++;
        }
    }
    s_rp_blood_explode(e);
}
/* A Key Master takes no key while the player has a Golden Key, a Bomb Bum no bomb while they have a Golden
 * Bomb (REP+ 0x662ced / 0x662d15 jump straight to the payout). 1.7.9b Entity_Slot::handle_collision needs
 * Keys >= 1 / Bombs >= 1 and takes one (0x32f434 / 0x32f450), unless Entity::IsForcedCollision (called first,
 * 0x32f1f4) was true, which goes straight to the payout (0x32f2cc). So at that site it answers true for these. */
#define RP_SITE_SLOT_FORCED 0x32f1f8u
typedef bool (*RpForcedFn)(void *);
static RpForcedFn s_rp_forced;
HIDDEN __attribute__((used)) bool rp_forced_c(void *slot, void *other, uintptr_t lr) {
    bool r = s_rp_forced(slot);
    if (!r && RP.on && lr == RP.base + RP_SITE_SLOT_FORCED && slot && other &&
        *(int32_t *)((u8 *)other + 0x38) == 1) {
        int32_t v = *(int32_t *)((u8 *)slot + 0x3c);
        if ((v == 7 && *((u8 *)other + RP_PL_GOLDEN_KEY)) || (v == 9 && *((u8 *)other + RP_PL_GOLDEN_BOMB)))
            return true;
    }
    return r;
}
/* A card or pill goes behind a pocket active item (REP+ 10: tainted characters' eternal pocket items).
 * 1.7.9b Entity_Player::add_pocketitem (0x2e8984) always puts the new item in slot 0 and shifts the rest
 * right; REP+ 0x7a3eba puts it in slot 1 when slot 0 holds a pocket active (type 2, id > 0) and the new one
 * is not an active. The drop of a full pocket before it is the same in both, so after the game's own call
 * slots 0 and 1 are put back in REP+'s order. When the game then dropped the new item itself (the
 * Player+0x390 case, 0x2e8ac4; REP+ drops the same item, 0x7a3f6e), slot 0 is already the active. */
#define RP_PL_POCKET 0x1c10
typedef void (*RpAddPocketFn)(void *, int, int);
static RpAddPocketFn s_rp_add_pocket;
HIDDEN __attribute__((used)) void rp_add_pocket_c(void *p, int id, int type) {
    u32 *sl = (u32 *)((u8 *)p + RP_PL_POCKET);
    u32 a0 = sl[0], a1 = sl[1];
    bool behind = RP.on && p && type != 2 && (int32_t)a0 > 0 && a1 == 2;
    s_rp_add_pocket(p, id, type);
    if (behind && sl[0] == (u32)id && sl[1] == (u32)type) {
        /* shifted: slot 1 was the active; full and not shifted: REP+ writes slot 1 instead of slot 0 */
        sl[2] = (u32)id;
        sl[3] = (u32)type;
        sl[0] = a0;
        sl[1] = a1;
        RP.pocket_calls++;
    }
}
/* Horse Gulp! (43), REP+ UsePill 0x7c7396: before the Smelter use, the held trinkets (PC Player+0x16c0/0x16c4,
 * Switch +0x1ab0/+0x1ab4) become golden (| 0x8000), then all cache flags and EvaluateItems. Called by the
 * loader's UsePill hook before the game's own UsePill. */
#define RP_PL_TRINKETS 0x1ab0
static void rp_pre_use_pill(void *p, int effect, int color) {
    if (!RP.on || !p || effect != 43 || !(color & 0x800)) return;
    u32 *t = (u32 *)((u8 *)p + RP_PL_TRINKETS);
    for (int i = 0; i < 2; i++)
        if (t[i]) t[i] |= 0x8000u;
    *(u32 *)((u8 *)p + RP_PL_CACHE_FLAGS) |= 0xffffu;
    if (s_rp_eval_items) s_rp_eval_items(p);
    RP.gulp_calls++;
}
#define RP_SITE_BOMB_BRIDGE 0x355a88u
typedef bool (*RpDestroyGridFn)(void *, int, bool, bool);
static RpDestroyGridFn s_rp_destroy_grid;
HIDDEN __attribute__((used)) bool rp_destroy_grid_c(void *room, int idx, bool a, bool b, uintptr_t lr) {
    u8 *ge = 0;
    int32_t st0 = -1;
    if (RP.on && lr == RP.base + RP_SITE_BOMB_BRIDGE && room && idx >= 0 && idx <= 0x1bf) {
        ge = *(u8 **)((u8 *)room + 0x30 + (size_t)idx * 8);
        if (ge && *(int32_t *)(ge + 8) == 5) st0 = *(int32_t *)(ge + 0x10);
        else ge = 0;
    }
    bool r = s_rp_destroy_grid(room, idx, a, b);
    if (!r && ge && st0 != 3 && *(int32_t *)(ge + 0x10) == 3) {
        RP.bridge_calls++;
        return true;
    }
    return r;
}
#define RP_SITE_LINGER 0x2d4f5cu
#define RP_GOT_VEC_ZERO 0xaac660u
typedef bool (*RpBoolFn)(void *);
static RpBoolFn s_rp_stage_active;
static void *hk_spawn_ex(void *g, u32 type, u32 var, const Vector2 *pos, const Vector2 *vel, void *spawner, u32 sub,
                         u32 seed, u32 flags);

HIDDEN __attribute__((used)) bool rp_stage_active_c(void *st, uintptr_t lr, u8 *p) {
    bool r = s_rp_stage_active(st);
    if (r || !RP.on || lr != RP.base + RP_SITE_LINGER) return r;
    u32 n = *(u32 *)(p + 0x1d68);
    if (p[0x400] && *(int32_t *)(p + 0x404) <= 0 && *(int32_t *)(p + 0x408) <= 0 && n >= 2 && n % 240u <= 1 &&
        s_rp_random_u32 && game_ptr()) {
        const Vector2 *zero = *(const Vector2 **)(RP.base + RP_GOT_VEC_ZERO);
        u8 *e = (u8 *)hk_spawn_ex(game_ptr(), 1000, 105, (const Vector2 *)(p + 0x310), zero, p, RP.mult(p, 134) >= 1, s_rp_random_u32(), 0);
        if (e) {
            ((void (*)(void *))(*(void ***)e)[4])(e);
        }
        RP.linger_calls++;
    }
    return true;  // the game's own spawn (mod 450) is skipped
}

/* Mega Blast (441) in Entity_Player::FullCharge (batteries etc.; Switch 0x299634, REP+ 0x7c3cbd): charges
 * GetActiveMaxCharge/2 (REP+) instead of /4 unless forced. Hooked whole (it only computes the amount and
 * tail-calls AddActiveCharge(amount, slot, true, false, force)). */
typedef int (*RpFullChargeFn)(void *, int, bool);
typedef int (*RpMaxChargeFn)(void *, int);
typedef int (*RpAddChargeFn)(void *, int, int, bool, bool, bool);
static RpFullChargeFn s_rp_full_charge;
static RpMaxChargeFn s_rp_max_charge;
static RpAddChargeFn s_rp_add_charge;

/* Battery Bum (REP+ 1.9.7.11): its charge payout is an Entity_Effect timer (callback Switch 0x32f120) that per tick
 * calls AddActiveCharge(1, slot, false, true, false) for slots 0, 1, 2, 3 until one takes it, so slot 0 got
 * overcharged before a second active was filled. REP+ fills every active first, then overcharges. Hooked at the
 * slot-0 call (LR 0x32f15c); the later per-slot calls of the same tick (LR 0x32f17c / 0x32f19c) only run when
 * nothing at all was taken, and then nothing can be. */
static RpAddChargeFn s_rp_add_charge_got;
HIDDEN __attribute__((used)) int rp_add_charge_c(void *p, int n, int slot, bool flash, bool over, bool force,
                                                 uintptr_t lr) {
    if (RP.on && s_rp_add_charge && n == 1 && over && !force) {
        if (lr == RP.base + 0x32f15cu) {
            for (int pass = 0; pass < 2; pass++)
                for (int sl = 0; sl < 4; sl++) {
                    /* ActiveItemDesc (0x1c each at +0x1964): item, charge, battery charge. AddActiveCharge
                     * overcharges with The Battery whatever its flag, so the first pass skips full slots */
                    const int32_t *d = (const int32_t *)((u8 *)p + 0x1964 + sl * 0x1c);
                    if (!d[0] || (pass == 0 && (!s_rp_max_charge || d[1] >= s_rp_max_charge(p, sl)))) continue;
                    int r = s_rp_add_charge(p, 1, sl, flash, pass == 1, false);
                    if (r) return r;
                }
            return 0;
        }
        if (lr == RP.base + 0x32f17cu || lr == RP.base + 0x32f19cu) return 0;
    }
    return s_rp_add_charge_got(p, n, slot, flash, over, force);
}

/* Sharp Plug (205) with Tainted Magdalene (22), REP+ 1.9.7.11 (.16 0x79387d): in the loop that pays the missing charges with
 * health (Entity_Player::control_active_item, Switch 0x2ca910) a hit on a soul heart or on a red heart that bleeds away by
 * itself (2 heart containers stay, 3 with Birthright) is worth half a charge: every first such hit gives none and is not
 * counted. The hearts are remembered at the item's config lookup before the loop (LR 0x2c9dc4) and after each hit. */
HIDDEN __attribute__((used)) uintptr_t s_rp_plug_site;
static struct { void *p; int32_t red, soul; bool half; } s_rp_plug;
static void rp_plug_begin(void *p) {
    s_rp_plug.p = p, s_rp_plug.half = false;
    if (p) s_rp_plug.red = *(const int32_t *)((u8 *)p + 0x16bc), s_rp_plug.soul = *(const int32_t *)((u8 *)p + 0x16c4);
}
HIDDEN __attribute__((used)) int rp_plug_hit_c(void *p, int n, int slot, bool flash, bool over, bool force) {
    if (RP.on && p == s_rp_plug.p && *(const int32_t *)((u8 *)p + 0x1738) == 22) {
        int32_t red = *(const int32_t *)((u8 *)p + 0x16bc), soul = *(const int32_t *)((u8 *)p + 0x16c4);
        bool bleeds = soul < s_rp_plug.soul || (red < s_rp_plug.red && red >= (RP.has(p, 619, false) ? 6 : 4));
        s_rp_plug.red = red, s_rp_plug.soul = soul;
        if (bleeds) {
            s_rp_plug.half = !s_rp_plug.half;
            if (s_rp_plug.half) return 1;
        }
    }
    s_rp_add_charge_got(p, n, slot, flash, over, force);
    return 0;
}

/* Battery Bum's charge payout first checks ItemConfig::GetCollectible(slot-0 item) (LR 0x32ae9c, x22 = the
 * player), so with only a pocket active (tainted characters) nothing was charged; REP+ charges the pocket item
 * then. Here the pocket item's config is returned for an empty slot 0. */
typedef void *(*RpGetCollFn)(void *, int);
static RpGetCollFn s_rp_get_coll_got;
HIDDEN __attribute__((used)) void *rp_get_coll_c(void *cfg, int id, uintptr_t lr, void *x22, void *x19) {
    if (lr == RP.base + 0x2c9dc4u) rp_plug_begin(x19);
    if (id == 0 && RP.on && lr == RP.base + 0x32ae9cu && x22) {
        int pocket = *(const int32_t *)((u8 *)x22 + 0x1964 + 2 * 0x1c);
        if (pocket > 0) id = pocket;
    }
    return s_rp_get_coll_got(cfg, id);
}

/* Keeper / T.Keeper healing with coins (Entity_Player::AddCoins 0x2800ac -> AddHearts(2n)): REP+ AddCoins
 * 0x7597d1 calls TriggerHeartPickedUp when the hearts went up, so it counts for Immaculate Conception (1.9.7.13). */
typedef void (*RpAddHeartsFn)(void *, int, bool);
static RpAddHeartsFn s_rp_add_hearts_got;
static void (*s_rp_heart_picked)(void *);
HIDDEN __attribute__((used)) void rp_add_hearts_c(void *p, int n, bool b, uintptr_t lr) {
    if (!(RP.on && s_rp_heart_picked && lr == RP.base + 0x2800b0u)) { s_rp_add_hearts_got(p, n, b); return; }
    int32_t before = *(const int32_t *)((u8 *)p + 0x16bc);
    s_rp_add_hearts_got(p, n, b);
    if (*(const int32_t *)((u8 *)p + 0x16bc) > before) s_rp_heart_picked(p);
}

/* Star of Bethlehem stat boost = Hallowed Ground (REP+ 1.9.7.11): Switch ai_north_star (0xce624) gives each
 * player in the aura AddHallowedGroundCountdown(2) and then ++player+0x245c, which EvaluateItems (0x283988) turns
 * into damage x1.5^n on top of the Hallowed x1.2. REP+ North Star (0x64e0f5) only adds the countdown. The
 * increment is inline right after the call, so the hook takes one off first (u16, wraps back to the old value). */
typedef void (*RpHallowFn)(void *, int);
static RpHallowFn s_rp_hallow_got;
HIDDEN __attribute__((used)) void rp_hallow_c(void *p, int n, uintptr_t lr) {
    if (RP.on && lr == RP.base + 0xce628u) *(uint16_t *)((u8 *)p + 0x245c) -= 1;
    s_rp_hallow_got(p, n);
}

/* The Siren no longer charms Isaac's Heart (familiar 62) or Incubus (80) (REP+ 1.9.7.11): Entity_Familiar::CanCharm
 * (Switch 0xaac0c, a per-variant table; used by the Siren and her song effect) answers no for them. */
typedef bool (*RpCanCharmFn)(void *);
static RpCanCharmFn s_rp_can_charm;
HIDDEN __attribute__((used)) bool rp_can_charm_c(void *f) {
    if (RP.on) {
        int32_t v = *(const int32_t *)((u8 *)f + 0x3c);
        if (v == 62 || v == 80) return false;
    }
    return s_rp_can_charm(f);
}

/* Necromancer (REP+ player form 15: Necronomicon 35 + Missing Page 2 262 + trinket A Missing Page 48): a
 * Necronomicon slot with VarData 1 is "powered" (Lua sets it on each new floor, REP+ TriggerNewStage
 * 0x7a5def). REP+ GetActiveMaxCharge(item, vardata) 0x79163c gives it 10 and GetActiveMinUsableCharge
 * 0x791733 gives 1, so it can be used at any charge; each use takes 1 (UseActiveItem 0x5b4977, in Lua).
 * Switch: both are reached through the GOT (GetActiveMaxCharge(slot) from HUD, control_active_item,
 * Discharge..., GetActiveMinUsableCharge(item, vardata) from control_active_item, Discharge, HasFullCharge). */
#define RP_SLOT(p, s, o) (*(int32_t *)((u8 *)(p) + 0x1964 + (s) * 0x1c + (o)))
static RpMaxChargeFn s_rp_max_charge_got;
typedef int (*RpMinUsableFn)(void *, int, int);
/* Milk! (familiar 100), REP+ Entity_Familiar::CanBlockProjectiles 0x612b80: it blocks shots until broken
 * (REP+ SubType = hits taken < Familiar+0xf38 = 10). 1.7.9b Milk does not block. On Switch the hits are counted
 * in repplus.lua and the vanilla SubType stays 0 until the 10th hit breaks it, so it blocks while SubType is 0.
 * Lil Portal (232) blocks them only in flight since 1.9.7.22 (0x6189f0: +0xd4c < 0, Switch +0xd60), not in the notes. */
typedef bool (*RpCanBlockFn)(void *f);
static RpCanBlockFn s_rp_can_block;
static bool rp_hk_can_block(void *f) {
    if (RP.on && f && *(s32 *)((u8 *)f + 0x3c) == 100) return *(s32 *)((u8 *)f + 0x40) == 0;
    if (RP.on && f && *(s32 *)((u8 *)f + 0x3c) == 232 && *(s32 *)((u8 *)f + 0xd60) >= 0) return false;
    return s_rp_can_block(f);
}
/* Jacob & Esau "Better" controls (REP+ option JacobEsauControls, options.ini, default 1 = Better, Options+0x98;
 * read in Entity_Player::control_active_item 0x791e2e and control_pocket_item 0x7a411a). 0 = Classic = 1.7.9b:
 * Jacob's active and pocket use Item (9), Esau's Pill/Card (10), drop (11) held switches actives -> pockets.
 * Better: actives on Item, pockets on Pill/Card, drop held switches Jacob -> Esau. The Switch functions ask
 * IsActionPressed/Triggered(9 or 10) and then IsActionPressed(11) (active: & !drop, pocket: & drop), so while
 * one of them runs for a twin those first questions are answered for the Better layout. */
static int s_rp_je_mode;  // 0 off, 1 active slot 0, 2 active other slot, 3 pocket
static bool s_rp_je_esau;
static int s_rp_je_controls = 1;
typedef void (*RpCtrlActiveFn)(void *, int);
typedef void (*RpCtrlPocketFn)(void *);
static RpCtrlActiveFn s_rp_ctrl_active;
static RpCtrlPocketFn s_rp_ctrl_pocket;
static bool rp_je_twin(void *pl, bool *esau) {
    u8 *p = pl;
    s32 t = *(s32 *)(p + 0x1738);
    if (t != 19 && t != 20) return false;
    u8 *tw = *(u8 **)(p + 0x2580);
    if (!tw) return false;
    *esau = *(s32 *)(tw + 0x19f0) < *(s32 *)(p + 0x19f0);  // 1.7.9b: the twin with the lower index is the main one
    return true;
}
static void rp_hk_ctrl_active(void *p, int slot) {
    bool e;
    if (RP.on && s_rp_je_controls && p && rp_je_twin(p, &e)) {
        s_rp_je_mode = slot ? 2 : 1, s_rp_je_esau = e;
        s_rp_ctrl_active(p, slot);
        s_rp_je_mode = 0;
        return;
    }
    s_rp_ctrl_active(p, slot);
}
static void rp_hk_ctrl_pocket(void *p) {
    bool e;
    if (RP.on && s_rp_je_controls && p && rp_je_twin(p, &e)) {
        s_rp_je_mode = 3, s_rp_je_esau = e;
        s_rp_ctrl_pocket(p);
        s_rp_je_mode = 0;
        return;
    }
    s_rp_ctrl_pocket(p);
}
static int rp_je_action(int trig, void *im, u32 action, u32 ctrl, u32 *pp) {
    if (!s_rp_je_mode || action < 9 || action > 11 || !s_action_pressed || !s_action_triggered) return -1;
    if (action == 11) {
        bool d = s_action_pressed(im, 11, ctrl, pp);
        int m = s_rp_je_mode;
        s_rp_je_mode = 0;  // only the first questions of the function
        if (m == 3) return s_rp_je_esau ? d : !d;  // the pocket wants drop held
        return s_rp_je_esau ? !d : d;              // the active wants drop up
    }
    /* the twin the drop button does not select is not asked at all: KAGE's IsActionTriggered answers an action
     * once, so Jacob's question would take the Item press from Esau (drop + Item, Jacob also holding an active) */
    if (s_action_pressed(im, 11, ctrl, pp) != s_rp_je_esau) return 0;
    u32 a = s_rp_je_mode == 1 ? 9 : 10;
    return (trig ? s_action_triggered : s_action_pressed)(im, a, ctrl, pp);
}
static int core_rp_je(lua_State *l) {
    if (lua_gettop(l) >= 1) s_rp_je_controls = (int)luaL_checkinteger(l, 1) != 0;
    lua_pushinteger(l, s_rp_je_controls);
    return 1;
}
static RpMinUsableFn s_rp_min_usable;
static bool rp_necro_on(void *p) {
    return RP.mult && RP.has(p, 35, false) && RP.has(p, 262, false) && RP.mult(p, 48) >= 1;
}
static int rp_hk_max_charge(void *p, int slot) {
    if (RP.on && p && slot >= 0 && slot < 3 && RP_SLOT(p, slot, 0) == 35 && RP_SLOT(p, slot, 0x18) == 1 && rp_necro_on(p)) {
        RP.necro_calls++;
        return 10;
    }
    return s_rp_max_charge_got(p, slot);
}
static int rp_hk_min_usable(void *p, int item, int vardata) {
    if (RP.on && p && item == 35 && vardata == 1 && rp_necro_on(p)) return 1;
    return s_rp_min_usable(p, item, vardata);
}

/* The powered Necronomicon's charge bar is purple: REP+ HUD 0x846f2f colours the bar fill with tint 0.6 and
 * colorize (1.2, 0.6, 1.2, 1). Switch PlayerHUD::RenderActiveItem draws the fill with ANM2::Render (returns to
 * 0x3a5274) with the player in x27 and the slot at [sp+0x48]; the hook sets the sprite colour (ANM2+0xe8:
 * tint[4], colorize[4], offset[3]) for that one call and puts it back. */
#define RP_SITE_CHARGE_FILL 0x3a5274u
static __attribute__((used)) uintptr_t s_rp_fill_site = (uintptr_t)-1;
/* PlayerHUD::RenderHearts draws 1.7.9b's single Holy Mantle icon with ANM2::Render returning to 0x3a3afc (x19 =
 * the player). repplus.lua draws REP+'s per-source shield icons itself for the player it names through
 * C.repplus(nil, player): that player's native icon is skipped, or both would show (Egor 2026-12-21). */
#define RP_SITE_HOLY_ICON 0x3a3afcu
static __attribute__((used)) uintptr_t s_rp_holy_site = (uintptr_t)-1;
static __attribute__((used)) uintptr_t s_rp_holy_player;
/* Red Skull (Death's Head 212.4, Entity_NPC::ai_deaths_head): REP+ 0x53389d does not start its "Attack" while the
 * skull has FLAG_SHRINK (1 << 24, Entity+0x1b8); 1.7.9b (PC 0x520c3d) has no such check. On the Switch the
 * uncontrolled start rolls Entity::IsFrame(6, 0) (returns to 0x1d82d0, x26 = the skull); the hook answers false
 * there while the flag is set. */
#define RP_SITE_REDSKULL_FRAME 0x1d82d0u
static __attribute__((used)) uintptr_t s_rp_redskull_site = (uintptr_t)-1;
static __attribute__((used)) void *s_rp_is_frame_got;
static u32 s_rp_redskull_calls;
HIDDEN __attribute__((used)) bool rp_is_frame_c(void *e, int freq, int off, const u8 *npc) {
    if (RP.on && npc && (*(const uint64_t *)(npc + 0x1b8) & (1ull << 24))) {
        s_rp_redskull_calls++;
        return false;
    }
    return ((bool (*)(void *, int, int))s_rp_is_frame_got)(e, freq, off);
}
/* Tainted Isaac: taking an item moves his 8 (12 with Birthright) inventory slots (Entity_Player+0x24f8) down by one and
 * leaves slot 0 empty (-1) for the queued item. When Void / Abyss destroys that queued item the hole stayed in slot 0, and
 * control_drop_pocket_items (0x2cb478) cycles only the slots before the first hole: nothing, until the next passive
 * item. REP+ 1.9.7.20 DestroyQueueItem (0x766399, note of 1.9.7.19) moves the hole to the end, as here. */
static void (*s_rp_destroy_queue)(void *);
static void (*s_rp_inval_history)(void *hud, bool, bool);  // HUD::InvalidateItemHistory
static void rp_hk_destroy_queue(void *p) {
    s_rp_destroy_queue(p);
    if (!RP.on || !p || *(const int *)((const u8 *)p + 0x1738) != 21) return;
    int *slot = (int *)((u8 *)p + 0x24f8);
    int n = RP.has(p, 619, false) ? 12 : 8;
    if (slot[0] >= 0) return;
    for (int i = 0; i < n - 1; i++) slot[i] = slot[i + 1];
    slot[n - 1] = -1;
    if (s_rp_inval_history && game_ptr()) s_rp_inval_history(game_ptr() + 0xe8468, false, false);
}

/* Mama Mega's blast (effect 127) opened the collapsed door (door flag 0x20) of the Mother's Shadow sequence. REP+ 0x6058f5 (note of
 * 1.9.7.22) leaves such a door out. Entity_Effect::Update calls GridEntity_Door::Destroy (returns to 0x964c4, x19 = the
 * effect), which jumps to TryBlowOpen. */
static __attribute__((used)) bool (*s_rp_blow_open)(void *, bool, void *);
HIDDEN __attribute__((used)) bool rp_blow_open_c(void *door, bool force, void *src, uintptr_t lr, const u8 *fx) {
    if (lr == RP.base + 0x964c4u && RP.on && *(const u32 *)(fx + 0x3c) == 127 && (*((const u8 *)door + 0x318) & 0x20)) return false;
    return s_rp_blow_open(door, force, src);
}
#ifdef __aarch64__
__attribute__((naked)) static void rp_hk_blow_open(void) {
    __asm__("mov x3, x30\nmov x4, x19\nb rp_blow_open_c\n");
}
#else
static void rp_hk_blow_open(void) {}
#endif

/* Curse of the Maze: Level::ChangeRoom (Switch 0x3da474, 1 room change in 10) may lead into another room of the floor, but not
 * into a secret, super secret or curse room (types 7, 8, 10). REP+ 1.9.7.20 (0x747a10, note of 1.9.7.19 "could trap players in
 * the Ultra Secret Room") adds type 29. Level::GetRoomByIdx gives that loop's candidate: an Ultra Secret Room is shown as
 * a curse room there (the loop reads only Data->Type before it goes on). */
#define RP_SITE_MAZE_ROOM 0x3da940u
static void *(*s_rp_room_by_idx)(const void *, int, int);
/* Mom's Knife + Tiny Planet: Knife::Update makes a flying knife larger with its distance. When the room changed while it was out,
 * Knife::Reset ended the flight and left the size. REP+ 0xa1fde6 (note of 1.9.7.22) sets the size of the entity config again. */
static void (*s_rp_knife_reset)(void *);
static void (*s_rp_ent_set_size)(void *, float, float, float, int);
static void rp_hk_knife_reset(void *k) {
    s_rp_knife_reset(k);
    if (!RP.on || !k || !s_rp_ent_set_size) return;
    const u8 *cfg = *(const u8 *const *)((const u8 *)k + 0x300);
    if (cfg)
        s_rp_ent_set_size(k, *(const float *)(cfg + 0x3c), *(const float *)(cfg + 0x40), *(const float *)(cfg + 0x44),
                          *(const int *)(cfg + 0x4c));
}

/* A stick held diagonally was 10% slower than straight: its dead zone (0.2) is taken from each axis apart (InputDeviceBase::Poll).
 * REP+ 1.9.7.22 (0xa40290) counts it by the tilt, but then takes it once more from each axis (0x787792), so the dead zone grew to
 * 0.36 and half a tilt walks at 22% instead of 37%: players complain, and that part is left out. Here only the length of a
 * diagonal becomes the one a straight tilt has; the direction and straight moves stay. The d-pad gives (1, 1) and is not touched. */
static Vec2Arg (*s_rp_movement_input)(void *);
static Vec2Arg rp_hk_movement_input(void *player) {
    Vec2Arg v = s_rp_movement_input(player);
    if (!RP.on || v.x == 0 || v.y == 0) return v;
    const float dead = 0.2f;
    float x = __builtin_fabsf(v.x) * (1 - dead) + dead, y = __builtin_fabsf(v.y) * (1 - dead) + dead;
    float want = (__builtin_sqrtf(x * x + y * y) - dead) / (1 - dead), is = __builtin_sqrtf(v.x * v.x + v.y * v.y);
    if (want > 1) want = 1;
    if (is < want) v.x *= want / is, v.y *= want / is;
    return v;
}

/* Mom's Knife + Tractor Beam + Conjoined: Weapon_Knife::Fire set the turn that a flying knife collects (Knife+0x42c) back to 0 on
 * every frame. REP+ 0xa25458 (note of 1.9.7.22) does so only while the first knife (x26) is not in flight (+0x454). The four
 * calls of NormalizeAngle(0) return here with the knife in x20. */
static __attribute__((used)) float (*s_rp_normalize_angle)(float);
HIDDEN __attribute__((used)) float rp_normalize_angle_c(float a, uintptr_t lr, const u8 *knife, const u8 *first) {
    uintptr_t o = lr - RP.base;
    if ((o == 0x4b6b48u || o == 0x4b6b7cu || o == 0x4b6bb0u || o == 0x4b6be4u) && RP.on && first[0x454])
        return *(const float *)(knife + 0x42c);
    return s_rp_normalize_angle(a);
}
#ifdef __aarch64__
__attribute__((naked)) static void rp_hk_normalize_angle(void) {
    __asm__("mov x0, x30\nmov x1, x20\nmov x2, x26\nb rp_normalize_angle_c\n");
}
#else
static void rp_hk_normalize_angle(void) {}
#endif

/* Maw of the Void: Player::control_shooting also runs on the half steps between two updates (entity flag 14, interpolation), and
 * a Maw let go there set the fire delay to 30 although another charged weapon was being held. REP+ 0x78abb3 (note of 1.9.7.22)
 * lets it go on whole updates only. The game skips it while Room::GetFrameCount (returns to 0x2b3aa8, x19 = player) is
 * below 6. */
static __attribute__((used)) int (*s_rp_room_frames)(const void *);
/* Azazel's Rage (699), charged (effect count 4): Player::update_effects (returns to 0x2d37e8, count in w21) fires it on frame 3
 * of a room that is not clear, so never in a Challenge Room or the Boss Rush (types 11, 17: clear while the waves run). REP+
 * 1.9.7.22 (0x7ab5d6) fires it there once the ambush runs and its first wave is out. The clear bit of the room is dropped for
 * the check that follows and comes back with the next call. */
static u8 *s_rp_rage_room;
HIDDEN __attribute__((used)) int rp_room_frames_c(u8 *room, uintptr_t lr, void *p, int count) {
    if (s_rp_rage_room) s_rp_rage_room[0x50] |= 1, s_rp_rage_room = NULL;
    uintptr_t o = lr - RP.base;
    if (o == 0x2b3aa8u && RP.on && (*(const u64 *)((const u8 *)p + 0x1b8) & 0x4000)) return 0;
    if (o == 0x2d37e8u && RP.on && count == 4) {
        int type = *(const int *)(room + 0x10);
        const u8 *ambush = game_ptr() + 0x26faa8;
        u8 *desc = *(u8 **)(room + 8);
        if ((type == 11 || type == 17) && ambush[0x38] && *(const int *)(ambush + 0x3c) > 0 && RP.has(p, 699, false)) {
            if (desc[0x50] & 1) desc[0x50] &= (u8)~1, s_rp_rage_room = desc;
            return 3;
        }
    }
    return s_rp_room_frames(room);
}
#ifdef __aarch64__
__attribute__((naked)) static void rp_hk_room_frames(void) {
    __asm__("mov x1, x30\nmov x2, x19\nmov w3, w21\nb rp_room_frames_c\n");
}
#else
static void rp_hk_room_frames(void) {}
#endif

/* Level::load_room gives a Black Market (type 22) a door only when the room before it was the crawl space (type 16): without
 * one the player is locked in after a teleport back into it (The Forgotten with Birthright). REP+ 0x74b766 (note of 1.9.7.22)
 * makes the door if this floor has a crawl space; repplus.lua sets where it leads. The call that returns to 0x3d7090 asks for
 * the room before, load_room reads only its type. */
#define RP_SITE_LOAD_PREV 0x3d7090u
static int rp_desc_type(const void *desc) {
    const u8 *data = desc ? *(const u8 *const *)((const u8 *)desc + 0x10) : NULL;
    return data ? *(const int *)(data + 8) : -1;
}
static void *rp_black_market_prev(const void *level, void *prev) {
    if (rp_desc_type(prev) == 16 || rp_desc_type(s_rp_room_by_idx(level, *(const int *)((const u8 *)level + 0x21558), -1)) != 22)
        return prev;
    void *crawl = s_rp_room_by_idx(level, -4, -1);
    return rp_desc_type(crawl) == 16 ? crawl : prev;
}
static void *rp_hk_room_by_idx(const void *level, int idx, int dim) {
    uintptr_t lr = (uintptr_t)__builtin_return_address(0);
    void *desc = s_rp_room_by_idx(level, idx, dim);
    if (lr == RP.base + RP_SITE_LOAD_PREV && RP.on) return rp_black_market_prev(level, desc);
    if (lr != RP.base + RP_SITE_MAZE_ROOM || !RP.on || !desc) return desc;
    const u8 *data = *(const u8 *const *)((const u8 *)desc + 0x10);
    if (!data || *(const int *)(data + 8) != 29) return desc;
    static u8 fake_data[0x20], fake_desc[0x20];
    *(int *)(fake_data + 8) = 10;
    *(const u8 **)(fake_desc + 0x10) = fake_data;
    return fake_desc;
}

/* Adoption Papers (184) at multiplier 3+, REP+ Room::GetShopItem 0x814eaa..0x814fd1 + case 0x15 at 0x8154d3: in a shop or
 * black market (types 2, 22) one slot sells Soul of Lilith (card 92, achievement 629): the first slot of kind 2 or 6,
 * else 1, else 3, else 0. REP+ marks it as kind 21 in the room descriptor (+0xd8 on Switch, u16 x 8); here the slot is
 * picked anew every time, which gives the same one, so the save never holds a kind that 1.7.9b does not know. */
static void (*s_rp_shop_item)(void *, int, u32 *, u32 *, u32);
static bool (*s_rp_shop_unlocked)(void *, int);
static void rp_hk_shop_item(void *room, int slot, u32 *variant, u32 *subtype, u32 seed) {
    int type = room ? *(const int *)((const u8 *)room + 0x10) : 0;
    u8 *mgr = manager_ptr();
    if (RP.on && (type == 2 || type == 22) && mgr && s_rp_shop_unlocked && rp_pm_trinket_mult(184) >= 3 &&
        s_rp_shop_unlocked(mgr + 0x18, 629)) {
        const int16_t *kind = (const int16_t *)(*(const u8 *const *)((const u8 *)room + 8) + 0xd8);
        int first[4] = {-1, -1, -1, -1};  /* by priority: 2 or 6, 1, 3, 0 */
        for (int i = 0; i < 8; i++) {
            int k = kind[i], c = k == 2 || k == 6 ? 0 : k == 1 ? 1 : k == 3 ? 2 : k == 0 ? 3 : -1;
            if (c >= 0 && first[c] < 0) first[c] = i;
        }
        int pick = -1;
        for (int c = 0; c < 4 && pick < 0; c++) pick = first[c];
        if (pick >= 0 && pick == (slot < 0 ? 0 : slot)) {
            *variant = 300;
            *subtype = 92;
            return;
        }
    }
    s_rp_shop_item(room, slot, variant, subtype, seed);
}

/* A shrunken enemy (FLAG_SHRINK, 1 << 24: God's Flesh, Mega Mush...) dies without its last shots, explosion or souls in REP+: its AI
 * skips the "died this frame" part when the flag is set (0x4f6d4f, 0x502c1b, 0x50c417, 0x5103f3, 0x510476, 0x5105e0, 0x51148f, 0x513374,
 * 0x52af68, 0x52df5b, 0x52dfd8, 0x535496, 0x53bcf8, 0x549111, 0x54985a, 0x54cfca, 0x562455, 0x5631bb). 1.7.9b has the same parts
 * without that check. They all test the byte Entity+0x1c3 (dead) near the end of the AI, so for the same enemies the AI does not run
 * on that frame at all. The creep of 861, 283, 211 and the Brains: repplus.lua. */
static bool rp_quiet_death(int type, int variant, int state) {
    switch (type) {
    case 225: case 250: case 301: case 311: case 874: case 875: case 892: return true;
    case 822: return state != 16;
    case 16: return variant == 2;
    case 23: case 26: case 310: return variant == 1;
    case 25: return variant == 0 || variant == 2 || variant == 3;
    case 55: return variant != 0;
    case 61: return variant == 6;
    case 217: return variant == 3;
    default: return false;
    }
}
static void (*s_rp_update_ai)(void *);
static void rp_hk_update_ai(void *npc) {
    u8 *e = (u8 *)npc;
    if (!RP.on || !e || !e[0x1c3] || !(*(const u64 *)(e + 0x1b8) & (1ull << 24))) {
        s_rp_update_ai(npc);
        return;
    }
    if (!rp_quiet_death(*(const int *)(e + 0x38), *(const int *)(e + 0x3c), *(const int *)(e + 0xb70))) s_rp_update_ai(npc);
}

/* Controls picture on the first floor: Backdrop::pre_render_floor (Switch 0x1edf0) draws it when the current room index equals the
 * starting one. The starting room of Greed Mode takes several cells of the map, so coming back through another door (the silver
 * treasure room) gives another index and no picture. REP+ 1.9.7.20 (0x94b791) compares the rooms of the two indexes instead.
 * The starting index sits in w21 over the Level::IsAltPath call right before the compare: the trampoline swaps it there. */
#define RP_SITE_CONTROLS 0x1edf4u
typedef struct { u64 ret, w21; } RpPair;
__attribute__((used)) bool (*isaaclua_rp_alt_path_orig)(const u8 *);
__attribute__((used)) RpPair isaaclua_rp_alt_path(const u8 *level, u64 start, uintptr_t lr) {
    RpPair r = {isaaclua_rp_alt_path_orig(level), start};
    if (lr != RP.base + RP_SITE_CONTROLS || !RP.on || !s_rp_room_by_idx) return r;
    int cur = *(const int *)(level + 0x21558);
    if (cur < 0 || (int)start < 0 || cur == (int)start) return r;
    const void *a = s_rp_room_by_idx(level, (int)start, -1), *b = s_rp_room_by_idx(level, cur, -1);
    if (a && a == b) r.w21 = (u32)cur;
    return r;
}
__attribute__((naked)) static void rp_hk_alt_path(void) {
    __asm__ volatile("stp x29, x30, [sp, #-16]!\nmov x29, sp\nmov x1, x21\nmov x2, x30\nbl isaaclua_rp_alt_path\n"
                     "mov x21, x1\nldp x29, x30, [sp], #16\nret\n");
}

/* A treasure room entered again after Glowing Hourglass took the visit back: with More Options (414) Level::load_room picks a
 * two-item layout on the first visit (call at 0x3d802c, same seed each time), but every pick divides the picked room's weight by
 * ten, so the second one gave another layout. REP+ 1.9.7.8 note: "no longer create alternate treasure room layouts"; the place
 * in its exe was not found, this keeps the first pick for the same seed, room data and subtype. The room pointers live until the
 * stage's rooms are loaded again: rp_treasure_forget is called there and in Level::Init. */
#define RP_SITE_MORE_OPTIONS 0x3d8030u
typedef void *(*RpOptRoomFn)(void *, u32, bool, int, int, int, int, u32, u32, int, int, const void *, int, int);
static RpOptRoomFn s_rp_opt_room;
static struct { u32 seed; int subtype; const void *from; void *room; } s_rp_treasure[8];
static u32 s_rp_treasure_n;
static void rp_treasure_forget(void) { memset(s_rp_treasure, 0, sizeof s_rp_treasure), s_rp_treasure_n = 0; }
static void *rp_hk_opt_room(void *cfg, u32 seed, bool reduce, int stage, int stage2, int type, int shape, u32 var0, u32 var1,
                            int diff0, int diff1, const void *doors, int subtype, int mode) {
    bool ours = (uintptr_t)__builtin_return_address(0) == RP.base + RP_SITE_MORE_OPTIONS && RP.on;
    for (int i = 0; ours && i < 8; i++)
        if (s_rp_treasure[i].room && s_rp_treasure[i].seed == seed && s_rp_treasure[i].from == doors &&
            s_rp_treasure[i].subtype == subtype)
            return s_rp_treasure[i].room;
    void *room = s_rp_opt_room(cfg, seed, reduce, stage, stage2, type, shape, var0, var1, diff0, diff1, doors, subtype, mode);
    if (ours && room) {
        int i = s_rp_treasure_n++ % 8;
        s_rp_treasure[i].seed = seed, s_rp_treasure[i].subtype = subtype;
        s_rp_treasure[i].from = doors, s_rp_treasure[i].room = room;  // doors: address inside the old room's data
    }
    return room;
}

/* The treasure room of the first floor is next to the starting room (REP+ 1.9.7.22): Level::place_rooms asks the generator for its end
 * room (call at 0x3d212c), REP+ 0x7478b7 passes GetNewEndRoom (0x9cd590) a new flag there on stage 1, unless it is Downpour / Dross or
 * an XL floor (0x7473c2..0x747400): then only end rooms one step from the start count. Without one place_rooms fails and the floor
 * is generated again, as for any room it finds no place for. LevelGenerator::Room (0x60 bytes): distance +0x58; the generator:
 * rooms +0x368, end room indexes +0x380..+0x388. The far ones are taken off that list for the call and put back after it. */
#define RP_SITE_TREASURE_END 0x3d2130u
static void *(*s_rp_end_room)(u8 *, int, const void *);
static u32 (*s_rp_curses_on)(const void *), (*s_rp_curses_off)(const void *);
static u32 s_rp_treasure_tries;  // floors refused in a row: never keep the game generating for ever
static void *rp_hk_end_room(u8 *gen, int shape, const void *doors) {
    const u8 *g = game_ptr();
    if ((uintptr_t)__builtin_return_address(0) != RP.base + RP_SITE_TREASURE_END || !RP.on || !g) return s_rp_end_room(gen, shape, doors);
    const int *level = (const int *)g;  // stage, stage type, (+0xc) curses
    if (level[0] != 1 || (level[1] & ~1) == 4 || (((u32)level[3] | s_rp_curses_on(g)) & ~s_rp_curses_off(g) & 2) ||
        s_rp_treasure_tries >= 200)
        return s_rp_treasure_tries = 0, s_rp_end_room(gen, shape, doors);
    const u8 *rooms = *(const u8 **)(gen + 0x368);
    int *a = *(int **)(gen + 0x380), *b = *(int **)(gen + 0x388), far[64], *w = a;
    int n = 0;
    if (b - a > 64) return s_rp_end_room(gen, shape, doors);
    for (int *i = a; i < b; i++)
        if (*(const int *)(rooms + (size_t)*i * 0x60 + 0x58) == 1) *w++ = *i;
        else far[n++] = *i;
    *(int **)(gen + 0x388) = w;
    void *room = s_rp_end_room(gen, shape, doors);
    w = *(int **)(gen + 0x388);
    memmove(a + n, a, (size_t)((u8 *)w - (u8 *)a));  // the list is sorted, the farthest first
    memcpy(a, far, (size_t)n * 4);
    *(int **)(gen + 0x388) = w + n;
    s_rp_treasure_tries = room ? 0 : s_rp_treasure_tries + 1;
    return room;
}

/* ItemPool::GetCollectible with an empty pool asks the Treasure Room pool (0) instead (call at 0x3c6838, no default item).
 * REP+ 1.9.7.20 (0x73b2e7, not in the notes) asks the Greed treasure pool (16) in Greed Mode or when the empty pool is a Greed
 * pool (16..22). If 16 itself is empty the answer is Breakfast (-1 here): REP+ does not look any further (0x73b687).
 * A mod's ItemPool:GetCollectible(..., backupPool) names the pool to ask itself, -1 (its default) = Breakfast at once (0x733e17;
 * the second pool gets -1 too, 0x733e23). s_rp_backup_pool is set only while such a call runs. */
#define RP_SITE_EMPTY_POOL 0x3c683cu
#define RP_NO_BACKUP (-2)
static int s_rp_backup_pool = RP_NO_BACKUP;
static int rp_empty_pool(uintptr_t lr, int type, int outer) {
    const u8 *g = game_ptr();
    if (!RP.on || !g || type != 0 || lr != RP.base + RP_SITE_EMPTY_POOL) return type;
    if (s_rp_backup_pool != RP_NO_BACKUP) {
        int backup = s_rp_backup_pool;
        s_rp_backup_pool = -1;
        return backup;
    }
    if ((*(const u32 *)(g + 0x2f0028) & ~1u) != 2 && (outer < 16 || outer > 22)) return type;
    return outer == 16 ? -1 : 16;
}

/* Glitched Crown on pause (note of 1.9.7.11): the items on pedestals stand still while the game is paused, so a player can stop on the one
 * they want to read. REP+ PauseScreen::Update (0x9b6d50) with a Glitched Crown owner turns every pedestal once per call through
 * Entity_Pickup's own cycle step (0x6ee280; its frame check is skipped while the game is paused), so they spin fast. The Switch has that
 * step only inside Entity_Pickup::Update (0x26df3c): the same step here. Count at +0x604, next items at +0x5e4, sprite at +0x50. */
static void (*s_rp_pause_update)(void *);
static void (*s_rp_pickup_morph)(void *, int, u32, u32, bool, bool, bool);
static int (*s_rp_anm_frame)(const void *);
static void (*s_rp_anm_set_frame)(void *, int);
static void rp_cycle_step(u8 *e) {
    u32 n = *(u32 *)(e + 0x604), *next = (u32 *)(e + 0x5e4), list[8];
    if (n == 0 || n > 8 || !*(u32 *)(e + 0x40)) return;
    u32 to = next[0];
    memcpy(list, next, sizeof list);
    memmove(list, list + 1, (n - 1) * sizeof *list);
    list[n - 1] = *(u32 *)(e + 0x40);
    int frame = s_rp_anm_frame(e + 0x50), wait = *(int *)(e + 0x574);
    s_rp_pickup_morph(e, *(int *)(e + 0x38), *(u32 *)(e + 0x3c), to, true, true, true);
    s_rp_anm_set_frame(e + 0x50, frame);
    memcpy(next, list, sizeof list);  // Morph starts the cycle anew
    *(u32 *)(e + 0x604) = n;
    *(int *)(e + 0x574) = wait;
}
/* The same step in Entity_Pickup::Update clears the pickup's Wait (+0x574, frames until it can be taken), so an item out of a chest that
 * cycles (Glitched Crown, Tainted Isaac, Soul of Isaac) is taken at once by the player who opened the chest. REP+ keeps the Wait (0x6ee342
 * / 0x6ee3bb, "pickup buffer" of 1.9.7.13). Morph (returns to 0x26df98) notes it, the next call, update_magnet_effect (0x26dfc4), puts it back. */
static void (*s_rp_pickup_morph_got)(void *, int, u32, u32, bool, bool, bool);
static void (*s_rp_magnet)(void *);
static bool (*s_rp_open_chest)(void *, void *);
static void *s_rp_cycled;
static int s_rp_cycled_wait;
static void rp_hk_pickup_morph(void *e, int type, u32 var, u32 sub, bool price, bool seed, bool mods) {
    if ((uintptr_t)__builtin_return_address(0) == RP.base + 0x26df98u) s_rp_cycled = e, s_rp_cycled_wait = *(int *)((u8 *)e + 0x574);
    s_rp_pickup_morph_got(e, type, var, sub, price, seed, mods);
}
static void rp_hk_magnet(void *e) {
    if ((uintptr_t)__builtin_return_address(0) == RP.base + 0x26dfc4u && s_rp_cycled == e) {
        if (RP.on) *(int *)((u8 *)e + 0x574) = s_rp_cycled_wait;
        s_rp_cycled = NULL;
    }
    s_rp_magnet(e);
    /* Magneto (53) with Paper Clip (19) opens a Mega Chest within 80 as it does the other locked ones (REP+ 1.9.7.22, 0x6f944d) */
    const u8 *k = e;
    if (!RP.on || !s_rp_open_chest || *(const s32 *)(k + 0x3c) != 57 || !*(const s32 *)(k + 0x40) || !game_ptr()) return;
    u8 ***v = (u8 ***)(game_ptr() + 0x25c50);
    for (u8 **i = v[0]; i < v[1]; i++) {
        float x = *(const float *)(*i + 0x310) - *(const float *)(k + 0x310), y = *(const float *)(*i + 0x314) - *(const float *)(k + 0x314);
        if (*(const s32 *)(*i + 0x3c) == 0 && x * x + y * y < 6400.0f && RP.has(*i, 53, false) && RP.mult(*i, 19) >= 1) {
            s_rp_open_chest(e, *i);
            break;
        }
    }
}

/* Champions. MakeChampion(seed, colour, init): with init the "eternal fly" of the light-white champion (17, 25) is left to
 * the NPC's first update (0x113924, state 1). The Greed wave calls it without init on an NPC still in state 1, so it got
 * two flies; REP+ 1.9.7.22 0x6dcf9a / 0x6dd13f skips the fly in state 1 (init has no other use in the function). Super Envy
 * (51) is never made a champion there (1.9.7.22 note). load_graphics follows the choice of the colour (+0xd10): a Cultist
 * (885) is black (5) instead of white (6), 0x6dccdc. */
#define RP_SITE_GREED_CHAMPION 0x46ccbcu
#define RP_SITE_CHAMPION_GFX 0x109244u
static void (*s_rp_make_champion)(void *, u32, int, bool);
static void (*s_rp_load_graphics)(void *, bool);
static void rp_hk_make_champion(void *npc, u32 seed, int color, bool init) {
    if (RP.on && (uintptr_t)__builtin_return_address(0) == RP.base + RP_SITE_GREED_CHAMPION) {
        const u8 *e = npc;
        if (*(const int *)(e + 0x38) == 51) return;
        if (*(const int *)(e + 0xb70) == 1 && !e[0xd0f]) init = true;
    }
    s_rp_make_champion(npc, seed, color, init);
}
static void rp_hk_load_graphics(void *npc, bool b) {
    if ((uintptr_t)__builtin_return_address(0) == RP.base + RP_SITE_CHAMPION_GFX && RP.on) {
        int *color = (int *)((u8 *)npc + 0xd10);
        if (*(const int *)((const u8 *)npc + 0x38) == 885 && *color == 6) *color = 5;
    }
    s_rp_load_graphics(npc, b);
}

/* Super Bum (102) gives everything twice, but 1.7.9b ai_bumfriend spawns the pill (70), the card (300) and the spiders it gives
 * for red hearts once, only the soul heart twice. REP+ 1.9.7.22 0x62699a repeats all of them. Sites: Game::SpawnEx returns to
 * 0xb7088 (rp_spawn_extra), Entity_Player::ThrowBlueSpider to 0xb71f0 (x19 = the familiar), Entity_NPC::ThrowSpider to 0xb6cdc. */
static __attribute__((used)) void *(*s_rp_throw_blue_spider)(void *, const Vector2 *, const Vector2 *);
HIDDEN __attribute__((used)) void *rp_throw_blue_spider_c(void *player, const Vector2 *pos, const Vector2 *to, uintptr_t lr, const u8 *fam) {
    if (lr == RP.base + 0xb71f0u && RP.on && *(const u32 *)(fam + 0x3c) == 102) s_rp_throw_blue_spider(player, pos, to);
    return s_rp_throw_blue_spider(player, pos, to);
}
#ifdef __aarch64__
__attribute__((naked)) static void rp_hk_throw_blue_spider(void) {
    __asm__("mov x3, x30\nmov x4, x19\nb rp_throw_blue_spider_c\n");
}
#else
static void rp_hk_throw_blue_spider(void) {}
#endif
static void *(*s_rp_throw_spider)(const Vector2 *, void *, Vector2, bool, float);
static void *rp_hk_throw_spider(const Vector2 *pos, void *spawner, Vector2 to, bool big, float y) {
    uintptr_t lr = (uintptr_t)__builtin_return_address(0);
    if (lr == RP.base + 0xb6cdcu && RP.on && *(const u32 *)((const u8 *)spawner + 0x3c) == 102) s_rp_throw_spider(pos, spawner, to, big, y);
    return s_rp_throw_spider(pos, spawner, to, big, y);
}

/* Entity_NPC::Update, a purple champion (11, 25) pulls players and tears: the direction is normalized (returns to
 * 0x1143a4, x19 = the NPC). A friendly one no longer pulls (1.9.7.22 note): direction 0. */
static __attribute__((used)) uintptr_t s_rp_norm_site;
static __attribute__((used)) void *s_rp_normalize;
void rp_hk_normalize(void);
#ifdef __aarch64__
__asm__(".text\n.p2align 2\n.hidden rp_hk_normalize\n.type rp_hk_normalize,%function\n"
        "rp_hk_normalize:\n"
        "adrp x16, s_rp_norm_site\nldr x16, [x16, :lo12:s_rp_norm_site]\ncmp x16, x30\nb.ne 1f\n"
        "ldrb w16, [x19, #0x1bb]\ntbz w16, #5, 1f\nstr xzr, [x0]\nret\n"
        "1: adrp x16, s_rp_normalize\nldr x16, [x16, :lo12:s_rp_normalize]\nbr x16\n");
#else
void rp_hk_normalize(void) {} /* host tests */
#endif

/* Taurus (299) also starts with the first wave of a Challenge Room / Boss Rush and with the angel fight, as with the Greed
 * mode button (REP+ 1.9.7.22 0x8431cb / 0x847a55 call the button's Entity_Player function). Ambush +0x3c = the wave. */
static void (*s_rp_ambush_update)(void *);
static void (*s_rp_greed_start)(void *);
static void rp_greed_start_all(void) {
    u8 *g = game_ptr();
    if (!g || !s_rp_greed_start) return;
    for (u8 **p = *(u8 ***)(g + 0x25c50), **end = *(u8 ***)(g + 0x25c58); p && p < end; p++) s_rp_greed_start(*p);
}
static void rp_hk_ambush_update(void *ambush) {
    int wave = *(const int *)((const u8 *)ambush + 0x3c);
    s_rp_ambush_update(ambush);
    if (RP.on && wave == 0 && *(const int *)((const u8 *)ambush + 0x3c) == 1) rp_greed_start_all();
}
/* from the first player's update: an Angel Room (15) that was clear and no longer is = the angel fight started */
static void rp_angel_fight(void) {
    static const u8 *clear;  // the cleared Angel Room (its descriptor)
    const u8 *room = room_ptr(), *desc = room && *(const int *)(room + 0x10) == 15 ? *(u8 *const *)(room + 8) : NULL;
    const u8 *was = clear;
    clear = desc && (desc[0x50] & 1) ? desc : NULL;
    if (was && was == desc && !clear) rp_greed_start_all();
}

/* Revive Machine (slot 6.19) with one main player: REP+ removes it at the end of Entity_Slot::Init (0x6643b9), so it is never
 * seen. repplus.lua removes it on the room's first update (POST_NEW_ROOM), and the pictures before that showed it for a moment
 * (Egor 2026-12-25): it starts hidden here, and repplus.lua shows it if it stays. Main players as 0x9d7980 counts them. */
static int rp_main_players(void) {
    const u8 *g = game_ptr();
    int n = 0;
    for (u8 **p = g ? *(u8 ***)(g + 0x25c50) : NULL, **end = g ? *(u8 ***)(g + 0x25c58) : NULL; p && p < end; p++) {
        const u8 *twin = *p ? *(u8 *const *)(*p + 0x2580) : NULL;
        if (!*p || *(const int *)(*p + 0x3c) != 0 || *(void *const *)(*p + 0x390)) continue;  // co-op baby, Strawman
        if (!twin || *(const int *)(twin + 0x19f0) < 0 || *(const int *)(twin + 0x19f0) >= *(const int *)(*p + 0x19f0)) n++;
    }
    return n;
}
static void rp_slot_init(u8 *e) {
    if (RP.on && *(const int *)(e + 0x3c) == 19 && rp_main_players() < 2) e[0x1c1] = 0;  // Visible
}

/* Ultra Greed's spin (ai_ultra_greed, QueryRadius returns to 0x256194) pushes and hurts what is within 2.4 sizes of its
 * position; REP+ 1.9.7.22 (0x5ab90f): 1.4 sizes around the point 50 above it. The caller's own check stays, so the
 * entities outside of the new circle are taken out of the list (it skips NULLs). */
#define RP_SITE_GREED_SPIN 0x256194u
typedef struct { u64 flags; u8 **data; u32 cap, count; } RpEntityList;  // EntityList::EL, returned through x8
static RpEntityList (*s_rp_query_radius)(void *, const Vector2 *, float, u32);
static RpEntityList rp_hk_query_radius(void *list, const Vector2 *pos, float radius, u32 mask) {
    RpEntityList E = s_rp_query_radius(list, pos, radius, mask);
    if ((uintptr_t)__builtin_return_address(0) != RP.base + RP_SITE_GREED_SPIN || !RP.on) return E;
    float r = radius / 3.0f * 1.4f;
    for (u32 i = 0; i < E.count; i++) {
        const u8 *e = (const u8 *)E.data[i];
        if (!e) continue;
        float x = *(const float *)(e + 0x310) - pos->x, y = *(const float *)(e + 0x314) - (pos->y - 50.0f);
        if (x * x + y * y >= r * r) E.data[i] = NULL;
    }
    return E;
}
static void rp_hk_pause_update(void *ps) {
    u8 *g = game_ptr();
    if (RP.on && g && *(u32 *)ps && s_rp_first_coll && s_rp_pickup_morph && s_rp_anm_frame && s_rp_anm_set_frame &&
        ((void *(*)(void *, int, void **, bool))s_rp_first_coll)(g + 0x25c40, 689, NULL, true)) {
        EntList E = room_entities();
        for (u32 i = 0; i < E.count; i++) {
            u8 *e = (u8 *)E.data[i];
            if (e && *(int *)(e + 0x38) == 5 && *(u32 *)(e + 0x3c) == 100) rp_cycle_step(e);
        }
    }
    s_rp_pause_update(ps);
}

/* Challenge Room door from a Secret Room (note of 1.9.7.11): GridEntity_Door::Open asks Level::CanOpenChallengeRoom (returns to
 * 0x38590c), which wants full health (Boss Challenge: little health), so after a Greed fight there the door stayed shut. REP+ (0x711102)
 * opens it whenever the door is in a Secret (7) or Super Secret Room (8). GridEntity_Door::Update asks again (returns to 0x381a5c) and
 * shuts the door; REP+ (0x70cf16) leaves a door alone whose wall was blown open (+0x309). x19 = the door at both calls. */
static __attribute__((used)) bool (*s_rp_can_challenge)(const u8 *, int);
HIDDEN __attribute__((used)) bool rp_can_challenge_c(const u8 *level, int index, uintptr_t lr, const u8 *door) {
    u32 at = (u32)(lr - RP.base);
    if (RP.on && at == 0x38590cu && (*(const u32 *)(door + 0x1a4) == 7 || *(const u32 *)(door + 0x1a4) == 8)) return true;
    if (RP.on && at == 0x381a5cu && door[0x309]) return true;
    return s_rp_can_challenge(level, index);
}
#ifdef __aarch64__
__attribute__((naked)) static void rp_hk_can_challenge(void) {
    __asm__("mov x2, x30\nmov x3, x19\nb rp_can_challenge_c\n");
}
#else
static void rp_hk_can_challenge(void) {}
#endif

/* Echo Chamber after Continue (note of 1.9.7.13): the last cards and pills (deque Player+0x2648 = GameStatePlayer+0x560, up to 3 entries
 * of {id, type}) are in the save file, but GameStatePlayer::Read (0x376e7c, files of version 0x90 and up) reads and checks them and
 * never puts them in the deque, so the history is empty after Continue. The exe of 1.9.7.16 and 1.9.7.20 still does the same (0x9d3467,
 * 0x9eb2d0), so this is made from the note, not from REP+ code. The Checksum::Add call after each id (returns to 0x376f60) has the id
 * at x1, the type at sp+0x7c, the entry number in w22 and the GameStatePlayer in x20. libc++ deque: map +8, start +0x20, size +0x28. */
static u64 (*s_rp_checksum)(void *, const void *, u64);
static void (*s_rp_deque_front)(void *);
static u64 *rp_echo_at(u8 *dq, u64 i) {
    u64 n = *(u64 *)(dq + 0x20) + i;
    return (*(u64 ***)(dq + 8))[n >> 9] + (n & 511);
}
HIDDEN __attribute__((used)) u64 rp_checksum_c(void *sum, const void *data, u64 size, uintptr_t lr, u8 *state, u32 index, const u8 *type) {
    if (lr == RP.base + 0x376f60u && RP.on && index < 3) {
        u8 *dq = state + 0x560;
        if (index == 0) *(u64 *)(dq + 0x28) = 0;
        if (*(u64 *)(dq + 0x20) == 0) s_rp_deque_front(dq);
        --*(u64 *)(dq + 0x20);  // one more place in front, then the older entries move up: the file's order stays
        u64 n = (*(u64 *)(dq + 0x28))++;
        for (u64 i = 0; i < n; i++) *rp_echo_at(dq, i) = *rp_echo_at(dq, i + 1);
        *rp_echo_at(dq, n) = *(const u32 *)data | (u64)*type << 32;
    }
    return s_rp_checksum(sum, data, size);
}
#ifdef __aarch64__
__attribute__((naked)) static void rp_hk_checksum(void) {
    __asm__("mov x3, x30\nmov x4, x20\nmov w5, w22\nadd x6, sp, #0x7c\nb rp_checksum_c\n");
}
#else
static void rp_hk_checksum(void) {}
#endif

/* Monstro's Lung (patch note, 1.9.7.11 to 1.9.7.14): Weapon_MonstrosLung::shoot_monstro_burst gives each tear its own falling speed (negative = up) and
 * adds the player's falling speed stat with the wrong sign, so range ups made the burst fall short. REP+ (0xa08fb5) subtracts it, and
 * Ipecac or Haemolacria tears start at -5 - 10 * random, a higher arc than 5 - 15 * random. With a falling acceleration stat above 0
 * it is -10 * random minus the speed the tear had. The Switch call at 0x4ba96c already holds this tear's random number: x22 = the
 * player, falling speed / acceleration stats +0x184c / +0x1850, the tear's falling speed +0x404. */
static void (*s_rp_tear_fall)(void *, float);
HIDDEN __attribute__((used)) void rp_tear_fall_c(void *tear, float speed, uintptr_t lr, const u8 *player) {
    if (RP.on && lr == RP.base + 0x4ba970u && player) {
        float stat = *(const float *)(player + 0x184c);
        if (*(const float *)(player + 0x1850) > 0.0f)
            speed -= 2.0f * *(const float *)((u8 *)tear + 0x404);
        else if (RP.has((void *)player, 149, false) || RP.has((void *)player, 531, false))
            speed = -5.0f - (stat + 5.0f - speed) * (10.0f / 15.0f) - stat;
        else
            speed -= 2.0f * stat;
    }
    s_rp_tear_fall(tear, speed);
}
#ifdef __aarch64__
__attribute__((naked)) static void rp_hk_tear_fall(void) {
    __asm__("mov x1, x30\nmov x2, x22\nb rp_tear_fall_c\n");
}
#else
static void rp_hk_tear_fall(void) {}
#endif

/* NightmareScene::Render ends with a black quad for the fade and draws it with the blend mode the last picture left behind. REP+ 1.9.7.20
 * (0x936daa, "nightmare fades" in the notes of 1.9.7.17) sets the normal blend mode first. Switch call: 0x429b38. */
static void (*s_rp_fill_quad)(void *, const void *, const void *);
static void (*s_rp_set_blend)(void *, int);
static void *s_rp_graphics;
static u32 s_rp_fades, s_rp_fades_other;  // fades drawn, and those that would have used another blend mode (+8, 16 bytes)
/* The players' titles beside the death paper (REP+ gfx/ui/deedsdeathscreen.anm2, 0x9b7c60): in REP+ the game over screen of an
 * online game moves the paper left by 112 and shows the "SINS" paper next to it. Here for every co-op run whose sheet was
 * shown (repplus.lua, mod.sins). GameOver::Render takes the centre from WIDTH after it has darkened the screen: WIDTH is
 * smaller from there until the seed is written, the last thing on the paper; the button hints get the real one again.
 * 94, not 112: both papers in the middle of the 426 wide screen. */
enum { RP_DEEDS_SHIFT = 94 };
static void (*s_rp_go_render)(void *);
static float (*s_rp_draw_cstr)(const void *, const char *, float, float, const void *, u32, bool);
static float s_rp_go_width;  // the real WIDTH while it is changed
static bool rp_deeds(const char *ev, float x, float y) {
    if (!L) return false;
    int top = lua_gettop(L);
    bool r = false;
    if (lua_getglobal(L, "_isaaclua_deeds") == LUA_TFUNCTION) {
        lua_pushstring(L, ev), lua_pushnumber(L, x), lua_pushnumber(L, y);
        if (lua_pcall(L, 3, 1, 0) != LUA_OK) overlay_add(lua_tostring(L, -1), OVERLAY_ERROR);
        else r = lua_toboolean(L, -1);
    }
    lua_settop(L, top);
    return r;
}
static void rp_go_restore(void) {
    if (s_rp_go_width > 0) *G.width = s_rp_go_width;
    s_rp_go_width = 0;
}
static void rp_hk_go_render(void *go) {
    bool deeds = RP.on && *(int *)go != 0 && G.width && G.height && s_rp_fill_quad && rp_deeds("on", 0, 0);
    if (deeds) s_rp_go_width = -*G.width;  // negative: not changed yet
    s_rp_go_render(go);
    rp_go_restore();
    if (!deeds) return;
    bool was = g_in_render;
    g_in_render = true;
    rp_deeds("draw", *G.width * 0.5f + 16 - RP_DEEDS_SHIFT, *G.height * 0.5f + 16);
    g_in_render = was;
}
/* Minimap::Render, the lines under the clock with the big map: 1.7.9b shows the score outside of greed mode, REP+ only on a
 * victory lap (.22 0x9ae967); the Boss Rush counter stands in its place. The question "greed mode?" returns to 0x41e1b4. */
static bool (*s_rp_is_greed)(const void *);
static bool rp_hk_is_greed(const void *game) {
    if ((uintptr_t)__builtin_return_address(0) == RP.base + 0x41e1b4u && RP.on && *(const int *)((const u8 *)game + 0x26fd50) <= 0) return true;
    return s_rp_is_greed(game);
}
static float rp_hk_draw_cstr(const void *font, const char *s, float x, float y, const void *color, u32 box, bool center) {
    float r = s_rp_draw_cstr(font, s, x, y, color, box, center);
    if (s_rp_go_width > 0 && (uintptr_t)__builtin_return_address(0) == RP.base + 0x364314u) rp_go_restore();
    return r;
}

static void rp_hk_fill_quad(void *shape, const void *quad, const void *color) {
    if ((uintptr_t)__builtin_return_address(0) == RP.base + 0x429b3cu) {
        u64 was[2];
        memcpy(was, (const u8 *)s_rp_graphics + 8, sizeof was);
        if (RP.on) {
            s_rp_set_blend(s_rp_graphics, 1);
            if (memcmp(was, (const u8 *)s_rp_graphics + 8, sizeof was)) s_rp_fades_other++;
        }
        s_rp_fades++;
    }
    s_rp_fill_quad(shape, quad, color);
    if (s_rp_go_width < 0 && (uintptr_t)__builtin_return_address(0) == RP.base + 0x363d98u)
        s_rp_go_width = -s_rp_go_width, *G.width = s_rp_go_width - 2 * RP_DEEDS_SHIFT;
}

/* Soul of Jacob (UseCard, case 97) rolls Esau's items from the pools of Jacob's with flags 6, so they leave those pools for the rest of
 * the run although Esau is gone after the room. REP+ (0x7b8bb6, not in the notes) passes 7: bit 0 = the item stays in the pool. */
static u32 rp_get_coll_flags(uintptr_t lr, u32 flags) {
    return RP.on && lr == RP.base + 0x2efef0u ? flags | 1 : flags;
}

/* Mr. ME! (Entity_Effect::ai_mr_me 0x848a8, state at +0x448, MrMeData at +0x490, the wanted pickup is the Child) hides a pickup when it
 * is within 16 units, keeps its EntityCollisionClass and gives it back at the player. A card that was being picked up at that
 * moment has class 0, got 0 back and could never be taken. REP+ 1.9.7.20 (0x5d997c, note of 1.9.7.19) gives up on a pickup that is
 * dead or has class 0. The note's other two bugs (Glitched Crown target, doors and pressure plates) are in REP+'s own code. */
static void (*s_rp_mr_me)(void *);
static void rp_hk_mr_me(void *e) {
    u8 *p = e;
    if (RP.on && p && *(const int *)(p + 0x448) == 1) {
        const u8 *data = *(const u8 *const *)(p + 0x490), *c = *(const u8 *const *)(p + 0x398);
        if (data && c && *(const int *)(data + 8) == 4 && *(const int *)(data + 0x16c) < 0 && *(const int *)(c + 0x38) == 5 &&
            (c[0x1c3] || *(const int *)(c + 0x1e4) == 0)) {
            float dx = *(const float *)(c + 0x310) - *(const float *)(p + 0x310);
            float dy = *(const float *)(c + 0x314) - *(const float *)(p + 0x314);
            if (dx * dx + dy * dy < 256.0f) *(int *)(p + 0x448) = 3;  // done: he disappears
        }
    }
    s_rp_mr_me(e);
}

/* The Lamb's head (state 9) warns before its dash in REP+ 1.9.7.20 (ai_lamb 0x4878e0; not in the patch notes):
 * the dash timer starts at 46 instead of 30 (1.9.7.22 0x48ae5f; 54 before), and while it is above 30 the head stands still and
 * blinks red and purple, facing the dash (0x48889d). FLAG_FREEZE / FLAG_PETRIFIED / 1 << 24 skip it (they end
 * the dash). Switch ai_lamb: State +0xb70, V1 (dash velocity) +0xbe0, I1 +0xbf0 (1 = the body is alive, no
 * dash); State 1 has no branch there, so the rest of the function runs as after REP+'s jump. Its speed: rpb_rand_u_c. */
#define kLamb_State 0xb70
#define kLamb_V1 0xbe0
#define kLamb_I1 0xbf0
#define kLamb_Timer 0x400
static void (*s_rp_lamb)(void *);
static u32 s_rp_lamb_calls;
static void rp_lamb_tint(u8 *p, float r, float g, float b) {
    float *m = (float *)(p + 0x50 + kAnm_ColorMod);
    memset(m, 0, 11 * sizeof(float));  // colorize and offset stay 0
    m[0] = r, m[1] = g, m[2] = b, m[3] = 1.0f;
}
static void rp_hk_lamb(void *npc) {
    u8 *p = npc;
    if (!RP.on || !p) {
        s_rp_lamb(npc);
        return;
    }
    int *state = (int *)(p + kLamb_State), *timer = (int *)(p + kLamb_Timer), was = *state;
    const float *v = (const float *)(p + kLamb_V1);
    if (was == 9 && *(const int *)(p + kLamb_I1) != 1) {
        if ((v[0] != 0.0f || v[1] != 0.0f) && *timer > 30 && !(*(const u32 *)(p + 0x1b8) & 0x1000a00u)) {
            if (((46 - *timer) * 10 / 16) & 1) rp_lamb_tint(p, 0.65f, 0.15f, 1.0f);
            else rp_lamb_tint(p, 1.0f, 0.1f, 0.1f);
            p[0x190] = v[0] < 0.0f;                              // FlipX
            *(float *)(p + 0x334) = *(float *)(p + 0x338) = 0.0f;  // Velocity
            --*timer;
            s_rp_lamb_calls++;
            *state = 1;
            s_rp_lamb(npc);
            if (*state == 1) *state = 9;
            return;
        }
        rp_lamb_tint(p, 1.0f, 1.0f, 1.0f);
    }
    s_rp_lamb(npc);
    if (was != 9 && *state == 9 && (v[0] != 0.0f || v[1] != 0.0f)) *timer = 46;
}

/* a closed Host (27) / Floast (859) has FLAG_NO_TARGET (1 << 4); ai_host (0x1b97c0) sets and clears it only for the
 * variants with a skull, so a Host that lost the skull while closed (Morph to the Red Host: devolve and so on) kept it for
 * good. REP+ 1.9.7.20 Entity_NPC::Morph (0x6c86e8, note of 1.9.7.19 "de-skulled Hosts were impervious to certain kinds
 * of damage") clears the flag when a 27 / 859 changes. Hagalaz calls Morph from Lua and clears it there. */
static bool (*s_rp_npc_morph)(void *, int, u32, u32, int);
static bool rp_hk_npc_morph(void *npc, int type, u32 var, u32 sub, int champion) {
    if (RP.on && npc) {
        const int *id = (const int *)((u8 *)npc + 0x38);
        if ((id[0] == 27 || id[0] == 859) && (id[0] != type || (u32)id[1] != var || (u32)id[2] != sub))
            *(u64 *)((u8 *)npc + 0x1b8) &= ~(u64)0x10;
    }
    return s_rp_npc_morph(npc, type, var, sub, champion);
}

/* the same tears: REP+ 1.9.7.20 (0x676af5) rolls RandomInt(6) as 1.9.7.16 but 3 no longer gives a metal block (type 3;
 * wiki V1.9.7.19 "D12 wisps can no longer re-roll grids into metal blocks"), two rolls of six stay a rock */
#define RP_SITE_D12_TEAR_SPAWN 0x338920u
static bool (*s_rp_spawn_grid)(void *, int, int, u32, u32, int);
static bool rp_hk_spawn_grid(void *room, int idx, int type, u32 var, u32 seed, int data) {
    uintptr_t lr = (uintptr_t)__builtin_return_address(0);
    if (RP.on && type == 3 && lr == RP.base + RP_SITE_D12_TEAR_SPAWN) type = 2;
    if (rd_no_trapdoor(lr)) return false;
    return s_rp_spawn_grid(room, idx, type, var, seed, data);
}

/* Tainted Lazarus + Alabaster Box: when Birthright (619) brings the other body in (Entity_Player::Update 0x2bbfa8) RestoreGameState gives the saved soul
 * hearts back through AddSoulHearts, which charges an Alabaster Box that is not full with them: the hearts were lost.
 * REP+ 1.9.7.20's exe (note of 1.9.7.19) sets a flag around that restore (0x78b4b4, Player+0x26e5) and AddSoulHearts skips the box
 * (0x760f8b). Here the box is hidden from AddSoulHearts (ActiveItemDesc.Item at Player+0x1964 + 0x1c * slot) then. */
#define RP_SITE_TLAZ_RESTORE 0x2bbfacu
#define RP_SITE_RESTORE_SOUL 0x2c45a0u
static void (*s_rp_restore_player)(void *, const void *);
static void (*s_rp_add_soul)(void *, int);
static bool s_rp_tlaz_restoring;
static void rp_hk_restore_player(void *p, const void *state) {
    uintptr_t lr = (uintptr_t)__builtin_return_address(0);
    bool prev = s_rp_tlaz_restoring;
    if (RP.on && lr == RP.base + RP_SITE_TLAZ_RESTORE) s_rp_tlaz_restoring = true;
    s_rp_restore_player(p, state);
    s_rp_tlaz_restoring = prev;
}
static void rp_hk_add_soul(void *p, int n) {
    uintptr_t lr = (uintptr_t)__builtin_return_address(0);
    if (!s_rp_tlaz_restoring || !p || lr != RP.base + RP_SITE_RESTORE_SOUL) { s_rp_add_soul(p, n); return; }
    u32 hidden = 0;
    for (int i = 0; i < 4; i++) {
        int *item = (int *)((u8 *)p + 0x1964 + 0x1c * i);
        if (*item == 585) *item = 0, hidden |= 1u << i;
    }
    s_rp_add_soul(p, n);
    for (int i = 0; i < 4; i++)
        if (hidden >> i & 1) *(int *)((u8 *)p + 0x1964 + 0x1c * i) = 585;
}

/* D12 wisps' tears (tear flag 115, Entity_Tear::Update 0x33814c) turn the breakable rock under them into another grid
 * entity. GridEntity::IsBreakableRock looks at the type only, so rubble (State 2) was rerolled into a new rock too:
 * REP+ 1.9.7.19 "D12 wisps no longer reroll destroyed grids". The hook answers false for rubble at that call only. */
#define RP_SITE_D12_TEAR_ROCK 0x338194u
static bool (*s_rp_is_brk_rock)(void *);
static bool rp_hk_is_brk_rock(void *grid) {
    uintptr_t lr = (uintptr_t)__builtin_return_address(0);
    if (RP.on && grid && lr == RP.base + RP_SITE_D12_TEAR_ROCK && *(int *)((u8 *)grid + 0x10) == 2) return false;
    return s_rp_is_brk_rock(grid);
}

/* Glowing Hourglass (422) infinite charges, REP+ 1.9.7.19: PlayerManager::TriggerNewRoom ends with
 * Game::StoreGlowingHourGlassState(-1). 1.7.9b and REP+ 1.9.7.16 (0x9bc4b1) store it after every room change;
 * 1.9.7.20 (0x9d39e1 .. 0x9d3bc9) only while some player holds the Glowing Hourglass. Switch: the call returns
 * to 0x440250; the hook skips it there when PlayerManager::FirstCollectibleOwner(422) finds nobody. */
#define RP_SITE_HOURGLASS_STORE 0x440250u
static void *s_rp_hg_store_got;
static u32 s_rp_hg_skips;
static void rp_hk_hg_store(void *game, int arg) {
    uintptr_t lr = (uintptr_t)__builtin_return_address(0);
    if (RP.on && lr == RP.base + RP_SITE_HOURGLASS_STORE && game && s_rp_first_coll &&
        !((void *(*)(void *, int, void **, bool))s_rp_first_coll)((u8 *)game + 0x25c40, 422, NULL, true)) {
        s_rp_hg_skips++;
        return;
    }
    ((void (*)(void *, int))s_rp_hg_store_got)(game, arg);
}
static __attribute__((used)) void *s_rp_anm_render_got;
static float s_rp_fill_saved[11];
/* x27 is reused for the item sprite before the fill, so RenderActiveItem (called through the PLT) is hooked
 * too and keeps its player and slot for the fill hook. */
static void *s_rp_hud_player; static int s_rp_hud_slot = -1;
typedef void (*rp_render_active_fn)(void *, unsigned, const void *, float, float, bool);
static rp_render_active_fn s_rp_render_active;
static void rp_hk_render_active(void *hud, unsigned slot, const void *pos, float a, float b, bool c) {
    void *prev = s_rp_hud_player; int prev_slot = s_rp_hud_slot;
    s_rp_hud_player = hud ? *(void **)hud : NULL; s_rp_hud_slot = (int)slot;
    s_rp_render_active(hud, slot, pos, a, b, c);
    s_rp_hud_player = prev; s_rp_hud_slot = prev_slot;
}
HIDDEN __attribute__((used)) bool rp_bar_color_c(u8 *anm, void *p, u64 slot) {
    p = s_rp_hud_player; slot = (u64)(s64)s_rp_hud_slot;
    if (!RP.on || !anm || !p || slot > 2 || RP_SLOT(p, slot, 0) != 35 || RP_SLOT(p, slot, 0x18) != 1 || !rp_necro_on(p))
        return false;
    float *m = (float *)(anm + 0xe8);
    memcpy(s_rp_fill_saved, m, sizeof s_rp_fill_saved);
    m[0] = m[1] = m[2] = 0.6f;
    m[4] = 1.2f, m[5] = 0.6f, m[6] = 1.2f, m[7] = 1.0f;
    m[8] = m[9] = m[10] = 0.0f;
    return true;
}
HIDDEN __attribute__((used)) void rp_bar_color_restore_c(u8 *anm, u64 changed) {
    if (changed & 1) memcpy(anm + 0xe8, s_rp_fill_saved, sizeof s_rp_fill_saved);
}


/* Hairpin (trinket 120) in Entity_Player::update_effects (Switch 0x2cbd30..0x2cbd78, REP+ 0x795309): entering a
 * boss room fully charges the first active it can; golden or with Mom's Box REP+ passes overcharge to
 * FullCharge (0x7c3c40 arg 3 -> AddActiveCharge's overcharge), so the charge also fills the battery bar. */
#define RP_SITE_HAIRPIN 0x2cbd40u
static u32 s_rp_hairpin_calls;

static int rp_hk_full_charge(void *p, int slot, bool force) {
    uintptr_t lr = (uintptr_t)__builtin_return_address(0);
    if (RP.on && slot >= 0 && slot < 4 && s_rp_max_charge && s_rp_add_charge &&
        lr >= RP.base + RP_SITE_HAIRPIN && lr <= RP.base + RP_SITE_HAIRPIN + 0x3c && ((lr - RP.base - RP_SITE_HAIRPIN) % 0x14) == 0 &&
        (RP.mult(p, 120) >= 2 || RP.has(p, 439, false))) {
        int max = s_rp_max_charge(p, slot);
        int amount = *(int32_t *)((u8 *)p + 0x1964 + slot * 0x1c) == 441 && !force ? max / 2 : 2 * max;
        s_rp_hairpin_calls++;
        return s_rp_add_charge(p, amount, slot, true, true, force);
    }
    if (RP.on && !force && slot >= 0 && slot < 4 && s_rp_max_charge && s_rp_add_charge &&
        *(int32_t *)((u8 *)p + 0x1964 + slot * 0x1c) == 441) {
        RP.megablast_calls++;
        return s_rp_add_charge(p, s_rp_max_charge(p, slot) / 2, slot, true, false, false);
    }
    return s_rp_full_charge(p, slot, force);
}

/* Evil Charm (632), REP+ GridEntity_Web::Update 0x721b31 (vtable 0xb69618 after "gfx/grid/grid_web.anm2"):
 * a player with the item (or its temporary effect) is not slowed by a cobweb. Switch GridEntity_Web::Update
 * slows every non-flying entity in range with Entity::AddSlowing (returns to 0x397390). */
#define RP_SITE_WEB_SLOW 0x397390u
typedef void (*RpAddSlowFn)(void *, void *, int, float, void *);
static RpAddSlowFn s_rp_add_slowing;
static u32 s_rp_web_skips;
/* Book of the Dead (545), wiki REP+ ("Removed in Repentance+"): 1.7.9b upgrades a summoned friendly Bony to
 * Bone Fly (25.4), Big Bony (830) or Revenant (841) only if that enemy killed Isaac once on the save file
 * (PersistentGameData::GetBestiaryDeathCount, returns to 0x309b20 / 0x309b94 / 0x309c20 in UseActiveItem).
 * REP+ drops the condition: those three calls answer 1. */
typedef int (*RpDeathCountFn)(void *, u32, u32);
static RpDeathCountFn s_rp_death_count;
static u32 s_rp_botd_calls;
static int rp_hk_death_count(void *pgd, u32 type, u32 var) {
    uintptr_t o = (uintptr_t)__builtin_return_address(0) - RP.base;
    if (RP.on && (o == 0x309b20u || o == 0x309b94u || o == 0x309c20u)) { s_rp_botd_calls++; return 1; }
    return s_rp_death_count(pgd, type, var);
}

static void rp_hk_add_slowing(void *e, void *ref, int dur, float val, void *color) {
    uintptr_t lr = (uintptr_t)__builtin_return_address(0);
    if (RP.on && lr == RP.base + RP_SITE_WEB_SLOW && rp_is_player(e) &&
        (RP.has(e, 632, false) || RP.te_has((u8 *)e + 0x18d8, 632))) {
        s_rp_web_skips++;
        return;
    }
    s_rp_add_slowing(e, ref, dur, val, color);
}

/* The stubs hand the C part the caller's SP, LR and x19 (EvaluateItems keeps the player in x19 and its
 * locals at sp) and tail-call it, so it returns straight to the game. */
#ifndef ISAACLUA_HOST_TEST
void rp_hk_te_has_effect(void);
void rp_hk_has_collectible(void);
void rp_hk_random(void);
void rp_hk_trinket_mult(void);
void rp_hk_remove_trinket(void);
void rp_hk_can_reroll(void);
void rp_hk_add_charge(void);
void rp_hk_get_coll(void);
void rp_hk_add_hearts(void);
void rp_hk_hallow(void);
void rp_hk_gfuel(void);
void rp_hk_stage_active(void);
void rp_hk_free_random(void);
void rp_hk_rng_random(void);
void rp_hk_rng_ctor(void);
void rp_hk_pm_mult(void);
void rp_hk_destroy_grid(void);
void rp_hk_blood_explode(void);
void rp_hk_forced(void);
void rp_hk_first_coll(void);
void rp_hk_add_coins(void);
void rp_hk_use_key(void);
void rp_hk_move_random(void);
void rp_hk_has_trinket(void);
void rp_hk_check_fam(void);
void rp_hk_first_trinket(void);
void rp_hk_num_coll(void);
void rp_hk_load_image(void);
void rp_hk_get_trinket(void);
void rp_hk_anm_render(void);
void rp_hk_is_frame(void);
void rp_hk_multishot(void);
__asm__(".text\n.p2align 2\n.hidden rp_hk_te_has_effect\n.type rp_hk_te_has_effect,%function\n"
        "rp_hk_te_has_effect:\n"
        "mov x2, sp\nmov x3, x30\nmov x4, x19\nb rp_te_has_effect_c\n"
        ".hidden rp_hk_has_collectible\n.type rp_hk_has_collectible,%function\n"
        "rp_hk_has_collectible:\n"
        "adrp x16, s_rp_epi_site\nldr x16, [x16, :lo12:s_rp_epi_site]\ncmp x16, x30\nb.eq 5f\n"
        "mov x3, x30\nb rp_has_collectible_c\n"
        /* EvaluateItems' Epiphora check: s10 = shots per second there (callee-saved, only touched here) */
        "5:\nstp x29, x30, [sp, #-32]!\nmov x29, sp\nstp x0, x1, [sp, #16]\nbl rp_epi_mult_c\n"
        "ldp x0, x1, [sp, #16]\nldp x29, x30, [sp], #32\n"
        "fcmp s0, #0.0\nb.mi 6f\nb.eq 7f\nfmul s10, s10, s0\n7:\nmov w0, wzr\nret\n"
        "6:\nmov w2, wzr\nmov x3, x30\nb rp_has_collectible_c\n"
        ".hidden rp_hk_random\n.type rp_hk_random,%function\n"
        "rp_hk_random:\n"
        "mov x2, x30\nmov x3, x19\nmov x4, sp\nb rp_random_c\n"
        ".hidden rp_hk_trinket_mult\n.type rp_hk_trinket_mult,%function\n"
        "rp_hk_trinket_mult:\n"
        "mov x2, x30\nmov x3, sp\nmov x4, x20\nmov x5, x21\nmov x6, x23\nb rp_trinket_mult_c\n"
        ".hidden rp_hk_can_reroll\n.type rp_hk_can_reroll,%function\n"
        "rp_hk_can_reroll:\n"
        "mov x2, x30\nb rp_can_reroll_c\n"
        ".hidden rp_hk_add_charge\n.type rp_hk_add_charge,%function\n"
        "rp_hk_add_charge:\n"
        /* Sharp Plug's loop in control_active_item: w26 = its index (callee-saved). A hit that gives no charge does not count */
        "adrp x16, s_rp_plug_site\nldr x16, [x16, :lo12:s_rp_plug_site]\ncmp x16, x30\nb.ne 8f\n"
        "stp x29, x30, [sp, #-16]!\nmov x29, sp\nbl rp_plug_hit_c\nsub w26, w26, w0\nldp x29, x30, [sp], #16\nret\n"
        "8:\nmov x6, x30\nb rp_add_charge_c\n"
        ".hidden rp_hk_get_coll\n.type rp_hk_get_coll,%function\n"
        "rp_hk_get_coll:\n"
        "mov x2, x30\nmov x3, x22\nmov x4, x19\nb rp_get_coll_c\n"
        ".hidden rp_hk_hallow\n.type rp_hk_hallow,%function\n"
        "rp_hk_hallow:\n"
        "mov x2, x30\nb rp_hallow_c\n"
        ".hidden rp_hk_add_hearts\n.type rp_hk_add_hearts,%function\n"
        "rp_hk_add_hearts:\n"
        "mov x3, x30\nb rp_add_hearts_c\n"
        ".hidden rp_hk_remove_trinket\n.type rp_hk_remove_trinket,%function\n"
        "rp_hk_remove_trinket:\n"
        "mov x2, x30\nb rp_remove_trinket_c\n"
        /* GetGFuelWeaponType(player): the C part returns what to add to s9 (shots per second at the
         * EvaluateItems site, 0 elsewhere); s9 is callee-saved, so it is added here, then the real one */
        ".hidden rp_hk_gfuel\n.type rp_hk_gfuel,%function\n"
        "rp_hk_gfuel:\n"
        "adrp x16, s_rp_eq_site\nldr x16, [x16, :lo12:s_rp_eq_site]\ncmp x16, x30\nb.ne 3f\n"
        /* EvaluateItems' shots per second: s8 (callee-saved, only touched here) */
        "stp x29, x30, [sp, #-32]!\nmov x29, sp\nstr x0, [sp, #16]\nmov x1, x25\nbl rp_equality_c\nfadd s8, s8, s0\n"
        "ldr x0, [sp, #16]\nldp x29, x30, [sp], #32\n"
        "adrp x16, s_rp_gfuel\nldr x16, [x16, :lo12:s_rp_gfuel]\nbr x16\n"
        "3:\nstp x29, x30, [sp, #-32]!\nmov x29, sp\nstr x0, [sp, #16]\n"
        "mov x1, x30\nadd x2, sp, #32\nmov x3, x25\nbl rp_gfuel_c\n"
        /* only at the site: elsewhere v9 may hold a double or vector that a scalar write would clear */
        "fcmp s0, #0.0\nb.eq 1f\nfadd s9, s9, s0\n1:\n"
        "ldr x0, [sp, #16]\nldp x29, x30, [sp], #32\n"
        "adrp x16, s_rp_gfuel\nldr x16, [x16, :lo12:s_rp_gfuel]\nbr x16\n"
        ".hidden rp_hk_stage_active\n.type rp_hk_stage_active,%function\n"
        "rp_hk_stage_active:\n"
        "mov x1, x30\nmov x2, x19\nb rp_stage_active_c\n"
        ".hidden rp_hk_free_random\n.type rp_hk_free_random,%function\n"
        "rp_hk_free_random:\n"
        "mov x1, x30\nmov x2, x20\nmov x3, x19\nb rp_free_random_c\n"
        ".hidden rp_hk_rng_ctor\n.type rp_hk_rng_ctor,%function\n"
        "rp_hk_rng_ctor:\n"
        "adrp x16, s_rp_myo_site\nldr x16, [x16, :lo12:s_rp_myo_site]\ncmp x16, x30\nb.ne 9f\n"
        "stp x29, x30, [sp, #-48]!\nmov x29, sp\nstp x0, x1, [sp, #16]\nstr x2, [sp, #32]\n"
        "add x0, sp, #48\nbl rp_myosotis_c\ncmn w0, #1\nb.eq 1f\nmov w22, w0\n1:\n"
        "ldp x0, x1, [sp, #16]\nldr x2, [sp, #32]\nldp x29, x30, [sp], #48\n"
        "9:\nadrp x16, s_rp_rng_ctor\nldr x16, [x16, :lo12:s_rp_rng_ctor]\nbr x16\n"
        ".hidden rp_hk_rng_random\n.type rp_hk_rng_random,%function\n"
        "rp_hk_rng_random:\n"
        "mov x1, x30\nmov x2, x29\nfmov s0, s9\nb rp_rng_random_c\n"
        ".hidden rp_hk_forced\n.type rp_hk_forced,%function\n"
        "rp_hk_forced:\n"
        "mov x2, x30\nb rp_forced_c\n"
        ".hidden rp_hk_blood_explode\n.type rp_hk_blood_explode,%function\n"
        "rp_hk_blood_explode:\n"
        "mov x1, x30\nb rp_blood_explode_c\n"
        ".hidden rp_hk_destroy_grid\n.type rp_hk_destroy_grid,%function\n"
        "rp_hk_destroy_grid:\n"
        "mov x4, x30\nb rp_destroy_grid_c\n"
        ".hidden rp_hk_add_coins\n.type rp_hk_add_coins,%function\n"
        "rp_hk_add_coins:\n"
        "mov x2, x30\nb rp_add_coins_c\n"
        ".hidden rp_hk_use_key\n.type rp_hk_use_key,%function\n"
        "rp_hk_use_key:\n"
        "mov x1, x30\nmov x2, x19\nb rp_use_key_c\n"
        ".hidden rp_hk_move_random\n.type rp_hk_move_random,%function\n"
        "rp_hk_move_random:\n"
        "mov x4, x30\nb rp_move_random_c\n"
        ".hidden rp_hk_num_coll\n.type rp_hk_num_coll,%function\n"
        "rp_hk_num_coll:\n"
        "adrp x16, s_rp_sale_site\nldr x16, [x16, :lo12:s_rp_sale_site]\ncmp x16, x30\nb.eq 5f\n"
        "adrp x16, s_rp_num_coll_got\nldr x16, [x16, :lo12:s_rp_num_coll_got]\nbr x16\n"
        /* TryGetShopDiscount: x20 = room, w19 = slot (callee-saved) */
        "5:\nstp x29, x30, [sp, #-16]!\nmov x29, sp\n"
        "adrp x16, s_rp_num_coll_got\nldr x16, [x16, :lo12:s_rp_num_coll_got]\nblr x16\n"
        "mov x1, x20\nmov w2, w19\nbl rp_keeper_sale_c\nldp x29, x30, [sp], #16\nret\n"
        ".hidden rp_hk_first_trinket\n.type rp_hk_first_trinket,%function\n"
        "rp_hk_first_trinket:\n"
        "adrp x16, s_rp_planet_site\nldr x16, [x16, :lo12:s_rp_planet_site]\ncmp x16, x30\nb.eq 5f\n"
        "adrp x16, s_rp_adopt_site\nldr x16, [x16, :lo12:s_rp_adopt_site]\ncmp x16, x30\nb.eq 6f\n"
        "adrp x16, s_rp_first_trinket_got\nldr x16, [x16, :lo12:s_rp_first_trinket_got]\nbr x16\n"
        /* TryGetShopDiscount: x20 = room, w19 = slot, w21 = price (callee-saved) */
        "6:\nstp x29, x30, [sp, #-32]!\nmov x29, sp\n"
        "adrp x16, s_rp_first_trinket_got\nldr x16, [x16, :lo12:s_rp_first_trinket_got]\nblr x16\nstr x0, [sp, #16]\n"
        "mov x1, x20\nmov w2, w19\nmov w3, w21\nbl rp_adopt_price_c\nmov w21, w0\nldr x0, [sp, #16]\nldp x29, x30, [sp], #32\nret\n"
        /* GetPlanetariumChance: w23 = raw stage (callee-saved, only compared after this call) */
        "5:\nstp x29, x30, [sp, #-32]!\nmov x29, sp\n"
        "adrp x16, s_rp_first_trinket_got\nldr x16, [x16, :lo12:s_rp_first_trinket_got]\nblr x16\nstr x0, [sp, #16]\n"
        "mov x1, x23\nbl rp_planet_stage_c\nmov x23, x0\nldr x0, [sp, #16]\nldp x29, x30, [sp], #32\nret\n"
        ".hidden rp_hk_load_image\n.type rp_hk_load_image,%function\n"
        "rp_hk_load_image:\n"
        "adrp x16, s_rp_hud_img_site\nldr x16, [x16, :lo12:s_rp_hud_img_site]\ncmp x16, x30\nb.eq 5f\n"
        "adrp x16, s_rp_load_image_got\nldr x16, [x16, :lo12:s_rp_load_image_got]\nbr x16\n"
        /* PlayerHUD::Update: x20 = player, w26 = the slot's item; x8 = the returned image (kept) */
        "5:\nstp x29, x30, [sp, #-48]!\nmov x29, sp\nstp x0, x2, [sp, #16]\nstp x3, x8, [sp, #32]\n"
        "mov x0, x1\nmov x1, x20\nmov x2, x26\nbl rp_hud_img_c\nmov x1, x0\n"
        "ldp x0, x2, [sp, #16]\nldp x3, x8, [sp, #32]\nldp x29, x30, [sp], #48\n"
        "adrp x16, s_rp_load_image_got\nldr x16, [x16, :lo12:s_rp_load_image_got]\nbr x16\n"
        ".hidden rp_hk_get_trinket\n.type rp_hk_get_trinket,%function\n"
        "rp_hk_get_trinket:\n"
        "adrp x16, s_rp_hist_site\nldr x16, [x16, :lo12:s_rp_hist_site]\ncmp x16, x30\nb.eq 5f\n"
        "adrp x16, s_rp_get_trinket_got\nldr x16, [x16, :lo12:s_rp_get_trinket_got]\nbr x16\n"
        /* HistoryHUD::Recompute: x23 = player */
        "5:\nmov x2, x23\nb rp_hist_item_c\n"
        ".hidden rp_hk_multishot\n.type rp_hk_multishot,%function\n"
        "rp_hk_multishot:\n"
        "adrp x16, s_rp_rocket_site\nldr x16, [x16, :lo12:s_rp_rocket_site]\ncmp x16, x30\nb.eq 5f\n"
        "adrp x16, s_rp_multishot_got\nldr x16, [x16, :lo12:s_rp_multishot_got]\nbr x16\n"
        /* Weapon_Rockets::Fire: x19 = weapon, x26 = owner player (callee-saved); x8 = the params out */
        "5:\nstp x29, x30, [sp, #-32]!\nmov x29, sp\nstr x8, [sp, #16]\n"
        "adrp x16, s_rp_multishot_got\nldr x16, [x16, :lo12:s_rp_multishot_got]\nblr x16\n"
        "mov x0, x19\nmov x1, x26\nldr x2, [sp, #16]\nbl rp_rocket_params_c\n"
        "ldr x8, [sp, #16]\nldp x29, x30, [sp], #32\nret\n"
        ".hidden rp_hk_anm_render\n.type rp_hk_anm_render,%function\n"
        "rp_hk_anm_render:\n"
        "adrp x16, s_rp_fill_site\nldr x16, [x16, :lo12:s_rp_fill_site]\ncmp x16, x30\nb.eq 5f\n"
        "adrp x16, s_rp_holy_site\nldr x16, [x16, :lo12:s_rp_holy_site]\ncmp x16, x30\nb.ne 8f\n"
        "adrp x16, s_rp_holy_player\nldr x16, [x16, :lo12:s_rp_holy_player]\ncmp x16, x19\nb.ne 8f\nret\n"
        "8:\nadrp x16, s_rp_anm_render_got\nldr x16, [x16, :lo12:s_rp_anm_render_got]\nbr x16\n"
        /* RenderActiveItem's charge fill: x27 = player, [caller sp + 0x48] = slot */
        "5:\nstp x29, x30, [sp, #-64]!\nmov x29, sp\nstp x0, x1, [sp, #16]\nstp x2, x3, [sp, #32]\n"
        "mov x1, x27\nldr w2, [sp, #(64 + 0x48)]\nbl rp_bar_color_c\nstr x0, [sp, #48]\n"
        "ldp x0, x1, [sp, #16]\nldp x2, x3, [sp, #32]\n"
        "adrp x16, s_rp_anm_render_got\nldr x16, [x16, :lo12:s_rp_anm_render_got]\nblr x16\n"
        "ldr x0, [sp, #16]\nldr x1, [sp, #48]\nbl rp_bar_color_restore_c\n"
        "ldp x29, x30, [sp], #64\nret\n"
        ".hidden rp_hk_is_frame\n.type rp_hk_is_frame,%function\n"
        "rp_hk_is_frame:\n"
        "adrp x16, s_rp_redskull_site\nldr x16, [x16, :lo12:s_rp_redskull_site]\ncmp x16, x30\nb.ne 9f\n"
        "mov x3, x26\nb rp_is_frame_c\n"
        "9:\nadrp x16, s_rp_is_frame_got\nldr x16, [x16, :lo12:s_rp_is_frame_got]\nbr x16\n"
        ".hidden rp_hk_check_fam\n.type rp_hk_check_fam,%function\n"
        "rp_hk_check_fam:\n"
        "mov x6, x30\nb rp_check_fam_c\n"
        ".hidden rp_hk_has_trinket\n.type rp_hk_has_trinket,%function\n"
        "rp_hk_has_trinket:\n"
        "adrp x16, s_rp_cork1_site\nldr x16, [x16, :lo12:s_rp_cork1_site]\ncmp x16, x30\nb.eq 4f\n"
        "adrp x16, s_rp_cork2_site\nldr x16, [x16, :lo12:s_rp_cork2_site]\ncmp x16, x30\nb.eq 3f\n"
        "adrp x16, s_rp_head_site\nldr x16, [x16, :lo12:s_rp_head_site]\ncmp x16, x30\nb.ne 9f\n"
        /* fire_projectiles: s13 = the tear damage (callee-saved, only touched here) */
        "stp x29, x30, [sp, #-48]!\nmov x29, sp\nstp x0, x1, [sp, #16]\nstr x2, [sp, #32]\n"
        "mov x0, x19\nbl rp_head_dmg_c\nldp x0, x1, [sp, #16]\nldr x2, [sp, #32]\nldp x29, x30, [sp], #48\n"
        "fcmp s0, #0.0\nb.mi 9f\nfmov s13, s0\n"
        "9:\nadrp x16, s_rp_has_trinket\nldr x16, [x16, :lo12:s_rp_has_trinket]\nbr x16\n"
        /* Entity_Effect::Update, creep size: x0 = the player, x19 = the effect, s8 = the size (callee-saved) */
        "4:\nstp x29, x30, [sp, #-32]!\nmov x29, sp\nstr x0, [sp, #16]\n"
        "adrp x16, s_rp_has_trinket\nldr x16, [x16, :lo12:s_rp_has_trinket]\nblr x16\ncbz w0, 2f\n"
        "ldr x0, [sp, #16]\nmov x1, x19\nfmov s0, s8\nbl rp_cork1_c\n"
        "fcmp s0, #0.0\nb.mi 1f\nfmov s8, s0\nmov w0, wzr\nb 2f\n"
        "1:\nmov w0, #1\n"
        "2:\nldp x29, x30, [sp], #32\nret\n"
        /* Entity_Effect::Update, creep scale: x0 = the player, x19 = the effect */
        "3:\nstp x29, x30, [sp, #-32]!\nmov x29, sp\nstr x0, [sp, #16]\n"
        "adrp x16, s_rp_has_trinket\nldr x16, [x16, :lo12:s_rp_has_trinket]\nblr x16\ncbz w0, 2b\n"
        "ldr x0, [sp, #16]\nmov x1, x19\nbl rp_cork2_c\neor w0, w0, #1\nb 2b\n"
        ".hidden rp_hk_first_coll\n.type rp_hk_first_coll,%function\n"
        "rp_hk_first_coll:\n"
        "adrp x16, s_rp_deal_site\nldr x16, [x16, :lo12:s_rp_deal_site]\ncmp x16, x30\nb.eq 5f\n"
        "mov x4, x30\nb rp_first_coll_c\n"
        /* GetDevilRoomChance: s9 = the chance so far (callee-saved, only touched here) */
        "5:\nstp x29, x30, [sp, #-32]!\nmov x29, sp\n"
        "adrp x16, s_rp_first_coll\nldr x16, [x16, :lo12:s_rp_first_coll]\nblr x16\nstr x0, [sp, #16]\n"
        "bl rp_deal_bonus_c\nfadd s9, s9, s0\nldr x0, [sp, #16]\nldp x29, x30, [sp], #32\nret\n"
        ".hidden rp_hk_pm_mult\n.type rp_hk_pm_mult,%function\n"
        "rp_hk_pm_mult:\n"
        "adrp x16, s_rp_ph_site\nldr x16, [x16, :lo12:s_rp_ph_site]\ncmp x16, x30\nb.eq 5f\n"
        "adrp x16, s_rp_pm_mult\nldr x16, [x16, :lo12:s_rp_pm_mult]\nbr x16\n"
        /* load_entity_config's Purple Heart check: s8 = champion chance there (callee-saved, only touched here) */
        "5:\nstp x29, x30, [sp, #-32]!\nmov x29, sp\n"
        "adrp x16, s_rp_pm_mult\nldr x16, [x16, :lo12:s_rp_pm_mult]\nblr x16\nstr x0, [sp, #16]\n"
        "bl rp_ph_factor_c\nfmul s8, s8, s0\nldr x0, [sp, #16]\nldp x29, x30, [sp], #32\nret\n");
#endif

/* ------------------------------------------------------------ My Stuff (REP+ pause page)
 * REP+ PauseScreen::Update (0x9b6230) has 4 menu entries: 0 options, 1 My Stuff, 2 resume, 3 exit; Switch
 * 1.7.9b has 3 (ProcessInput 0x4313dc: [ps+8] 0 options, 1 resume, 2 exit, state [ps] 1 = the menu). The
 * entry is put between OPTIONS and RESUME as the main menu's MODS is: the game's cursor is taken off while
 * it is picked (its "Cursor" overlay), confirm opens the page, and while the page is open the game's
 * pause input and render are replaced by src/repplus.lua (_isaaclua_mystuff), as REP+ runs MyStuff in
 * pause state 3 instead of the menu (0x9b62b0 / 0x9b799b). */
#define kPause_State 0
#define kPause_Sel 8
#define kPause_Anm 0x30
enum { kActPause = 12, kActLeft = 17, kActRight = 18, kActLT = 21, kActRT = 22, kActTab = 23 };
static VoidFn s_ps_input, s_ps_render;
static void (*s_anm_remove_overlay)(void *);
static void (*s_anm_set_overlay)(void *, const char *, bool);
static void (*s_anm_set_overlay_frame)(void *, int);
static bool s_stuff_item, s_stuff_open;
static int s_pause_idx;
static bool s_pause_old;  // the pause picture is a mod's from before 1.9.7.22 (_isaaclua_pause_small): the older order

/* _isaaclua_mystuff(ev, triggered, held) -> its boolean */
static bool rp_mystuff(const char *ev, u32 trig, u32 held) {
    if (!L) return false;
    int top = lua_gettop(L);
    bool r = false;
    if (lua_getglobal(L, "_isaaclua_mystuff") == LUA_TFUNCTION) {
        lua_pushstring(L, ev);
        lua_pushinteger(L, trig);
        lua_pushinteger(L, held);
        if (lua_pcall(L, 3, 1, 0) != LUA_OK) overlay_add(lua_tostring(L, -1), OVERLAY_ERROR);
        else r = lua_toboolean(L, -1);
    }
    lua_settop(L, top);
    return r;
}
static bool rp_act(ActionBoolFn fn, u32 a) { return fn && s_input_mgr && fn(s_input_mgr, a, (u32)-1, NULL); }
/* menu buttons as _isaaclua_mystuff gets them: left 1, right 2, up 4, down 8, confirm 16, back 32, tab 64 */
static u32 rp_buttons(ActionBoolFn fn) {
    static const u32 acts[] = {kActLeft, kActRight, kActUp, kActDown, kActConfirm, kActBack};
    u32 m = 0;
    for (u32 i = 0; i < sizeof acts / sizeof *acts; i++)
        if (rp_act(fn, acts[i])) m |= 1u << i;
    if (rp_act(fn, kActTab) || rp_act(fn, kActLT) || rp_act(fn, kActRT)) m |= 64;
    return m;
}
static void rp_stuff_close(void) {
    if (s_stuff_open) rp_mystuff("close", 0, 0);
    s_stuff_open = false;
}
static void rp_hk_ps_input(void *ps) {
    int *state = (int *)((u8 *)ps + kPause_State), *sel = (int *)((u8 *)ps + kPause_Sel);
    if (!RP.on || *state != 1) {
        if (*state == 0) s_pause_idx = 0;  // opens on RESUME GAME; after the options it stays on OPTIONS
        s_stuff_item = false;
        rp_stuff_close();
        s_ps_input(ps);
        return;
    }
    if (s_stuff_open) {  // the page has the input (REP+ state 3); back closes it, the menu is as it was
        if (!rp_mystuff("input", rp_buttons(s_action_triggered), rp_buttons(s_action_pressed))) {
            rp_stuff_close();
            menu_sound(283);
        }
        return;
    }
    /* REP+ 1.9.7.22 (0x9d56f0 up, 0x9d572e down, jump table 0x9d5ee8): four lines, 0 resume, 1 options, 2 My Stuff,
     * 3 exit. The Switch menu only knows 0 options, 1 resume, 2 exit: it gets the matching line and no up / down. */
    static const int sel_of[4] = {1, 0, 0, 2};
    bool up = triggered(kActUp), down = !up && triggered(kActDown);
    if (up || down) {
        /* the older order is options, My Stuff, resume, exit: [line] -> the line under it / above it */
        static const u8 old_down[4] = {3, 2, 0, 1}, old_up[4] = {2, 3, 1, 0};
        s_pause_idx = s_pause_old ? (up ? old_up : old_down)[s_pause_idx] : (s_pause_idx + (up ? 3 : 1)) & 3;
        menu_sound(282);
    }
    s_stuff_item = s_pause_idx == 2;
    *sel = sel_of[s_pause_idx];
    s_block_actions = 1u << kActUp | 1u << kActDown;  // pause / back still resume the game
    if (s_stuff_item) {
        s_block_actions |= 1u << kActConfirm;
        if (triggered(kActConfirm) && rp_mystuff("open", 0, 0)) s_stuff_open = true, menu_sound(283);
    }
    s_ps_input(ps);
    s_block_actions = 0;
}
/* REP+ compact pause: REP+ PauseScreen::Open (0x9b7b90) always sets style [ps+4] = 1, so the pause menu is
 * PauseScreen_small.anm2 at (W*0.7, H*0.975) (0x9b774e) with no stats / My Stuff papers: RESUME GAME, OPTIONS,
 * MY STUFF!, EXIT GAME (that order since 1.9.7.22), the seed paper (null Seed, 2 lines 15 apart) and the completion widget (null 0).
 * Switch keeps its menu logic and animation timing (state 1, ANM2 at +0x30 playing Appear / Dissapear);
 * src/repplus.lua draws the REP+ sprite on that frame and returns the widget spot, the widget is the game's. */
#define kPause_Widget 0x80b90      /* CompletionWidget (Switch PauseScreen::Render 0x433018) */
#define kPause_WidgetOn 0x80cf0
#define kGame_Seeds 0x25d40
#define kGame_SeedHidden 0x26fb10  /* Switch hides the seed paper while it is non-zero (0x432f94) */
static bool (*s_anm_is_playing)(void *, const char *);
static int (*s_anm_get_frame)(void *);
static void (*s_widget_render)(void *, const Vec2Arg *, const Vec2Arg *);
static bool (*s_unlocks_disallowed)(void *);
static bool (*s_anm_is_finished)(void *, const char *);
static void (*s_widget_init)(void *, bool);
static bool rp_small_pause(void *ps, int sel) {
    if (!L || !s_anm_is_playing || !s_anm_get_frame) return false;
    void *anm = (u8 *)ps + kPause_Anm;
    /* a finished Dissapear stays the current animation until the state leaves 1: the menu must not come back
     * for those frames (HW: it flashed when closing) */
    bool gone = s_anm_is_finished && s_anm_is_finished(anm, "Dissapear");
    const char *anim = s_anm_is_playing(anm, "Appear") ? "Appear"
                       : gone || s_anm_is_playing(anm, "Dissapear") ? "Dissapear" : "Idle";
    if (gone) return true;
    int frame = s_anm_get_frame(anm);
    /* the widget's pause sheet (CompletionWidget::Init(true): completion_widget_pause.png) was loaded with the
     * PauseScreen at boot, before the mods' resources: load it again once so a mod's sheet is used, as on PC */
    static void *s_widget_reinit;
    if (s_widget_reinit != ps && s_widget_init) s_widget_init((u8 *)ps + kPause_Widget, true), s_widget_reinit = ps;
    u8 *game = G.g_Game ? (u8 *)*G.g_Game : NULL;
    int top = lua_gettop(L);
    bool r = false;
    float wx = 0, wy = 0, ws = 1;
    if (lua_getglobal(L, "_isaaclua_pause_small") == LUA_TFUNCTION) {
        lua_pushstring(L, anim);
        lua_pushinteger(L, frame);
        lua_pushinteger(L, sel);
        lua_pushboolean(L, game && *(int *)(game + kGame_SeedHidden) == 0);
        if (lua_pcall(L, 4, 5, 0) != LUA_OK) overlay_add(lua_tostring(L, -1), OVERLAY_ERROR);
        else r = lua_toboolean(L, -5), wx = (float)lua_tonumber(L, -4), wy = (float)lua_tonumber(L, -3),
             ws = lua_isnumber(L, -2) ? (float)lua_tonumber(L, -2) : 1, s_pause_old = lua_toboolean(L, -1);
    }
    lua_settop(L, top);
    if (r && wx > -100 && game && s_widget_render && *(int *)((u8 *)ps + kPause_WidgetOn) >= 1 &&
        !(s_unlocks_disallowed && s_unlocks_disallowed(game + kGame_Seeds))) {
        Vec2Arg pos = {wx, wy}, scale = {ws, ws};
        /* the widget fades in and out with the pause screen (HW: it vanished at once while the menu faded out),
         * over about the frames the menu takes to come and go (8 in, 7 out; tuned on HW); its ANM2 is at +8 */
        float *alpha = (float *)((u8 *)ps + kPause_Widget + 8 + kAnm_ColorMod + 12), was = *alpha;
        float k = anim[0] == 'A' ? frame / 8.0f : anim[0] == 'D' ? 1.0f - frame / 7.0f : 1.0f;
        *alpha = was * (k < 0 ? 0 : k > 1 ? 1 : k);
        s_widget_render((u8 *)ps + kPause_Widget, &pos, &scale);
        *alpha = was;
    }
    return r;
}
static void rp_hk_ps_render_in(void *ps);
static void rp_hk_ps_render(void *ps) {  // Lua text (Font, RenderText) only draws while g_in_render
    bool was = g_in_render;
    g_in_render = true;
    rp_hk_ps_render_in(ps);
    g_in_render = was;
}
static void rp_hk_ps_render_in(void *ps) {
    int state = *(int *)((u8 *)ps + kPause_State);
    if (RP.on && s_stuff_open && state == 1) {
        rp_mystuff("render", 0, 0);
        return;
    }
    if (RP.on && state == 1 && rp_small_pause(ps, s_pause_idx)) return;
    bool hide = RP.on && s_stuff_item && state == 1 && s_anm_remove_overlay && s_anm_set_overlay;
    if (hide) s_anm_remove_overlay((u8 *)ps + kPause_Anm);
    s_ps_render(ps);
    if (hide) {
        s_anm_set_overlay((u8 *)ps + kPause_Anm, "Cursor", true);
        if (s_anm_set_overlay_frame) s_anm_set_overlay_frame((u8 *)ps + kPause_Anm, 0);
        rp_mystuff("menu", 0, 0);
    }
}
static void rp_mystuff_install(const ModView *v) {
#ifndef ISAACLUA_HOST_TEST
    s_anm_remove_overlay = (void (*)(void *))api_sym("_ZN15IsaacRepentance4ANM213RemoveOverlayEv");
    s_anm_set_overlay = (void (*)(void *, const char *, bool))api_sym("_ZN15IsaacRepentance4ANM219SetOverlayAnimationEPKcb");
    s_anm_set_overlay_frame = (void (*)(void *, int))api_sym("_ZN15IsaacRepentance4ANM215SetOverlayFrameEi");
    s_anm_is_playing = (bool (*)(void *, const char *))api_sym("_ZNK15IsaacRepentance4ANM29IsPlayingEPKc");
    s_anm_get_frame = (int (*)(void *))api_sym("_ZNK15IsaacRepentance4ANM28GetFrameEv");
    s_widget_render = (void (*)(void *, const Vec2Arg *, const Vec2Arg *))api_sym(
        "_ZN15IsaacRepentance16CompletionWidget6RenderERKN4KAGE4Math7Vector2ES5_");
    s_anm_is_finished = (bool (*)(void *, const char *))api_sym("_ZNK15IsaacRepentance4ANM210IsFinishedEPKc");
    s_widget_init = (void (*)(void *, bool))api_sym("_ZN15IsaacRepentance16CompletionWidget4InitEb");
    s_unlocks_disallowed = (bool (*)(void *))api_sym("_ZNK15IsaacRepentance5Seeds28AchievementUnlocksDisallowedEv");
    s_ps_input = (VoidFn)hook_got(v, "_ZN15IsaacRepentance11PauseScreen12ProcessInputEv", (void *)rp_hk_ps_input);
    s_ps_render = (VoidFn)hook_got(v, "_ZN15IsaacRepentance11PauseScreen6RenderEv", (void *)rp_hk_ps_render);
    if (!s_ps_input || !s_ps_render) plugin_log("[isaac-repplus] PauseScreen GOT slots not found, no My Stuff page");
#else
    (void)v;
#endif
}

/* C.repplus(on): turn the hooks on/off; returns the number of tears / shot speed site hits so far */
/* core.repplus_proc_item(seed) -> a new glitched (procedural) item id, as TMTRAINER pedestals get one
 * (Switch Entity_Pickup::Update 0x26e6e8: ProceduralItemManager at Game+0x345f18, CreateProceduralItem(seed, 0));
 * used by REP+ Dataminer (UseActiveItem 0x5c05b0). */
#define RP_FN_CREATE_PROC_ITEM 0x4453e8u
#define RP_GAME_PROC_ITEMS 0x345f18u
static int core_rp_proc_item(lua_State *l) {
    u32 seed = (u32)luaL_checkinteger(l, 1);
    u8 *g = game_ptr();
    if (!g || !RP.base) return 0;
    s32 (*create)(void *, u32, u32) = (s32 (*)(void *, u32, u32))(RP.base + RP_FN_CREATE_PROC_ITEM);
    lua_pushinteger(l, create(g + RP_GAME_PROC_ITEMS, seed, 0));
    return 1;
}
/* Camillo Jr. (230, Entity_NPC::ai_swarmer): REP+ 0x51a6e6 sets NPC+0xba0 = 60 when its laser fires and counts it
 * down each frame; while it is above 0 the two branches that start the "Shoot" wind-up (0x519647 and 0x519f59)
 * are skipped, so it waits at least a second between lasers. 1.7.9b has no such field: repplus.lua reports the
 * laser frame (sprite event "Shoot") and the ANM2::Play hook in repplus_bosses.inc drops the two Play calls of
 * ai_swarmer that start the wind-up (they return to 0x1c0b54 and 0x1c1104) while 60 frames have not passed. */
#define RP_CAMILLO_SITE_1 0x1c0b54u
#define RP_CAMILLO_SITE_2 0x1c1104u
static struct { void *npc; int frame; } s_rp_camillo[8];
static u32 s_rp_camillo_calls;
static const u8 *s_rpb_deli_hush;  // the Hush that Delirious summoned (repplus_bosses.inc)
static void rp_camillo_shot(void *npc) {
    if (!npc || !s_rp_ent_frames) return;
    int f = s_rp_ent_frames(npc), k, free_k = -1;
    for (k = 0; k < 8; k++) {
        if (s_rp_camillo[k].npc == npc) break;
        if (free_k < 0 && (!s_rp_camillo[k].npc || s_rp_ent_frames(s_rp_camillo[k].npc) - s_rp_camillo[k].frame >= 60))
            free_k = k;
    }
    if (k == 8) k = free_k >= 0 ? free_k : (int)(s_rp_camillo_calls & 7u);
    s_rp_camillo[k].npc = npc;
    s_rp_camillo[k].frame = f;
}
static bool rp_camillo_wait(const u8 *npc) {
    if (!npc || !s_rp_ent_frames || *(const int32_t *)(npc + 0x38) != 230) return false;
    for (int k = 0; k < 8; k++) {
        if (s_rp_camillo[k].npc != npc) continue;
        int d = s_rp_ent_frames((void *)npc) - s_rp_camillo[k].frame;
        return d >= 0 && d < 60;
    }
    return false;
}
static int core_repplus(lua_State *l) {
    if (lua_gettop(l) >= 2 && lua_isnil(l, 1)) {
        /* the player whose Holy Mantle HUD icon repplus.lua draws (0 = none) */
        s_rp_holy_player = RP.on && lua_islightuserdata(l, 2) ? (uintptr_t)lua_touserdata(l, 2) : 0;
        return 0;
    }
    if (lua_gettop(l) >= 2 && lua_type(l, 1) == LUA_TSTRING && strcmp(lua_tostring(l, 1), "backup") == 0) {
        /* ("backup", pool or nil): the backupPool of the ItemPool:GetCollectible call that starts (nil: it is over); gives the one before */
        int before = s_rp_backup_pool;
        s_rp_backup_pool = lua_isnil(l, 2) ? RP_NO_BACKUP : (int)lua_tointeger(l, 2);
        if (before == RP_NO_BACKUP) lua_pushnil(l);
        else lua_pushinteger(l, before);
        return 1;
    }
    if (lua_gettop(l) >= 2 && lua_type(l, 1) == LUA_TSTRING) {
        /* ("hush", npc or nil): the Hush that Delirious summoned */
        if (!strcmp(lua_tostring(l, 1), "hush")) {
            s_rpb_deli_hush = lua_islightuserdata(l, 2) ? lua_touserdata(l, 2) : 0;
            return 0;
        }
        /* ("camillo", npc): Camillo Jr. fired its laser this frame */
        if (RP.on && lua_islightuserdata(l, 2)) rp_camillo_shot(lua_touserdata(l, 2));
        return 0;
    }
    if (lua_gettop(l) >= 1) RP.on = lua_toboolean(l, 1) && RP.has && RP.te_has;
    if (!RP.on) { s_rpb_deli_hush = 0; s_rp_holy_player = 0; memset(s_rp_camillo, 0, sizeof s_rp_camillo); }
    lua_pushinteger(l, RP.tears_calls);
    lua_pushinteger(l, RP.ss_calls);
    lua_pushboolean(l, RP.on);
    lua_pushinteger(l, RP.blood_calls);
    lua_pushinteger(l, RP.linger_calls);
    lua_pushinteger(l, RP.megablast_calls);
    lua_pushinteger(l, RP.superball_calls);
    lua_pushinteger(l, RP.leash_calls);
    lua_pushinteger(l, RP.epi_calls);
    lua_pushinteger(l, RP.penny_calls);
    lua_pushinteger(l, RP.ph_calls);
    lua_pushinteger(l, RP.ithurts_calls);
    lua_pushinteger(l, RP.bridge_calls);
    lua_pushinteger(l, RP.void_calls);
    lua_pushinteger(l, RP.bum_calls);
    lua_pushinteger(l, RP.gold_calls);
    lua_pushinteger(l, RP.pocket_calls);
    lua_pushinteger(l, RP.gulp_calls);
    lua_pushinteger(l, RP.deal_calls);
    lua_pushinteger(l, RP.tear_calls);
    lua_pushinteger(l, RP.coin_calls);
    lua_pushinteger(l, RP.magnet_calls);
    lua_pushinteger(l, RP.callus_calls);
    lua_pushinteger(l, RP.clip_calls);
    lua_pushinteger(l, RP.head_calls);
    lua_pushinteger(l, RP.eq_calls);
    lua_pushinteger(l, RP.crown_calls);
    lua_pushinteger(l, RP.skull_calls);
    lua_pushinteger(l, RP.rocket_calls);
    lua_pushinteger(l, RP.bomb_calls);
    lua_pushinteger(l, RP.necro_calls);
    lua_pushinteger(l, RP.infamy_calls);
    return 32;
}

/* Co-op ghosts (Player+0x284c), the rules REP+ got together with its online mode; they work in local co-op too:
 *  - Entity_Player::revive_coop_ghost (REP+ .20 0x7e1a10, Switch 0x2f7cdc) gives more health: up to 3 half red
 *    hearts (1.7.9b: 1; The Forgotten 2), a coin heart full (2), nothing left: 3 half soul hearts (The Lost types
 *    1), The Forgotten a bone heart with a full red one, the Keepers two full coin hearts;
 *  - AddEternalHearts on a ghost revives it (0x760e0a);
 *  - a ghost may pick up (0x6ef57f, table 0x6f3dd0): an eternal heart, coins, keys, bombs, chests, sacks, the big
 *    chest; 1.7.9b Entity_Player::CanPickup refuses everything (0x2f6434). */
static VoidFn s_rp_revive_ghost;
static void (*s_rp_add_eternal)(void *, int);
static bool (*s_rp_can_pickup)(const void *, const void *);
static int (*s_rp_health_type)(const void *);  // 0 red, 1 soul, 2 lost, 3 coin, 4 bone
static void rp_hk_revive_ghost(void *p) {
    u8 *b = p;
    int had = p ? *(int *)(b + 0x16b8) : 0;  // heart containers before the revival
    s_rp_revive_ghost(p);
    if (!RP.on || !p || !s_rp_health_type) return;
    int *max = (int *)(b + 0x16b8), *red = (int *)(b + 0x16bc), *soul = (int *)(b + 0x16c4);
    int t = s_rp_health_type(p);
    // 1.7.9b has already given The Forgotten his bone heart and the Keepers one coin heart when they had none
    if (t == 3) {
        if (had < 1) *max = 4;
        *red = had < 1 ? 4 : 2;
    } else if (t == 4) {
        *red = 2;
    } else if (*max > 0) {
        *red = *max > 3 ? 3 : *max;
    } else {
        *red = 0;
        *soul = t == 2 ? 1 : 3;
    }
}
static RpNumFn s_rp_num_held;
/* The Mother's Shadow sequence (curse mist, Player+0x27e0) takes the items away for a while. 1.7.9b EvaluateItems (returns to
 * 0x28a6e8) then finds no Strawman (667) and no Found Soul (180, returns to 0x28a6ac) and removes their characters; new ones
 * without their items come back after it. REP+ 0x77d0d7, 0x77d219 (notes of 1.9.7.22) counts the real items, so the characters
 * stay; they are hidden for the time of the sequence (repplus.lua). */
static int rp_hk_num_held(void *p, int id, bool only_real) {
    uintptr_t lr = (uintptr_t)__builtin_return_address(0);
    if (rp_ghost_without(p, id)) return 0;
    if (id == 667 && lr == RP.base + 0x28a6e8u && RP.on && *((const u8 *)p + 0x27e0)) only_real = true;
    return s_rp_num_held(p, id, only_real);
}
static bool (*s_rp_has_form)(const void *, int);
static bool rp_hk_has_form(const void *p, int form) { return !rp_is_ghost(p) && s_rp_has_form(p, form); }
/* The boss intro with everybody on it: REP+ plays "SceneCoop" / "DoubleTroubleCoop" of its versus screens when more than one
 * player is in an online game (0x837c10, players 0x838130, layers 0x83a190); here in any co-op game, up to four players.
 * RoomTransition::StartBossIntro (Switch 0x4984c4, the ANM2 is at +0x48, "loaded" at +0x191) runs as it is, only for co-op
 * its calls are changed by call site:
 *  - ANM2::Load gets REP+'s file (layers 0-14 are the old ones, 15-23 the spots and portraits of players 2-4);
 *  - ReplaceSpritesheet for the first player's portrait (layer 5) also sets the other players', the one for the player spot
 *    (layer 3) theirs, and Mother's extra portrait is layer 24 there, not 15;
 *  - ANM2::Play gets the co-op animation (rp_vs_play, called by the ANM2::Play hook).
 * The file is made for 480x270 around the centre, the ANM2 is scaled to the screen.
 *  - a portrait can have a moving part (players.xml extraportrait: Tainted Eden's head), one more ANM2 the game keeps at +0x278
 *    and draws over the first player's portrait. REP+ has one for each portrait (0x840565, drawn at 0x84174d): so have the
 *    others here, and all are drawn by rp_vs_head because the game's own drawing knows nothing of the scale. */
#define RP_VS_SITE_LOAD 0x4986e0u
#define RP_VS_SITE_PORTRAIT 0x49876cu
#define RP_VS_SITE_SPOT 0x498eccu
#define RP_VS_SITE_MOTHER 0x498fccu
#define RP_VS_SITE_PLAY 0x499348u
enum { RP_VS_LAYERS = 24, RP_VS_ANM = 0x48, RP_VS_LOADED = 0x191, RP_VS_PLAYER = 0x3d8 };
typedef struct { size_t cap, size; char *data; } RpStdStr;  // libc++, long form (cap has bit 0 set)
static void (*s_rp_vs_start)(void *, int, int);
static u64 (*s_rp_anm_load)(void *, const void *, bool);
static void (*s_rp_anm_sheet)(void *, int, const void *);
static const u8 *(*s_rp_cfg_player)(const void *, int);
static struct { u8 *rt; int boss, n; void *extra[3]; bool ours, scaled; } s_vs;
#define RP_VS_HEAD 0x278       /* the first player's extra portrait, "loaded" at +0x3c1 */
#define RP_VS_HEAD_LOADED 0x3c1
#define RP_VS_RUNS 0x3e8       /* the intro is playing (RoomTransition::Update 0x49a1cc) */
static _Alignas(16) u8 s_vs_head[3][kAnm_Size];  // players 2-4
static bool s_vs_head_on[4], s_vs_head_made;
static void (*s_rp_anm_play_str)(void *, const void *, bool);
static const u8 *(*s_rp_anm_cur_frame)(const void *, int);
static int (*s_rp_anm_layer_pos)(const void *, int);
static void (*s_rp_rt_update)(void *), (*s_rp_rt_render)(void *);
static int s_vs_pending;  // portrait layer the game draws now; its head comes before the next layer
static u8 *s_vs_render_rt;
/* a player of his own: not a co-op baby or The Found Soul (variant 1), not a Strawman (it has a parent) */
static bool rp_vs_main(const u8 *p) { return p && *(const u32 *)(p + 0x3c) == 0 && !*(void *const *)(p + 0x390); }
/* Camo Undies (497): Player::Update takes the effect away while a shoot action (4..7) is down. On a controller these are the
 * buttons that skip the boss intro, so the skip ended it (note of REP+ 1.9.7.22). After an intro the buttons count again
 * once all of them have been let go. */
static bool s_rp_camo_wait, s_rp_camo_down;
static bool rp_camo_pressed(bool pressed, u32 action, uintptr_t lr) {
    (void)action;
    if (!s_rp_camo_wait || !RP.on) return pressed;
    uintptr_t o = lr - RP.base;
    if (o != 0x2bdb58u && o != 0x2bdb74u && o != 0x2bdb90u && o != 0x2bdbacu) return pressed;
    if (o == 0x2bdb58u) s_rp_camo_down = false;
    s_rp_camo_down |= pressed;
    if (o == 0x2bdbacu && !s_rp_camo_down) s_rp_camo_wait = false;
    return false;
}

static void rp_hk_vs_start(void *rt, int boss, int boss2) {
    s_rp_camo_wait = true;
    s_vs.rt = NULL, s_vs.n = 0, s_vs.ours = false;
    memset(s_vs_head_on, 0, sizeof s_vs_head_on);
    const u8 *g = game_ptr();
    if (RP.on && g && s_rp_anm_load && s_rp_anm_sheet && s_rp_cfg_player && s_rp_anm_get_layer) {
        u8 **b = *(u8 ***)(g + 0x25c50), **e = *(u8 ***)(g + 0x25c58), *first = *(u8 **)((u8 *)rt + RP_VS_PLAYER);
        if (!first && b < e) first = *b;
        for (u8 **p = b; first && p < e && s_vs.n < 3; p++)
            if (rp_vs_main(*p) && *p != first && *p != *(u8 **)(first + 0x2580)) {
                bool twin = false;
                for (int i = 0; i < s_vs.n; i++) twin |= *(void **)((u8 *)s_vs.extra[i] + 0x2580) == *p;
                if (!twin) s_vs.extra[s_vs.n++] = *p;
            }
        /* the game loads the file only when its name changes */
        if (s_vs.n) s_vs.rt = rt, s_vs.boss = boss, ((u8 *)rt)[RP_VS_LOADED] = 0;
    }
    s_rp_vs_start(rt, boss, boss2);
    s_vs.rt = NULL;
}
static const char *day_anm(const void *path);
static u64 rp_hk_anm_load(void *anm, const void *path, bool graphics) {
    uintptr_t lr = (uintptr_t)__builtin_return_address(0);
    if (lr != RP.base + RP_VS_SITE_LOAD || !s_vs.rt || anm != s_vs.rt + RP_VS_ANM) {
        const char *other = day_anm(path); /* repplus_days.inc */
        if (!other) return s_rp_anm_load(anm, path, graphics);
        RpStdStr o = {0x61, strlen(other), (char *)other};
        return s_rp_anm_load(anm, &o, graphics);
    }
    char *f = s_vs.boss == 0x63   ? "gfx/ui/boss/rp_versusscreen_dogma.anm2"
              : s_vs.boss == 0x58 ? "gfx/ui/boss/rp_versusscreen_mother.anm2"
                                  : "gfx/ui/boss/rp_versusscreen.anm2";
    RpStdStr s = {0x31, strlen(f), f};
    u64 r = s_rp_anm_load(anm, &s, graphics);
    s_vs.ours = *(u32 *)((u8 *)anm + 0xb0) >= RP_VS_LAYERS;
    return s_vs.ours ? r : s_rp_anm_load(anm, path, graphics);  // without REP+'s art: the game's own screen
}
static bool rp_str_empty(const u8 *s) { return s[0] & 1 ? *(const u64 *)(s + 8) == 0 : s[0] == 0; }  // libc++ string
static void rp_vs_head_load(int i, const u8 *cfg) {
    s_vs_head_on[i + 1] = false;
    if (rp_str_empty(cfg + 0x80) || !s_rp_anm_play_str || !G.anm_ctor || !G.anm_reset) return;
    if (!s_vs_head_made)
        for (int k = 0; k < 3; k++) G.anm_ctor(s_vs_head[k]);
    s_vs_head_made = true;
    u8 *a = s_vs_head[i];
    G.anm_reset(a);
    s_rp_anm_load(a, cfg + 0x80, true);
    s_rp_anm_play_str(a, a + 0x18, false);  // its default animation, as the game does (0x4987f0)
    s_vs_head_on[i + 1] = true;
}
/* the head over the portrait on this layer: the layer's frame moves, turns and tints it (0x49b140 for the first player) */
static void rp_vs_head(u8 *rt, int layer) {
    int i = layer == 5 || layer == 12 ? 0 : layer >= 18 && layer <= 20 ? layer - 17 : layer >= 21 && layer <= 23 ? layer - 20 : -1;
    if (i < 0 || !s_vs_head_on[i]) return;
    u8 *main = rt + RP_VS_ANM, *a = i ? s_vs_head[i - 1] : rt + RP_VS_HEAD;
    const u8 *f = s_rp_anm_cur_frame(main + 0x30, layer);
    if (!f) return;
    const Vector2 *at = (const Vector2 *)(f + 0x10), *fs = (const Vector2 *)(f + 0x18), *pivot = (const Vector2 *)(f + 0x20);
    const Vector2 *off = (const Vector2 *)(main + kAnm_Offset), *k = (const Vector2 *)(main + kAnm_Scale);
    float rot = *(const float *)(f + 0x5c), r = rot * 0.0174532925f, c = (float)cos(r), n = (float)sin(r);
    float x = -pivot->x * fs->x, y = -pivot->y * fs->y;
    *(Vector2 *)(a + kAnm_Offset) = (Vector2){off->x + k->x * (at->x + x * c - y * n), off->y + k->y * (at->y + x * n + y * c)};
    *(Vector2 *)(a + kAnm_Scale) = (Vector2){k->x * fs->x, k->y * fs->y};
    *(float *)(a + kAnm_Rotation) = rot;
    memcpy(a + kAnm_ColorMod, f + 0x30, 44);
    Vector2 mid = {*G.width * 0.5f, *G.height * 0.5f}, zero = {0, 0};
    /* the first player's "loaded" is cleared by rp_hk_rt_render so that the game leaves the head to us; ANM2::Render reads it too */
    if (!i) rt[RP_VS_HEAD_LOADED] = 1;
    G.anm_render(a, &mid, &zero, &zero);
    if (!i) rt[RP_VS_HEAD_LOADED] = 0;
}
static void rp_vs_flush(void) {
    int l = s_vs_pending;
    s_vs_pending = -1;
    if (l >= 0 && s_vs_render_rt) rp_vs_head(s_vs_render_rt, l);
}
static int rp_hk_anm_layer_pos(const void *state, int layer) {  // asked for each visible layer right before it is drawn
    if (s_vs_render_rt && (uintptr_t)__builtin_return_address(0) == RP.base + 0x49b10cu) rp_vs_flush(), s_vs_pending = layer;
    return s_rp_anm_layer_pos(state, layer);
}
static void rp_hk_rt_render(void *rt) {
    u8 *loaded = (u8 *)rt + RP_VS_HEAD_LOADED, was = *loaded;
    bool any = RP.on && s_vs.ours && s_vs.n && G.anm_render && G.width && G.height && s_rp_anm_cur_frame && s_rp_anm_layer_pos;
    if (any) {
        s_vs_head_on[0] = was != 0;
        any = s_vs_head_on[0] || s_vs_head_on[1] || s_vs_head_on[2] || s_vs_head_on[3];
    }
    if (!any) { s_rp_rt_render(rt); return; }
    s_vs_render_rt = rt, s_vs_pending = -1, *loaded = 0;
    s_rp_rt_render(rt);
    rp_vs_flush();
    s_vs_render_rt = NULL, *loaded = was;
}
static void rp_hk_rt_update(void *rt) {
    if (RP.on && s_vs.ours && ((u8 *)rt)[RP_VS_RUNS] && G.anm_update)
        for (int i = 0; i < 3; i++)
            if (s_vs_head_on[i + 1]) G.anm_update(s_vs_head[i]);
    s_rp_rt_update(rt);
}
static void rp_vs_visible(void *anm, int layer, bool on) {
    u8 *l = (u8 *)s_rp_anm_get_layer(anm, layer);
    if (l) l[0x7c] = on;
}
static void rp_hk_anm_sheet(void *anm, int layer, const void *path) {
    uintptr_t lr = (uintptr_t)__builtin_return_address(0);
    if (!s_vs.rt || !s_vs.ours || anm != s_vs.rt + RP_VS_ANM) { s_rp_anm_sheet(anm, layer, path); return; }
    if (lr == RP.base + RP_VS_SITE_MOTHER) layer = RP_VS_LAYERS;
    s_rp_anm_sheet(anm, layer, path);
    if (lr == RP.base + RP_VS_SITE_SPOT) {
        for (int i = 0; i < 3; i++) s_rp_anm_sheet(anm, 15 + i, path);
    } else if (lr == RP.base + RP_VS_SITE_PORTRAIT) {
        for (int l = 15; l < RP_VS_LAYERS; l++) rp_vs_visible(anm, l, false);
        const u8 *mgr = manager_ptr();
        for (int i = 0; mgr && i < s_vs.n; i++) {
            int t = *(int *)((u8 *)s_vs.extra[i] + 0x1738);
            const u8 *cfg = s_rp_cfg_player(mgr + 0x36758, t);
            if (!cfg) continue;
            /* ??? , Keeper, The Forgotten, his soul and the tainted three use the second portrait layer (0x83a1ad) */
            bool alt = t == 4 || t == 0xe || t == 0x10 || t == 0x11 || t == 0x19 || t == 0x21 || t == 0x23;
            int l = (alt ? 21 : 18) + i;
            s_rp_anm_sheet(anm, l, cfg + 0x50);
            rp_vs_visible(anm, 15 + i, true), rp_vs_visible(anm, l, true);
            rp_vs_head_load(i, cfg);
        }
    }
}
/* ANM2::Play(anm, name) returning to lr: the animation to play instead */
static const char *rp_vs_play(void *anm, const char *name, uintptr_t lr) {
    if (lr != RP.base + RP_VS_SITE_PLAY || !name) return name;
    Vector2 *scale = (Vector2 *)((u8 *)anm + kAnm_Scale);
    if (!s_vs.rt || !s_vs.ours || anm != s_vs.rt + RP_VS_ANM) {
        if (s_vs.scaled) *scale = (Vector2){1, 1}, s_vs.scaled = false;
        return name;
    }
    float w = G.width ? *G.width : 480, h = G.height ? *G.height : 270, k = w / 480 < h / 270 ? w / 480 : h / 270;
    if (k > 0 && k < 1) *scale = (Vector2){k, k}, s_vs.scaled = true;
    else *scale = (Vector2){1, 1}, s_vs.scaled = false;
    return !strcmp(name, "DoubleTrouble") ? "DoubleTroubleCoop" : !strcmp(name, "Scene") ? "SceneCoop" : name;
}

/* PlayerManager searches that skip the ghosts in REP+ (0x9d6610, 0x9d6650, 0x9d6a20, 0x9d6b10): Tainted Keeper's prices and
 * shops, Tainted Lost's items and the like end with that player's death, his luck no longer counts, his hearts do not close a
 * challenge room. The game's own function runs on a player list without them. */
enum { RP_PLAYERS_MAX = 64 };
typedef struct { void **b, **e, *list[RP_PLAYERS_MAX]; } RpLiving;
static bool rp_living_begin(void *pm, RpLiving *s) {
    void ***v = (void ***)((u8 *)pm + 0x10);  // the players: vector begin, end
    s->b = v[0], s->e = v[1];
    size_t n = 0, ghosts = 0;
    if (!RP.on || s->e - s->b > RP_PLAYERS_MAX) return false;
    for (void **p = s->b; p < s->e; p++) {
        if (rp_is_ghost(*p)) ghosts++;
        else s->list[n++] = *p;
    }
    if (ghosts) v[0] = s->list, v[1] = s->list + n;
    return ghosts != 0;
}
static void rp_living_end(void *pm, const RpLiving *s) {
    void ***v = (void ***)((u8 *)pm + 0x10);
    v[0] = s->b, v[1] = s->e;
}
static void *(*s_rp_first_type)(void *, int);
static bool (*s_rp_all_type)(void *, int), (*s_rp_full_hearts)(void *, bool);
static float (*s_rp_pm_luck)(void *);
static void *rp_hk_first_type(void *pm, int t) {
    RpLiving s;
    bool g = rp_living_begin(pm, &s);
    void *r = s_rp_first_type(pm, t);
    if (g) rp_living_end(pm, &s);
    return r;
}
static bool rp_hk_all_type(void *pm, int t) {
    RpLiving s;
    bool g = rp_living_begin(pm, &s), r = s_rp_all_type(pm, t);
    if (g) rp_living_end(pm, &s);
    return r;
}
static bool rp_hk_full_hearts(void *pm, bool all) {
    RpLiving s;
    bool g = rp_living_begin(pm, &s), r = s_rp_full_hearts(pm, all);
    if (g) rp_living_end(pm, &s);
    return r;
}
static float rp_hk_pm_luck(void *pm) {
    RpLiving s;
    bool g = rp_living_begin(pm, &s);
    float r = s_rp_pm_luck(pm);
    if (g) rp_living_end(pm, &s);
    return r;
}
static void rp_hk_add_eternal(void *p, int n) {
    if (RP.on && n > 0 && p && ((u8 *)p)[RP_COOP_GHOST] && s_rp_revive_ghost) { rp_hk_revive_ghost(p); return; }
    s_rp_add_eternal(p, n);
}
static bool rp_hk_can_pickup(const void *p, const void *pickup) {
    if (!RP.on || !p || !pickup || !((const u8 *)p)[RP_COOP_GHOST]) return s_rp_can_pickup(p, pickup);
    u32 var = *(const u32 *)((const u8 *)pickup + 0x3c), sub = *(const u32 *)((const u8 *)pickup + 0x40);
    if (var == 10) return sub == 4;
    return var == 20 || var == 30 || var == 40 || (var >= 50 && var <= 58) || var == 60 || var == 69 || var == 340 || var == 360;
}

/* C.repplus_freeze(): no game updates for the next moment; the caller repeats it every render frame, so a screen
 * that goes away (or an error in it) can never leave the game standing */
static int s_rp_freeze;
static int core_repplus_freeze(lua_State *l) { (void)l; s_rp_freeze = RP.on ? 4 : 0; return 0; }
/* Game::End(ending) kept back while repplus.lua shows the "SINS" sheet, as REP+ does online (0x700120).
 * C.repplus_end(1 / 0): keep the next one / let it through; (2): the ending that waits, 0 none; (3): end the game now; (4): forget it. */
static void (*s_rp_end)(void *, int);
static bool s_rp_end_hold;
static int s_rp_end_wait;
static void rp_hk_end(void *game, int ending) {
    if (RP.on && s_rp_end_wait) return;
    if (RP.on && s_rp_end_hold && ending > 0 && ending < 0xe && (uintptr_t)__builtin_return_address(0) != RP.base + 0x4316a8u) {
        s_rp_end_wait = ending, s_rp_end_hold = false, s_rp_freeze = 8;
        return;
    }
    s_rp_end(game, ending);
}
static int core_repplus_end(lua_State *l) {
    int what = (int)luaL_checkinteger(l, 1), wait = s_rp_end_wait;
    if (what < 2) s_rp_end_hold = what == 1 && s_rp_end;
    if (what == 4) s_rp_end_wait = 0;  // another run
    if (what == 3 && wait) {
        s_rp_end_wait = 0, s_rp_freeze = 0;
        if (s_rp_end && game_ptr()) s_rp_end(game_ptr(), wait);
    }
    lua_pushinteger(l, wait);
    return 1;
}

/* Co-op: the price of a shop item or a deal follows the player nearest to it (REP+ Entity_Pickup::Update 0x6eb1cf:
 * nearest living player, given to Room::GetShopItemPrice 0x81d870 and TryGetShopDiscount 0x81eb10). There Keeper, his
 * trinkets, Pound of Flesh, the hearts and ??? count for that player alone; Steam Sale and the others, Judas' Tongue
 * and Your Soul for everybody. 1.7.9b looks at all players (GetShopItemPrice returns to 0x26e024 / 0x26e060,
 * TryGetShopDiscount to 0x26e038 / 0x26e07c in Entity_Pickup::Update): the player list is cut to him for those calls. */
enum { RP_PLAYERS = 0x25c50, RP_PM = 0x25c40 };
static int (*s_rp_shop_price)(void *, u32, u32, int), (*s_rp_shop_discount)(void *, int, int);
static void *(*s_rp_nearest)(void *, const Vector2 *, bool, bool, bool);
static void *(*s_rp_trinket_owner)(void *, int, void **, bool);
static u32 s_rp_near_prices;
static void *rp_price_player(void) {
    u8 *g = game_ptr();
    if (!RP.on || !g || !s_pickup_updating || !s_rp_nearest || !s_rp_trinket_owner) return NULL;
    void ***v = (void ***)(g + RP_PLAYERS);
    return v[1] - v[0] > 1 ? s_rp_nearest(g, (const Vector2 *)((u8 *)s_pickup_updating + kEnt_Position), true, false, false) : NULL;
}
static int day_price(int price); /* repplus_days.inc: the crime day */
static int rp_hk_shop_price(void *room, u32 variant, u32 subtype, int slot) {
    uintptr_t o = (uintptr_t)__builtin_return_address(0) - RP.base;
    void *p = o == 0x26e024u || o == 0x26e060u ? rp_price_player() : NULL;
    if (!p) return day_price(s_rp_shop_price(room, variant, subtype, slot));
    void ***v = (void ***)(game_ptr() + RP_PLAYERS), **b = v[0], **e = v[1], *one[1] = {p};
    v[0] = one, v[1] = one + 1;
    int r = s_rp_shop_price(room, variant, subtype, slot);
    v[0] = b, v[1] = e;
    return day_price(r);
}
static int rp_hk_shop_discount(void *room, int slot, int price) {
    uintptr_t o = (uintptr_t)__builtin_return_address(0) - RP.base;
    void *p = price < 0 && price != -5 && (o == 0x26e038u || o == 0x26e078u) ? rp_price_player() : NULL;
    if (!p) return s_rp_shop_discount(room, slot, price);
    u8 *pm = game_ptr() + RP_PM;
    bool soul = s_rp_trinket_owner(pm, 173, NULL, true) != NULL;
    if (price == -2 && s_rp_trinket_owner(pm, 56, NULL, true)) price = -1;
    void ***v = (void ***)(game_ptr() + RP_PLAYERS), **b = v[0], **e = v[1], *one[1] = {p};
    v[0] = one, v[1] = one + 1;
    int r = s_rp_shop_discount(room, slot, price);
    v[0] = b, v[1] = e;
    s_rp_near_prices++;
    return soul ? -6 : r;
}

/* Co-op: Dark Esau (866) follows and charges at the Tainted Jacob he belongs to, not at the nearest player (REP+ ai_dark_esau
 * 0x55aab3: his target if it is the player whose Dark Esau he is). Switch: Player+0x2738 = the player's Dark Esau;
 * ai_dark_esau takes GetPlayerTarget (returns to 0x1f1ee4 following, 0x1f223c charging without a target). */
#define RP_DARK_ESAU 0x2738
static void *(*s_rp_player_target)(void *);
static void *rp_hk_player_target(void *npc) {
    uintptr_t o = (uintptr_t)__builtin_return_address(0) - RP.base;
    u8 *g;
    if (RP.on && (o == 0x1f1ee4u || o == 0x1f223cu) && (g = game_ptr())) {
        void ***v = (void ***)(g + RP_PLAYERS);
        for (void **p = v[0]; p < v[1]; p++)
            if (*p && *(void **)((u8 *)*p + RP_DARK_ESAU) == npc && !((u8 *)*p)[RP_COOP_GHOST]) return *p;
    }
    return s_rp_player_target(npc);
}

/* Dr. Fetus bombs are thrown at a speed of 6 at least ("Increased the range of Dr. Fetus with Number One and Pluto", 1.9.7.11:
 * REP+ Weapon::FireBomb 0xa0f075; 1.7.9b's has no such check). Entity_Player::FireBomb returning to Weapon::FireBomb. */
static void *(*s_rp_fire_bomb)(void *, const Vector2 *, const Vector2 *, void *);
static void *rp_hk_fire_bomb(void *p, const Vector2 *pos, const Vector2 *vel, void *src) {
    uintptr_t o = (uintptr_t)__builtin_return_address(0) - RP.base;
    void *b = s_rp_fire_bomb(p, pos, vel, src);
    if (RP.on && b && o == 0x4a9fe4u) {
        Vector2 *v = (Vector2 *)((u8 *)b + kEnt_Velocity);
        float q = v->x * v->x + v->y * v->y;
        if (q > 0 && q < 36) {
            float k = 6 / __builtin_sqrtf(q);
            v->x *= k, v->y *= k;
        }
    }
    return b;
}

/* A Corn Poop makes its blue flies while Tainted ??? holds or throws it as well, so they come along to the next room
 * (1.9.7.19; REP+ 0x578b6b does it in the AI phase that also runs for a held poop, 1.7.9b's ai_poop 0x231248 only in the
 * normal phase and not for a thrown one). The rest is 1.7.9b's: a fly each 60 frames, 3 at most, orbiting the poop. */
enum {
    RP_NPC_PHASE = 0xb80, RP_NPC_STATE = 0xb70, RP_NPC_REFS = 0xc28, /* std::deque<Entity *> */
    RP_POOP_CORN = 12, RP_ENT_SPAWNER = 0x3a8, RP_ENT_FLAGS = 0x1b8,
};
static VoidFn s_rp_ai_poop;
static struct {
    bool (*is_frame)(const void *, int, int);
    void *(*add_flies)(void *, int, const Vector2 *, void *);
    void (*set_ref)(void **, void *);
    void (*set_parent)(void *, void *);
    void (*set_layer)(void *, int);
    void (*append)(void *, size_t, void *const *);
} s_rp_corn;
static void rp_corn_flies(u8 *e) {
    u8 *player = *(u8 **)(e + RP_ENT_SPAWNER), *dq = e + RP_NPC_REFS;
    if (!player || *(u32 *)(player + 0x38) != 1 || !(*(float *)(e + 0x354) > 1) || !s_rp_corn.is_frame(e, 60, 0)) return;
    size_t n = *(size_t *)(dq + 0x28);
    if (n < 3) {
        void *none = NULL;
        s_rp_corn.append(dq, 3 - n, &none);
    }
    void ***map = *(void ****)(dq + 8);
    size_t start = *(size_t *)(dq + 0x20);
    for (size_t i = start; i < start + 3; i++) {
        void **slot = &map[i / 512][i % 512];
        if (*slot) continue;
        void *fly = s_rp_corn.add_flies(player, 1, (const Vector2 *)(e + 0x310), NULL);
        if (fly) {
            s_rp_corn.set_ref(slot, fly);
            s_rp_corn.set_parent(fly, e);
            s_rp_corn.set_layer(fly, 1);
        }
        return;
    }
}
static void rp_hk_ai_poop(void *npc) {
    static void *done; /* the poop whose normal phase has just run: its flies are taken care of */
    u8 *e = npc;
    int phase = *(int *)(e + RP_NPC_PHASE);
    bool corn = RP.on && s_rp_corn.append && *(u32 *)(e + 0x3c) == RP_POOP_CORN && *(int *)(e + RP_NPC_STATE) != 0;
    if (corn && phase == 0) done = (*(u64 *)(e + RP_ENT_FLAGS) >> 58 & 1) ? NULL : npc; /* FLAG_THROWN */
    s_rp_ai_poop(npc);
    if (corn && phase == 1) {
        if (done != npc) rp_corn_flies(e);
        done = NULL;
    }
}

/* No dash goes on while the room is changing (1.9.7.19 "Tainted Forgotten could get out of bounds when using certain active
 * items"; REP+ update_effects 0x7a3a53 and 0x79db3b, new against 1.9.7.16): the Pony's timer, Suplex!, Mars and Recall end up
 * where no dash is. Any transition but walking through a door also ends the Pony's dash. Switch 0x2d1628 .. 0x2d19b8. */
enum { RP_GAME_ROOM_TRANS = 0x25810, RP_PL_PONY = 0x1d00, RP_PL_SUPLEX = 0x2678 };
static VoidFn s_rp_update_effects;
static void rp_hk_update_effects(void *p) {
    if (RP.on && game_ptr() && p == **(u8 ***)(game_ptr() + 0x25c50)) rp_angel_fight();
    u8 *g = RP.on && G.g_Game ? (u8 *)*G.g_Game : NULL;
    if (!g || *(int *)(g + RP_GAME_ROOM_TRANS) == 0) {
        s_rp_update_effects(p);
        return;
    }
    int *pony = (int *)((u8 *)p + RP_PL_PONY), *suplex = (int *)((u8 *)p + RP_PL_SUPLEX);
    int left = *(int *)(g + RP_GAME_ROOM_TRANS + 0x1c) == 0 ? *pony : 0, state = *suplex;
    *pony = 0;
    if (state == 1) *suplex = 0;
    s_rp_no_dash = true;
    s_rp_update_effects(p);
    s_rp_no_dash = false;
    if (*pony == 0 && left > 1) *pony = left - 1;
    if (state == 1 && *suplex == 0) *suplex = state;
}

/* Doors that src/repplus.lua draws something on (the glint of a golden Shiny Rock): C.repplus_doors(mask), bit = door
 * slot. After such a door's own Render it calls _isaaclua_door(slot, offset x, offset y). */
enum { RP_DOOR_SLOT = 0x1a0 };
static u32 s_rp_doors;
static int core_repplus_doors(lua_State *l) {
    s_rp_doors = (u32)luaL_checkinteger(l, 1);
    return 0;
}
static void rp_door_render(void *door, const Vector2 *off) {
    if (!s_rp_doors || !RP.on || !L) return;
    int slot = *(const int *)((const u8 *)door + RP_DOOR_SLOT), top = lua_gettop(L);
    if (slot < 0 || slot > 7 || !(s_rp_doors >> slot & 1)) return;
    if (lua_getglobal(L, "_isaaclua_door") == LUA_TFUNCTION) {
        lua_pushinteger(L, slot);
        lua_pushnumber(L, off->x);
        lua_pushnumber(L, off->y);
        if (lua_pcall(L, 3, 0, 0) != LUA_OK) {
            s_rp_doors = 0;
            overlay_add(lua_tostring(L, -1), OVERLAY_ERROR);
        }
    }
    lua_settop(L, top);
}
static bool rp_frozen(void) {
    if (s_rp_freeze > 0) { s_rp_freeze--; return true; }
    if (s_rp_end_wait && s_rp_end && game_ptr()) {  // the sheet went without ending the game (an error in it)
        int wait = s_rp_end_wait;
        s_rp_end_wait = 0;
        s_rp_end(game_ptr(), wait);
    }
    return false;
}

static void rp_bosses_install(const ModView *v);  // repplus_bosses.inc
static void repplus_install(const ModView *v, const struct nnro_Module *m) {
#ifndef ISAACLUA_HOST_TEST
    RP.base = v->base;
    if (!lookup(m, "_ZNK15IsaacRepentance13Entity_Player18NumCollectibleHeldENS_16eCollectibleTypeEb", &RP.num) ||
        !lookup(m, "_ZNK15IsaacRepentance16TemporaryEffects12GetEffectNumENS_16eCollectibleTypeE", &RP.te_num) ||
        !lookup(m, "_ZNK15IsaacRepentance16TemporaryEffects9HasEffectENS_12eTrinketTypeE", &RP.te_has_trinket) ||
        !lookup(m, "_ZNK15IsaacRepentance13Entity_Player20GetTrinketMultiplierENS_12eTrinketTypeE", &RP.mult)) {
        plugin_log("[isaac-repplus] symbols missing, native changes off");
        return;
    }
    s_rp_player_target = (void *(*)(void *))hook_got(v, "_ZN15IsaacRepentance10Entity_NPC15GetPlayerTargetEv", (void *)rp_hk_player_target);
    s_rp_fire_bomb = (void *(*)(void *, const Vector2 *, const Vector2 *, void *))hook_got(
        v, "_ZN15IsaacRepentance13Entity_Player8FireBombERKN4KAGE4Math7Vector2ES5_PNS_6EntityE", (void *)rp_hk_fire_bomb);
    if (!s_rp_fire_bomb) plugin_log("[isaac-repplus] FireBomb GOT slot not found, Dr. Fetus as 1.7.9b");
    s_rp_corn.is_frame = (bool (*)(const void *, int, int))api_sym("_ZNK15IsaacRepentance6Entity7IsFrameEii");
    s_rp_corn.add_flies = (void *(*)(void *, int, const Vector2 *, void *))api_sym(
        "_ZN15IsaacRepentance13Entity_Player12AddBlueFliesEiRKN4KAGE4Math7Vector2EPNS_6EntityE");
    s_rp_corn.set_ref = (void (*)(void **, void *))api_sym("_ZN15IsaacRepentance6Entity14set_entity_refEPPS0_S1_");
    s_rp_corn.set_parent = (void (*)(void *, void *))api_sym("_ZN15IsaacRepentance6Entity9SetParentEPS0_");
    s_rp_corn.set_layer = (void (*)(void *, int))api_sym("_ZN15IsaacRepentance15Entity_Familiar13SetOrbitLayerEi");
    if (s_rp_corn.is_frame && s_rp_corn.add_flies && s_rp_corn.set_ref && s_rp_corn.set_parent && s_rp_corn.set_layer)
        s_rp_corn.append = (void (*)(void *, size_t, void *const *))api_sym(
            "_ZNSt3__15dequeIPN15IsaacRepentance6EntityENS_9allocatorIS3_EEE8__appendEmRKS3_");
    if (!s_rp_corn.append) plugin_log("[isaac-repplus] a held Corn Poop makes no flies (symbols not found)");
    s_rp_update_effects = (VoidFn)hook_got(v, "_ZN15IsaacRepentance13Entity_Player14update_effectsEv", (void *)rp_hk_update_effects);
    if (!s_rp_update_effects) plugin_log("[isaac-repplus] update_effects GOT slot not found, dashes go on in a room change");
    s_rp_ai_poop = (VoidFn)hook_got(v, "_ZN15IsaacRepentance10Entity_NPC7ai_poopEv", (void *)rp_hk_ai_poop);
    s_rp_nearest = api_sym("_ZN15IsaacRepentance4Game18GetNearestPlayerExERKN4KAGE4Math7Vector2Ebbb");
    s_rp_trinket_owner = api_sym("_ZN15IsaacRepentance13PlayerManager17FirstTrinketOwnerENS_12eTrinketTypeEPPNS_3RNGEb");
    s_rp_shop_price = (int (*)(void *, u32, u32, int))hook_got(v, "_ZN15IsaacRepentance4Room16GetShopItemPriceEjji", (void *)rp_hk_shop_price);
    s_rp_shop_discount = (int (*)(void *, int, int))hook_got(v, "_ZN15IsaacRepentance4Room18TryGetShopDiscountEii", (void *)rp_hk_shop_discount);
    RP.te_has = (RpTeHasFn)hook_got(v, "_ZNK15IsaacRepentance16TemporaryEffects9HasEffectENS_16eCollectibleTypeE",
                                    (void *)rp_hk_te_has_effect);
    RP.has = (RpHasFn)hook_got(v, "_ZNK15IsaacRepentance13Entity_Player14HasCollectibleENS_16eCollectibleTypeEb",
                               (void *)rp_hk_has_collectible);
    if (!RP.te_has || !RP.has) plugin_log("[isaac-repplus] GOT slots not found, native changes off");
    s_rp_eval_items = (VoidFn)api_sym("_ZN15IsaacRepentance13Entity_Player13EvaluateItemsEv");
    s_rp_epi_site = RP.base + RP_SITE_EPI_EVAL;
    s_rp_random = (RpRandFn)hook_got(v, "_ZN15IsaacRepentance3RNG6RandomEj", (void *)rp_hk_random);
    s_rp_mult_got = (RpMultFn)hook_got(v, "_ZNK15IsaacRepentance13Entity_Player20GetTrinketMultiplierENS_12eTrinketTypeE",
                                       (void *)rp_hk_trinket_mult);
    s_rp_remove_trinket = (RpRemoveTrinketFn)hook_got(
        v, "_ZN15IsaacRepentance13Entity_Player16TryRemoveTrinketENS_12eTrinketTypeE", (void *)rp_hk_remove_trinket);
    s_rp_gfuel = (RpIntFn)hook_got(v, "_ZNK15IsaacRepentance13Entity_Player18GetGFuelWeaponTypeEv", (void *)rp_hk_gfuel);
    s_rp_random_u32 = (RpU32Fn)api_sym("_ZN15IsaacRepentance9RandomU32Ev");
    s_rp_clicker_u32 = (u32 (*)(void))s_rp_random_u32;
    s_rp_rm_gold_key = api_sym("_ZN15IsaacRepentance13Entity_Player15RemoveGoldenKeyEv");
    s_rp_anm_get_layer = (void *(*)(void *, int))api_sym("_ZN15IsaacRepentance4ANM28GetLayerEi");
    s_rp_rm_gold_bomb = api_sym("_ZN15IsaacRepentance13Entity_Player16RemoveGoldenBombEv");
    s_rp_stage_active = (RpBoolFn)hook_got(v, "_ZNK15IsaacRepentance15StageTransition8IsActiveEv", (void *)rp_hk_stage_active);
    if (!s_rp_stage_active) plugin_log("[isaac-repplus] StageTransition::IsActive GOT slot not found, no Linger Bean change");
    s_rp_max_charge = (RpMaxChargeFn)api_sym("_ZNK15IsaacRepentance13Entity_Player18GetActiveMaxChargeEi");
    s_rp_add_charge = (RpAddChargeFn)api_sym("_ZN15IsaacRepentance13Entity_Player15AddActiveChargeEiibbb");
    s_rp_add_charge_got = (RpAddChargeFn)hook_got(v, "_ZN15IsaacRepentance13Entity_Player15AddActiveChargeEiibbb", (void *)rp_hk_add_charge);
    if (s_rp_add_charge_got) s_rp_plug_site = RP.base + 0x2ca9a8u;
    s_rp_can_charm = (RpCanCharmFn)hook_got(v, "_ZNK15IsaacRepentance15Entity_Familiar8CanCharmEv", (void *)rp_can_charm_c);
    s_rp_get_coll_got = (RpGetCollFn)hook_got(v, "_ZNK15IsaacRepentance10ItemConfig14GetCollectibleEi", (void *)rp_hk_get_coll);
    s_rp_heart_picked = (void (*)(void *))api_sym("_ZN15IsaacRepentance13Entity_Player20TriggerHeartPickedUpEv");
    s_rp_add_hearts_got = (RpAddHeartsFn)hook_got(v, "_ZN15IsaacRepentance13Entity_Player9AddHeartsEib", (void *)rp_hk_add_hearts);
    s_rp_hallow_got = (RpHallowFn)hook_got(v, "_ZN15IsaacRepentance13Entity_Player26AddHallowedGroundCountdownEi", (void *)rp_hk_hallow);
    if (!s_rp_hallow_got) plugin_log("[isaac-repplus] AddHallowedGroundCountdown GOT slot not found, Star of Bethlehem keeps x1.8");
    if (!s_rp_add_hearts_got) plugin_log("[isaac-repplus] AddHearts GOT slot not found, no Keeper Immaculate Conception");
    if (!s_rp_get_coll_got) plugin_log("[isaac-repplus] ItemConfig::GetCollectible GOT slot not found, no Battery Bum pocket charge");
    if (!s_rp_add_charge_got) { s_rp_add_charge_got = s_rp_add_charge; plugin_log("[isaac-repplus] AddActiveCharge GOT slot not found, no Battery Bum change"); }
    s_rp_can_reroll = (RpCanRerollFn)hook_got(
        v, "_ZN15IsaacRepentance13Entity_Player20CanRerollCollectibleENS_16eCollectibleTypeE", (void *)rp_hk_can_reroll);
    s_rp_full_charge = (RpFullChargeFn)hook_got(v, "_ZN15IsaacRepentance13Entity_Player10FullChargeEib", (void *)rp_hk_full_charge);
    s_rp_max_charge_got = (RpMaxChargeFn)hook_got(v, "_ZNK15IsaacRepentance13Entity_Player18GetActiveMaxChargeEi", (void *)rp_hk_max_charge);
    s_rp_min_usable = (RpMinUsableFn)hook_got(v, "_ZNK15IsaacRepentance13Entity_Player24GetActiveMinUsableChargeENS_16eCollectibleTypeEi", (void *)rp_hk_min_usable);
    if (!s_rp_max_charge_got || !s_rp_min_usable) plugin_log("[isaac-repplus] charge GOT slots not found, no powered Necronomicon");
    s_rp_can_block = (RpCanBlockFn)hook_got(v, "_ZNK15IsaacRepentance15Entity_Familiar19CanBlockProjectilesEv", (void *)rp_hk_can_block);
    s_rp_ctrl_active = (RpCtrlActiveFn)hook_got(v, "_ZN15IsaacRepentance13Entity_Player19control_active_itemEi", (void *)rp_hk_ctrl_active);
    s_rp_ctrl_pocket = (RpCtrlPocketFn)hook_got(v, "_ZN15IsaacRepentance13Entity_Player19control_pocket_itemEv", (void *)rp_hk_ctrl_pocket);
    if (!s_rp_ctrl_active || !s_rp_ctrl_pocket) plugin_log("[isaac-repplus] control_*_item GOT slots not found, no J&E Better controls");
    if (!s_rp_can_block) plugin_log("[isaac-repplus] CanBlockProjectiles GOT slot not found, Milk! does not block");
    s_rp_fill_site = RP.base + RP_SITE_CHARGE_FILL;
    s_rp_holy_site = RP.base + RP_SITE_HOLY_ICON;
    s_rp_redskull_site = RP.base + RP_SITE_REDSKULL_FRAME;
    s_rp_is_frame_got = hook_got(v, "_ZNK15IsaacRepentance6Entity7IsFrameEii", (void *)rp_hk_is_frame);
    if (!s_rp_is_frame_got) plugin_log("[isaac-repplus] Entity::IsFrame GOT slot not found, no Red Skull shrink check");
    s_rp_render_active = (rp_render_active_fn)hook_got(v, "_ZN15IsaacRepentance3HUD9PlayerHUD16RenderActiveItemEjRKN4KAGE4Math7Vector2Effb", (void *)rp_hk_render_active);
    if (s_rp_render_active) s_rp_anm_render_got = hook_got(v, "_ZN15IsaacRepentance4ANM26RenderERKN4KAGE4Math7Vector2ES5_S5_", (void *)rp_hk_anm_render);
    if (!s_rp_anm_render_got) plugin_log("[isaac-repplus] ANM2::Render GOT slot not found, no purple Necronomicon bar");
    s_rp_ent_frames = (int (*)(void *))api_sym("_ZNK15IsaacRepentance6Entity13GetFrameCountEv");
    s_rp_free_random = (RpFreeRandFn)hook_got(v, "_ZN15IsaacRepentance6RandomEj", (void *)rp_hk_free_random);
    s_rp_free_random_fn = s_rp_free_random;
    if (!s_rp_free_random) plugin_log("[isaac-repplus] Random GOT slot not found, no Super Ball change");
    s_rp_rng_random = (RpRngFloatFn)hook_got(v, "_ZN15IsaacRepentance3RNG6RandomEv", (void *)rp_hk_rng_random);
    if (!s_rp_rng_random) plugin_log("[isaac-repplus] RNG::Random GOT slot not found, no Blessed Penny change");
    s_rp_ph_site = RP.base + RP_SITE_PURPLE_HEART;
    s_rp_first_trinket = (void *(*)(void *, int, void **, bool))api_sym("_ZN15IsaacRepentance13PlayerManager17FirstTrinketOwnerENS_12eTrinketTypeEPPNS_3RNGEb");
    s_rp_deal_site = RP.base + RP_SITE_DEAL_CHANCE;
    s_rp_adopt_site = RP.base + RP_SITE_ADOPT;
    s_rp_planet_site = RP.base + RP_SITE_PLANET_LENS;
    s_rp_hud_img_site = RP.base + RP_SITE_HUD_ACTIVE_IMG;
    s_rp_load_image_got = hook_got(v, "_ZN15IsaacRepentance7Manager9LoadImageEPKcPN4KAGE8Graphics25VertexAttributeDescriptorEb",
                                   (void *)rp_hk_load_image);
    if (!s_rp_load_image_got) plugin_log("[isaac-repplus] Manager::LoadImage GOT slot not found, no powered Necronomicon icon");
    s_rp_hist_site = RP.base + RP_SITE_HISTORY_TRINKET;
    s_rp_get_collectible = (void *(*)(void *, int))api_sym("_ZNK15IsaacRepentance10ItemConfig14GetCollectibleEi");
    s_rp_get_trinket_got = hook_got(v, "_ZNK15IsaacRepentance10ItemConfig10GetTrinketEi", (void *)rp_hk_get_trinket);
    if (!s_rp_get_trinket_got) plugin_log("[isaac-repplus] ItemConfig::GetTrinket GOT slot not found, no Modeling Clay / Error in the Extra HUD");
    s_rp_rocket_site = RP.base + RP_SITE_ROCKET_PARAMS;
    s_rp_multishot_got = hook_got(v, "_ZNK15IsaacRepentance6Weapon18GetMultiShotParamsENS_11eWeaponTypeE",
                                  (void *)rp_hk_multishot);
    if (!s_rp_multishot_got) plugin_log("[isaac-repplus] Weapon::GetMultiShotParams GOT slot not found, no Doctor's Remote change");
    s_rp_sale_site = RP.base + RP_SITE_KEEPER_SALE;
    s_rp_num_coll_got = hook_got(v, "_ZN15IsaacRepentance13PlayerManager18GetNumCollectiblesENS_16eCollectibleTypeE",
                                 (void *)rp_hk_num_coll);
    if (!s_rp_num_coll_got) plugin_log("[isaac-repplus] PlayerManager::GetNumCollectibles GOT slot not found, no Keeper's Bargain sale");
    s_rp_first_trinket_got = hook_got(v, "_ZN15IsaacRepentance13PlayerManager17FirstTrinketOwnerENS_12eTrinketTypeEPPNS_3RNGEb",
                                      (void *)rp_hk_first_trinket);
    if (!s_rp_first_trinket_got) plugin_log("[isaac-repplus] FirstTrinketOwner GOT slot not found, no Womb planetariums");
    s_rp_add_coins = (RpAddCoinsFn)hook_got(v, "_ZN15IsaacRepentance13Entity_Player8AddCoinsEi", (void *)rp_hk_add_coins);
    if (!s_rp_add_coins) plugin_log("[isaac-repplus] Entity_Player::AddCoins GOT slot not found, no Counterfeit Penny change");
    s_rp_has_trinket = hook_got(v, "_ZNK15IsaacRepentance13Entity_Player10HasTrinketENS_12eTrinketTypeEb", (void *)rp_hk_has_trinket);
    if (!s_rp_has_trinket) plugin_log("[isaac-repplus] Entity_Player::HasTrinket GOT slot not found, no Isaac's Head change");
    s_rp_head_site = RP.base + RP_SITE_HEAD_DMG;
    s_rp_cork1_site = RP.base + RP_SITE_CORK_SIZE;
    s_rp_cork2_site = RP.base + RP_SITE_CORK_SCALE;
    s_rp_eq_site = RP.base + RP_SITE_EQUALITY;
    s_rp_rng_ctor = hook_got(v, "_ZN15IsaacRepentance3RNGC1Ejj", (void *)rp_hk_rng_ctor);
    if (s_rp_rng_ctor) s_rp_myo_site = RP.base + RP_SITE_MYOSOTIS;
    else plugin_log("[isaac-repplus] RNG::RNG GOT slot not found, no Myosotis change");
    s_rp_check_fam = (RpCheckFamFn)hook_got(v, "_ZN15IsaacRepentance13Entity_Player14check_familiarEjiRNS_3RNGEPKNS_10ItemConfig4ItemEi", (void *)rp_hk_check_fam);
    if (!s_rp_check_fam) plugin_log("[isaac-repplus] Entity_Player::check_familiar GOT slot not found, no Soul change");
    s_rp_move_random = (RpMoveRandFn)hook_got(v, "_ZN15IsaacRepentance4Game16MoveToRandomRoomEbjPNS_13Entity_PlayerE", (void *)rp_hk_move_random);
    s_rp_transition = (RpTransFn)api_sym("_ZN15IsaacRepentance4Game19StartRoomTransitionEiNS_10eDirectionENS_14RoomTransition10eAnimationEPNS_13Entity_PlayerEi");
    if (!s_rp_move_random) plugin_log("[isaac-repplus] Game::MoveToRandomRoom GOT slot not found, no Cursed Skull change");
    s_rp_use_key = (RpUseKeyFn)hook_got(v, "_ZN15IsaacRepentance13Entity_Player9TryUseKeyEv", (void *)rp_hk_use_key);
    if (!s_rp_use_key) plugin_log("[isaac-repplus] Entity_Player::TryUseKey GOT slot not found, no Paper Clip change");
    s_rp_first_coll = hook_got(v, "_ZN15IsaacRepentance13PlayerManager21FirstCollectibleOwnerENS_16eCollectibleTypeEPPNS_3RNGEb", (void *)rp_hk_first_coll);
    if (!s_rp_first_coll) plugin_log("[isaac-repplus] PlayerManager::FirstCollectibleOwner GOT slot not found, no deal chance change");
    s_rp_room_by_idx = (void *(*)(const void *, int, int))hook_got(v, "_ZNK15IsaacRepentance5Level12GetRoomByIdxEii", (void *)rp_hk_room_by_idx);
    if (!s_rp_room_by_idx) plugin_log("[isaac-repplus] Level::GetRoomByIdx GOT slot not found, no maze fix for the Ultra Secret Room");
    s_rp_blow_open = (bool (*)(void *, bool, void *))hook_got(v, "_ZN15IsaacRepentance15GridEntity_Door11TryBlowOpenEbPNS_6EntityE", (void *)rp_hk_blow_open);
    if (!s_rp_blow_open) plugin_log("[isaac-repplus] GridEntity_Door::TryBlowOpen GOT slot not found, no Mama Mega change");
    s_rp_ent_set_size = (void (*)(void *, float, float, float, int))api_sym("_ZN15IsaacRepentance6Entity7SetSizeEfN4KAGE4Math7Vector2Ei");
    s_rp_movement_input = (Vec2Arg (*)(void *))hook_got(
        v, "_ZN15IsaacRepentance13Entity_Player18get_movement_inputEv", (void *)rp_hk_movement_input);
    s_rp_knife_reset = (void (*)(void *))hook_got(v, "_ZN15IsaacRepentance12Entity_Knife5ResetEv", (void *)rp_hk_knife_reset);
    s_rp_normalize_angle = (float (*)(float))hook_got(v, "_ZN15IsaacRepentance14NormalizeAngleEf", (void *)rp_hk_normalize_angle);
    s_rp_room_frames = (int (*)(const void *))hook_got(v, "_ZN15IsaacRepentance4Room13GetFrameCountEv", (void *)rp_hk_room_frames);
    if (!s_rp_room_frames) plugin_log("[isaac-repplus] Room::GetFrameCount GOT slot not found, no Maw of the Void change");
    if (!s_rp_knife_reset || !s_rp_normalize_angle) plugin_log("[isaac-repplus] Knife::Reset / NormalizeAngle GOT slot not found");
    s_rp_update_ai = (void (*)(void *))hook_got(v, "_ZN15IsaacRepentance10Entity_NPC9update_aiEv", (void *)rp_hk_update_ai);
    if (!s_rp_update_ai) plugin_log("[isaac-repplus] Entity_NPC::update_ai GOT slot not found, no quiet death of shrunken enemies");
    s_rp_shop_unlocked = (bool (*)(void *, int))api_sym("_ZNK15IsaacRepentance18PersistentGameData8UnlockedENS_12eAchievementE");
    s_rp_shop_item = (void (*)(void *, int, u32 *, u32 *, u32))hook_got(v, "_ZN15IsaacRepentance4Room11GetShopItemEiRjS1_j", (void *)rp_hk_shop_item);
    if (!s_rp_shop_item) plugin_log("[isaac-repplus] Room::GetShopItem GOT slot not found, no Soul of Lilith from Adoption Papers x3");
    isaaclua_rp_alt_path_orig = (bool (*)(const u8 *))hook_got(v, "_ZNK15IsaacRepentance5Level9IsAltPathEv", (void *)rp_hk_alt_path);
    if (!isaaclua_rp_alt_path_orig) plugin_log("[isaac-repplus] Level::IsAltPath GOT slot not found, no controls picture fix");
    s_rp_opt_room = (RpOptRoomFn)hook_got(v,
        "_ZN15IsaacRepentance10RoomConfig30GetRandomRoomFromOptionalStageEjbNS0_6eStageES1_NS_9eRoomTypeENS_10eRoomShapeEjjNS0_11eDifficultyES4_RKNSt3__16bitsetILm8EEEjNS0_5eModeE",
        (void *)rp_hk_opt_room);
    if (!s_rp_opt_room) plugin_log("[isaac-repplus] GetRandomRoomFromOptionalStage GOT slot not found, no treasure room layout fix");
    s_rp_curses_on = (u32 (*)(const void *))api_sym("_ZNK15IsaacRepentance4Game29GetSpecialSeedPermanentCursesEv");
    s_rp_curses_off = (u32 (*)(const void *))api_sym("_ZNK15IsaacRepentance4Game26GetSpecialSeedBannedCursesEv");
    if (s_rp_curses_on && s_rp_curses_off)
        s_rp_end_room = (void *(*)(u8 *, int, const void *))hook_got(
            v, "_ZN15IsaacRepentance14LevelGenerator13GetNewEndRoomENS_10eRoomShapeERKNSt3__16bitsetILm8EEE", (void *)rp_hk_end_room);
    if (!s_rp_end_room) plugin_log("[isaac-repplus] LevelGenerator::GetNewEndRoom not hooked, the first treasure room may be far");
    s_rp_inval_history = (void (*)(void *, bool, bool))api_sym("_ZN15IsaacRepentance3HUD21InvalidateItemHistoryEbb");
    s_rp_destroy_queue = (void (*)(void *))hook_got(v, "_ZN15IsaacRepentance13Entity_Player16DestroyQueueItemEv", (void *)rp_hk_destroy_queue);
    if (!s_rp_destroy_queue) plugin_log("[isaac-repplus] Entity_Player::DestroyQueueItem GOT slot not found, no Tainted Isaac cycle fix");
    s_rp_mr_me = (void (*)(void *))hook_got(v, "_ZN15IsaacRepentance13Entity_Effect8ai_mr_meEv", (void *)rp_hk_mr_me);
    if (!s_rp_mr_me) plugin_log("[isaac-repplus] Entity_Effect::ai_mr_me GOT slot not found, no Mr. ME! card fix");
    s_rp_pickup_morph = (void (*)(void *, int, u32, u32, bool, bool, bool))api_sym(
        "_ZN15IsaacRepentance13Entity_Pickup5MorphENS_11eEntityTypeEjjbbb");
    s_rp_anm_frame = (int (*)(const void *))api_sym("_ZNK15IsaacRepentance4ANM28GetFrameEv");
    s_rp_anm_set_frame = (void (*)(void *, int))api_sym("_ZN15IsaacRepentance4ANM28SetFrameEi");
    s_rp_pause_update = (void (*)(void *))hook_got(v, "_ZN15IsaacRepentance11PauseScreen6UpdateEv", (void *)rp_hk_pause_update);
    if (!s_rp_pause_update) plugin_log("[isaac-repplus] PauseScreen::Update GOT slot not found, Glitched Crown stops on pause");
    s_rp_throw_blue_spider = (void *(*)(void *, const Vector2 *, const Vector2 *))hook_got(
        v, "_ZN15IsaacRepentance13Entity_Player15ThrowBlueSpiderERKN4KAGE4Math7Vector2ES5_", (void *)rp_hk_throw_blue_spider);
    s_rp_throw_spider = (void *(*)(const Vector2 *, void *, Vector2, bool, float))hook_got(
        v, "_ZN15IsaacRepentance10Entity_NPC11ThrowSpiderERKN4KAGE4Math7Vector2EPNS_6EntityES3_bf", (void *)rp_hk_throw_spider);
    if (!s_rp_throw_blue_spider || !s_rp_throw_spider) plugin_log("[isaac-repplus] ThrowSpider GOT slots not found, Super Bum gives one spider");
    s_rp_can_challenge = (bool (*)(const u8 *, int))hook_got(v, "_ZNK15IsaacRepentance5Level20CanOpenChallengeRoomEi", (void *)rp_hk_can_challenge);
    if (!s_rp_can_challenge) plugin_log("[isaac-repplus] Level::CanOpenChallengeRoom GOT slot not found, no Secret Room door fix");
    s_rp_pickup_morph_got = (void (*)(void *, int, u32, u32, bool, bool, bool))hook_got(
        v, "_ZN15IsaacRepentance13Entity_Pickup5MorphENS_11eEntityTypeEjjbbb", (void *)rp_hk_pickup_morph);
    s_rp_open_chest = (bool (*)(void *, void *))api_sym("_ZN15IsaacRepentance13Entity_Pickup12TryOpenChestEPNS_13Entity_PlayerE");
    s_rp_magnet = (void (*)(void *))hook_got(v, "_ZN15IsaacRepentance13Entity_Pickup20update_magnet_effectEv", (void *)rp_hk_magnet);
    s_rp_make_champion = (void (*)(void *, u32, int, bool))hook_got(
        v, "_ZN15IsaacRepentance10Entity_NPC12MakeChampionEjib", (void *)rp_hk_make_champion);
    s_rp_load_graphics = (void (*)(void *, bool))hook_got(
        v, "_ZN15IsaacRepentance10Entity_NPC13load_graphicsEb", (void *)rp_hk_load_graphics);
    s_rp_greed_start = (void (*)(void *))api_sym("_ZN15IsaacRepentance13Entity_Player21TriggerGreedModeStartEv");
    s_rp_ambush_update = (void (*)(void *))hook_got(v, "_ZN15IsaacRepentance6Ambush6UpdateEv", (void *)rp_hk_ambush_update);
    s_rp_norm_site = RP.base + 0x1143a4u;
    s_rp_normalize = hook_got(v, "_ZN4KAGE4Math7Vector29NormalizeEv", (void *)rp_hk_normalize);
    s_rp_query_radius = (RpEntityList (*)(void *, const Vector2 *, float, u32))hook_got(
        v, "_ZN15IsaacRepentance10EntityList11QueryRadiusERKN4KAGE4Math7Vector2Efj", (void *)rp_hk_query_radius);
    if (!s_rp_ambush_update || !s_rp_greed_start || !s_rp_make_champion || !s_rp_load_graphics || !s_rp_normalize || !s_rp_query_radius)
        plugin_log("[isaac-repplus] GOT slots not found, some changes missing of 1.9.7.22");
    if (!s_rp_pickup_morph_got || !s_rp_magnet) plugin_log("[isaac-repplus] Pickup::Morph / update_magnet_effect GOT slot not found, no pickup buffer for cycling items");
    s_rp_laser_tick = (bool (*)(const void *))api_sym("_ZNK15IsaacRepentance12Entity_Laser14is_damage_tickEv");
    s_rp_weapon_tech = (void *(*)(void *, const void *, u32, const void *, bool, bool, float))hook_got(
        v, "_ZN15IsaacRepentance6Weapon13FireTechLaserERKN4KAGE4Math7Vector2EjS5_bbf", (void *)rp_hk_weapon_tech);
    if (!s_rp_laser_tick || !s_rp_weapon_tech) plugin_log("[isaac-repplus] laser functions not found, no Technology 2 extra beam fix");
    s_rp_scaled_frame = (bool (*)(const void *, float, float))api_sym("_ZNK15IsaacRepentance6Entity17IsTimeScaledFrameEff");
    s_rp_clamped_pos = (Vector2 (*)(const void *, const Vector2 *, float, float, float, float))api_sym(
        "_ZNK15IsaacRepentance4Room18GetClampedPositionERKN4KAGE4Math7Vector2Effff");
    s_rp_unit_vector = (Vector2 (*)(void))api_sym("_ZN15IsaacRepentance16RandomUnitVectorEv");
    s_rp_laser_tear_color = (RpColorBuf (*)(const void *))api_sym("_ZNK15IsaacRepentance12Entity_Laser20calculate_tear_colorEv");
    s_rp_laser_spawn = (void *(*)(void *, u32, u32, const Vector2 *, const Vector2 *, void *, u32, u32, u32))api_sym(
        "_ZN15IsaacRepentance4Game7SpawnExENS_11eEntityTypeEjRKN4KAGE4Math7Vector2ES6_PNS_6EntityEjjj");
    s_rp_tear_height = (void (*)(void *, float))api_sym("_ZN15IsaacRepentance11Entity_Tear9SetHeightEf");
    s_rp_tear_scale = (void (*)(void *, float))api_sym("_ZN15IsaacRepentance11Entity_Tear8SetScaleEf");
    s_rp_tear_flags = (void (*)(void *, u64, u64))api_sym("_ZN15IsaacRepentance11Entity_Tear12SetTearFlagsENS_11bitset128_tE");
    if (s_rp_scaled_frame && s_rp_clamped_pos && s_rp_unit_vector && s_rp_laser_tear_color && s_rp_laser_spawn && s_rp_tear_height &&
        s_rp_tear_scale && s_rp_tear_flags && s_rp_random_u32)
        s_rp_laser_hit = (void (*)(void *, const Vector2 *, const Vector2 *, float))hook_got(
            v, "_ZN15IsaacRepentance12Entity_Laser17trigger_collisionERKN4KAGE4Math7Vector2ES5_f", (void *)rp_hk_laser_hit);
    if (!s_rp_laser_hit) plugin_log("[isaac-repplus] Entity_Laser::trigger_collision not hooked, The Parasite gives nothing with Tech X");
    s_rp_pick_target = (u64 (*)(void *, float, int, u32, const Vector2 *, float))hook_got(
        v, "_ZN15IsaacRepentance15Entity_Familiar17pick_enemy_targetEfijRKN4KAGE4Math7Vector2Ef", (void *)rp_hk_pick_target);
    s_rp_aim_marked = (u64 (*)(void *, Vector2 *, u32 *, Vector2 *))hook_got(
        v, "_ZN15IsaacRepentance15Entity_Familiar24try_aim_at_marked_targetERN4KAGE4Math7Vector2ERNS_10eDirectionEPS3_", (void *)rp_hk_aim_marked);
    if (!s_rp_pick_target || !s_rp_aim_marked) plugin_log("[isaac-repplus] Gello target functions not hooked, its Brimstone beam stops when the enemy dies");
    s_rp_deque_front = (void (*)(void *))api_sym(
        "_ZNSt3__15dequeIN15IsaacRepentance16PlayerPocketItemENS_9allocatorIS2_EEE20__add_front_capacityEv");
    if (s_rp_deque_front)
        s_rp_checksum = (u64 (*)(void *, const void *, u64))hook_got(v, "_ZN15IsaacRepentance8Checksum3AddEPKvm", (void *)rp_hk_checksum);
    if (!s_rp_checksum) plugin_log("[isaac-repplus] Checksum::Add not hooked, Echo Chamber forgets its cards after Continue");
    s_rp_tear_fall = (void (*)(void *, float))hook_got(v, "_ZN15IsaacRepentance11Entity_Tear15SetFallingSpeedEf", (void *)rp_hk_tear_fall);
    if (!s_rp_tear_fall) plugin_log("[isaac-repplus] Entity_Tear::SetFallingSpeed not hooked, Monstro's Lung keeps its old arc");
    s_rp_graphics = (void *)api_sym("_ZN4KAGE8Graphics9g_ManagerE");
    s_rp_set_blend = (void (*)(void *, int))api_sym("_ZN4KAGE8Graphics11ManagerBase12SetBlendModeENS0_9BlendMode10eBlendModeE");
    if (s_rp_graphics && s_rp_set_blend)
        s_rp_fill_quad = (void (*)(void *, const void *, const void *))hook_got(
            v, "_ZN4KAGE8Graphics13ShapeRenderer8FillQuadERKNS0_15DestinationQuadERKNS0_5ColorE", (void *)rp_hk_fill_quad);
    s_rp_go_render = (void (*)(void *))hook_got(v, "_ZN15IsaacRepentance8GameOver6RenderEv", (void *)rp_hk_go_render);
    s_rp_draw_cstr = (float (*)(const void *, const char *, float, float, const void *, u32, bool))hook_got(
        v, "_ZNK4KAGE8Graphics4Font10DrawStringEPKcffNS0_5ColorEjb", (void *)rp_hk_draw_cstr);
    s_rp_is_greed = (bool (*)(const void *))hook_got(v, "_ZNK15IsaacRepentance4Game11IsGreedModeEv", (void *)rp_hk_is_greed);
    if (!s_rp_is_greed) plugin_log("[isaac-repplus] Game::IsGreedMode GOT slot not found, the score stays under the clock");
    if (!s_rp_go_render || !s_rp_draw_cstr) plugin_log("[isaac-repplus] GameOver::Render not hooked, no titles on the death screen");
    if (!s_rp_fill_quad) plugin_log("[isaac-repplus] ShapeRenderer::FillQuad not hooked, the nightmare fade keeps the last blend mode");
    s_rp_lamb = (void (*)(void *))hook_got(v, "_ZN15IsaacRepentance10Entity_NPC7ai_lambEv", (void *)rp_hk_lamb);
    if (!s_rp_lamb) plugin_log("[isaac-repplus] Entity_NPC::ai_lamb GOT slot not found, no Lamb dash warning");
    s_rp_npc_morph = (bool (*)(void *, int, u32, u32, int))hook_got(v, "_ZN15IsaacRepentance10Entity_NPC5MorphENS_11eEntityTypeEjji", (void *)rp_hk_npc_morph);
    if (!s_rp_npc_morph) plugin_log("[isaac-repplus] Entity_NPC::Morph GOT slot not found, no de-skulled Host fix");
    s_rp_spawn_grid = (bool (*)(void *, int, int, u32, u32, int))hook_got(v, "_ZN15IsaacRepentance4Room15SpawnGridEntityEiNS_15eGridEntityTypeEjji", (void *)rp_hk_spawn_grid);
    if (!s_rp_spawn_grid) plugin_log("[isaac-repplus] Room::SpawnGridEntity GOT slot not found, D12 wisps still make metal blocks");
    s_rp_restore_player = (void (*)(void *, const void *))hook_got(v, "_ZN15IsaacRepentance13Entity_Player16RestoreGameStateERKNS_15GameStatePlayerE", (void *)rp_hk_restore_player);
    s_rp_add_soul = (void (*)(void *, int))hook_got(v, "_ZN15IsaacRepentance13Entity_Player13AddSoulHeartsEi", (void *)rp_hk_add_soul);
    if (!s_rp_restore_player || !s_rp_add_soul) plugin_log("[isaac-repplus] RestoreGameState / AddSoulHearts GOT slot not found, no Tainted Lazarus Alabaster Box fix");
    s_rp_is_brk_rock = (bool (*)(void *))hook_got(v, "_ZNK15IsaacRepentance10GridEntity15IsBreakableRockEv", (void *)rp_hk_is_brk_rock);
    if (!s_rp_is_brk_rock) plugin_log("[isaac-repplus] GridEntity::IsBreakableRock GOT slot not found, no D12 wisp fix");
    s_rp_hg_store_got = hook_got(v, "_ZN15IsaacRepentance4Game26StoreGlowingHourGlassStateEi", (void *)rp_hk_hg_store);
    if (!s_rp_hg_store_got) plugin_log("[isaac-repplus] Game::StoreGlowingHourGlassState GOT slot not found, no Glowing Hourglass fix");
    s_rp_pm_mult = hook_got(v, "_ZN15IsaacRepentance13PlayerManager20GetTrinketMultiplierENS_12eTrinketTypeE", (void *)rp_hk_pm_mult);
    if (!s_rp_pm_mult) plugin_log("[isaac-repplus] PlayerManager::GetTrinketMultiplier GOT slot not found, no Purple Heart change");
    s_rp_blood_explode = (RpVoidFn)hook_got(v, "_ZN15IsaacRepentance6Entity12BloodExplodeEv", (void *)rp_hk_blood_explode);
    if (!s_rp_blood_explode) plugin_log("[isaac-repplus] Entity::BloodExplode GOT slot not found, no beggar deal chance");
    s_rp_add_pocket = (RpAddPocketFn)hook_got(v, "_ZN15IsaacRepentance13Entity_Player14add_pocketitemEiNS_16PlayerPocketItem11ePocketTypeE", (void *)rp_add_pocket_c);
    if (!s_rp_add_pocket) plugin_log("[isaac-repplus] Entity_Player::add_pocketitem GOT slot not found, cards go before pocket actives");
    s_rp_forced = (RpForcedFn)hook_got(v, "_ZN15IsaacRepentance6Entity17IsForcedCollisionEv", (void *)rp_hk_forced);
    if (!s_rp_forced) plugin_log("[isaac-repplus] Entity::IsForcedCollision GOT slot not found, golden key/bomb still cost one");
    s_rp_destroy_grid = (RpDestroyGridFn)hook_got(v, "_ZN15IsaacRepentance4Room11DestroyGridEibb", (void *)rp_hk_destroy_grid);
    if (!s_rp_destroy_grid) plugin_log("[isaac-repplus] Room::DestroyGrid GOT slot not found, no bomb rock bridges");
    s_rp_is_hologram = (RpPlayerBoolFn)api_sym("_ZNK15IsaacRepentance13Entity_Player10IsHologramEv");
    s_rp_fam_mult = (RpFamMultFn)hook_got(v, "_ZNK15IsaacRepentance15Entity_Familiar13GetMultiplierEv", (void *)rp_hk_fam_mult);
    if (!s_rp_fam_mult) plugin_log("[isaac-repplus] Familiar::GetMultiplier GOT slot not found, no Child Leash change");
    s_rp_try_hold_trinket = (RpHoldTrinketFn)hook_got(v, "_ZN15IsaacRepentance13Entity_Player14TryHoldTrinketENS_12eTrinketTypeE",
                                                       (void *)rp_hk_try_hold_trinket);
    if (!s_rp_try_hold_trinket) plugin_log("[isaac-repplus] TryHoldTrinket GOT slot not found, no Tick change");
    s_rp_slot_max_charge =
        (RpSlotChargeFn)hook_got(v, "_ZNK15IsaacRepentance13Entity_Player18GetActiveMaxChargeEi", (void *)rp_hk_slot_max_charge);
    if (!s_rp_slot_max_charge) plugin_log("[isaac-repplus] GetActiveMaxCharge GOT slot not found, no Flip change");
    if (!s_rp_full_charge) plugin_log("[isaac-repplus] FullCharge GOT slot not found, no Mega Blast change");
    if (!s_rp_gfuel) plugin_log("[isaac-repplus] GetGFuelWeaponType GOT slot not found, no Blood Rights tears");
    if (!s_rp_random || !s_rp_mult_got || !s_rp_remove_trinket)
        plugin_log("[isaac-repplus] Tonsil/Bag Lunch GOT slots not found");
    s_rp_add_slowing = (RpAddSlowFn)hook_got(v, "_ZN15IsaacRepentance6Entity10AddSlowingERKNS0_9EntityRefEifNS_8ColorModE",
                                             (void *)rp_hk_add_slowing);
    if (!s_rp_add_slowing) plugin_log("[isaac-repplus] Entity::AddSlowing GOT slot not found, no Evil Charm web immunity");
    s_rp_death_count = (RpDeathCountFn)hook_got(
        v, "_ZNK15IsaacRepentance18PersistentGameData21GetBestiaryDeathCountENS_11eEntityTypeEj", (void *)rp_hk_death_count);
    if (!s_rp_death_count) plugin_log("[isaac-repplus] GetBestiaryDeathCount GOT slot not found, Book of the Dead as 1.7.9b");
    s_rp_health_type = (int (*)(const void *))api_sym("_ZNK15IsaacRepentance13Entity_Player13GetHealthTypeEv");
    s_rp_end = (void (*)(void *, int))hook_got(v, "_ZN15IsaacRepentance4Game3EndENS_7eEndingE", (void *)rp_hk_end);
    if (!s_rp_end) plugin_log("[isaac-repplus] Game::End GOT slot not found, no SINS sheet");
    s_rp_cfg_player = (const u8 *(*)(const void *, int))api_sym("_ZNK15IsaacRepentance12EntityConfig9GetPlayerENS_11ePlayerTypeE");
    s_rp_anm_load = (u64 (*)(void *, const void *, bool))hook_got(
        v, "_ZN15IsaacRepentance4ANM24LoadERKNSt3__112basic_stringIcNS1_11char_traitsIcEENS1_9allocatorIcEEEEb", (void *)rp_hk_anm_load);
    s_rp_anm_sheet = (void (*)(void *, int, const void *))hook_got(
        v, "_ZN15IsaacRepentance4ANM218ReplaceSpritesheetEiRKNSt3__112basic_stringIcNS1_11char_traitsIcEENS1_9allocatorIcEEEE",
        (void *)rp_hk_anm_sheet);
    s_rp_vs_start = (void (*)(void *, int, int))hook_got(
        v, "_ZN15IsaacRepentance14RoomTransition14StartBossIntroENS_7eBossIdES1_", (void *)rp_hk_vs_start);
    s_rp_anm_play_str = (void (*)(void *, const void *, bool))api_sym(
        "_ZN15IsaacRepentance4ANM24PlayERKNSt3__112basic_stringIcNS1_11char_traitsIcEENS1_9allocatorIcEEEEb");
    s_rp_anm_cur_frame = (const u8 *(*)(const void *, int))api_sym("_ZNK15IsaacRepentance4ANM214AnimationState15GetCurrentFrameEi");
    s_rp_anm_layer_pos = (int (*)(const void *, int))hook_got(
        v, "_ZNK15IsaacRepentance4ANM214AnimationState16GetLayerPositionEi", (void *)rp_hk_anm_layer_pos);
    s_rp_rt_update = (void (*)(void *))hook_got(v, "_ZN15IsaacRepentance14RoomTransition6UpdateEv", (void *)rp_hk_rt_update);
    s_rp_rt_render = (void (*)(void *))hook_got(v, "_ZN15IsaacRepentance14RoomTransition6RenderEv", (void *)rp_hk_rt_render);
    if (!s_rp_anm_layer_pos || !s_rp_rt_update || !s_rp_rt_render) plugin_log("[isaac-repplus] no moving heads on the boss intro");
    if (!s_rp_cfg_player || !s_rp_anm_load || !s_rp_anm_sheet || !s_rp_vs_start)
        plugin_log("[isaac-repplus] boss intro GOT slots not found, one player on it");
    s_rp_revive_ghost = (VoidFn)hook_got(v, "_ZN15IsaacRepentance13Entity_Player17revive_coop_ghostEv", (void *)rp_hk_revive_ghost);
    s_rp_add_eternal = (void (*)(void *, int))hook_got(v, "_ZN15IsaacRepentance13Entity_Player16AddEternalHeartsEi", (void *)rp_hk_add_eternal);
    s_rp_can_pickup = (bool (*)(const void *, const void *))hook_got(
        v, "_ZNK15IsaacRepentance13Entity_Player9CanPickupEPNS_13Entity_PickupE", (void *)rp_hk_can_pickup);
    s_rp_num_held = (RpNumFn)hook_got(v, "_ZNK15IsaacRepentance13Entity_Player18NumCollectibleHeldENS_16eCollectibleTypeEb", (void *)rp_hk_num_held);
    s_rp_has_form = (bool (*)(const void *, int))hook_got(v, "_ZNK15IsaacRepentance13Entity_Player13HasPlayerFormENS_11ePlayerFormE", (void *)rp_hk_has_form);
    s_rp_first_type = (void *(*)(void *, int))hook_got(v, "_ZN15IsaacRepentance13PlayerManager17FirstPlayerByTypeENS_11ePlayerTypeE", (void *)rp_hk_first_type);
    s_rp_all_type = (bool (*)(void *, int))hook_got(v, "_ZN15IsaacRepentance13PlayerManager13AllPlayerTypeENS_11ePlayerTypeE", (void *)rp_hk_all_type);
    s_rp_full_hearts = (bool (*)(void *, bool))hook_got(v, "_ZN15IsaacRepentance13PlayerManager23HasFullHeartsSoulHeartsEb", (void *)rp_hk_full_hearts);
    s_rp_pm_luck = (float (*)(void *))hook_got(v, "_ZN15IsaacRepentance13PlayerManager7GetLuckEv", (void *)rp_hk_pm_luck);
    if (!s_rp_revive_ghost || !s_rp_add_eternal || !s_rp_can_pickup || !s_rp_num_held || !s_rp_has_form || !s_rp_first_type ||
        !s_rp_all_type || !s_rp_full_hearts || !s_rp_pm_luck) plugin_log("[isaac-repplus] co-op ghost GOT slots not found, ghosts as in 1.7.9b");
    rp_mystuff_install(v);
    rp_bosses_install(v);  // last: its hooks chain to the ones above
#else
    (void)v; (void)m;
#endif
}

#include "repplus_bosses.inc"
