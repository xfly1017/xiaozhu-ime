-- 一旦原始输入里出现句点，整段交给网址，不再按拼音和标点切开。
-- 这样预编辑保持 xiaomi.com，而不会变成「小米。」。

local function segmentor(segmentation, env)
  local input = segmentation.input or ""
  if not input:match("^%a+%.[%w%._~:/?#@!$&'()*+,;=%-]*$") then
    return true
  end
  local seg = Segment(0, #input)
  seg.tags = Set({ "url_raw" })
  segmentation:add_segment(seg)
  return false
end

return { func = segmentor }
