-- ===========================================================================
--  book/filters/inlinecode.lua
--
--  Let long inline code wrap.
--
--  Pandoc emits an inline code span as a single \texttt{...}. TeX treats that
--  span as one unbreakable run, so a paragraph that names long identifiers
--  (noUncheckedIndexedAccess, undefined.toLowerCase(), countPrimesInRange(1, 1))
--  gives the line breaker nothing to work with and can overflow the measure —
--  the overfull-hbox warning build.sh reports. This filter opens a break
--  opportunity inside the span, after the punctuation that separates the words
--  of an expression and at camelCase word boundaries, and joins the pieces with
--  \allowbreak, so the line justifies again.
--
--  Each piece is escaped with pandoc's own LaTeX escaping, so every character
--  is written exactly as the ordinary writer would write it.
--
--  Only the LaTeX writer is affected; HTML/EPUB keep their ordinary <code>
--  spans. The filter must run *after* tables.lua, which measures the code runs
--  it sizes its columns around, and after marks.lua/unnumbered.lua, which
--  stringify headings for the running heads.
-- ===========================================================================

-- Characters after which inline code may break: the punctuation that separates
-- the words of an identifier or an expression. `-` is last so it stays literal.
local AFTER = "[%.%,%:%|%/%(%)%[%]%{%}%_%+%*%=%<%>%-]"

-- pandoc's escaping for a single code span, without the \texttt{...} wrapper.
-- Memoised, because the pieces repeat heavily (".", "(", " ", …) across a book.
local escaped = {}
local function escape(piece)
  local hit = escaped[piece]
  if hit then return hit end
  local tex = pandoc.write(
    pandoc.Pandoc({ pandoc.Plain({ pandoc.Code(piece) }) }), "latex")
  tex = tex:gsub("^%s*", ""):gsub("%s*$", "")
  tex = tex:gsub("^\\texttt{", "", 1):gsub("}$", "", 1)
  escaped[piece] = tex
  return tex
end

-- Split code into pieces that each end at a break opportunity.
local function split(text)
  local pieces, buf = {}, ""
  for ch in text:gmatch(".") do
    -- CamelCase: open a break before an upper-case letter that follows a
    -- lower-case one, so a long identifier wraps at its own word boundaries.
    if buf ~= "" and ch:match("%u") and buf:sub(-1):match("%l") then
      pieces[#pieces + 1] = buf
      buf = ""
    end
    buf = buf .. ch
    if ch:find(AFTER) then
      pieces[#pieces + 1] = buf
      buf = ""
    end
  end
  if buf ~= "" then pieces[#pieces + 1] = buf end
  return pieces
end

function Code(el)
  if not FORMAT:match("latex") then return nil end
  if el.text == "" then return nil end
  local pieces = split(el.text)
  if #pieces < 2 then return nil end        -- no break opportunity in this span

  local out = {}
  for _, piece in ipairs(pieces) do out[#out + 1] = escape(piece) end
  return pandoc.RawInline("latex",
    "\\texttt{" .. table.concat(out, "\\allowbreak{}") .. "}")
end
