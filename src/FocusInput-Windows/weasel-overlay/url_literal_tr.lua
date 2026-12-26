-- 网址段只有一条候选，文本和预编辑都是原始输入。

local function translator(input, seg, env)
  if not seg:has_tag("url_raw") then
    return
  end
  local cand = Candidate("url", seg.start, seg._end, input, "")
  cand.preedit = input
  yield(cand)
end

return { func = translator }
