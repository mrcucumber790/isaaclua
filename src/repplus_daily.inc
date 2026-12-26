/* ------------------------------------------------------------ isaac-repplus: the daily run of Repentance+
 *
 * Included after src/repplus_hooks.inc. While the isaac-repplus mod is on, DAILY RUN is the daily PC players of
 * Repentance+ get on the same date (seed, character, goal, difficulty: src/daily_rules.h); with the mod off it stays the
 * one of 1.7.9b. The game's own DailyChallenge::Init still runs first: it gives the special day, its rooms and seed effects.
 *
 * New goals. Mother (secret path) and Delirium are handled by 1.7.9b's own code apart from the big chest after ??? / The
 * Lamb, which would end a run that has to go on to The Void. The Beast is not: 1.7.9b shuts the way to Home in a daily.
 * What REP+ does for it (addresses of 1.9.7.20):
 *  - the strange door in the first room of Depths II, whatever is unlocked, its place kept free (0x74925e, 0x8003a3);
 *  - both photos after Mom, no trapdoor (0x8048ae, 0x80481e); a door out of her room, also on coming back (0x80ef90, 0x746e83);
 *  - no next floor before Dad's Note is taken (0x7536d1), no way to stage 7+ content (0x75380d);
 *  - the photos cannot be rerolled (0x6f4cd0), nor the knife pieces when Mother is the goal.
 *
 * A REP+ daily never goes to Nintendo's leaderboard, where the runs of that day have another seed (daily_hooks.inc). */
#include "daily_rules.h"

enum {
    RD_GAME_DATE = 0x26fb10, /* Game: the DailyChallenge of the run; date, 0 = not a daily */
    RD_DATE = 0, RD_SEED = 4, RD_SPECIAL = 0xc, RD_ROOM_FILTER = 0x28, RD_START_ITEMS = 0x40, RD_STAGE = 0x78, RD_CHARACTER = 0x7c, RD_ALT = 0xb1, RD_DIFFICULTY = 0xb4,
    RD_MEGA_SATAN = 0xb8, RD_SECRET = 0xcc,
    RD_ASCENT = 0x26fa56, /* Game state flags, bit 48: Dad's Note taken */
    RD_START_ROOM = 0x21514, RD_CUR_ROOM = 0x21558, RD_BOSS_ROOM = 0x21568, /* Level: grid indexes */
    RD_ROOM_DESC = 8, RD_ROOM_DOOR_UP = 0xe38, RD_DOOR_TARGET = 0x30c,
    RD_CURSE_LABYRINTH = 2, RD_SECRET_EXIT_ROOM = -10,
};
#define RD_SITE_PHOTO_POLAROID 0x457168u /* SpawnClearAward after IsStageAvailable(10, 0) and (10, 1) */
#define RD_SITE_PHOTO_NEGATIVE 0x45717cu
#define RD_SITE_MOM_TRAPDOOR 0x458394u
#define RD_SITE_CHEST_11 0x459184u /* the big chest or trophy after ??? / The Lamb */
#define RD_SITE_PORTAL_10 0x45902cu /* the roll for a Void portal after Isaac / Satan */
#define RD_SITE_GOAL_ICON 0x3ad628u /* HUD::Render: Play("Destination"), the frame is set after it */
#define RD_SITE_DUNGEON_RESET 0x3dcff0u /* generate_dungeon */

static void (*s_rd_init)(void *, u32);
static bool (*s_rd_secret_exit)(void *, bool, bool), (*s_rd_next_stage)(const void *), (*s_rd_stage_available)(const void *, int, int);
static bool (*s_rd_can_reroll)(const void *);
static void (*s_rd_reset_blocked)(void *), (*s_rd_block)(void *, const int *, bool);
static void (*s_rd_mom_exit)(void *), (*s_rd_set_door_types)(void *, int, int);
static void (*s_rd_make_door)(void *, int);
static u8 *(*s_rd_init_exit)(void *, u32), *(*s_rd_room_by_idx)(void *, int, int);
static u32 (*s_rd_curses)(const void *);
static void (*s_rd_set_frame)(void *, int);
static void (*s_rd_board_update)(void *), (*s_rd_board_input)(void *);
static bool s_rd_ready;
static u32 s_rd_date; /* core.repplus_daily(date): the daily of another day, debug build (isaaclua.ini daily_date: any build) */

