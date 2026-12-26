---------------------------------------------------------------- debug console (as PC's ` console)
-- PC's console window (isaac-ng.exe Console::Render, Update, ProcessInput), drawn and driven from here. The Switch build
-- still has the whole Console class but never makes the object: commands (RunCommand) and the list of completions
-- (fill_omnicomplete) are the game's own, called on an object of ours. While it is open the game stands still, as on PC.
-- It opens with the ` key of the on-screen keyboard, or by holding + and -; the keyboard then stays under it (keyboard.c,
-- console mode). Commands neither we nor the game know go to MC_EXECUTE_CMD, so mods can add their own.
;(function()  -- its own function: the main chunk is near Lua's 200-locals limit
  local KEY_GRAVE, KEY_ESC, KEY_ENTER, KEY_TAB, KEY_BKSP, KEY_DEL = 96, 256, 257, 258, 259, 261
  local KEY_RIGHT, KEY_LEFT, KEY_DOWN, KEY_UP, KEY_PGUP, KEY_PGDN = 262, 263, 264, 265, 266, 267
  local KEY_HOME, KEY_END, KEY_SHIFT, KEY_CTRL = 268, 269, 340, 341
  -- keyboard.c, console mode: B, X, R3, right stick
  local CON_ERASE, CON_SYSTEM, CON_FONT, CON_UP, CON_DOWN = 471, 472, 473, 474, 475
  local raw_pressed, raw_triggered = Input.IsButtonPressed, Input.IsButtonTriggered
  local kb_console = C.kb_console
  local SAVE = "cmd_history.txt"
  local MAX_LINES, MAX_HISTORY, MAX_INPUT = 1024, 100, 250
  local SLIDE, FADE = 14, 150  -- frames, as on PC

  local GRAY, LIGHT, RED = {0.502, 0.502, 0.502}, {0.827, 0.827, 0.827}, {0.941, 0.502, 0.502}
  local YELLOW, GREEN, VIOLET = {1, 0.85, 0.4}, {0.678, 1, 0.184}, {0.541, 0.169, 0.886}

  -- lines: {text, color, frame it came}; the last one is still open for more text while con.partial
  local con = {open = false, input = "", caret = 0, lines = {}, history = {}, hist = 0, scroll = 0, slide = 0, frame = 0,
    height = 0, hints = {}}

  local function put(text, color)
    color = color or LIGHT
    text = tostring(text)
    local lines, at = con.lines, 1
    while at <= #text do
      local nl = text:find("\n", at, true)
      local part = text:sub(at, (nl or #text + 1) - 1):gsub("\t", "    ")
      local last = con.partial and lines[#lines]
      if last and last[2] == color then last[1], last[3], last.key = last[1] .. part, con.frame, nil
      else lines[#lines + 1] = {part, color, con.frame} end
      con.partial = not nl
      at = (nl or #text) + 1
    end
    if #lines > MAX_LINES + 64 then table.move(lines, 65, #lines + 64, 1) end
  end
  local function out(text, color)  -- whole lines
    if con.partial then put("\n") end
    text = tostring(text)
    put(text:sub(-1) == "\n" and text or text .. "\n", color)
  end
  local function err(text) out(text, RED) end

  -- what mods write to the console (Isaac.ConsoleOutput: PC adds no end of line), and their errors, as on PC
  local debug_string = Isaac.DebugString
  function Isaac.ConsoleOutput(s)
    put(s)
    debug_string(s)
  end
  local con_message = C.con_message
  local recent = {}
  local function messages()
    if not con_message then return end
    for _ = 1, 16 do
      local text, kind = con_message()
      if not text then return end
      local seen = false  -- the same few errors every frame: once
      for i = 1, #recent do if recent[i] == text then seen = true end end
      if not seen or kind == 0 then
        out(text, kind == 2 and RED or kind == 1 and YELLOW or LIGHT)
        if kind ~= 0 then
          recent[#recent + 1] = text
          if #recent > 8 then table.remove(recent, 1) end
        end
      end
    end
  end

  -- keys typed into the line: GLFW codes -> characters, shifted variants as on a US keyboard
  local plain = {[32] = " ", [39] = "'", [44] = ",", [45] = "-", [46] = ".", [47] = "/", [59] = ";", [61] = "=",
    [91] = "[", [92] = "\\", [93] = "]"}
  local shifted = {[39] = '"', [44] = "<", [45] = "_", [46] = ">", [47] = "?", [59] = ":", [61] = "+", [91] = "{",
    [92] = "|", [93] = "}", [48] = ")", [49] = "!", [50] = "@", [51] = "#", [52] = "$", [53] = "%", [54] = "^",
    [55] = "&", [56] = "*", [57] = "("}
  local function typed_char(key, shift)
    if key >= 65 and key <= 90 then return shift and string.char(key) or string.char(key + 32) end
    if shift and shifted[key] then return shifted[key] end
    if key >= 48 and key <= 57 then return string.char(key) end
    return plain[key]
  end

  local function player() return Isaac.GetPlayer(0) end

  local help = {
    {"giveitem", "g", "giveitem c<id>, t<id>, k<id>, p<id> or a name: a collectible, trinket, card or pill"},
    {"remove", "r", "remove c<id>, t<id> or a name: take it away"},
    {"spawn", nil, "spawn <type>.<variant>.<subtype>: an entity in the middle of the room"},
    {"goto", nil, "goto s.boss.<id>, d.<id> or x.<kind>.<id>: another room"},
    {"stage", nil, "stage <number>[a-d]: another floor"},
    {"debug", nil, "debug <1-14>: 3 endless health, 4 high damage, 8 endless charge, 10 quick kill"},
    {"restart", nil, "restart [character]: a new run"},
    {"reseed", nil, "reseed: a new layout for this floor"},
    {"seed", nil, "seed <seed>: a run with this seed"},
    {"repeat", nil, "repeat <times>: the last command again"},
    {"lua", "l", "lua <code>: run Lua; what an expression returns is printed"},
    {"luarun", nil, "luarun <file>: run a Lua file of the romfs folder (mods/...)"},
    {"luamem", nil, "luamem: how much memory Lua uses"},
    {"clear", "cls", "clear: empty the console"},
    {"help", nil, "help: this list. While you type, matching names stand below the line"},
  }
  local alias = {l = "lua", cls = "clear"}

  function commands.lua(rest)
    local f, msg = load("return " .. rest, "console")
    if not f then f, msg = load(rest, "console") end
    if not f then return nil, msg end
    local res = table.pack(pcall(f))
    if not res[1] then return nil, tostring(res[2]) end
    if res.n < 2 then return nil end
    local parts = {}
    for i = 2, res.n do parts[#parts + 1] = tostring(res[i]) end
    return table.concat(parts, "\t")
  end
  function commands.luarun(rest)
    local text = rest ~= "" and C.readfile("rom:/" .. rest:gsub("^rom:/", ""))
    if not text then return nil, "cannot open " .. rest end
    local f, msg = load(text, "@" .. rest)
    if not f then return nil, msg end
    local ok, e = pcall(f)
    if not ok then return nil, tostring(e) end
  end
  function commands.luamem()
    local kb = collectgarbage("count")
    return string.format("Lua mem usage: %d KB and %d bytes", math.floor(kb), math.floor(kb % 1 * 1024))
  end
  function commands.clear()
    con.lines, con.partial, con.scroll = {}, false, 0
    out("Repentance Console")
  end
  function commands.help()
    for _, h in ipairs(help) do out(h[3] .. (h[2] and "  (" .. h[2] .. ")" or "")) end
  end

  -- the commands Console::RunCommand knows on Switch (it has no lua, luarun, luamem, clear and rewind; restart and reseed
  -- are ours: they must go through our hooks)
  local game_cmds = {}
  for w in ("giveitem g giveitem2 g2 remove r remove2 r2 spawn gridspawn goto stage debug curse seed challenge combo " ..
            "playsfx clearcache cutscene restock forceroom time macro m listcollectibles hud copy delirious costumetest " ..
            "bigchest clearseeds eggs metronome achievement"):gmatch("%S+") do game_cmds[w] = true end
  local RUN = NS .. "7Console10RunCommandERKNSt3__112basic_stringIcNS1_11char_traitsIcEENS1_9allocatorIcEEEEPS7_PNS_13Entity_PlayerE"
  local gcon
  local function make_gcon()  -- sizeof(Console) is 0x168 (Console::Init writes up to +0x15c)
    if gcon then return end
    gcon = C.buf(0x400)
    call(sym(NS .. "7ConsoleC1Ev"), "_p", gcon)
    call(sym(NS .. "7Console4InitEv"), "_p", gcon)
  end
  local function game_command(line)
    local f = sym(RUN)
    if not f then return nil, "not on Switch yet: console command" end
    make_gcon()
    local n = #line
    local chars, str, res = C.buf(n + 1), C.buf(24), C.buf(24)
    for i = 1, n do poke(chars, i - 1, "u8", line:byte(i)) end
    poke(str, 0, "i64", ((n + 16) & ~15) | 1)  -- libc++ long string: capacity | 1, size, data
    poke(str, 8, "i64", n)
    poke(str, 16, "p", chars)
    -- RunCommand+0x40: with no player argument the game takes Game+0x25c50 (its player vector)[0]; on an
    -- empty vector (between a restart/stage change and the new player) that is a null read. Our player()
    -- walks the room's entity list, which can still hold a player then (HW 0.99.38/0.99.39 crashes).
    local g = C.gameptr()
    if not g or peek(g, 0x25c50, "i64") == peek(g, 0x25c58, "i64") then
      return "", "no player yet: command skipped"
    end
    -- always pass a player: with one, RunCommand never reads the vector (HW 0.99.44 still crashed there once
    -- with this check passed; cause unknown, so the null path is not taken at all)
    local p = player()
    local pp = p and ptr(p) or peek(peek(g, 0x25c50, "p"), 0, "p")
    if not pp then return "", "no player yet: command skipped" end
    call(f, "_pppp", gcon, str, res, pp)
    return peek(res, 0, "str") or ""
  end

  -- one console line: our commands, the game's, then mods' MC_EXECUTE_CMD
  local execute
  function execute(line, echo)
    local word, rest = line:match("^%s*(%S+)%s*(.-)%s*$")
    if not word then return end
    if echo then out(">" .. line, GRAY) end
    word = word:lower()
    word = alias[word] or word
    if word == "repeat" then
      if not con.last then return err("Nothing to repeat.") end
      for _ = 1, math.min(tonumber(rest) or 1, 1000) do execute(con.last, false) end
      return ""
    end
    if echo then con.last = line end
    local f = commands[word]
    if f then
      local ok, r, e = pcall(f, rest)
      if not ok then err(r) elseif e then err(e) elseif r and r ~= "" then out(r) end
      return r or ""
    end
    if game_cmds[word] then
      local ok, r, e = pcall(game_command, line:match("^%s*(.-)%s*$"))
      -- the game ends each answer with "\n"; PC's Isaac.ExecuteCommand returns it without (CustomHealthAPI in
      -- Fiend Folio repeats "debug 3" until it gets exactly "Enabled debug flag.": HW 0.99.35 hung for ever)
      if ok and type(r) == "string" then r = r:gsub("\n$", "") end
      if not ok then err(r) elseif e then err(e) elseif r ~= "" then out(r) end
      -- a mod's goto that finds no room only prints (no transition): keep what the game said in errors.log
      -- (only a failure: "Changed room." on screen for every scripted goto was noise)
      if not echo and word == "goto" and ok and r and r:find("Error") and C.log then
        C.log("Isaac.ExecuteCommand(\"" .. line .. "\"): " .. r:gsub("%s+$", ""))
      end
      return ok and r or ""
    end
    if HasCallbacks(ModCallbacks.MC_EXECUTE_CMD) then
      -- PC (isaac-ng.exe 0x801f30): a string the callback returns is the command's output
      local r = Run(ModCallbacks.MC_EXECUTE_CMD, nil, word, rest, player())
      if type(r) == "string" then
        if r ~= "" then out(r) end
        return r
      end
      return ""
    end
    err("unknown command " .. word .. " (help: list)")
    return ""
  end
  function Isaac.ExecuteCommand(cmd) return execute(tostring(cmd), false) or "" end

  ---------------------------------------------------------------- completions: the six lines under the input
  local FILL = NS .. "7Console17fill_omnicompleteEv"
  local names  -- every command, sorted: the first word (the game's own list has no lua, clear...)
  local function command_names(word)
    if not names then
      names = {}
      for name in pairs(commands) do names[#names + 1] = name end
      for name in pairs(game_cmds) do if #name > 2 and name ~= "copy" then names[#names + 1] = name end end
      names[#names + 1] = "repeat"
      table.sort(names)
    end
    local hits = {}
    for i = 1, #names do if names[i]:sub(1, #word) == word then hits[#hits + 1] = names[i] end end
    return hits
  end
  local function game_hints(line)  -- Console::fill_omnicomplete(): input at +0x20, six strings at +0xc0
    local f = sym(FILL)
    local g = C.gameptr()
    if not f or not g or peek(g, 0x25c50, "i64") == peek(g, 0x25c58, "i64") then return {} end
    make_gcon()
    local n = #line
    local chars = C.buf(n + 1)
    for i = 1, n do poke(chars, i - 1, "u8", line:byte(i)) end
    local keep = {peek(gcon, 0x20, "i64"), peek(gcon, 0x28, "i64"), peek(gcon, 0x30, "i64")}
    poke(gcon, 0x20, "i64", ((n + 16) & ~15) | 1)
    poke(gcon, 0x28, "i64", n)
    poke(gcon, 0x30, "p", chars)
    call(f, "_p", gcon)
    for i = 1, 3 do poke(gcon, 0x18 + 8 * i, "i64", keep[i]) end
    local res = {}
    for i = 0, 5 do
      local s = peek(gcon, 0xc0 + 24 * i, "str")
      if s and s ~= "" then res[#res + 1] = s end
    end
    return res
  end
  local function hints()  -- only when the line changed
    local line = con.input
    if con.hinted == line then return end
    con.hinted, con.pick = line, nil
    local word, rest = line:match("^(%S+)(.*)$")
    if not word then con.hints = {} return end
    if rest == "" then
      con.words = command_names(word:lower())
      con.hints = {table.concat(con.words, " ")}
    else
      con.words = nil
      local w = word:lower()
      if game_cmds[w] then
        local ok, res = pcall(game_hints, w .. rest)
        con.hints = ok and res or {}
      else con.hints = {} end
    end
  end
  local function set_input(text)
    con.input, con.caret = text, #text
  end
  -- what can be taken from the game's lines: "c1:The Sad Onion c10:Halo of Flies", "s d x", but not "0..1340"
  local function candidates()
    if con.words then return con.words end
    local list = {}
    for _, row in ipairs(con.hints) do
      if row:find("%f[%S][%w%.]+:") then for id in row:gmatch("%f[%S]([%w%.]+):") do list[#list + 1] = id end
      else for word in row:gmatch("%S+") do if not word:find("..", 1, true) then list[#list + 1] = word end end end
    end
    return list
  end
  local function complete()  -- ZR / Tab: the next of the names shown (PC only shows them)
    hints()
    local list = candidates()
    if #list == 0 then return end
    local base = con.pick and con.base or con.input
    local at = (con.pick or 0) % #list + 1
    local id = list[at]
    if con.words then set_input(id .. " ")
    else
      local head, arg = base:match("^(%s*%S+%s+)(.*)$")
      if head:lower():find("goto", 1, true) then  -- goto s.boss.1010: one part at a time
        head = head .. arg:match("^(.-)[^%.]*$")
        if not id:find("%d") then id = id .. "." end
      end
      set_input(head .. id)
    end
    if #list > 1 then con.base, con.pick, con.pick_id, con.hinted = base, at, list[at], con.input end
  end

  ---------------------------------------------------------------- history and settings, kept with the save
  local function load_saved()
    if con.loaded or not C.save_ready or not C.save_ready() then return end
    con.loaded = true
    local text = C.save_read(SAVE)
    if not text then return end
    local font = text:match("^font (%d)\n")
    if font then Options.ConsoleFont = tonumber(font) end
    if Options.SaveCommandHistory == false then return end
    local list = {}
    for line in text:gsub("^font %d\n", ""):gmatch("[^\r\n]+") do list[#list + 1] = line end
    table.move(con.history, 1, #con.history, #list + 1, list)
    con.history, con.hist = list, #list + 1
  end
  local function save()
    if not con.dirty or not C.save_write then return end
    con.dirty = false
    local text = "font " .. math.floor(Options.ConsoleFont or 1) .. "\n"
    if Options.SaveCommandHistory ~= false then text = text .. table.concat(con.history, "\n") .. "\n" end
    C.save_write(SAVE, text)
  end
  local function remember(line)
    local h = con.history
    for i = #h, 1, -1 do if h[i] == line then table.remove(h, i) end end
    h[#h + 1] = line
    if #h > MAX_HISTORY then table.remove(h, 1) end
    con.hist, con.dirty = #h + 1, true
  end

  ---------------------------------------------------------------- fonts (Options.ConsoleFont)
  local FONTS = {[0] = {"font/terminus.fnt", 15, 0}, {"font/terminus8.fnt", 12, 0}, {"font/luaminioutlined.fnt", 8, -4}}
  local function font()
    local f = FONTS[Options.ConsoleFont or 1] or FONTS[1]
    if not f.font then
      f.font, f.width = Font(), {}
      f.font:Load(f[1])
    end
    return f
  end
  local function char_width(f, c)
    local w = f.width[c]
    if not w then
      w = f.font:GetStringWidth(string.char(c))
      f.width[c] = w
    end
    return w
  end
  local function text_width(f, s, to)
    local w = 0
    for i = 1, to or #s do w = w + char_width(f, s:byte(i)) end
    return w
  end
  local function wrap(f, s, max)  -- rows of a line: broken after a space or a sign when there is one in the row's second half
    if text_width(f, s) <= max then return {s} end
    local rows, from, w, i = {}, 1, 0, 1
    while i <= #s do
      w = w + char_width(f, s:byte(i))
      if w > max and i > from then
        local cut = i - 1
        for k = cut, from + (cut - from) // 2, -1 do
          if s:find("^[%s%p]", k) then cut = k break end
        end
        while cut > from and s:byte(cut + 1) and s:byte(cut + 1) & 0xc0 == 0x80 do cut = cut - 1 end  -- not inside a UTF-8 letter
        rows[#rows + 1] = s:sub(from, cut)
        from, w, i = cut + 1, 0, cut
      end
      i = i + 1
    end
    rows[#rows + 1] = s:sub(from)
    return rows
  end
  local function rows_of(f, line, max)
    local key = f[2] * 10000 + max
    if line.key ~= key then line.rows, line.key = wrap(f, line[1], max), key end
    return line.rows
  end

  ---------------------------------------------------------------- keys
  local function open()
    con.open = true
    kb_console(true)
    load_saved()
    con.scroll, con.hist = 0, #con.history + 1
  end
  local function close()
    con.open = false
    kb_console(false)
    save()
  end
  local function submit()
    local line = con.input
    set_input("")
    con.scroll = 0
    if not line:match("%S") then return close() end
    remember(line)
    execute(line, true)
  end
  local function insert(s)
    if #con.input >= MAX_INPUT then return end
    con.input = con.input:sub(1, con.caret) .. s .. con.input:sub(con.caret + 1)
    con.caret = con.caret + #s
  end
  local function erase()
    if con.caret == 0 then return end
    con.input = con.input:sub(1, con.caret - 1) .. con.input:sub(con.caret + 1)
    con.caret = con.caret - 1
  end
  local held = {}
  local function hit(key)  -- pressed, or held for longer than 20 frames (then every second one)
    if raw_triggered(key, 0) then
      held[key] = 0
      return true
    end
    if not held[key] then return false end
    if not raw_pressed(key, 0) then
      held[key] = nil
      return false
    end
    held[key] = held[key] + 1
    return held[key] > 20 and held[key] % 2 == 0
  end
  local function recall(step)
    local h = con.history
    if #h == 0 then return end
    con.hist = math.max(1, math.min(#h + 1, con.hist + step))
    set_input(h[con.hist] or "")
  end

  local function read_keys()
    if not con.open then
      if raw_triggered(KEY_GRAVE, 0) then open() end
      return
    end
    if not kb_console() then return close() end  -- the HUD was gone for a while (menu, cutscene): the keys went as well
    local typed = C.syskb()  -- the Switch's own keyboard: its OK runs the line
    if typed then
      set_input((typed:gsub("[\r\n]", " ")))
      submit()
      return
    end
    local shift, ctrl = raw_pressed(KEY_SHIFT, 0), raw_pressed(KEY_CTRL, 0)
    if raw_triggered(KEY_ESC, 0) then return close() end
    if raw_triggered(KEY_ENTER, 0) then return submit() end
    if raw_triggered(CON_ERASE, 0) and con.input == "" then return close() end
    if raw_triggered(CON_SYSTEM, 0) then
      C.syskb(con.input)
      return
    end
    if raw_triggered(CON_FONT, 0) then
      Options.ConsoleFont = ((Options.ConsoleFont or 1) + 1) % 3
      con.dirty = true
    end
    if raw_triggered(KEY_TAB, 0) then complete() end
    if hit(KEY_BKSP) or hit(CON_ERASE) then erase() end
    if hit(KEY_DEL) and con.caret < #con.input then
      con.caret = con.caret + 1
      erase()
    end
    if hit(KEY_LEFT) then con.caret = math.max(0, con.caret - 1) end
    if hit(KEY_RIGHT) then con.caret = math.min(#con.input, con.caret + 1) end
    if hit(KEY_UP) then recall(-1) end
    if hit(KEY_DOWN) then recall(1) end
    if raw_pressed(CON_UP, 0) and con.frame % 3 == 0 or hit(KEY_PGUP) then con.scroll = con.scroll + 1 end
    if raw_pressed(CON_DOWN, 0) and con.frame % 3 == 0 or hit(KEY_PGDN) then con.scroll = con.scroll - 1 end
    if raw_triggered(KEY_HOME, 0) then if shift or ctrl then con.scroll = 1 << 20 else con.caret = 0 end end
    if raw_triggered(KEY_END, 0) then if shift or ctrl then con.scroll = 0 else con.caret = #con.input end end
    for key = 32, 93 do
      if raw_triggered(key, 0) then
        local c = typed_char(key, shift)
        if c then insert(c) end
      end
    end
  end

  ---------------------------------------------------------------- drawing
  local quad = C.quad
  local kcolor = {}
  local function kc(c, a)  -- one table for each color
    local k = kcolor[c]
    if not k then
      k = KColor(c[1], c[2], c[3], 1)
      kcolor[c] = k
    end
    k.Alpha = a or 1
    return k
  end
  local function draw()
    local on, top = kb_console()
    local w = Isaac.GetScreenWidth()
    if con.open then
      con.slide = math.min(SLIDE, con.slide + 1)
      con.top = on and top or con.top or 150
    else con.slide = con.slide - 1 end
    local t = 1 - con.slide / SLIDE
    con.height = (con.top - 1) * (con.open and 1 - t * t or 1 - t)
    local height = con.height
    quad(0, 0, w, height, 0, 0, 0, 0.5)
    quad(0, height - 2, w, 2, 1, 1, 1, 0.8)
    local f = font()
    local fnt, line_h, dy = f.font, f[2], f[3]
    local function text(s, y, c) fnt:DrawString(s, 10, y + dy, kc(c), 0, false) end
    local max = w - 20
    hints()
    local input = wrap(f, con.input, max)
    -- six lines for the completions, one less for every further line of input
    local y = height - line_h - 3
    local slots = math.max(1, 7 - #input)
    local rows = con.words and con.hints[1] and wrap(f, con.hints[1], max) or con.hints  -- the names of commands: one long line
    for i = slots, 1, -1 do
      local s = rows[i]
      if s then
        if text_width(f, s) > max then s = wrap(f, s, max)[1] end
        text(s, y, VIOLET)
        local id = con.pick and con.pick_id  -- the one ZR took
        local at = id and ((" " .. s .. " "):find(" " .. id .. (con.words and " " or ":"), 1, true) or
          not con.words and (" " .. s .. " "):find(" " .. id .. " ", 1, true))
        if at then fnt:DrawString(id, 10 + text_width(f, s, at - 1), y + dy, kc(GREEN), 0, false) end
      end
      y = y - line_h
    end
    local before = math.min(con.caret, #con.input)
    local first = y - (#input - 1) * line_h
    for i = 1, #input do
      local ly = first + (i - 1) * line_h
      text(input[i], ly, GREEN)
      if before and (before < #input[i] or i == #input) then
        if con.frame % 30 < 15 then
          local x = 10 + text_width(f, input[i], before) - 1
          quad(x, ly, 3, line_h, 0, 0, 0, 1)
          quad(x + 1, ly + 1, 1, line_h - 2, GREEN[1], GREEN[2], GREEN[3], 1)
        end
        before = nil
      elseif before then before = before - #input[i] end
    end
    -- what was printed, the newest at the bottom
    y = first - line_h
    local lines, skip = con.lines, math.max(0, con.scroll)
    local room = math.max(1, math.floor(y / line_h) + 1)
    if skip > 0 then
      local total = 0
      for i = #lines, 1, -1 do
        total = total + #rows_of(f, lines[i], max)
        if total >= skip + room then break end
      end
      skip = math.max(0, math.min(skip, total - room))
    end
    con.scroll = skip
    for i = #lines, 1, -1 do
      local rows = rows_of(f, lines[i], max)
      for k = #rows, 1, -1 do
        if skip > 0 then skip = skip - 1
        else
          if y <= -line_h then return end
          if rows[k] ~= "" then text(rows[k], y, lines[i][2]) end
          y = y - line_h
        end
      end
    end
  end
  local function draw_faded()  -- Options.FadedConsoleDisplay: new lines at the bottom of the screen, console closed
    local f = font()
    local line_h, max = f[2], Isaac.GetScreenWidth() - 20
    local y, n = Isaac.GetScreenHeight() - line_h - 3, 0
    for i = #con.lines, 1, -1 do
      local l = con.lines[i]
      local left = FADE - (con.frame - l[3])
      if left <= 0 or n >= 10 then return end
      local rows = rows_of(f, l, max)
      for k = #rows, 1, -1 do
        local a = math.min(1, left / 90) * 0.5 * (1 - 0.1 * n)
        if a > 0 then f.font:DrawString(rows[k], 10, y + f[3], kc(l[2], a), 0, false) end
        y, n = y - line_h, n + 1
      end
    end
  end

  local function frame()
    con.frame = con.frame + 1
    messages()
    read_keys()
    if con.open or con.slide > 0 then draw()
    elseif Options.FadedConsoleDisplay then draw_faded() end
  end
  C.on_frame_end(function()  -- after everything the game and the mods draw, as on PC
    local ok, e = pcall(frame)
    if ok then return end
    con.open, con.slide, con.input, con.caret, con.hints = false, 0, "", 0, {}  -- a fault here must not hold the game
    kb_console(false)
    C.error("console: " .. tostring(e))
  end)
  -- keys typed into the console are not mods' keys
  function Input.IsButtonPressed(key, ctrl)
    if con.open and key >= 32 and (ctrl or 0) <= 0 then return false end
    return raw_pressed(key, ctrl)
  end
  function Input.IsButtonTriggered(key, ctrl)
    if con.open and key >= 32 and (ctrl or 0) <= 0 then return false end
    return raw_triggered(key, ctrl)
  end
  Isaac.IsConsoleOpen = function() return con.open end
  _isaaclua_console = con  -- for the host test
  con.complete, con.hints_now = complete, hints
  commands.clear()
  out("isaaclua " .. tostring(C.version) .. ": help lists the commands")
end)()

return exports
