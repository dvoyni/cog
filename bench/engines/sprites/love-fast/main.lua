-- Sprites in LÖVE by its fast way: one SpriteBatch, filled anew in every frame.
local WIDTH, HEIGHT, STEP, LOAD_SECONDS = 1920, 1080, 1 / 60, 6

local state = 1
local function random()
  state = state * 16807 % 2147483647
  return state / 2147483647
end

local atlas, batch
local quads, sprites = {}, {}

local function resize(wanted)
  for i = #sprites, wanted + 1, -1 do sprites[i] = nil end
  for i = #sprites + 1, wanted do
    sprites[i] = {
      x = random() * WIDTH, y = random() * HEIGHT,
      vx = random() * 400 - 200, vy = random() * 400 - 200,
      angle = random() * 2 * math.pi, spin = random() * 6 - 3,
      scale = 0.5 + random(),
      r = 0.4 + 0.6 * random(), g = 0.4 + 0.6 * random(), b = 0.4 + 0.6 * random(),
      quad = quads[(i - 1) % 16 + 1],
    }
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
  atlas = love.graphics.newImage("sprites.png")
  batch = love.graphics.newSpriteBatch(atlas, 50000, "stream")
  for i = 0, 15 do quads[i + 1] = love.graphics.newQuad(i % 4 * 256, math.floor(i / 4) * 256, 16, 16, atlas) end
end

function love.update()
  local wanted = clock(love.timer.getTime())
  if wanted == 0 then love.event.quit() end
  if wanted then resize(wanted) end
  for i = 1, #sprites do
    local s = sprites[i]
    s.x = s.x + s.vx * STEP
    s.y = s.y + s.vy * STEP
    if (s.x < 0 and s.vx < 0) or (s.x > WIDTH and s.vx > 0) then s.vx = -s.vx end
    if (s.y < 0 and s.vy < 0) or (s.y > HEIGHT and s.vy > 0) then s.vy = -s.vy end
    s.angle = s.angle + s.spin * STEP
  end
end

function love.draw()
  batch:clear()
  for i = 1, #sprites do
    local s = sprites[i]
    batch:setColor(s.r, s.g, s.b)
    batch:add(s.quad, s.x, s.y, s.angle, s.scale, s.scale, 8, 8)
  end
  love.graphics.draw(batch)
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
