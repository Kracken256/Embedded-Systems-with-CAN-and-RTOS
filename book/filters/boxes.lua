-- ===========================================================================
--  book/filters/boxes.lua
--
--  Maps fenced divs onto the designed callout environments defined in
--  book/styles/preamble.tex (LaTeX/PDF output) and onto CSS classes
--  (HTML/EPUB output).
--
--  Markdown usage
--  --------------
--      ::: {.designcard title="Timing invariant"}
--      The ISR never blocks, and the task it wakes runs before the next
--      deadline.
--      :::
--
--  Supported classes: designcard, patterncard, insight, pitfall, practice,
--  solution, note, checkpoint, budget, complexity, partintro, draftnote
-- ===========================================================================

local boxes = {
  -- The two names are deliberate: `designcard` is the vocabulary this book
  -- uses, and `patterncard` keeps the underlying environment's older name
  -- working in any paragraph carried over from the companion volume.
  designcard  = { latex = "patterncard", title = "Design invariant" },
  patterncard = { latex = "patterncard", title = "Design invariant" },
  insight     = { latex = "insight",     title = "Key insight" },
  pitfall     = { latex = "pitfall",     title = "Pitfall" },
  practice    = { latex = "practice",    title = "Practice" },
  solution    = { latex = "solution",    title = "Solution" },
  note        = { latex = "notebox",     title = "Note" },
  checkpoint  = { latex = "checkpoint",  title = "Checkpoint" },
  budget      = { latex = "complexity",  title = "Resource budget" },
  complexity  = { latex = "complexity",  title = "Resource budget" },
  partintro   = { latex = "partintro",   title = "About this part" },
  draftnote   = { latex = "draftnote",   title = nil },
}

-- Escape a short inline string for use in LaTeX (box titles, TOC entries).
local function latex_escape(text)
  local map = {
    ["\\"] = "\\textbackslash{}", ["{"] = "\\{", ["}"] = "\\}",
    ["$"] = "\\$", ["&"] = "\\&", ["#"] = "\\#", ["%"] = "\\%",
    ["_"] = "\\_", ["^"] = "\\textasciicircum{}", ["~"] = "\\textasciitilde{}",
  }
  return (text:gsub("[\\{}$&#%%_^~]", map))
end

local function inline_to_latex(inlines)
  local doc = pandoc.Pandoc({ pandoc.Plain(inlines) })
  local tex = pandoc.write(doc, "latex")
  return (tex:gsub("%s+$", ""))
end

local function classify(el)
  for _, class in ipairs(el.classes) do
    if boxes[class] then return class end
  end
  return nil
end

function Div(el)
  -- The chapter strapline is a layout environment, not a callout, so it is
  -- handled before the callout table is consulted.
  if el.classes:includes("chaptermeta") then
    if FORMAT:match("latex") then
      local out = { pandoc.RawBlock("latex", "\\begin{chaptermeta}") }
      for _, block in ipairs(el.content) do table.insert(out, block) end
      table.insert(out, pandoc.RawBlock("latex", "\\end{chaptermeta}"))
      return out
    end
    return el
  end

  local class = classify(el)
  if not class then return nil end

  local spec = boxes[class]
  local title = el.attributes.title or spec.title

  if FORMAT:match("latex") then
    local out = {}
    if title and title ~= "" then
      local rendered = inline_to_latex(pandoc.read(title).blocks[1].content)
      -- The title is passed as the callout's optional argument, so a bare `]`
      -- would close it early: `title="Window $[1, N]$"` would break the build.
      -- Braces are transparent in the optional argument, so wrapping the title
      -- hides any bracket inside it.
      if rendered:find("]", 1, true) then rendered = "{" .. rendered .. "}" end
      table.insert(out, pandoc.RawBlock("latex",
        "\\begin{" .. spec.latex .. "}[" .. rendered .. "]"))
    else
      table.insert(out, pandoc.RawBlock("latex", "\\begin{" .. spec.latex .. "}"))
    end
    for _, block in ipairs(el.content) do table.insert(out, block) end
    table.insert(out, pandoc.RawBlock("latex", "\\end{" .. spec.latex .. "}"))
    return out
  end

  -- HTML / EPUB: keep the div, tag it for CSS, and render the title as a
  -- first paragraph so the stylesheet can style it.
  el.classes = { "bkbox", class }
  if title and title ~= "" then
    local first = pandoc.Para({ pandoc.Strong(pandoc.read(title).blocks[1].content) })
    table.insert(el.content, 1, first)
  end
  return el
end