static bool rd_on(void) { return RP.on && s_rd_ready; }

/* the day DAILY RUN would be of, as YYYYMMDD of the console's clock (UTC) */
static u32 rd_today(void) {
    if (g_daily_date) return g_daily_date;
#ifdef ISAACLUA_DEBUG
    if (s_rd_date) return s_rd_date;
#endif
    s64 t = isaaclua_now();
    if (t < 1000000000) return 0;
    /* days since 1 March of year 0 (the civil calendar repeats every 146097 days) */
    u32 z = (u32)(t / 86400) + 719468u, era = z / 146097u, d = z - era * 146097u;
    u32 y = (d - d / 1460u + d / 36524u - d / 146096u) / 365u, n = d - (365u * y + y / 4u - y / 100u), m = (5u * n + 2u) / 153u;
    u32 day = n - (153u * m + 2u) / 5u + 1u, month = m < 10 ? m + 3 : m - 9;
    return (y + era * 400u + (month <= 2)) * 10000u + month * 100u + day;
}

/* The rules lists of the day (ChallengeParam: rooms left out, starting items) are empty after 1.7.9b's Init on the two days that
 * REP+ gives some; Reset and the copy to Game free and copy them, so they are filled with the game's own allocator. */
static void rd_rules_lists(u8 *dc, int special) {
    u8 **root = (u8 **)(dc + RD_ROOM_FILTER + 8);
    if (dr_no_treasure(special) && !*root) {
        u8 *node = nn_new(0x20); /* std::set<eRoomType>, libc++: left, right, parent, black, key */
        *(u8 **)node = *(u8 **)(node + 8) = NULL;
        *(u8 ***)(node + 0x10) = root;
        node[0x18] = 1;
        *(int *)(node + 0x1c) = 4; /* treasure room */
        *root = *(u8 **)(dc + RD_ROOM_FILTER) = node;
        *(u64 *)(dc + RD_ROOM_FILTER + 0x10) = 1;
    }
    int **items = (int **)(dc + RD_START_ITEMS); /* std::vector<eCollectibleType>; a negative one is taken away */
    if (dr_start_item(special) && items[0] == items[1]) {
        if (!items[0]) {
            items[0] = nn_new(sizeof(int));
            items[2] = items[0] + 1;
        }
        items[0][0] = dr_start_item(special);
        items[1] = items[0] + 1;
    }
}

/* June 2 is a special day in 1.7.9b only: Init for the day after gives an ordinary one. */
static void rd_hk_init(u8 *dc, u32 date) {
    if (g_daily_date) date = g_daily_date;
#ifdef ISAACLUA_DEBUG
    if (s_rd_date) date = s_rd_date;
#endif
    if (!rd_on()) {
        s_rd_init(dc, date);
        return;
    }
    s_rd_init(dc, date % 10000u == 602u ? date + 1 : date);
    DailyRules r = daily_rules(date, dr_special(date, *(int *)(dc + RD_SPECIAL)));
    *(u32 *)(dc + RD_DATE) = date;
    *(u32 *)(dc + RD_SEED) = r.seed;
    *(int *)(dc + RD_STAGE) = r.stage;
    *(int *)(dc + RD_CHARACTER) = r.character;
    dc[RD_ALT] = r.path == DR_ALT;
    dc[RD_SECRET] = r.path == DR_SECRET && r.stage == 8;
    *(int *)(dc + RD_DIFFICULTY) = r.difficulty;
    dc[RD_MEGA_SATAN] = r.mega_satan;
    rd_rules_lists(dc, r.special);
    day_seed_effects(dc, r.special);
}

