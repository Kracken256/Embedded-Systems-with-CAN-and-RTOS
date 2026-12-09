-- ===========================================================================
--  book/filters/marks.lua
--
--  Heading classes understood by this filter:
--
--    {.unnumbered}  pandoc already renders these as \chapter* / \section* and
--                   adds them to the contents, but a starred heading leaves the
--                   running heads untouched. This filter also emits \markboth,
--                   so an unnumbered chapter (Glossary, Further Reading, About
--                   the Author) stops inheriting the previous chapter's name.
-- ===========================================================================

local function inline_to_latex(inlines)
  local doc = pandoc.Pandoc({ pandoc.Plain(inlines) })
  return (pandoc.write(doc, "latex"):gsub("%s+$", ""))
end

function Header(el)
  if not FORMAT:match("latex") then return nil end
  if not el.classes:includes("unnumbered") then return nil end
  if el.level > 2 then return nil end

  local rendered = inline_to_latex(el.content)
  return {
    el,
    pandoc.RawBlock("latex", "\\markboth{" .. rendered .. "}{" .. rendered .. "}"),
  }
end
