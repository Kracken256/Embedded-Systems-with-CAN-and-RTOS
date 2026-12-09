-- ===========================================================================
--  book/filters/tables.lua
--
--  Pandoc derives LaTeX column widths from the *number of dashes* in a pipe
--  table's separator line. Hand-written markdown almost always gets this
--  slightly wrong, so narrow columns end up too narrow for their own header
--  ("Chapter", "Grade", "#") and TeX reports overfull boxes.
--
--  This filter measures the longest unbreakable token in every column and
--  widens any column that could not fit it, renormalising the rest. Only the
--  LaTeX writer is affected; HTML/EPUB keep their natural layout.
-- ===========================================================================

local CHAR_WIDTH = 0.0150   -- one character, as a fraction of the text width
local PADDING = 3           -- characters of slack per column
local MIN_FRACTION = 0.045  -- never narrower than about 15 pt

local function longest_token(rows, column)
  local longest = 0
  for _, row in ipairs(rows) do
    local cell = row.cells[column]
    if cell then
      -- A cell's contents are Blocks. Individual Str words may be broken across
      -- lines, but Code and Math runs are atomic for TeX, so measure them whole.
      pandoc.walk_block(pandoc.Div(cell.contents or {}), {
        Inline = function(el)
          local atomic = nil
          if el.t == "Math" then
            atomic = pandoc.utils.stringify(el)
          elseif el.t == "Code" then
            atomic = el.text
          elseif el.t == "Str" then
            for word in el.text:gmatch("%S+") do
              if #word > longest then longest = #word end
            end
          end
          if atomic and #atomic > longest then longest = #atomic end
        end,
      })
    end
  end
  return longest
end


local function all_rows(tbl)
  local rows = {}
  for _, row in ipairs(tbl.head.rows) do rows[#rows + 1] = row end
  for _, body in ipairs(tbl.bodies) do
    -- TableBody exposes head/body as plain lists of Row (not .rows)
    for _, row in ipairs(body.head or {}) do rows[#rows + 1] = row end
    for _, row in ipairs(body.body or {}) do rows[#rows + 1] = row end
  end
  return rows
end


function Table(tbl)
  if not FORMAT:match("latex") then return nil end

  local n = #tbl.colspecs
  if n == 0 then return nil end

  -- Bail out if pandoc did not assign widths at all (simple tables).
  local widths, any_width = {}, false
  for i = 1, n do
    local spec = tbl.colspecs[i]
    if type(spec[2]) == "number" then
      widths[i] = spec[2]
      any_width = true
    else
      widths[i] = 1 / n
    end
  end
  if not any_width then return nil end

  local rows = all_rows(tbl)
  local minimum, total_min = {}, 0
  for i = 1, n do
    local chars = longest_token(rows, i) + PADDING
    local frac = chars * CHAR_WIDTH
    if frac < MIN_FRACTION then frac = MIN_FRACTION end
    if frac > 0.6 then frac = 0.6 end
    minimum[i] = frac
    total_min = total_min + frac
  end

  -- If even the minimums do not fit, scale them all down and give up gracefully.
  if total_min >= 1 then
    for i = 1, n do minimum[i] = minimum[i] / total_min end
    for i = 1, n do
      tbl.colspecs[i] = { tbl.colspecs[i][1], minimum[i] }
    end
    return tbl
  end

  -- Otherwise allocate each column its minimum, then share what is left in
  -- proportion to how much slack the original widths had. Columns that are
  -- already at their minimum (long unbreakable tokens) are never squeezed
  -- further, and wide columns keep their intent.
  local slack, total_slack = {}, 0
  for i = 1, n do
    slack[i] = math.max(0, widths[i] - minimum[i])
    total_slack = total_slack + slack[i]
  end
  local remaining = 1 - total_min
  local final = {}
  for i = 1, n do
    if total_slack > 0 then
      final[i] = minimum[i] + remaining * (slack[i] / total_slack)
    else
      final[i] = minimum[i] + remaining / n
    end
  end

  for i = 1, n do
    tbl.colspecs[i] = { tbl.colspecs[i][1], final[i] }
  end
  return tbl
end