/* end stage of the REP+ daily that is being played, 0 = not in one */
static int rd_goal(void) {
    u8 *g = rd_on() ? game_ptr() : NULL;
    return g && *(u32 *)(g + RD_GAME_DATE) ? *(int *)(g + RD_GAME_DATE + RD_STAGE) : 0;
}
static bool rd_home(void) { return rd_goal() == 13; }
/* the floor with Mom: Depths II, or Depths XL */
static bool rd_mom_floor(u8 *g) {
    int stage = *(int *)g;
    return stage == 6 || (stage == 5 && (s_rd_curses(g) & RD_CURSE_LABYRINTH));
}
static bool rd_ascent(const u8 *g) { return g[RD_ASCENT] & 1; }

static bool rd_strange_door(u8 *g, u8 *room) {
    if (rd_ascent(g) || !rd_mom_floor(g) || (*(int *)(g + 4) & ~1) == 4) return false;
    if (*(int *)(g + RD_CUR_ROOM) != *(int *)(g + RD_START_ROOM)) return false;
    u8 **door = (u8 **)(room + RD_ROOM_DOOR_UP);
    if (*door) return true;
    s_rd_make_door(room, 1);
    u8 *exit_desc = s_rd_init_exit(g, 3);
    if (!*door || !exit_desc) return true;
    *(int *)(*door + RD_DOOR_TARGET) = RD_SECRET_EXIT_ROOM;
    u8 *desc = *(u8 **)(room + RD_ROOM_DESC);
    s_rd_set_door_types(*door, *(int *)(*(u8 **)(desc + 0x10) + 8), *(int *)(*(u8 **)(exit_desc + 0x10) + 8));
    return true;
}
/* called when a room is cleared and when a cleared one is entered */
static bool rd_hk_secret_exit(u8 *room, bool cleared_now, bool b) {
    u8 *g = rd_home() ? game_ptr() : NULL;
    if (g) {
        if (rd_mom_floor(g)) {
            u8 *desc = s_rd_room_by_idx(g, *(int *)(g + RD_CUR_ROOM), -1);
            if (desc && *(int *)(desc + 8) == *(int *)(g + RD_BOSS_ROOM)) s_rd_mom_exit(room);
        }
        if (rd_strange_door(g, room)) return true;
    }
    return s_rd_secret_exit(room, cleared_now, b);
}

static bool rd_hk_next_stage(const void *level) {
    u8 *g = rd_home() ? game_ptr() : NULL;
    if (g && rd_mom_floor(g) && !rd_ascent(g)) return false;
    return s_rd_next_stage(level);
}
static bool rd_hk_stage_available(const void *level, int stage, int type) {
    uintptr_t o = (uintptr_t)__builtin_return_address(0) - RP.base;
    if (rd_home()) return (o == RD_SITE_PHOTO_POLAROID || o == RD_SITE_PHOTO_NEGATIVE) && rd_mom_floor(game_ptr());
    return s_rd_stage_available(level, stage, type);
}
/* the cell above the first room stays free for the strange door, as 1.7.9b does outside dailies */
static void rd_hk_reset_blocked(void *generator) {
    uintptr_t o = (uintptr_t)__builtin_return_address(0) - RP.base;
    s_rd_reset_blocked(generator);
    u8 *g = o == RD_SITE_DUNGEON_RESET && rd_home() ? game_ptr() : NULL;
    if (!g || rd_ascent(g) || !rd_mom_floor(g) || (*(int *)(g + 4) & ~1) == 4) return;
    static const int above[2] = {6, 5};
    s_rd_block(generator, above, false);
}

