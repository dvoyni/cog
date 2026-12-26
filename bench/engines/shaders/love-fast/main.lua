-- Shaders in LÖVE by its fast way: one SpriteBatch, filled anew in every frame, the moments an attribute attached to it.
local WIDTH, HEIGHT, STEP, LOAD_SECONDS = 1920, 1080, 1 / 60, 6

-- The images stand every 256 pixels of the 1024: a fragment's place on its own, in pixels.
local DISSOLVE = [[
varying float moment;
float hash(vec2 c) { return fract(52.9829189 * fract(dot(c, vec2(0.06711056, 0.00583715)))); }
float noise(vec2 p) {
  p *= 0.4;
  vec2 c = floor(p), f = p - c;
  f = f * f * (3.0 - 2.0 * f);
  return mix(mix(hash(c), hash(c + vec2(1.0, 0.0)), f.x),
         mix(hash(c + vec2(0.0, 1.0)), hash(c + vec2(1.0, 1.0)), f.x), f.y);
}
vec4 effect(vec4 tint, Image image, vec2 uv, vec2 at) {
  vec4 color = Texel(image, uv);
  float n = noise(fract(uv * 4.0) * 256.0);
  float edge = 1.0 - smoothstep(moment, moment + 0.15, n);
  return vec4(mix(color.rgb, vec3(1.0, 0.6, 0.1), edge), color.a * step(moment, n)) * tint;
}
]]

local VERTEX = [[
attribute float Moment;
varying float moment;
vec4 position(mat4 transform_projection, vec4 at) {
  moment = Moment;
  return transform_projection * at;
}
]]

local state = 1
local function random()
  state = state * 16807 % 2147483647
  return state / 2147483647
end

local ffi = require("ffi")
local atlas, batch, dissolve, moments, data, values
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
      quad = quads[(i - 1) % 16 + 1], moment = random(),
    }
  end
end

-- Room for a moment at each corner of every sprite.
local function make_room(count)
  data = love.data.newByteData(count * 16)
  values = ffi.cast("float *", data:getFFIPointer())
  moments = love.graphics.newMesh({ { "Moment", "float", 1 } }, count * 4, "points", "stream")
  batch = love.graphics.newSpriteBatch(atlas, count, "stream")
  batch:attachAttribute("Moment", moments)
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
  dissolve = love.graphics.newShader(DISSOLVE, VERTEX)
  atlas = love.graphics.newImage("sprites.png")
  make_room(1)
  for i = 0, 15 do quads[i + 1] = love.graphics.newQuad(i % 4 * 256, math.floor(i / 4) * 256, 16, 16, atlas) end
end

function love.update()
  local wanted = clock(love.timer.getTime())
  if wanted == 0 then love.event.quit() end
  if wanted and wanted > 0 then
    resize(wanted)
    make_room(wanted)
  end
  for i = 1, #sprites do
    local s = sprites[i]
    s.x = s.x + s.vx * STEP
    s.y = s.y + s.vy * STEP
    if (s.x < 0 and s.vx < 0) or (s.x > WIDTH and s.vx > 0) then s.vx = -s.vx end
    if (s.y < 0 and s.vy < 0) or (s.y > HEIGHT and s.vy > 0) then s.vy = -s.vy end
    s.angle = s.angle + s.spin * STEP
    s.moment = (s.moment + STEP / 2) % 1
  end
end

function love.draw()
  batch:clear()
  for i = 1, #sprites do
    local s = sprites[i]
    batch:setColor(s.r, s.g, s.b)
    batch:add(s.quad, s.x, s.y, s.angle, s.scale, s.scale, 8, 8)
    local at = 4 * i - 4
    values[at], values[at + 1], values[at + 2], values[at + 3] = s.moment, s.moment, s.moment, s.moment
  end
  moments:setVertices(data)
  love.graphics.setShader(dissolve)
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
