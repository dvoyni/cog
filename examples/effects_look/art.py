# PROTOTYPE, throwaway: the images of the effects, made from noise: white, their shape in alpha. 4 x 4 cells of 128.
import numpy as np
from PIL import Image
N = 128
r = np.random.default_rng(5)
y, x = np.mgrid[0:N, 0:N] / (N - 1) * 2 - 1
def noise(n, seed):  # smooth noise of n cells a side, -1 to 1
    g = np.random.default_rng(seed).uniform(-1, 1, (n + 1, n + 1)); u = np.linspace(0, n - 1e-6, N); i = u.astype(int); f = u - i; f = f * f * f * (f * (f * 6 - 15) + 10)
    a = g[i][:, i] * (1 - f) + g[i][:, i + 1] * f; b = g[i + 1][:, i] * (1 - f) + g[i + 1][:, i + 1] * f
    return a * (1 - f)[:, None] + b * f[:, None]
def fbm(seed, n=3, octaves=5): return sum(noise(n * 2 ** k, seed * 31 + k) * .5 ** k for k in range(octaves)) / 1.6
def smooth(a, b, v): t = np.clip((v - a) / (b - a), 0, 1); return t * t * (3 - 2 * t)
def at(f, px, py):  # f read at px, py, blended
    p = np.clip((py + 1) / 2 * (N - 1), 0, N - 1.001); q = np.clip((px + 1) / 2 * (N - 1), 0, N - 1.001); i = p.astype(int); j = q.astype(int); u = p - i; v = q - j
    return (f[i, j] * (1 - v) + f[i, j + 1] * v) * (1 - u) + (f[i + 1, j] * (1 - v) + f[i + 1, j + 1] * v) * u
edge = smooth(1, .9, np.maximum(abs(x), abs(y)))
def smoke(s):
    wx, wy = x + .35 * fbm(s + 100), y + .35 * fbm(s + 200); d = np.hypot(wx, wy)
    a = smooth(.95, .05, d + .38 * fbm(s, 3)) * (.72 + .5 * fbm(s + 50, 6)); return np.clip(a, 0, 1) * edge * smooth(1, .75, np.hypot(x, y))
def flame(s):  # a tongue: wide below, a tip above, torn by noise drawn out upwards
    v = (1 - y) / 2; n = fbm(s + 300, 3); wx = x + .42 * v * at(n, x * .9, y * .55) ; wide = .62 * np.sqrt(np.clip(v * 3.2, 0, 1)) * np.clip(1 - v, 0, 1) ** .62 + 1e-3
    a = smooth(1, .15, abs(wx) / wide) * smooth(.02, .18, v) * smooth(1, .7, v); return np.clip(a * (.82 + .55 * at(fbm(s + 400, 5), x, y * .6)), 0, 1) * edge
dot = np.clip(1 - np.hypot(x, y), 0, 1) ** 2.2
hard = smooth(.62, .5, np.hypot(x, y))
ring = np.exp(-((np.hypot(x, y) - .78) / .07) ** 2) * (.75 + .5 * fbm(900, 6)); ring = np.clip(ring, 0, 1) * edge
star = np.clip(.02 / (abs(x) * abs(y) * 9 + .012) * np.clip(1 - np.hypot(x, y), 0, 1) ** 3 * .6, 0, 1)
a_ = np.arctan2(y, x); flake = np.clip(smooth(.1, .0, abs(np.sin(a_ * 3)) * np.hypot(x, y)) * smooth(.75, .6, np.hypot(x, y)) + smooth(.2, .1, np.hypot(x, y)), 0, 1)
burst = np.clip((smooth(.9, .0, np.hypot(x, y) * (1.25 + .8 * np.interp(a_, np.linspace(-np.pi, np.pi, 33), np.append(k := r.uniform(-1, 1, 32), k[0])))))**1.5, 0, 1) * edge
cells = [smoke(1), smoke(2), smoke(3), smoke(4), flame(1), flame(2), flame(3), flame(4), dot, hard, ring, star, flake, burst, smoke(7), smoke(8)]
sheet = np.zeros((4 * N, 4 * N, 4), np.uint8); sheet[..., :3] = 255
for i, c in enumerate(cells): sheet[i // 4 * N:(i // 4 + 1) * N, i % 4 * N:(i % 4 + 1) * N, 3] = (np.clip(c, 0, 1) * 255 + .5).astype(np.uint8)
Image.fromarray(sheet).save("data/effects.png", optimize=True)
a = sheet[..., 3]; Image.fromarray(np.where(a > 0, a, 24).astype(np.uint8)).save("/home/dvoyni/.cache/cog-research/effects/sheet.png")
import io
for n in (128, 64):
    for name, c in (("smoke", cells[:4]), ("flame", cells[4:8]), ("dot ring star flake burst", cells[8:14])):
        t = 0; w = 0
        for i in c: im = Image.fromarray((np.clip(i, 0, 1) * 255).astype(np.uint8)).resize((n, n), 1); b = io.BytesIO(); im.save(b, "PNG", optimize=True); t += len(b.getvalue()); b = io.BytesIO(); im.convert("RGB").save(b, "WEBP", quality=80); w += len(b.getvalue())
        print(n, name, t, "PNG", w, "WebP")
