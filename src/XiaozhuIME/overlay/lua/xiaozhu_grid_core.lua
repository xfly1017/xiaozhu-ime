-- 小住多排候选：共享状态与工具函数（processor 与 filter 各自 require 一份）。
-- 配合 Weasel C++ 补丁：C++ 负责画 4x9 网格、方向键跨行、当前行数字编号；
-- 这里负责展开/收起状态、页码、一屏候选数、按活动行映射数字选词。
-- 移植自 weasel-vmenu 实测经验（GPL v3），已剥离全部 v 菜单功能。

local M = {}

local GRID_COLS = 9
local GRID_ROWS = 4
M.PAGE_SIZE = GRID_COLS * GRID_ROWS   -- 36
M.GRID_COLS = GRID_COLS
M.GRID_ROWS = GRID_ROWS

local OPT_GRID = "xiaozhu_grid"
local PROP_PAGE = "xiaozhu_grid_page"
local PROP_MORE = "xiaozhu_grid_more"
local PROP_INPUT = "xiaozhu_grid_input"
-- 翻页用的"触发重译"开关：property 变化不会重新走一遍 filters，
-- 只改 PROP_PAGE 的话候选窗口不会变（实测翻页无效）。
-- 每次翻页翻转这个 option，借 option 变化的通知强制重新翻译一次，
-- 让 filter 用新页码重新切片。它本身不参与任何逻辑。
local OPT_TICK = "xiaozhu_grid_tick"

-- 页码存成字符串 property，不再用一组布尔 option，故没有固定 MAX_PAGE。
-- property 变化不触发重新翻译（option 才会），翻页成本更低。
function M.page_get(ctx)
  local ok, v = pcall(function() return ctx:get_property(PROP_PAGE) end)
  local n = tonumber(ok and v or "0") or 0
  if n < 0 then n = 0 end
  return math.floor(n)
end

function M.page_set(ctx, n)
  n = tonumber(n) or 0
  if n < 0 then n = 0 end
  n = math.floor(n)
  if M.page_get(ctx) == n then return end
  pcall(function() ctx:set_property(PROP_PAGE, tostring(n)) end)
  -- 强制重新翻译，否则候选窗口仍是上一页（property 不触发 filters）。
  local ok, cur = pcall(function() return ctx:get_option(OPT_TICK) end)
  pcall(function() ctx:set_option(OPT_TICK, not (ok and cur)) end)
end

-- filter 在每次渲染时写入：当前窗口之后是否还有候选。
-- processor 用它阻止越过末页，避免末页空白与回卷。
function M.set_more(ctx, more)
  local s = more and "1" or "0"
  local ok, v = pcall(function() return ctx:get_property(PROP_MORE) end)
  if ok and v == s then return end
  pcall(function() ctx:set_property(PROP_MORE, s) end)
end

function M.has_more(ctx)
  local ok, v = pcall(function() return ctx:get_property(PROP_MORE) end)
  return ok and v == "1"
end

function M.grid_open(ctx)
  local ok, v = pcall(function() return ctx:get_option(OPT_GRID) end)
  return (ok and v) and true or false
end

function M.grid_set(ctx, open)
  open = open and true or false
  if M.grid_open(ctx) == open then return end
  pcall(function() ctx:set_option(OPT_GRID, open) end)
end

-- 展开/收起都先复位页码再写 grid option，避免中间帧跳变（vmenu 实测顺序）。
function M.grid_open_reset(ctx)
  M.page_set(ctx, 0)
  M.grid_set(ctx, true)
end

function M.grid_close_reset(ctx)
  M.page_set(ctx, 0)
  M.set_more(ctx, false)
  M.grid_set(ctx, false)
end

-- 输入串变化 => 候选集合已变，页码必须归零并收起展开态。
-- 用 property 记住上一次输入；避免"展开后输入新拼音出现旧候选/旧页码"。
function M.sync_input(ctx)
  local cur = ctx.input or ""
  local ok, prev = pcall(function() return ctx:get_property(PROP_INPUT) end)
  if not ok then prev = nil end
  if prev == cur then return false end
  pcall(function() ctx:set_property(PROP_INPUT, cur) end)
  M.grid_close_reset(ctx)
  return true
end

-- librime-lua 暴露的路径：ctx.composition:back().selected_index 是当前高亮候选
-- 在当前可见页内的 0 基下标；menu:candidate_count() 是 filter 之后可见候选数。
local function current_segment(ctx)
  local ok, seg = pcall(function()
    local comp = ctx.composition
    return comp and comp:back() or nil
  end)
  if ok then return seg end
  return nil
end

function M.active_index(ctx)
  local seg = current_segment(ctx)
  local ok, idx = pcall(function() return seg and seg.selected_index or 0 end)
  if ok and type(idx) == "number" then return math.floor(idx) end
  return 0
end

function M.visible_count(ctx)
  local seg = current_segment(ctx)
  local ok, n = pcall(function()
    local menu = seg and seg.menu
    return menu and menu:candidate_count() or 0
  end)
  if ok and type(n) == "number" then return math.floor(n) end
  return 0
end

-- 数字键必须选"当前活动行"的对应候选。
-- C++ 补丁只把 1-9 画在高亮行（视觉编号），原生 selector 的 1-9 仍指向整页前 9 项，
-- 因此这里要用 0 基真实索引 ctx:select(index) 完成选择，不能让两者错位。
function M.select_digit(ctx, digit)
  local idx = M.active_index(ctx)
  local row = math.floor(idx / GRID_COLS)
  local target = row * GRID_COLS + (digit - 1)
  local count = M.visible_count(ctx)
  if count <= 0 or target < 0 or target >= count then return false end
  local ok = pcall(function() ctx:select(target) end)
  return ok and true or false
end

return M