static bool rd_hk_can_reroll(const u8 *pickup) {
    int goal = *(const int *)(pickup + 0x3c) == 100 ? rd_goal() : 0;
    if (goal) {
        int item = *(const int *)(pickup + 0x40);
        if ((item == 327 || item == 328) && goal >= 12) return false;
        if ((item == 626 || item == 627) && game_ptr()[RD_GAME_DATE + RD_SECRET]) return false;
    }
    return s_rd_can_reroll(pickup);
}

/* asked by the hooks other files own */
static bool rd_no_trapdoor(uintptr_t lr) { return lr == RP.base + RD_SITE_MOM_TRAPDOOR && rd_home(); }
static bool rd_no_chest(uintptr_t lr) { return lr == RP.base + RD_SITE_CHEST_11 && rd_goal() == 12; }
static bool rd_sure_portal(uintptr_t offset) { return offset == RD_SITE_PORTAL_10 && rd_goal() == 12; }
/* the goal's picture on the HUD: 1.7.9b picks frames for stages 6..11 only (REP+ 0x9bcb80) */
static void rd_goal_icon(void *anm, uintptr_t offset) {
    if (offset != RD_SITE_GOAL_ICON || !s_rd_set_frame) return;
    int goal = rd_goal();
    if (goal >= 12) s_rd_set_frame(anm, goal == 13 ? 12 : 9);
}

/* The score is never sent, so "Upload failed! Do you want to try to connect?" is not asked: the fields Leaderboard::ProcessInput
 * sets after "No" (0x3cceac), the ranks stay N/A. */
static void rd_board_answer_no(u8 *board) {
    int state = *(int *)(board + 0x202b4), scope = *(int *)(board + 0x202b0); /* 4 closing, 5 connecting; 0 the score sheet */
    if (!state || state == 4 || state == 5 || scope || board[0x202e8]) return;
    board[0x202e8] = 1;
    board[0x20298] = board[0x20299] = 1;
    *(u64 *)(board + 0x2029c) = 0;
    *(u64 *)(board + 0xa05b8) = 1;
}
/* The result screen: as without a connection, or it would wait for a leaderboard that is never asked for */
static void rd_board(void (*orig)(void *), void *board) {
    if (!rd_on() || !s_dc_net || s_dc_faking) {
        orig(board);
        return;
    }
    u8 real[3];
    for (int i = 0; i < 3; i++) real[i] = s_dc_net[i + 1], s_dc_net[i + 1] = 0;
    rd_board_answer_no(board);
    orig(board);
    for (int i = 0; i < 3; i++)
        if (!s_dc_net[i + 1]) s_dc_net[i + 1] = real[i];
}
static void rd_hk_board_update(void *board) { rd_board(s_rd_board_update, board); }
static void rd_hk_board_input(void *board) { rd_board(s_rd_board_input, board); }

/* core.repplus_daily() -> date, seed, character, end stage, light path, secret path, difficulty, Mega Satan, special day of the
 * daily being played, nil outside one. Debug build: core.repplus_daily(YYYYMMDD) makes DAILY RUN that day's, 0 = today's. */
static int core_repplus_daily(lua_State *l) {
#ifdef ISAACLUA_DEBUG
    if (lua_gettop(l) >= 1) s_rd_date = (u32)luaL_checkinteger(l, 1);
#endif
    u8 *g = game_ptr();
    if (!g || !*(u32 *)(g + RD_GAME_DATE)) return 0;
    const u8 *dc = g + RD_GAME_DATE;
    lua_pushinteger(l, *(const u32 *)(dc + RD_DATE));
    lua_pushinteger(l, *(const u32 *)(dc + RD_SEED));
    lua_pushinteger(l, *(const int *)(dc + RD_CHARACTER));
    lua_pushinteger(l, *(const int *)(dc + RD_STAGE));
    lua_pushboolean(l, dc[RD_ALT]);
    lua_pushboolean(l, dc[RD_SECRET]);
    lua_pushinteger(l, *(const int *)(dc + RD_DIFFICULTY));
    lua_pushboolean(l, dc[RD_MEGA_SATAN]);
    lua_pushinteger(l, *(const int *)(dc + RD_SPECIAL));
    return 9;
}

