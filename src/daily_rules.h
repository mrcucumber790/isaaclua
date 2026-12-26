/* The daily run of Repentance+ (1.9.7.22, DailyChallenge::Init 0x42d180 and its special days 0x42d9c0): everything follows
 * from the date, nothing is downloaded. Plain C without the game, so tools/repplus/daily_check.py can run it against the exe.
 * 1.7.9b (PC and Switch alike) shuffles with other shifts and has fewer goals, so its daily is another one each day. */
#pragma once
#include <stdbool.h>
#include <stdint.h>

/* where the goal lies: DR_NONE a plain path, DR_ALT the light one (Cathedral, Chest), DR_SECRET Mother, DR_HOME The Beast */
enum { DR_NONE, DR_ALT, DR_SECRET, DR_HOME };
typedef struct {
    uint32_t seed;
    int character, stage, path, difficulty;
    int special; /* number of the special day in REP+, 0: an ordinary one */
    bool mega_satan;
} DailyRules;

static uint32_t dr_next(uint32_t *x) {
    *x ^= *x >> 10, *x ^= *x << 9, *x ^= *x >> 21;
    return *x;
}

/* 0 = Sunday */
static int dr_weekday(uint32_t date) {
    static const int t[12] = {0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4};
    int y = (int)(date / 10000), m = (int)(date / 100 % 100), d = (int)(date % 100);
    if (m < 1 || m > 12) return 0;
    y -= m < 3;
    return (y + y / 4 - y / 100 + y / 400 + t[m - 1] + d) % 7;
}

static int dr_tainted(int c) {
    static const signed char t[20] = {21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31, 11, 12, 32, 33, 34, 35, 17, 36, 37};
    return c >= 0 && c < 20 ? t[c] : c;
}

static void dr_goal(DailyRules *r, uint32_t *x) {
    int p = (int)(dr_next(x) % 100u);
    if (p < 20) r->stage = 6;
    else if (p < 40) r->stage = 8;
    else if (p < 50) r->stage = 12, r->path = dr_next(x) % 2u == 0 ? DR_ALT : DR_NONE;
    else if (p < 65) r->stage = 10, r->path = DR_NONE;
    else if (p < 80) r->stage = 10, r->path = DR_ALT;
    else r->stage = 11, r->path = p >= 90 ? DR_ALT : DR_NONE;
}

/* the special day's number in REP+ from the one 1.7.9b's own Init gives: June 2 is an ordinary day in REP+, the days after it
 * in the list moved down by one, and 2026-11-19 (its release) is a new one */
static int dr_special(uint32_t date, int id179) {
    if (date == 20261119u) return 53;
    return id179 < 35 ? id179 : id179 == 35 ? 0 : id179 - 1;
}

/* What a special day fixes. Since 1.9.7.22 (0x42d9c0) the days that left the path to the draw set it too: Thanksgiving, always a
 * Thursday, had the way to Home and could not be finished. */
static void dr_override(DailyRules *r) {
    static const signed char big[20][6] = {/* id, stage, character, difficulty, Mega Satan, path */
        {1, 11, 8, 0, 0, 0},    {3, 8, 1, 0, 0, 0},     {4, 11, 0, 0, 1, 0},   {5, 11, 2, 0, 1, 0},   {6, 10, 8, 0, 0, 1},
        {7, 11, 14, 0, 1, 1},   {8, 8, 0, 0, 0, 0},     {9, 11, 10, 0, 0, 1},  {10, 8, 2, 0, 0, 0},   {11, 6, 10, 0, 0, 0},
        {12, 11, 6, 0, 1, 0},   {13, 10, 5, 0, 0, 0},   {14, 11, 10, 1, 0, 0}, {15, 11, 10, 1, 1, 0}, {16, 11, 1, 0, 1, 0},
        {17, 10, 0, 0, 0, 0},   {18, 10, 0, 0, 0, 1},   {19, 10, 0, 0, 0, 1},  {52, 11, 0, 0, 0, 1},  {53, 11, 0, 0, 0, 1}};
    static const signed char who[32] = {/* 20..51 */ 0, 15, 4, 2, 1, 0, 1, 0, 0, 13, 8, 1, 0, 1, 0, 4,
                                        2, 16, 4, 8, 1, 14, 0, 1, 2, 1, 3, 0, 0, 4, 3, 0};
    if (r->special >= 20 && r->special <= 51) r->character = who[r->special - 20];
    for (int i = 0; i < 20; i++)
        if (big[i][0] == r->special) {
            r->stage = big[i][1], r->character = big[i][2], r->difficulty = big[i][3], r->mega_satan = big[i][4] != 0;
            r->path = big[i][5];
        }
    if (r->special == 52) r->seed = 2486082445u; /* XRA8 J6GH */
    if (r->special == 19) r->seed = 335691366u;  /* Christmas since 1.9.7.22: DR0Y DG20 */
}

/* two special days have no treasure rooms; at Christmas Isaac also starts without The D6 */
static bool dr_no_treasure(int special) { return special == 19 || special == 53; }
static int dr_start_item(int special) { return special == 19 ? -105 : 0; }

/* date: YYYYMMDD */
static DailyRules daily_rules(uint32_t date, int special) {
    static const signed char stages[4] = {6, 8, 10, 11};
    DailyRules r = {.path = DR_ALT, .special = special};
    uint32_t x = special == 2 ? date - 1 : date;
    do r.character = (int)(dr_next(&x) % 20u);
    while (r.character == 11 || r.character == 12 || r.character == 17);
    r.stage = stages[dr_next(&x) & 3u];
    if (r.stage >= 10) r.path = dr_next(&x) & 1u ? DR_ALT : DR_NONE;
    switch (dr_weekday(date)) {
    case 0:
        r.stage = 11, r.mega_satan = true;
        if (dr_next(&x) % 6u == 0) r.difficulty = 1;
        break;
    case 1: r.path = DR_SECRET, r.stage = 8; break;
    case 2:
        r.character = dr_tainted(r.character);
        dr_goal(&r, &x);
        break;
    case 3: {
        r.stage = 12, r.path = dr_next(&x) % 2u == 0 ? DR_ALT : DR_NONE;
        dr_goal(&r, &x);
        break;
    }
    case 4: r.path = DR_HOME, r.stage = 13; break;
    case 5:
        r.difficulty = 1;
        dr_goal(&r, &x);
        break;
    default: {
        int p = (int)(dr_next(&x) % 100u);
        if (p < 15) r.stage = 6;
        else if (p < 30) r.stage = 8;
        else if (p < 40) r.stage = 12, r.path = dr_next(&x) % 2u == 0 ? DR_ALT : DR_NONE;
        else if (p < 60) r.stage = 10, r.path = p < 50 ? DR_NONE : DR_ALT;
        else if (p < 80) r.stage = 11, r.path = p < 70 ? DR_NONE : DR_ALT;
        else if (p < 90) r.stage = 13, r.path = DR_HOME;
        if (dr_next(&x) % 2u) r.character = dr_tainted(r.character);
        if (dr_next(&x) % 2u) r.difficulty = 1;
    }
    }
    r.seed = dr_next(&x);
    dr_override(&r);
    return r;
}
