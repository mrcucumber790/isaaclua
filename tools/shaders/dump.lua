-- for check.py: every shader of an xml through src/shaders.lua, fields split by \1 and \2
local file, xml = ...
local M = load((readfile(file):gsub("^(.-)\n;%(function", "%1\nreturn (function")))()
for _, sh in ipairs(M.parse(readfile(xml))) do
  local params = {}
  for i, p in ipairs(sh.params) do params[i] = p.name .. ":" .. p.size end
  local v, f = M.translate(sh)
  local out = {sh.name, table.concat(params, ","), tostring(M.passthrough(sh)), v and "" or f}
  if v then out[5], out[6], out[7], out[8] = v, f, sh.vertex, sh.fragment end
  -- whether all zeros and whether some other values leave the picture alone
  local idle, n = M.idle_test(sh), 0
  for _, p in ipairs(sh.params) do n = n + p.size end
  local zero, some = {}, {}
  for i = 1, n do zero[i], some[i] = 0, (i * 0.37 + 0.11) % 1 end
  if v then out[9] = idle and (idle(zero) and "1" or "0") .. (idle(some) and "1" or "0") or "unknown" end
  print("\1" .. table.concat(out, "\2"))
end
