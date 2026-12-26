-- Text in LÖVE, its fast way: a Text object for each paragraph, laid out where the paragraph changes and drawn from its
-- own buffer.
local LENGTH, LOAD_SECONDS = 500, 6
local WORDS = {}
for word in ([[
the engine draws a page of text again in every frame and each line breaks where its words no longer
fit so that old river stone light under quiet morning garden window travel between mountain summer
little yellow lantern harbour winter silver branches remember distance machine number measure
carefully with from over paper letters sentence paragraph because nothing stays same for long enough
here
]]):gmatch("%a+") do WORDS[#WORDS + 1] = word end

local state = 1
local function random()
  state = state * 16807 % 2147483647
  return state / 2147483647
end

-- The paragraphs of ../paragraph.h.
local function make_paragraph(i)
  local p = { r = 0.6 + 0.4 * random(), g = 0.6 + 0.4 * random(), b = 0.6 + 0.4 * random() }
  p.head = ("Paragraph %04d has been drawn "):format(i + 1)
  local rest, length = { " times." }, #p.head + 13
  while length < LENGTH - 1 do
    local word = WORDS[math.floor(random() * 64) + 1]
    rest[#rest + 1] = word
    length = length + 1 + #word
  end
  p.tail = table.concat(rest, " "):sub(1, LENGTH - 1 - #p.head - 6) .. "."
  local shift = math.floor(i / 20) % 8 * 2
  p.x = i % 4 * 480 + 4 + shift
  p.y = math.floor(i / 4) % 5 * 216 + 4 + shift
  return p
end

local function page_offset(shown)
  local at = shown % 200
  return at < 100 and at or 200 - at
end

local font
local paragraphs = {}
local shown, is_still = 0, false

local function resize(wanted)
  for i = #paragraphs, wanted + 1, -1 do paragraphs[i] = nil end
  for i = #paragraphs + 1, wanted do
    local p = make_paragraph(i - 1)
    p.text = love.graphics.newText(font)
    p.text:setf(p.head .. "000000" .. p.tail, 472, "left")
    paragraphs[i] = p
  end
end

-- The clock of a run (../../clock.h).
local times, start, last
local function clock(now)
  if times and not start then
    start, last = now, now
    return
  end
  if times then
    times[#times + 1] = ("%.4f"):format((now - last) * 1000)
    last = now
    if now - start < LOAD_SECONDS then return end
  end
  io.stdout:write("BENCH ", table.concat(times or {}, ","), "\n")
  io.stdout:flush()
  times, start = {}, nil
  return tonumber(io.read("*l") or 0)
end


function love.load()
  font = love.graphics.newFont("font.ttf", 15)
  font:setLineHeight(19 / font:getHeight())
  love.graphics.setFont(font)
end

function love.update()
  local wanted = clock(love.timer.getTime())
  if wanted == 0 then love.event.quit() end
  if wanted then
    resize(math.floor(wanted / LENGTH))
    is_still, shown = wanted % LENGTH ~= 0, 0
  end
  shown = shown + 1
  if is_still then return end
  local number = ("%06d"):format(shown)
  for i = 1, #paragraphs do
    local p = paragraphs[i]
    p.text:setf(p.head .. number .. p.tail, 472, "left")
  end
end

function love.draw()
  local up = is_still and page_offset(shown) or 0
  for i = 1, #paragraphs do
    local p = paragraphs[i]
    love.graphics.setColor(p.r, p.g, p.b)
    love.graphics.draw(p.text, p.x, p.y - up)
  end
end

-- LÖVE's own loop without its sleep of 1 ms a frame.
function love.run()
  love.load()
  love.timer.step()
  return function()
    love.event.pump()
    for name, a, b, c, d, e, f in love.event.poll() do
      if name == "quit" then return a or 0 end
      love.handlers[name](a, b, c, d, e, f)
    end
    love.update(love.timer.step())
    love.graphics.origin()
    love.graphics.clear(love.graphics.getBackgroundColor())
    love.draw()
    love.graphics.present()
  end
end
