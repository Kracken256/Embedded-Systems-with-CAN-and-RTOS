-- ===========================================================================
--  book/filters/include-listings.lua
--
--  Replaces a code block whose only content is
--
--      @@INCLUDE:path/to/file@@
--      @@EXCERPT:path/to/file:FIRST:LAST@@
--
--  with the contents of that file, or the inclusive 1-based line range from
--  it. The path is resolved relative to the directory Pandoc runs in, which
--  build.sh pins to the repository root.
--
--  EXCERPT keeps a chapter to the one structure, state machine, or function
--  the prose analyses. The lines still come from a file that compiles;
--  check_listings.py verifies the slice byte-for-byte against the source.
--  Use INCLUDE only when a complete file is genuinely the teaching unit.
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

local function read_source(path)
  local file, message = io.open(path, "r")
  if not file then
    error("include-listings: cannot open " .. path .. ": " .. tostring(message))
  end
  local content = file:read("*a")
  file:close()
  return content:gsub("\r\n", "\n")
end

local function source_lines(content)
  local lines = {}
  for line in content:gmatch("([^\n]*)\n") do
    lines[#lines + 1] = line
  end
  if content:sub(-1) ~= "\n" and content ~= "" then
    lines[#lines + 1] = content:match("([^\n]*)$")
  end
  return lines
end

function CodeBlock(el)
  local path = el.text:match("^@@INCLUDE:(.+)@@%s*$")
  if path then
    el.text = read_source(path):gsub("%s+$", "")
    el.classes = { language_for(path) }
    return el
  end

  local excerpt_path, first, last =
    el.text:match("^@@EXCERPT:([^:]+):(%d+):(%d+)@@%s*$")
  if not excerpt_path then
    return nil
  end

  local lines = source_lines(read_source(excerpt_path))
  first, last = tonumber(first), tonumber(last)
  if first < 1 or last < first or last > #lines then
    error(string.format(
      "include-listings: %s lines %d:%d outside 1:%d",
      excerpt_path, first, last, #lines))
  end

  el.text = table.concat(lines, "\n", first, last):gsub("%s+$", "")
  el.classes = { language_for(excerpt_path) }
  return el
end