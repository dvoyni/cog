"""PROTOTYPE: makes data/flames.png: a flame that burns on, 32 images of 128 by 128 that go round, from a small
fluid simulation. Coloured by its heat. python flames.py [preview.png]"""
import sys
import numpy as np
from PIL import Image
N, OUT, FRAMES, SUB, SEAM = 256, 128, 32, 5, 8
k = np.fft.fftfreq(N) * 2 * np.pi; KX, KY = np.meshgrid(k, k); K2 = KX**2 + KY**2; K2[0, 0] = 1
Y, X = np.mgrid[0:N, 0:N].astype(np.float32)                   # y up
def sample(f, x, y):
    x = np.clip(x, 0, N - 1.001); y = np.clip(y, 0, N - 1.001); i = y.astype(int); j = x.astype(int); u = y - i; v = x - j
    return (f[i, j] * (1 - v) + f[i, j + 1] * v) * (1 - u) + (f[i + 1, j] * (1 - v) + f[i + 1, j + 1] * v) * u
def noise(rng, low, high):
    f = np.fft.fft2(rng.normal(size=(N, N))); r = np.sqrt(K2) * N / (2 * np.pi); f = np.where((r > low) & (r < high), f / np.maximum(r, 1), 0); f = np.fft.ifft2(f).real; return f / f.std()

PUSH, CURL, RISE, COOL, HIGH, LIFT = (float(x) for x in sys.argv[2:8]) if len(sys.argv) > 7 else (.06, 0, 4.4, .0175, .0006, .15)
SMOOTH = np.exp(-K2 * .12)
tops = []
def burn(seed):
    rng = np.random.default_rng(seed); u = np.zeros((N, N)); v = np.zeros((N, N)); t = np.zeros((N, N)); frames = []; rough = [noise(rng, 2, 14) for _ in range(3)]; push = [noise(rng, 2, 10) for _ in range(2)]
    for f in range(-40, FRAMES + SEAM):
        for s in range(SUB):
            now = f + s / SUB; r = sum(np.roll(rough[i], int(now * (5 + 3 * i)), axis=0) * np.sin(now * (.5 + .23 * i) + i * 2) for i in range(3))
            base = np.exp(-np.abs((X - N / 2) / 62)**2.6 - ((Y - 22) / 13)**2); t = np.maximum(t, base * np.clip(.85 + .45 * r, 0, 1.25) * (.8 + .3 * np.sin(now * .8 + X * .045) * np.sin(now * .47)))
            up = np.exp(-((X - N / 2) / 60)**2); v += t * LIFT + .05 * up; u += PUSH * t * np.roll(push[0], int(now * 6), axis=0) + .010 * (N / 2 - X) / 40 * np.exp(-((Y - 90) / 70)**2)
            w = np.gradient(v, axis=1) - np.gradient(u, axis=0); gy, gx = np.gradient(np.abs(w)); l = np.hypot(gx, gy) + 1e-4; u += CURL * gy / l * w; v -= CURL * gx / l * w
            fu, fv = np.fft.fft2(u) * SMOOTH, np.fft.fft2(v) * SMOOTH; d = (KX * fu + KY * fv) / K2; u = np.fft.ifft2(fu - KX * d).real * .97; v = np.fft.ifft2(fv - KY * d).real * .97
            x, y = X - u - .0042 * (N / 2 - X) * np.clip((Y - 30) / 60, 0, 1), Y - v - RISE; u, v, t = sample(u, x, y), sample(v, x, y), sample(t, x, y)
            t = np.fft.ifft2(np.fft.fft2(t) * np.exp(-K2 * .11)).real; t = np.maximum(0, t - COOL - HIGH * np.maximum(0, Y - 110)); rim = (Y > N - 8) | (Y < 4); u[rim] = v[rim] = t[rim] = 0
        if f < 0: continue
        tops.append(float((t * 1.1)[-20:].max())); edge = np.clip(np.minimum(np.minimum(X, N - 1 - X), np.minimum(Y, N - 1 - Y)) / 16, 0, 1)
        a = np.clip(t * 1.1, 0, 1)**1.1 * edge; frames.append(a.reshape(OUT, N // OUT, OUT, N // OUT).mean(axis=(1, 3))[::-1])
    for i in range(SEAM): frames[i] = frames[FRAMES + i] * (1 - i / SEAM) + frames[i] * (i / SEAM)
    return frames[:FRAMES]
sheet = np.zeros((OUT * 4, OUT * 8))
for i, a in enumerate(burn(5)): y, x = i // 8 * OUT, i % 8 * OUT; sheet[y:y + OUT, x:x + OUT] = a
# its colour by its heat, linear: dark red at the edge, orange, then yellow in the heart
h = np.clip(sheet, 0, 1); at = [0, .18, .5, .85, 1]; rgb = np.stack([np.interp(h, at, c) for c in ([.55, .9, 1, 1, 1], [.03, .10, .33, .68, .82], [.004, .01, .035, .18, .36])], -1)
rgb = np.where(rgb <= .0031308, rgb * 12.92, 1.055 * np.maximum(rgb, 1e-9)**(1 / 2.4) - .055); a = np.clip(h * 1.7, 0, 1)**.9
q = np.concatenate([(rgb * 255).astype(np.uint8), (a * 255).astype(np.uint8)[..., None]], -1); q = (q // 4) * 4; Image.fromarray(q).save('data/flames.png', optimize=True)
if len(sys.argv) > 1: Image.fromarray((q[..., :3] * a[..., None]).astype(np.uint8)).save(sys.argv[1])
print('the most heat where an image is cut at its top:', round(max(tops), 3))
