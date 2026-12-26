-- 小住多排候选：候选窗口切片。注册为 lua_filter@*xiaozhu_grid_filter，
-- 放在 filters 链末尾（uniquifier 之后），拿到最终候选序列再切片。
local core = require('xiaozhu_grid_core')

local filter = {}

-- 单次遍历同时收集「当前窗口」和「第一窗口」（仅用于陈旧页码的兜底），
-- 不假设 input:iter() 可以重复消费。只多读 1 个候选来判断是否还有下一屏。
local function windows(input, start, lim)
  local cur, first = {}, {}
  local n = 0
  local stop_at = start + lim + 1
  if stop_at < lim + 1 then stop_at = lim + 1 end
  for cand in input:iter() do
    n = n + 1
    if n <= lim then first[#first + 1] = cand end
    if n > start and n <= start + lim then cur[#cur + 1] = cand end
    if n == stop_at then break end
  end
  return cur, first, n
end

function filter.func(input, env)
  local ctx = env.engine.context
  local opened = core.grid_open(ctx)
  local lim = opened and core.PAGE_SIZE or core.GRID_COLS
  local page = opened and core.page_get(ctx) or 0
  local start = page * lim

  local cur, first, n = windows(input, start, lim)

  if n == 0 then
    -- 无候选：复位页码与"还有下一屏"标记。
    core.page_set(ctx, 0)
    core.set_more(ctx, false)
  elseif #cur == 0 and page > 0 then
    -- 陈旧页码（输入变化但 processor 尚未同步）的兜底：回第 1 屏，不留空白窗口。
    -- 正常翻页不会到这里：processor 用 set_more 阻止越过末页。
    core.page_set(ctx, 0)
    core.set_more(ctx, n > lim)
    cur = first
  else
    -- 多读到第 lim+1 个 => 后面还有候选；否则当前就是末屏，processor 不再下翻。
    core.set_more(ctx, n >= start + lim + 1)
  end

  for _, c in ipairs(cur) do yield(c) end
end

return filter
