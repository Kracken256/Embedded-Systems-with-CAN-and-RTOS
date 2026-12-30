-- ===========================================================================
--  book/filters/unnumbered.lua
--
--  Used only when rendering the *front matter* to LaTeX. Front matter
--  headings must be unnumbered ("Preface", not "Chapter 7") yet still appear
--  in the table of contents and set the running heads.
--
--  In HTML/EPUB output headings are left exactly as they are.
-- ===========================================================================

local commands = { "chapter", "section", "subsection", "subsubsection" }

local function inline_to_latex(inlines)
  local doc = pandoc.Pandoc({ pandoc.Plain(inlines) })
  local tex = pandoc.write(doc, "latex")
  return (tex:gsub("%s+$", ""))
end

function Header(el)
  if not FORMAT:match("latex") then return nil end

  local command = commands[el.level]
  if not command then return nil end

  local rendered = inline_to_latex(el.content)
  local out = {}

  if el.identifier and el.identifier ~= "" then
    table.insert(out, pandoc.RawBlock("latex", "\\hypertarget{" .. el.identifier .. "}{}"))
  end
  if el.level == 1 then
    table.insert(out, pandoc.RawBlock("latex", "\\bkchapterstar{" .. rendered .. "}"))
  else
    table.insert(out, pandoc.RawBlock("latex", "\\" .. command .. "*{" .. rendered .. "}"))
  end

  if el.level == 1 then
    table.insert(out, pandoc.RawBlock("latex",
      "\\addcontentsline{toc}{chapter}{" .. rendered .. "}"))
    table.insert(out, pandoc.RawBlock("latex",
      "\\markboth{" .. rendered .. "}{" .. rendered .. "}"))
  end

  return out
end