static void rp_daily_install(const ModView *v) {
#ifndef ISAACLUA_HOST_TEST
    s_rd_block = (void (*)(void *, const int *, bool))api_sym("_ZN15IsaacRepentance14LevelGenerator13BlockPositionERKNS_2XYEb");
    s_rd_mom_exit = (void (*)(void *))api_sym("_ZN15IsaacRepentance4Room16SpawnMomExitDoorEv");
    s_rd_set_door_types = (void (*)(void *, int, int))api_sym("_ZN15IsaacRepentance15GridEntity_Door12SetRoomTypesENS_9eRoomTypeES1_");
    s_rd_make_door = (void (*)(void *, int))api_sym("_ZN15IsaacRepentance4Room9make_doorENS_9eDoorSlotE");
    s_rd_init_exit = (u8 *(*)(void *, u32))api_sym("_ZN15IsaacRepentance5Level20InitializeSecretExitEj");
    s_rd_room_by_idx = (u8 *(*)(void *, int, int))api_sym("_ZN15IsaacRepentance5Level12GetRoomByIdxEii");
    s_rd_curses = (u32 (*)(const void *))api_sym("_ZNK15IsaacRepentance5Level9GetCursesEv");
    s_rd_set_frame = (void (*)(void *, int))api_sym("_ZN15IsaacRepentance4ANM28SetFrameEi");
    if (!s_dc_net || !s_rd_block || !s_rd_mom_exit || !s_rd_set_door_types || !s_rd_make_door || !s_rd_init_exit ||
        !s_rd_room_by_idx || !s_rd_curses) {
        plugin_log("[isaac-repplus] daily run: symbols missing, it stays the one of 1.7.9b");
        return;
    }
    s_rd_secret_exit = (bool (*)(void *, bool, bool))hook_got(
        v, "_ZN15IsaacRepentance4Room18TrySpawnSecretExitEbb", (void *)rd_hk_secret_exit);
    s_rd_next_stage = (bool (*)(const void *))hook_got(
        v, "_ZNK15IsaacRepentance5Level20IsNextStageAvailableEv", (void *)rd_hk_next_stage);
    s_rd_stage_available = (bool (*)(const void *, int, int))hook_got(
        v, "_ZNK15IsaacRepentance5Level16IsStageAvailableENS_11eLevelStageENS_10eStageTypeE", (void *)rd_hk_stage_available);
    s_rd_reset_blocked = (void (*)(void *))hook_got(
        v, "_ZN15IsaacRepentance14LevelGenerator21ResetBlockedPositionsEv", (void *)rd_hk_reset_blocked);
    s_rd_can_reroll = (bool (*)(const void *))hook_got(v, "_ZNK15IsaacRepentance13Entity_Pickup9CanRerollEv", (void *)rd_hk_can_reroll);
    s_rd_board_update = (void (*)(void *))hook_got(v, "_ZN15IsaacRepentance11Leaderboard6UpdateEv", (void *)rd_hk_board_update);
    s_rd_board_input = (void (*)(void *))hook_got(v, "_ZN15IsaacRepentance11Leaderboard12ProcessInputEv", (void *)rd_hk_board_input);
    s_rd_init = (void (*)(void *, u32))hook_got(v, "_ZN15IsaacRepentance14DailyChallenge4InitEj", (void *)rd_hk_init);
    s_rd_ready = s_rd_secret_exit && s_rd_next_stage && s_rd_stage_available && s_rd_reset_blocked && s_rd_can_reroll &&
                 s_rd_board_update && s_rd_board_input && s_rd_init;
    plugin_log(s_rd_ready ? "[isaac-repplus] daily run of Repentance+ ready"
                          : "[isaac-repplus] daily run: GOT slots not found, it stays the one of 1.7.9b");
#else
    (void)v;
#endif
}
