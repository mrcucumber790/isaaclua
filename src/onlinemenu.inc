/* The menus behind ONLINE in the main menu (src/netlobby.lua, src/netlobby_art.lua), REP+'s PLAY ONLINE! screen. main.c includes this.
 * core.net_lobby_fn(f): f(pressed) once per menu frame, pressed: bits as in net_lobby_update, nil while drawing. true: the online
 * menu is open, the game's under it get no input; while drawing also where the main menu's papers are on their way out (x, from 0),
 * or nil: not to be drawn */
static char s_net_lobby_key;
static int core_net_lobby_fn(lua_State *l) {
    luaL_checktype(l, 1, LUA_TFUNCTION);
    lua_settop(l, 1);
    lua_rawsetp(l, LUA_REGISTRYINDEX, &s_net_lobby_key);
    return 0;
}
static bool s_net_lobby;  // it is open
static float s_net_menu_x;
static bool s_net_menu_drawn;
/* false: the main menu is not to be drawn; dx: how far it is off its place */
static bool net_menu_at(float *dx) {
    *dx = s_net_lobby ? s_net_menu_x : 0;
    return !s_net_lobby || s_net_menu_drawn;
}
static bool net_lobby_call(int pressed) {
    if (!L) return false;
    int top = lua_gettop(L);
    bool open = false;
    if (lua_rawgetp(L, LUA_REGISTRYINDEX, &s_net_lobby_key) == LUA_TFUNCTION) {
        if (pressed < 0) lua_pushnil(L);
        else lua_pushinteger(L, pressed);
        if (lua_pcall(L, 1, 2, 0) == LUA_OK) {
            open = lua_toboolean(L, -2);
            if (pressed < 0) s_net_menu_drawn = lua_isnumber(L, -1), s_net_menu_x = (float)lua_tonumber(L, -1);
        } else {
            overlay_add(lua_tostring(L, -1), OVERLAY_ERROR);
            lua_pushnil(L), lua_rawsetp(L, LUA_REGISTRYINDEX, &s_net_lobby_key);  // once is enough
        }
    }
    lua_settop(L, top);
    return s_net_lobby = open;
}
/* bits: 0-3 up, down, left, right, 4 confirm, 5 back, 6 ONLINE was picked, 7 X, 8 L, 9 R */
static bool net_lobby_update(bool main_menu) {
    enum { kActLT = 21, kActRT = 22 };
    static const u8 kActions[9][2] = {{kActUp, 2}, {kActDown, 3}, {0, 0}, {1, 1}, {kActConfirm, kActConfirm}, {kActBack, kActBack},
                                      {kActModsToggle, kActModsToggle}, {kActLT, kActLT}, {kActRT, kActRT}};
    static u32 was;
    if (!s_net_lobby && !s_net_lobby_ask) return false;
    u32 down = 0;
    for (int i = 0; i < 9 && s_action_pressed; i++)
        for (int k = 0; k < 2; k++)
            if (s_action_pressed(s_input_mgr, kActions[i][k], (u32)-1, NULL)) down |= 1u << (i < 6 ? i : i + 1);
    u32 pressed = down & ~was;
    was = down;
    if (s_net_lobby_ask) pressed = 1u << 6;
    s_net_lobby_ask = false;
    return net_lobby_call((int)(main_menu ? pressed : pressed & ~(1u << 6)));
}
/* core.net_ui("sound", id), ("icon", action, x, y): the button's picture, ("daily"): can the daily run be played, ("menu", state): the
 * game's own menu of that number, once this one is closed */
static int core_net_ui(lua_State *l) {
    static const char *const kWhat[] = {"sound", "icon", "daily", "menu", NULL};
    u8 *m = manager_ptr(), *mm = s_g_menu_manager ? (u8 *)*s_g_menu_manager : NULL;
    switch (luaL_checkoption(l, 1, NULL, kWhat)) {
    case 0: menu_sound((int)luaL_checkinteger(l, 2)); break;
    case 1:
        if (m && mm && s_render_icon)
            s_render_icon(m, *(int *)(mm + kMM_Controller), (int)luaL_checkinteger(l, 2), 0,
                          (Vec2Arg){(float)luaL_checknumber(l, 3), (float)luaL_checknumber(l, 4)}, true);
        break;
    case 2: lua_pushboolean(l, s_daily_avail); return 1;
    case 3:
        if (mm && s_menu_set_state) s_menu_set_state(mm, (int)luaL_checkinteger(l, 2));
    }
    return 0;
}
