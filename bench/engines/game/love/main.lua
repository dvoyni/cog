-- The small game in LÖVE: a SpriteBatch for each layer of tiles, as its docs' tile-based scrolling has it, two
-- ParticleSystems for each person, and table.sort for their order.
local TILE, COLUMNS, ROWS, PARTICLES, SLOTS, LABELS = 32, 64, 38, 20, 40, 20
local STEP, LOAD_SECONDS = 1 / 60, 6

local state = 1
local function random()
  state = state * 16807 % 2147483647
  return state / 2147483647
end

-- The rules of ../game.h.
local ground, above = {}, {}
for row = 0, ROWS - 1 do
  ground[row], above[row] = {}, {}
  for column = 0, COLUMNS - 1 do
    ground[row][column] = math.floor(random() * 4)
    local is_wall = random() < 0.08 or row == 0 or row == ROWS - 1 or column == 0 or column == COLUMNS - 1
    above[row][column] = (is_wall and 8 or 4) + math.floor(random() * 4)
  end
end
local function is_wall_at(x, y) return above[math.floor(y / TILE)][math.floor(x / TILE)] >= 8 end

local function make_person(i)
  local column, row
  repeat
    column = 1 + math.floor(random() * (COLUMNS - 2))
    row = 1 + math.floor(random() * (ROWS - 2))
  until above[row][column] < 8
  local p = { x = column * TILE + 8 + random() * 16, y = row * TILE + 8 + random() * 16, look = i % 4 + 1 }
  p.direction = math.floor(random() * 4)
  p.speed = 40 + 60 * random()
  p.walked = random() * 8
  return p
end

local DX, DY = { [0] = 0, 0, -1, 1 }, { [0] = 1, -1, 0, 0 }
local BACK = { [0] = 1, 0, 3, 2 }
local function step_person(p)
  local dx, dy = DX[p.direction], DY[p.direction]
  p.x = p.x + dx * p.speed * STEP
  p.y = p.y + dy * p.speed * STEP
  if is_wall_at(p.x + dx * 14, p.y + dy * 14) then p.direction = BACK[p.direction] end
  p.walked = (p.walked + 10 * STEP) % 8
end

local function camera(shown)
  return math.floor(64.5 + 64 * math.sin(shown * 0.01)), math.floor(68.5 + 68 * math.sin(shown * 0.013))
end
local function bar_level(bar, shown) return 0.5 + 0.5 * math.sin(shown * 0.02 + bar * 2) end

local BARS = { "Health", "Mana", "Stamina" }
local STILL = { [7] = "Level 7 ranger", [8] = "Find the old lantern", [9] = "Inventory" }
local function write_label(label, shown, people)
  if label < 3 then return ("%s %3d/100"):format(BARS[label + 1], math.floor(100 * bar_level(label, shown))) end
  if label == 3 then return ("Frame %06d"):format(shown) end
  if label == 4 then return ("Camera %3d, %3d"):format(camera(shown)) end
  if label == 5 then return ("Gold %05d"):format(1000 + math.floor(shown / 10)) end
  if label == 6 then return "People " .. people end
  return STILL[label] or tostring((label - 9) % 10)
end
local function place_label(label)
  if label < 3 then return 24, 16 + label * 28 end
  if label < 9 then return 1700, 16 + (label - 3) * 22 end
  if label == 9 then return 702, 838 end
  return 702 + (label - 10) * 52 + 5, 861
end

local layers, looks, frames, hud, hud_quads = {}, {}, {}, nil, {}
local puffs, sparks
local people = {}
local shown = 0

