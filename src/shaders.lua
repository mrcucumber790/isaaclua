
-- Mod shaders (content/shaders.xml, MC_GET_SHADER_PARAMS). PC (ModManager::LoadShaders 0x86f2b0, ApplyShaders
-- 0x871d30) draws the finished picture through each shader of each mod; the Switch build has these functions empty
-- and compiles GLSL 4.30 with uniform blocks (NVN) instead of PC's GLSL 1.10. This part reads the xml and rewrites
-- the sources, src/shader.c compiles them and draws. Notes: re/mod_shaders.md.
;(function()
local M = {}

---------------------------------------------------------------- shaders.xml
local entities = {lt = "<", gt = ">", amp = "&", quot = '"', apos = "'"}
local function unescape(s) return (s:gsub("&(%a+);", entities)) end
-- -> {name, attrs, text, children...}; text = character data and CDATA together
local function parse_xml(s)
  local root = {name = "", attrs = {}, text = ""}
  local stack, pos = {root}, 1
  while true do
    local lt = s:find("<", pos, true)
    local top = stack[#stack]
    top.text = top.text .. unescape(s:sub(pos, (lt or #s + 1) - 1))
    if not lt then break end
    if s:sub(lt, lt + 3) == "<!--" then
      local _, e = s:find("-->", lt + 4, true)
      pos = (e or #s) + 1
    elseif s:sub(lt, lt + 8) == "<![CDATA[" then
      local b, e = s:find("]]>", lt + 9, true)
      top.text = top.text .. s:sub(lt + 9, (b or #s + 1) - 1)
      pos = (e or #s) + 1
    else
      local gt = lt + 1  -- the end of the tag; '>' may stand inside an attribute value
      local quote
      while gt <= #s do
        local c = s:sub(gt, gt)
        if quote then if c == quote then quote = nil end
        elseif c == '"' or c == "'" then quote = c
        elseif c == ">" then break end
        gt = gt + 1
      end
      local tag = s:sub(lt + 1, gt - 1)
      pos = gt + 1
      if tag:sub(1, 1) == "/" then
        local name = tag:match("^/%s*([^%s]+)")
        for i = #stack, 2, -1 do
          if stack[i].name == name then for _ = i, #stack do stack[#stack] = nil end break end
        end
      elseif not tag:find("^[?!]") then
        local node = {name = tag:match("^[^%s/]+") or "", attrs = {}, text = ""}
        for k, _, v in tag:gmatch("([%w_:%-]+)%s*=%s*([\"'])(.-)%2") do node.attrs[k] = unescape(v) end
        top[#top + 1] = node
        if tag:sub(-1) ~= "/" then stack[#stack + 1] = node end
      end
    end
  end
  return root
end
local function child(node, name)
  for _, c in ipairs(node or {}) do if c.name == name then return c end end
end

local param_size = {float = 1, vec2 = 2, vec3 = 3, vec4 = 4}
-- the shaders of one file, in its order: {name, params = {{name, size}...}, vertex, fragment}. Parameters go in
-- the order of their names (PC keeps them in a std::map), a name given twice counts once
function M.parse(xml)
  local out = {}
  for _, s in ipairs(child(parse_xml(xml), "shaders") or {}) do
    if s.name == "shader" and s.attrs.name then
      local params, seen = {}, {}
      for _, p in ipairs(child(s, "parameters") or {}) do
        local size = p.name == "param" and param_size[p.attrs.type or ""]
        local name = p.attrs.name
        if size and name then
          if not seen[name] then seen[name] = {name = name}; params[#params + 1] = seen[name] end
          seen[name].size = size
        end
      end
      table.sort(params, function(a, b) return a.name < b.name end)
      local v, f = child(s, "vertex"), child(s, "fragment")
      out[#out + 1] = {name = s.attrs.name, params = params, vertex = v and v.text or "", fragment = f and f.text or ""}
    end
  end
  return out
end

---------------------------------------------------------------- GLSL 1.10 -> 4.30
-- tokens: {kind, text}; kinds: "id", "num", "op", "ws" (spaces, comments), "pp" (a preprocessor line)
local function tokenize(src)
  local t, pos, line_start = {}, 1, true
  src = src:gsub("\r\n?", "\n")
  local function add(kind, s) t[#t + 1] = {kind = kind, s = s}; pos = pos + #s end
  while pos <= #src do
    local c2 = src:sub(pos, pos + 1)
    local s
    if c2 == "//" then
      s = src:match("^[^\n]*", pos)
      pos = pos + #s
    elseif c2 == "/*" then
      local _, e = src:find("*/", pos + 2, true)
      s = src:sub(pos, e or #src)
      t[#t + 1] = {kind = "ws", s = " " .. s:gsub("[^\n]", "")}
      pos = pos + #s
    elseif src:find("^%s", pos) then
      s = src:match("^%s+", pos)
      if s:find("\n", 1, true) then line_start = true end
      add("ws", s)
    elseif line_start and c2:sub(1, 1) == "#" then
      local e = pos
      while true do  -- a line ending in a backslash goes on
        local nl = src:find("\n", e, true) or #src + 1
        if src:sub(nl - 1, nl - 1) ~= "\\" or nl > #src then e = nl break end
        e = nl + 1
      end
      s = src:sub(pos, e - 1)
      t[#t + 1] = {kind = "pp", s = (s:gsub("//.*", ""))}
      pos = e
    else
      line_start = false
      s = src:match("^[%a_][%w_]*", pos)
      if s then add("id", s)
      else
        s = src:match("^%d+%.?%d*[eE][%+%-]?%d+[fF]?", pos) or src:match("^%.%d+[eE][%+%-]?%d+[fF]?", pos)
          or src:match("^0[xX]%x+[uU]?", pos) or src:match("^%d+%.%d*[fF]?", pos) or src:match("^%.%d+[fF]?", pos)
          or src:match("^%d+[uUfF]?", pos)
        if s then add("num", s) else add("op", src:sub(pos, pos)) end
      end
    end
  end
  return t
end

local precision = {lowp = true, mediump = true, highp = true}
local interpolation = {flat = true, smooth = true, noperspective = true}
local dropped = {invariant = true, centroid = true}
-- ordinary names in GLSL 1.10 that 4.30 keeps for itself
local reserved = {}
for w in ([[sample buffer shared patch subroutine precise coherent volatile restrict readonly writeonly layout flat
    smooth noperspective resource active filter common partition superp hvec2 hvec3 hvec4 dmat2 dmat3 dmat4 dvec2 dvec3
    dvec4 double uint uvec2 uvec3 uvec4 isampler2D usampler2D case switch default image2D sampler2DArray samplerBuffer
    ]]):gmatch("%S+") do reserved[w] = true end
local standard = {Position = "vec3", Color = "vec4", TexCoord = "vec2", RenderData = "vec4", Scale = "float"}
local standard_order = {"Position", "Color", "TexCoord", "RenderData", "Scale"}
local function type_name(n) return n == 1 and "float" or "vec" .. n end

local function fail(msg) error({msg = msg}, 0) end

-- takes the global declarations out of a source: st = {attributes, varyings, uniforms: name -> {type, array, qual,
-- init}, out = the fragment's output variable, rest = the other tokens}
local function read_stage(src, fragment)
  local t = tokenize(src)
  local version = 110
  for _, k in ipairs(t) do
    if k.kind == "pp" then
      local v = k.s:match("^#%s*version%s+(%d+)")
      if v then version = tonumber(v); k.s = "" end
    end
  end
  local st = {attributes = {}, varyings = {}, uniforms = {}, rest = {}, version = version}
  local i, depth = 1, 0
  local function declare(from, to)  -- tokens of one statement without its ';'
    local words = {}
    for j = from, to do
      local k = t[j]
      if k.kind == "pp" then st.rest[#st.rest + 1] = k; st.rest[#st.rest + 1] = {kind = "ws", s = "\n"}
      elseif k.kind ~= "ws" and not precision[k.s] then words[#words + 1] = k end
    end
    local p, qual, class = 1, nil, nil
    while words[p] do
      local w = words[p].s
      if w == "layout" and words[p + 1] and words[p + 1].s == "(" then
        while words[p] and words[p].s ~= ")" do p = p + 1 end
      elseif interpolation[w] then qual = w
      elseif dropped[w] then -- not needed
      elseif w == "attribute" or w == "varying" or w == "uniform" then class = w
      elseif w == "in" then class = fragment and "varying" or "attribute"
      elseif w == "out" then class = fragment and "output" or "varying"
      else break end
      p = p + 1
    end
    local type_token = words[p]
    if not type_token then return end  -- "invariant;" and the like
    if type_token.kind ~= "id" then fail("a declaration it can't read") end
    p = p + 1
    while words[p] do
      local name = words[p]
      if name.kind ~= "id" then fail("a declaration it can't read") end
      if not class then break end  -- "invariant gl_Position": nothing to declare
      p = p + 1
      local array, init = "", nil
      if words[p] and words[p].s == "[" then
        while words[p] do
          array = array .. words[p].s
          p = p + 1
          if words[p - 1].s == "]" then break end
        end
      end
      if words[p] and words[p].s == "=" then
        p = p + 1
        init = ""
        local d = 0
        while words[p] and not (d == 0 and words[p].s == ",") do
          if words[p].s == "(" then d = d + 1 elseif words[p].s == ")" then d = d - 1 end
          init = init .. words[p].s .. " "
          p = p + 1
        end
      end
      local d = {type = type_token.s, array = array, qual = qual, init = init}
      if class == "attribute" then st.attributes[name.s] = d
      elseif class == "varying" then st.varyings[name.s] = d
      elseif class == "uniform" then st.uniforms[name.s] = d
      else
        if st.out then fail("more than one output") end
        st.out = name.s
      end
      if words[p] and words[p].s ~= "," then fail("a declaration it can't read") end
      p = p + 1
    end
  end
  while i <= #t do
    local k = t[i]
    if k.kind == "id" and depth == 0 and (k.s == "attribute" or k.s == "varying" or k.s == "uniform" or k.s == "precision"
        or k.s == "layout" or k.s == "invariant" or interpolation[k.s] or k.s == "centroid" or k.s == "in" or k.s == "out") then
      local e = i
      while t[e] and t[e].s ~= ";" do
        if t[e].s == "{" and t[e].kind == "op" then fail("a block of uniforms or varyings") end
        e = e + 1
      end
      if k.s ~= "precision" then declare(i, e - 1) end
      i = e + 1
    else
      if k.kind == "op" then
        if k.s == "{" or k.s == "(" then depth = depth + 1 elseif k.s == "}" or k.s == ")" then depth = depth - 1 end
      end
      if not (k.kind == "id" and precision[k.s]) then st.rest[#st.rest + 1] = k end
      i = i + 1
    end
  end
  return st
end

local function uses(st, name)
  for _, k in ipairs(st.rest) do
    if k.kind == "id" and k.s == name or k.kind == "pp" and k.s:find("%f[%w_]" .. name .. "%f[^%w_]") then return true end
  end
  return false
end
local function rename(st, map)
  for _, k in ipairs(st.rest) do
    if k.kind == "id" and map[k.s] then k.s = map[k.s]
    elseif k.kind == "pp" then k.s = k.s:gsub("[%a_][%w_]*", map) end
  end
  for _, set in ipairs({st.attributes, st.varyings, st.uniforms}) do
    for from, to in pairs(map) do if set[from] then set[to], set[from] = set[from], nil end end
  end
end
local function sorted(set)
  local names = {}
  for n in pairs(set) do names[#names + 1] = n end
  table.sort(names)
  return names
end
local function text_of(st)
  local out = {}
  for n, k in ipairs(st.rest) do out[n] = k.s end
  return (table.concat(out):gsub("[ \t]+\n", "\n"):gsub("\n\n+", "\n"))
end
-- a uniform nobody sets is zero in GL
local function constants(st, out)
  for _, name in ipairs(sorted(st.uniforms)) do
    local d = st.uniforms[name]
    if d.array ~= "" then fail("uniform " .. name .. " is an array") end
    if d.type:find("[sS]ampler") then
      if d.type ~= "sampler2D" then fail("uniform " .. name .. " is a " .. d.type) end
      if name ~= "Texture0" then rename(st, {[name] = "Texture0"}) end  -- every sampler is on unit 0
      st.sampler = true
    elseif not (d.type:find("^[biu]?vec[234]$") or d.type:find("^mat[234]$") or d.type == "float" or d.type == "int"
        or d.type == "bool" or d.type == "uint") then
      fail("uniform " .. name .. " is a " .. d.type)
    else
      out[#out + 1] = ("const %s %s = %s;"):format(d.type, name, d.init or d.type .. "(0)")
    end
  end
end

-- -> vertex, fragment sources for the Switch, or nil and the reason
local function translate(sh)
  local v, f = read_stage(sh.vertex, false), read_stage(sh.fragment, true)
  local layout, layout_set = {}, {}  -- what the vertices hold: the same five as PC, then the parameters
  for _, n in ipairs(standard_order) do layout[#layout + 1] = {n, standard[n]}; layout_set[n] = true end
  for _, p in ipairs(sh.params) do
    if layout_set[p.name] then fail("parameter " .. p.name .. " has the name of a standard attribute") end
    if not p.name:find("^[%a_][%w_]*$") then fail("parameter " .. p.name .. " is not a GLSL name") end
    layout[#layout + 1] = {p.name, type_name(p.size)}
    layout_set[p.name] = true
  end
  local map = {}
  for w in pairs(reserved) do
    if (v.version < 130 and (uses(v, w) or v.varyings[w])) or (f.version < 130 and (uses(f, w) or f.varyings[w])) then map[w] = w .. "_m" end
  end
  for n in pairs(layout_set) do  -- declared below even if the source doesn't: its own thing of that name moves
    if not v.attributes[n] and (uses(v, n) or v.varyings[n] or v.uniforms[n]) then map[n] = n .. "_m" end
  end
  for _, n in ipairs({"INPUT", "OUTPUT", "ProjectionMatrix", "ModFragColor"}) do
    if uses(v, n) or uses(f, n) or v.varyings[n] then map[n] = n .. "_m" end
  end
  rename(v, map); rename(f, map)
  if f.out and map[f.out] then f.out = map[f.out] end
  -- the names the vertex shader's attributes have in the vertex buffer must stay
  for n in pairs(map) do if layout_set[n] and v.attributes[n .. "_m"] then fail("attribute " .. n .. " is a reserved word") end end
  for _, st in ipairs({v, f}) do  -- 1.10's names; a source with its own "texture" keeps them (the compiler knows both)
    if not (st.uniforms.texture or st.varyings.texture or st.version < 130 and uses(st, "texture")) then
      rename(st, {texture2D = "texture", texture2DLod = "textureLod", texture2DProj = "textureProj"})
    end
  end

  if v.uniforms.Transform then
    if v.uniforms.Transform.type ~= "mat4" then fail("Transform is not a mat4") end
    v.uniforms.Transform = nil
  end
  if not uses(v, "Transform") then fail("the vertex shader doesn't use Transform") end
  if f.uniforms.Transform then fail("the fragment shader uses Transform") end

  -- the varyings travel in one block, the same on both sides
  local members = {}
  for _, st in ipairs({v, f}) do
    for n, d in pairs(st.varyings) do
      local m = members[n]
      if m and (m.type ~= d.type or m.array ~= d.array) then fail("varying " .. n .. " differs between the two shaders") end
      members[n] = m or d
      if d.array ~= "" and not d.array:find("^%[%d+%]$") then fail("varying " .. n .. " has a size it can't read") end
    end
  end
  local block = {}
  for _, n in ipairs(sorted(members)) do
    local d = members[n]
    block[#block + 1] = ("  %s%s %s%s;"):format(d.qual and d.qual .. " " or "", d.type, n, d.array)
  end
  if #block == 0 then block[1] = "  vec4 ModUnused;" end
  block = table.concat(block, "\n")

  local vs = {"#version 430"}
  for _, a in ipairs(layout) do
    local own = v.attributes[a[1]]
    vs[#vs + 1] = ("in %s %s;"):format(own and own.type or a[2], a[1])
  end
  for _, n in ipairs(sorted(v.attributes)) do
    if not layout_set[n] then  -- not in the vertices: GL gives 0, 0, 0, 1
      local ty = v.attributes[n].type
      vs[#vs + 1] = ("const %s %s = %s;"):format(ty, n, ty == "vec4" and "vec4(0, 0, 0, 1)" or ty .. "(0)")
    end
  end
  vs[#vs + 1] = "out gl_PerVertex { vec4 gl_Position; };"
  vs[#vs + 1] = "out OUTPUT {\n" .. block .. "\n};"
  vs[#vs + 1] = "layout(std140) uniform ProjectionMatrix { mat4 Transform; };"
  v.uniforms.Texture0 = nil  -- StageAPI declares it here and doesn't use it
  if uses(v, "Texture0") then fail("the vertex shader reads the texture") end
  constants(v, vs)
  if v.sampler then fail("the vertex shader has a sampler") end

  if f.out and uses(f, "gl_FragColor") then fail("two outputs") end
  local r = f.rest
  for i = 1, #r do  -- gl_FragData[0]
    if r[i].s == "gl_FragData" then
      local w = {}
      for j = i + 1, #r do if r[j].kind ~= "ws" then w[#w + 1] = r[j] end if #w == 3 then break end end
      if #w < 3 or w[1].s ~= "[" or w[2].s ~= "0" or w[3].s ~= "]" then fail("more than one output") end
      r[i].s, w[1].s, w[2].s, w[3].s = "gl_FragColor", "", "", ""
    end
  end
  rename(f, {gl_FragColor = "ModFragColor"})
  local fs = {"#version 430", "in INPUT {\n" .. block .. "\n};", "out vec4 " .. (f.out or "ModFragColor") .. ";",
    "uniform sampler2D Texture0;"}
  constants(f, fs)
  return table.concat(vs, "\n") .. "\n" .. text_of(v), table.concat(fs, "\n") .. "\n" .. text_of(f)
end
function M.translate(sh)
  local ok, v, f = pcall(translate, sh)
  if ok then return v, f end
  return nil, type(v) == "table" and v.msg or tostring(v)
end

---------------------------------------------------------------- shaders that change nothing
-- Most mods' shaders give the picture back as it was: their callback is the PC way to draw over the HUD. Such a
-- pair needs no pass over the screen. main() as the value of each variable, for straight code only
local function straight(st)
  local s, words = "", {}
  for _, k in ipairs(st.rest) do
    if k.kind == "pp" and k.s ~= "" then return end
    if k.kind ~= "ws" and k.s ~= "" then words[#words + 1] = k.s end
  end
  s = table.concat(words, " ")
  local body = s:match("^void main %( [void]* ?%) { ([^{}]*)}$")
  if not body then return end
  local val = {}
  local function subst(e)
    return (e:gsub("%.? ?[%a_][%w_]*", function(w)
      if w:sub(1, 1) == "." then return w end
      local v = val[w:match("[%a_][%w_]*")]
      return v and w:gsub("[%a_][%w_]*", function() return v end) or w
    end))
  end
  for stmt in body:gmatch("([^;]+);") do
    local left, e = stmt:match("^%s*([^=]-) = ([^=]+)$")
    if left then
      local name = left:match("^([%a_][%w_]*)$") or left:match("^[%a_][%w_]* ([%a_][%w_]*)$")
      if not name or name == "return" then return end
      e = subst(e:gsub("%s+$", ""))
      val[name] = e:find("[%+%-%*/]") and not e:find("^[%a_][%w_]* %b()$") and "( " .. e .. " )" or e
    elseif stmt:find("%S") then
      return
    end
  end
  return val
end
local function strip(e)
  e = e:gsub("%s", "")
  while e:find("^%b()$") do e = e:sub(2, -2) end
  return e
end
function M.passthrough(sh)
  local ok, v, f = pcall(function() return read_stage(sh.vertex, false), read_stage(sh.fragment, true) end)
  if not ok then return false end
  local vv, fv = straight(v), straight(f)
  local out = fv and (fv.gl_FragColor or f.out and fv[f.out])
  if not vv or not out or not vv.gl_Position then return false end
  local pos = strip(vv.gl_Position)
  if pos ~= "Transform*vec4(Position.xyz,1.0)" and pos ~= "Transform*vec4(Position,1.0)" then return false end
  -- varyings by what the vertex shader puts in them
  out = strip(out):gsub("%.?[%a_][%w_]*", function(w)
    if f.varyings[w] then return vv[w] and strip(vv[w]) or "?" end
  end)
  out = out:gsub("%.rgba%f[^%w]", ""):gsub("%.xyzw%f[^%w]", ""):gsub("texture2D%(", "texture(")
  for a, b in out:gmatch("%(([%w%.]+)/([%w%.]+)%)") do  -- (a / b) * b
    local from, to = "(" .. a .. "/" .. b .. ")*" .. b, a
    local x, y = out:find(from, 1, true)
    if x then out = out:sub(1, x - 1) .. to .. out:sub(y + 1) end
  end
  out = out:gsub("TexCoord%.xy", "TexCoord"):gsub("TexCoord%.st", "TexCoord")
  out = out:gsub("%((texture%b())%)", "%1")
  return out == "Color*texture(Texture0,TexCoord)" or out == "texture(Texture0,TexCoord)*Color"
end

---------------------------------------------------------------- a shader that does nothing right now
-- An effect shader mostly waits: StageAPI's gets PixelAmount = 0 outside a transition, Forget Me in 3s's Ratio = 0
-- without its item. Its pass over the screen would cost FPS for nothing (HW: 60 -> 30 in a heavy room). So its two
-- main()s are worked out with the parameters as numbers and everything that differs between pixels as a name (a
-- string): x * 0 is 0, mix(a, b, 0) is a, a branch on a number is taken. If what comes out is exactly the picture's own
-- pixel, the pass is left out. Anything this can't follow counts as an effect.
local ops2 = {["<="] = true, [">="] = true, ["=="] = true, ["!="] = true, ["&&"] = true, ["||"] = true, ["+="] = true,
  ["-="] = true, ["*="] = true, ["/="] = true, ["++"] = true, ["--"] = true}
local sizes = {float = 1, int = 1, bool = 1, vec2 = 2, vec3 = 3, vec4 = 4, ivec2 = 2, ivec3 = 3, ivec4 = 4}
local swizzle = {}
for _, set in ipairs({"xyzw", "rgba", "stpq"}) do for i = 1, 4 do swizzle[set:sub(i, i)] = i end end
local GIVE_UP = {msg = "can't follow"}
local function give_up() error(GIVE_UP, 0) end

local function num2(op, a, b)
  local na, nb = type(a) == "number", type(b) == "number"
  if type(a) == "boolean" or type(b) == "boolean" then give_up() end
  if na and nb then
    if op == "+" then return a + b elseif op == "-" then return a - b elseif op == "*" then return a * b end
    if b == 0 then give_up() end
    return a / b
  end
  if op == "*" then
    if a == 0 or b == 0 then return 0.0 elseif a == 1 then return b elseif b == 1 then return a end
  elseif op == "+" then
    if a == 0 then return b elseif b == 0 then return a end
  elseif op == "-" then
    if b == 0 then return a elseif a == b then return 0.0 end
  elseif b == 1 then return a
  elseif a == 0 then return 0.0 end
  a, b = tostring(a), tostring(b)
  if #a + #b > 2000 then give_up() end
  if (op == "+" or op == "*") and a > b then a, b = b, a end
  return "(" .. a .. op .. b .. ")"
end
local function each2(f, a, b)  -- component by component, a float with every component of a vector
  local n = math.max(#a, #b)
  if #a ~= n and #a ~= 1 or #b ~= n and #b ~= 1 then give_up() end
  local r = {}
  for i = 1, n do r[i] = f(#a == 1 and a[1] or a[i], #b == 1 and b[1] or b[i]) end
  return r
end
local function opaque(name, args)
  local t = {}
  for i, a in ipairs(args) do t[i] = tostring(a) end
  local s = name .. "(" .. table.concat(t, ",") .. ")"
  if #s > 2000 then give_up() end
  return s
end
local pure = {  -- functions of one component of each argument
  sin = math.sin, cos = math.cos, tan = math.tan, asin = math.asin, acos = math.acos, exp = math.exp, abs = math.abs,
  sqrt = function(x) return x < 0 and give_up() or math.sqrt(x) end,
  inversesqrt = function(x) return x <= 0 and give_up() or 1 / math.sqrt(x) end,
  log = function(x) return x <= 0 and give_up() or math.log(x) end,
  exp2 = function(x) return 2.0 ^ x end,
  floor = function(x) return x - x % 1 end, ceil = function(x) return -(-x - (-x) % 1) end, fract = function(x) return x % 1 end,
  sign = function(x) return x > 0 and 1 or x < 0 and -1 or 0 end, radians = math.rad, degrees = math.deg,
  pow = function(x, y) return (x < 0 or x == 0 and y <= 0) and give_up() or x ^ y end,
  mod = function(x, y) return y == 0 and give_up() or x % y end,
  min = math.min, max = math.max, step = function(e, x) return x < e and 0 or 1 end,
  clamp = function(x, a, b) return math.min(math.max(x, a), b) end,
  smoothstep = function(a, b, x)
    if a >= b then give_up() end
    local t = math.min(math.max((x - a) / (b - a), 0), 1)
    return t * t * (3 - 2 * t)
  end,
  mix = function(a, b, t) return a * (1 - t) + b * t end,
}
local function call_pure(name, args)
  local n = 1
  for _, a in ipairs(args) do n = math.max(n, #a) end
  local r = {}
  for i = 1, n do
    local v, known = {}, true
    for j, a in ipairs(args) do
      if #a ~= 1 and #a ~= n then give_up() end
      v[j] = #a == 1 and a[1] or a[i]
      if type(v[j]) == "boolean" then give_up() end
      known = known and type(v[j]) == "number"
    end
    if name == "mix" and #v == 3 and (v[3] == 0 or v[1] == v[2]) then r[i] = v[1]
    elseif name == "mix" and #v == 3 and v[3] == 1 then r[i] = v[2]
    elseif known then r[i] = pure[name](table.unpack(v)) + 0.0
    else r[i] = opaque(name, v) end
  end
  return r
end
local function dot(a, b)
  if #a ~= #b then give_up() end
  local s = 0.0
  for i = 1, #a do s = num2("+", s, num2("*", a[i], b[i])) end
  return s
end
local builtin = {
  dot = function(a) return {dot(a[1], a[2])} end,
  length = function(a) return call_pure("sqrt", {{dot(a[1], a[1])}}) end,
  distance = function(a) local d = each2(function(x, y) return num2("-", x, y) end, a[1], a[2]) return call_pure("sqrt", {{dot(d, d)}}) end,
}
local function texture(a)
  if #a[2] ~= 2 or not a[1].sampler then give_up() end
  local r = {}
  for i = 1, 4 do r[i] = opaque("picture" .. i, a[2]) end
  return r
end
builtin.texture2D, builtin.texture = texture, texture

-- main() of a stage as a function(env); env: name -> list of components. Global constants run each time
local function compile(st)
  local t, skip = {}, {}
  for _, k in ipairs(st.rest) do
    if k.kind == "pp" and k.s ~= "" then  -- #ifdef GL_ES ... #endif is all that is followed
      local s = k.s:gsub("^#%s*", ""):gsub("%s+", " "):gsub(" $", "")
      if s == "ifdef GL_ES" then skip[#skip + 1] = true
      elseif s == "ifndef GL_ES" then skip[#skip + 1] = false
      elseif s == "else" and #skip > 0 then skip[#skip] = not skip[#skip]
      elseif s == "endif" and #skip > 0 then skip[#skip] = nil
      else give_up() end
    elseif k.kind ~= "ws" and k.s ~= "" then
      local off = false
      for _, x in ipairs(skip) do off = off or x end
      local last = t[#t]
      if not off then
        if last and k.kind == "op" and last.kind == "op" and ops2[last.s .. k.s] then t[#t] = {kind = "op", s = last.s .. k.s}
        else t[#t + 1] = {kind = k.kind, s = k.s} end
      end
    end
  end
  local p = 1
  local function peek_s() return t[p] and t[p].s end
  local function accept(s) if peek_s() == s then p = p + 1 return true end end
  local function expect(s) if not accept(s) then give_up() end end
  local expr, statement, block

  local function args()
    local list = {}
    if accept(")") then return list end
    if peek_s() == "void" then p = p + 1 expect(")") return list end
    repeat list[#list + 1] = expr() until not accept(",")
    expect(")")
    return list
  end
  local function primary()
    local k = t[p]
    if not k then give_up() end
    p = p + 1
    if k.kind == "num" then
      local v = {(tonumber((k.s:gsub("[fFuU]$", ""))) or give_up()) + 0.0}
      if not k.s:find("[%.eEfF]") then v.int = true end
      return function() return v end
    elseif k.s == "(" then
      local e = expr()
      expect(")")
      return e
    elseif k.kind ~= "id" then give_up()
    elseif k.s == "true" or k.s == "false" then
      local v = {k.s == "true"}
      return function() return v end
    elseif accept("(") then
      local name, list = k.s, args()
      local n = sizes[name]
      if n and name ~= "bool" then
        if name:find("^i") then give_up() end
        return function(env)
          local r = {}
          for _, a in ipairs(list) do for _, c in ipairs(a(env)) do r[#r + 1] = c end end
          if n == 1 or #list == 1 and #r > n then for i = #r, n + 1, -1 do r[i] = nil end end
          if #r == 1 then for i = 2, n do r[i] = r[1] end end
          if #r ~= n then give_up() end
          for _, c in ipairs(r) do if type(c) == "boolean" then give_up() end end
          return r
        end
      end
      local f = builtin[name]
      if not f and not pure[name] then give_up() end
      return function(env)
        local v = {}
        for i, a in ipairs(list) do v[i] = a(env) end
        return f and f(v) or call_pure(name, v)
      end
    end
    return function(env) return env[k.s] or give_up() end
  end
  local function postfix()
    local e, name = nil, t[p] and t[p].kind == "id" and t[p + 1] and t[p + 1].s ~= "(" and t[p].s
    e = primary()
    local target = name and {name = name}
    while accept(".") do
      local f = peek_s() or give_up()
      p = p + 1
      local idx = {}
      for c in f:gmatch(".") do idx[#idx + 1] = swizzle[c] or give_up() end
      local inner = e
      e = function(env)
        local v, r = inner(env), {}
        for i, j in ipairs(idx) do r[i] = v[j]; if r[i] == nil then give_up() end end
        return r
      end
      if target then target = not target.idx and {name = target.name, idx = idx} or nil end
    end
    if peek_s() == "[" then give_up() end
    return e, target
  end
  local function unary()
    if accept("-") then
      local e = unary()
      return function(env) return each2(function(a, b) return num2("*", a, b) end, e(env), {-1.0}) end
    elseif accept("+") then return unary()
    elseif accept("!") then
      local e = unary()
      return function(env) local v = e(env)[1] if type(v) ~= "boolean" then give_up() end return {not v} end
    end
    return (postfix())
  end
  local level = {["||"] = 1, ["&&"] = 2, ["=="] = 3, ["!="] = 3, ["<"] = 4, [">"] = 4, ["<="] = 4, [">="] = 4,
    ["+"] = 5, ["-"] = 5, ["*"] = 6, ["/"] = 6}
  local compare = {["<"] = function(a, b) return a < b end, [">"] = function(a, b) return a > b end,
    ["<="] = function(a, b) return a <= b end, [">="] = function(a, b) return a >= b end,
    ["=="] = function(a, b) return a == b end, ["!="] = function(a, b) return a ~= b end}
  local function binary(min)
    local a = unary()
    while true do
      local op = peek_s()
      local l = op and t[p].kind == "op" and level[op]
      if not l or l < min then return a end
      p = p + 1
      local x, y = a, binary(l + 1)
      if op == "&&" or op == "||" then
        a = function(env)
          local u = x(env)[1]
          if type(u) ~= "boolean" then give_up() end
          if u == (op == "||") then return {u} end
          u = y(env)[1]
          if type(u) ~= "boolean" then give_up() end
          return {u}
        end
      elseif compare[op] then
        a = function(env)
          local u, v = x(env), y(env)
          if #u ~= 1 or #v ~= 1 or type(u[1]) ~= "number" or type(v[1]) ~= "number" then give_up() end
          return {compare[op](u[1], v[1])}
        end
      else
        a = function(env)
          local u, v = x(env), y(env)
          if u.matrix then  -- Transform * v
            if op ~= "*" or #v ~= 4 then give_up() end
            local r = {}
            for i = 1, 4 do r[i] = opaque("transform" .. i, v) end
            return r
          elseif v.matrix or op == "/" and u.int and v.int then give_up() end
          local r = each2(function(c, d) return num2(op, c, d) end, u, v)
          r.int = u.int and v.int
          return r
        end
      end
    end
  end
  function expr()
    local c = binary(1)
    if not accept("?") then return c end
    local a = expr()
    expect(":")
    local b = expr()
    return function(env)
      local v = c(env)[1]
      if type(v) ~= "boolean" then give_up() end
      return (v and a or b)(env)
    end
  end
  local function store(env, target, v)
    local old = env[target.name] or give_up()
    if not target.idx then
      if #v ~= #old then give_up() end
      env[target.name] = v
    else
      if #v ~= #target.idx then give_up() end
      local r = {table.unpack(old)}
      for i, j in ipairs(target.idx) do if r[j] == nil then give_up() end r[j] = v[i] end
      env[target.name] = r
    end
  end
  local scope = {}  -- the names of the blocks around; hiding one of them is not followed
  function statement()
    local list = {}
    if accept(";") then return function() end end
    if peek_s() == "{" then p = p + 1 return block() end
    if accept("if") then
      expect("(")
      local c = expr()
      expect(")")
      local a = statement()
      local b = accept("else") and statement() or function() end
      return function(env)
        local v = c(env)[1]
        if type(v) ~= "boolean" then give_up() end
        return (v and a or b)(env)
      end
    end
    accept("const")
    local n = sizes[peek_s() or ""]
    if n and t[p + 1] and t[p + 1].kind == "id" then
      local ty = t[p].s
      p = p + 1
      if ty:find("^i") then give_up() end
      repeat
        local name = t[p] and t[p].kind == "id" and t[p].s or give_up()
        p = p + 1
        if scope[name] or st.varyings[name] or st.attributes[name] or st.uniforms[name] then give_up() end
        scope[name] = true
        local init = accept("=") and expr()
        list[#list + 1] = function(env)
          local v = init and init(env)
          if v and #v ~= n then give_up() end
          if not v then v = {} for i = 1, n do v[i] = "unset" .. i end end
          env[name] = v
        end
      until not accept(",")
      expect(";")
    else
      local _, target = postfix()
      local op = peek_s()
      p = p + 1
      if not target or op ~= "=" and op ~= "+=" and op ~= "-=" and op ~= "*=" and op ~= "/=" then give_up() end
      local e = expr()
      expect(";")
      list[1] = function(env)
        local v = e(env)
        if op ~= "=" then
          local old = env[target.name] or give_up()
          if target.idx then local r = {} for i, j in ipairs(target.idx) do r[i] = old[j] end old = r end
          v = each2(function(a, b) return num2(op:sub(1, 1), a, b) end, old, v)
        end
        store(env, target, v)
      end
    end
    return function(env) for _, f in ipairs(list) do f(env) end end
  end
  function block()
    local list, outer = {}, scope
    scope = setmetatable({}, {__index = outer})
    while not accept("}") do list[#list + 1] = statement() end
    scope = outer
    return function(env) for _, f in ipairs(list) do f(env) end end
  end

  local globals, main = {}, nil
  while t[p] do
    if t[p].s == "void" and t[p + 1] and t[p + 1].s == "main" then
      p = p + 2
      expect("(")
      accept("void")
      expect(")")
      expect("{")
      main = block()
    else globals[#globals + 1] = statement() end  -- a function of the mod's own gives up here
  end
  if not main then give_up() end
  return function(env)
    for _, f in ipairs(globals) do f(env) end
    main(env)
    return env
  end
end

-- -> function(values: the parameters one after another) -> true when the picture comes out unchanged; nil when the
-- shader can't be followed at all
function M.idle_test(sh)
  local ok, v, f, vmain, fmain = pcall(function()
    local v, f = read_stage(sh.vertex, false), read_stage(sh.fragment, true)
    return v, f, compile(v), compile(f)
  end)
  if not ok then return nil end
  local function unset(n) local r = {} for i = 1, n do r[i] = "unset" .. i end return r end
  local position = opaque("transform1", {"x", "y", "z", 1.0}):gsub("^transform1", "")
  local function run(values)
    -- the picture is drawn in white; RenderData and Scale are the same for the whole picture, but not known here
    local env = {Position = {"x", "y", "z"}, Color = {1.0, 1.0, 1.0, 1.0}, TexCoord = {"u", "v"},
      RenderData = {"width", "height", "pwidth", "pheight"}, Scale = {"scale"}, Transform = {matrix = true}, gl_Position = unset(4)}
    local at = 0
    for _, p in ipairs(sh.params) do
      local c = {}
      for i = 1, p.size do c[i] = (values[at + i] or 0) + 0.0 end
      env[p.name] = c
      at = at + p.size
    end
    for n, d in pairs(v.attributes) do
      local have = env[n]
      if not have or #have ~= sizes[d.type] then give_up() end
    end
    for n, d in pairs(v.varyings) do
      if d.array ~= "" or not sizes[d.type] then give_up() end
      env[n] = unset(sizes[d.type])
    end
    for n in pairs(v.uniforms) do if n ~= "Transform" and n ~= "Texture0" then give_up() end end
    vmain(env)
    for i = 1, 4 do if env.gl_Position[i] ~= "transform" .. i .. position then return false end end
    local out = f.out or "gl_FragColor"
    local fenv = {gl_FragCoord = {"px", "py", "pz", "pw"}, [out] = unset(4)}
    for n, d in pairs(f.uniforms) do
      if d.type ~= "sampler2D" then give_up() end
      fenv[n] = {sampler = true}
    end
    for n, d in pairs(f.varyings) do
      if not v.varyings[n] or v.varyings[n].type ~= d.type then give_up() end
      fenv[n] = env[n]
    end
    fmain(fenv)
    for i = 1, 4 do if fenv[out][i] ~= opaque("picture" .. i, {"u", "v"}) then return false end end
    return true
  end
  return function(values)
    local fine, r = pcall(run, values)
    return fine and r
  end
end

---------------------------------------------------------------- in the game
-- core.shader_add(name, vertex, fragment, names, sizes) hands a shader to src/shader.c, in the mods' order; without
-- sources the C side only runs its callback at its turn. test/test_shaders.lua loads this file without it
if not (core and core.shader_add) then return M end
local list = {}  -- by the number shader_add gave: {name, dir, params}
content_loaders[#content_loaders + 1] = function(dir)
  local mod = dir:match("([^/]+)/$") or dir
  for _, sub in ipairs({"content/", "content-dlc3/"}) do
    local xml = C.readfile(dir .. sub .. "shaders.xml")
    for _, sh in ipairs(xml and M.parse(xml) or {}) do
      local v, f, why
      if not M.passthrough(sh) then
        v, f = M.translate(sh)
        if not v then why = f; f = nil end
      end
      if why then core.error(mod .. ": shader " .. sh.name .. " is not drawn on Switch: " .. why) end
      local names, sizes = {}, {}
      for i, p in ipairs(sh.params) do names[i] = p.name; sizes[i] = p.size end
      local n = core.shader_add(mod .. ": " .. sh.name, v, f, names, sizes)
      if n then list[n] = {name = sh.name, dir = dir, params = sh.params, idle_test = v and M.idle_test(sh), last = {}} end
    end
  end
end
local set_mod_off = exports.SetModOff
exports.SetModOff = function(dir, off)
  set_mod_off(dir, off)
  for n, sh in pairs(list) do if sh.dir == dir then core.shader_enable(n, not off) end end
end
-- MC_GET_SHADER_PARAMS for shader n -> whether the shader changes nothing with what it has now, then its parameters one
-- after another, nil where the callback gave none (PC 0x871d30: a number for a float, a table of exactly that length
-- for a vector, or the vertices stay as they are)
exports.ShaderParams = function(n)
  local sh = list[n]
  local r
  if HasCallbacks(ModCallbacks.MC_GET_SHADER_PARAMS) then r = Run(ModCallbacks.MC_GET_SHADER_PARAMS, nil, sh.name) end
  local out, at, last, changed = {}, 0, sh.last, sh.idle == nil
  if type(r) ~= "table" then r = nil end
  for _, p in ipairs(sh.params) do
    local v = r and r[p.name]
    if p.size == 1 then v = {v}
    elseif type(v) ~= "table" or #v ~= p.size then v = nil end
    for i = 1, v and p.size or 0 do
      local x = tonumber(v[i])
      if x and x ~= last[at + i] then last[at + i] = x; changed = true end
    end
    at = at + p.size
  end
  if changed then sh.idle = sh.idle_test and sh.idle_test(last) or false end
  for i = 1, at do out[i] = last[i] end
  return sh.idle, table.unpack(out, 1, at)
end
-- until the game's drawing is hooked (or if it can't be) the callbacks run after the HUD, with nothing drawn
Isaac.AddPriorityCallback(internal_mod, ModCallbacks.MC_POST_RENDER, 9000, function()
  if core.shader_native() then return end
  for n, sh in ipairs(list) do
    if not mods_off[sh.dir] then exports.ShaderParams(n) end
  end
end)
return M
end)();
