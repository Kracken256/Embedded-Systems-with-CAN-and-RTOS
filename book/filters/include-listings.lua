-- ===========================================================================
--  book/filters/include-listings.lua
--
--  Replaces a code block whose only content is
--
--      @@INCLUDE:path/to/file@@
--
--  with the contents of that file. The path is resolved relative to the
--  directory Pandoc runs in, which build.sh pins to the repository root.
--
--  This keeps every production listing in the book sourced from a file that
--  compiles, instead of a copy that can drift from the tree.
-- ===========================================================================

local languages = {
  cpp = "cpp",
  hpp = "cpp",
  cc = "cpp",
  cxx = "cpp",
  c = "c",
  h = "c",
  ld = "text",
  lua = "lua",
  py = "python",
  sh = "bash",
  md = "markdown",
}

local function language_for(path)
  local extension = path:match("%.([%w]+)$")
  return languages[extension] or "text"
end

function CodeBlock(el)
  local path = el.text:match("^@@INCLUDE:(.+)@@%s*$")
  if not path then
    return nil
  end

  local file, message = io.open(path, "r")
  if not file then
    error("include-listings: cannot open " .. path .. ": " .. tostring(message))
  end
  local content = file:read("*a")
  file:close()

  el.text = content:gsub("%s+$", "")
  el.classes = { language_for(path) }
  return el
end