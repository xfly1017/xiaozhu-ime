-- 未上屏的纯拼音遇到句点时，不选中文、不输出句号，
-- 把句点留在原始输入里，方便继续键入网址。
-- 空组合的句点仍交给后面的标点处理器，输出「。」。
-- 退格删回句点之前，拼音候选会按 librime 自己的输入串恢复。

local function url_char(key)
  if key:release() or key:ctrl() or key:alt() then return nil end
  local code = key.keycode
  if code >= 48 and code <= 57 then return string.char(code) end
  if code >= 65 and code <= 90 then return string.char(code) end
  if code >= 97 and code <= 122 then return string.char(code) end
  if code == 45 or code == 47 or code == 58 or code == 63 or code == 61 or code == 38 or
      code == 37 or code == 43 or code == 95 or code == 126 then
    return string.char(code)
  end
  return nil
end

local function processor(key, env)
  if key:release() then return 2 end
  local context = env.engine.context
  local input = context.input or ""
  if input:find(".", 1, true) then
    local repr = key:repr()
    if repr == "Return" or repr == "space" then
      env.engine:commit_text(input)
      context:clear()
      return 1
    end
    if repr == "BackSpace" or repr == "Escape" then return 2 end
    local ch = url_char(key)
    if ch then
      context:push_input(ch)
      return 1
    end
    return 2
  end
  if key:repr() == "period" and input:match("^[a-z]+$") then
    context:push_input(".")
    return 1
  end
  return 2
end

return { func = processor }
