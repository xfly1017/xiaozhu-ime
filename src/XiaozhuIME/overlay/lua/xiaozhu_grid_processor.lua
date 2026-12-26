-- 小住多排候选：按键处理器。注册为 lua_processor@*xiaozhu_grid_processor，
-- 必须排在 navigator / selector 之前（拦截方向键、翻页键、数字选词）。
local core = require('xiaozhu_grid_core')

local processor = {}

local function digit_of(repr)
  if not repr then return nil end
  local d = repr:match('^[1-9]$')
  if d then return tonumber(d) end
  d = repr:match('^KP_([1-9])$')
  if d then return tonumber(d) end
  return nil
end

function processor.func(key, env)
  local ctx = env.engine.context
  if key:release() then return 2 end

  -- 输入串变化：候选集合已变，页码归零并收起；这一步在任何按键处理之前。
  -- 注意：选词后 ctx.input 变空也会走这里完成收起，不需要在选词前复位。
  core.sync_input(ctx)

  if ctx.input == "" or not ctx:has_menu() then return 2 end

  local repr = key:repr() or ""
  -- 组合键放行，不干扰 Ctrl/Alt/Shift + 方向键等原生编辑行为。
  if repr:find("+", 1, true) then return 2 end

  if repr == "Down" then
    if not core.grid_open(ctx) then
      core.grid_open_reset(ctx)     -- 首次 ↓：展开 4x9 并回第 1 页
      return 1
    end
    -- 已展开的 ↓ 由 C++ 补丁处理跨行；越界（末行）才到这里 → 下一屏。
    if core.has_more(ctx) then core.page_set(ctx, core.page_get(ctx) + 1) end
    return 1
  end

  if repr == "Up" then
    if core.grid_open(ctx) then
      -- C++ 补丁在首行按 ↑ 时越界放行到这里：
      -- 非首页先退一页，首页才收起（不会提交/取消组字）。
      local p = core.page_get(ctx)
      if p > 0 then core.page_set(ctx, p - 1)
      else core.grid_close_reset(ctx) end
      return 1
    end
    return 2
  end

  if repr == "Next" or repr == "Page_Down" then
    if not core.grid_open(ctx) then
      core.grid_open_reset(ctx)     -- 未展开时 PgDn 进入多排浏览，停在第 1 屏
      return 1
    end
    if core.has_more(ctx) then core.page_set(ctx, core.page_get(ctx) + 1) end
    return 1
  end

  if repr == "Prior" or repr == "Page_Up" then
    if core.grid_open(ctx) then
      local p = core.page_get(ctx)
      if p > 0 then core.page_set(ctx, p - 1) end
      return 1                    -- 首页继续 PgUp：保持首页，不提交、不取消
    end
    return 2
  end

  if repr == "Left" or repr == "Right" then
    -- 展开态的行内移动由 C++ 补丁完成；越界时也吞掉，避免破坏拼音光标。
    return core.grid_open(ctx) and 1 or 2
  end

  -- 展开态的数字键：按活动行真实索引选词，而不是只改视觉编号。
  -- 选词前绝不复位 grid / page：那会改变引擎实际候选，造成"1 选到上一行"。
  if core.grid_open(ctx) then
    local digit = digit_of(repr)
    if digit then
      core.select_digit(ctx, digit)
      return 1
    end
    -- 空格提交当前高亮候选；Enter 提交原始拼音；Esc 取消组字。
    -- 三者都必须在当前展开状态下交给引擎处理，不做预先复位。
    if repr == "space" or repr == "Return" or repr == "Escape" then
      return 2
    end
    -- 其余键（继续输入拼音/标点）先收起，再放行，保证新输入从单排开始。
    core.grid_close_reset(ctx)
  end

  return 2
end

return processor
