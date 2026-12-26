-- Effects in LÖVE by its fast way: one SpriteBatch, filled anew in every frame, with the blend mode "add"
-- into a Canvas, then the bloom's passes, each a Canvas drawn through a shader into the next.
local WIDTH, HEIGHT, STEP, LOAD_SECONDS = 1920, 1080, 1 / 60, 6

local state = 1
local function random()
  state = state * 16807 % 2147483647
  return state / 2147483647
end

local THRESHOLD = [[
vec4 effect(vec4 color, Image source, vec2 at, vec2 pixel) {
  return vec4(max(Texel(source, at).rgb - 0.5, 0.0), 1.0);
}]]
local BLUR = [[
uniform vec2 texel;
vec4 effect(vec4 color, Image source, vec2 at, vec2 pixel) {
  vec4 sum = vec4(0.0);
  for (int i = -8; i <= 8; i++)
    sum += exp(float(-i * i) / 32.0) * vec4(Texel(source, at + float(i) * texel).rgb, 1.0);
  return vec4(sum.rgb / sum.a, 1.0);
}]]
local ADD = [[
uniform Image blurred;
vec4 effect(vec4 color, Image source, vec2 at, vec2 pixel) {
  return vec4(Texel(source, at).rgb + Texel(blurred, at).rgb, 1.0);
}]]

local glow, drawn, across, down, threshold, blur, add, batch
local sprites = {}

local function resize(wanted)
  for i = #sprites, wanted + 1, -1 do sprites[i] = nil end
  for i = #sprites + 1, wanted do
    sprites[i] = {
      x = random() * WIDTH, y = random() * HEIGHT,
      vx = random() * 400 - 200, vy = random() * 400 - 200,
      angle = random() * 2 * math.pi, spin = random() * 6 - 3,
      scale = 0.5 + random(),
      r = 40 / 255 * random(), g = 40 / 255 * random(), b = 40 / 255 * random(),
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
  glow = love.graphics.newImage("glow.png")
  -- The picture's own pixels, whatever the display's scale.
  drawn = love.graphics.newCanvas(WIDTH, HEIGHT, { dpiscale = 1 })
  across = love.graphics.newCanvas(WIDTH / 2, HEIGHT / 2, { dpiscale = 1 })
  down = love.graphics.newCanvas(WIDTH / 2, HEIGHT / 2, { dpiscale = 1 })
  threshold = love.graphics.newShader(THRESHOLD)
  blur = love.graphics.newShader(BLUR)
  add = love.graphics.newShader(ADD)
  batch = love.graphics.newSpriteBatch(glow, 5000, "stream")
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

-- Draws a picture over the whole of a canvas, or of the screen, through a shader.
local function draw_pass(target, shader, source, scale)
  love.graphics.setCanvas(target)
  love.graphics.setShader(shader)
  love.graphics.draw(source, 0, 0, 0, scale)
end

function love.draw()
  love.graphics.setCanvas(drawn)
  love.graphics.clear(0, 0, 0)
  love.graphics.setBlendMode("add")
  batch:clear()
  for i = 1, #sprites do
    local s = sprites[i]
    batch:setColor(s.r, s.g, s.b)
    batch:add(s.x, s.y, s.angle, s.scale, s.scale, 128, 128)
  end
  love.graphics.draw(batch)
  love.graphics.setBlendMode("none")
  love.graphics.setColor(1, 1, 1)
  draw_pass(down, threshold, drawn, 0.5)
  blur:send("texel", { 2 / WIDTH, 0 })
  draw_pass(across, blur, down, 1)
  blur:send("texel", { 0, 2 / HEIGHT })
  draw_pass(down, blur, across, 1)
  add:send("blurred", down)
  draw_pass(nil, add, drawn, 1 / love.graphics.getDPIScale())
  love.graphics.setShader()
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