local function resize(wanted)
  local kept = {}
  table.sort(people, function(a, b) return a.i < b.i end)
  for i = 1, math.min(wanted, #people) do kept[i] = people[i] end
  people = kept
  for i = #people + 1, wanted do
    local p = make_person(i - 1)
    p.i = i
    p.puffs, p.sparks = puffs:clone(), sparks:clone()
    p.puffs:start()
    p.sparks:start()
    people[i] = p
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
  local tiles = love.graphics.newImage("tiles.png")
  local tile_quads = {}
  for i = 0, 11 do tile_quads[i] = love.graphics.newQuad(0, i * TILE, TILE, TILE, tiles) end
  for i, map in ipairs({ ground, above }) do
    layers[i] = love.graphics.newSpriteBatch(tiles, COLUMNS * ROWS, "static")
    for row = 0, ROWS - 1 do
      for column = 0, COLUMNS - 1 do layers[i]:add(tile_quads[map[row][column]], column * TILE, row * TILE) end
    end
  end
  for i = 1, 4 do looks[i] = love.graphics.newImage("people" .. i - 1 .. ".png") end
  for direction = 0, 3 do
    frames[direction] = {}
    for i = 0, 7 do frames[direction][i] = love.graphics.newQuad(i * 32, direction * 32, 32, 32, looks[1]) end
  end

  local particles = love.graphics.newImage("particles.png")
  puffs = love.graphics.newParticleSystem(particles, PARTICLES)
  puffs:setQuads(love.graphics.newQuad(0, 0, 16, 16, particles))
  puffs:setParticleLifetime(1)
  puffs:setEmissionRate(PARTICLES)
  puffs:setEmissionArea("uniform", 6, 0)
  puffs:setDirection(-math.pi / 2)
  puffs:setSpread(math.pi / 6)
  puffs:setSpeed(20, 40)
  puffs:setSizes(1, 2)
  puffs:setColors(0.8, 0.8, 0.85, 0.6, 0.8, 0.8, 0.85, 0)
  sparks = love.graphics.newParticleSystem(particles, PARTICLES)
  sparks:setQuads(love.graphics.newQuad(16, 0, 16, 16, particles))
  sparks:setParticleLifetime(1)
  sparks:setEmissionRate(PARTICLES)
  sparks:setEmissionArea("uniform", 8, 0)
  sparks:setSpread(2 * math.pi)
  sparks:setSpeed(20, 80)
  sparks:setSizes(0.5)
  sparks:setColors(1, 0.6, 0.2, 1, 1, 0.6, 0.2, 0)

  hud = love.graphics.newImage("hud.png")
  hud_quads.bar = love.graphics.newQuad(0, 0, 256, 20, hud)
  hud_quads.fill = love.graphics.newQuad(0, 24, 256, 20, hud)
  hud_quads.slot = love.graphics.newQuad(0, 48, 48, 48, hud)
  for i = 0, 7 do hud_quads[i] = love.graphics.newQuad(i * 32, 96, 32, 32, hud) end
  love.graphics.setFont(love.graphics.newFont("font.ttf", 15))
end

local function is_higher(a, b) return a.y < b.y end

function love.update()
  local wanted = clock(love.timer.getTime())
  if wanted == 0 then love.event.quit() end
  if wanted then resize(wanted) end
  shown = shown + 1
  for i = 1, #people do
    local p = people[i]
    step_person(p)
    p.puffs:moveTo(p.x, p.y + 12)
    p.puffs:update(STEP)
    p.sparks:moveTo(p.x, p.y - 4)
    p.sparks:update(STEP)
  end
  table.sort(people, is_higher)
end

local function draw_hud()
  local graphics = love.graphics
  local colors = {
		{ 214 / 255, 64 / 255, 64 / 255 }, { 70 / 255, 120 / 255, 224 / 255 }, { 224 / 255, 178 / 255, 64 / 255 },
	}
  for i = 0, 2 do
    graphics.draw(hud, hud_quads.bar, 16, 16 + i * 28)
    hud_quads.fill:setViewport(0, 24, math.floor(256 * bar_level(i, shown) + 0.5), 20)
    graphics.setColor(colors[i + 1])
    graphics.draw(hud, hud_quads.fill, 16, 16 + i * 28)
    graphics.setColor(1, 1, 1)
  end
  for i = 0, SLOTS - 1 do
    local x, y = 702 + i % 10 * 52, 860 + math.floor(i / 10) * 52
    graphics.draw(hud, hud_quads.slot, x, y)
    graphics.draw(hud, hud_quads[i % 8], x + 8, y + 8)
  end
  graphics.setColor(238 / 255, 232 / 255, 213 / 255)
  for i = 0, LABELS - 1 do graphics.print(write_label(i, shown, #people), place_label(i)) end
  graphics.setColor(1, 1, 1)
end

function love.draw()
  local graphics = love.graphics
  local x, y = camera(shown)
  graphics.push()
  graphics.translate(-x, -y)
  graphics.draw(layers[1])
  graphics.draw(layers[2])
  for i = 1, #people do
    local p = people[i]
    graphics.draw(p.puffs)
    graphics.draw(looks[p.look], frames[p.direction][math.floor(p.walked)], p.x - 16, p.y - 16)
    graphics.setBlendMode("add")
    graphics.draw(p.sparks)
    graphics.setBlendMode("alpha")
  end
  graphics.pop()
  draw_hud()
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
