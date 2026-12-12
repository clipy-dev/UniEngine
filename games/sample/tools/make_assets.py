#!/usr/bin/env python3
"""產生範例遊戲的美術與音效（全部用程式畫 / 合成，沒有外部素材）。
需要: pip install pillow numpy；音樂需要 oggenc（vorbis-tools）。"""
import os
import subprocess
import wave

import numpy as np
from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
A = os.path.join(HERE, "..", "assets")
os.makedirs(os.path.join(A, "sprites"), exist_ok=True)
os.makedirs(os.path.join(A, "audio"), exist_ok=True)
os.makedirs(os.path.join(A, "music"), exist_ok=True)


def img(w, h):
    return Image.new("RGBA", (w, h), (0, 0, 0, 0))


def px(im, x, y, c):
    if 0 <= x < im.width and 0 <= y < im.height:
        im.putpixel((x, y), c)


def rect(im, x0, y0, x1, y1, c):
    for y in range(y0, y1 + 1):
        for x in range(x0, x1 + 1):
            px(im, x, y, c)


# ---------------- 玩家：4 格走路動畫 16x16 ----------------
body, dark, skin, eye = (77, 157, 224, 255), (40, 90, 150, 255), (255, 214, 170, 255), (20, 24, 40, 255)
sheet = img(64, 16)
legs = [(0, 0), (1, -1), (0, 0), (-1, 1)]
for f in range(4):
    ox = f * 16
    bob = 1 if f in (1, 3) else 0
    rect(sheet, ox + 4, 2 + bob, ox + 11, 8 + bob, skin)          # 頭
    rect(sheet, ox + 4, 2 + bob, ox + 11, 3 + bob, dark)          # 頭髮
    px(sheet, ox + 9, 5 + bob, eye)
    px(sheet, ox + 10, 5 + bob, eye)
    rect(sheet, ox + 4, 9 + bob, ox + 11, 12, body)               # 身體
    l, r = legs[f]
    rect(sheet, ox + 5 + l, 13, ox + 6 + l, 15, dark)             # 腳
    rect(sheet, ox + 9 + r, 13, ox + 10 + r, 15, dark)
sheet.save(os.path.join(A, "sprites", "player.png"))

# ---------------- 箱子 16x16 ----------------
c = img(16, 16)
wood, edge, line = (196, 132, 74, 255), (120, 74, 38, 255), (160, 100, 52, 255)
rect(c, 0, 0, 15, 15, edge)
rect(c, 1, 1, 14, 14, wood)
for i in range(1, 15):
    px(c, i, i, line)
    px(c, 15 - i, i, line)
rect(c, 1, 7, 14, 8, line)
c.save(os.path.join(A, "sprites", "crate.png"))

# ---------------- 金幣 12x12 ----------------
coin = img(12, 12)
for y in range(12):
    for x in range(12):
        d = ((x - 5.5) ** 2 + (y - 5.5) ** 2) ** 0.5
        if d <= 5.6:
            col = (255, 200, 40, 255) if d < 4.2 else (200, 140, 20, 255)
            if x < 5 and y < 5 and d < 3.5:
                col = (255, 240, 150, 255)
            px(coin, x, y, col)
coin.save(os.path.join(A, "sprites", "coin.png"))

# ---------------- 地面 tile 16x16 ----------------
t = img(16, 16)
rng = np.random.default_rng(7)
for y in range(16):
    for x in range(16):
        if y < 4:
            col = (95, 173, 86, 255) if y < 3 or rng.random() < 0.5 else (70, 140, 64, 255)
        else:
            v = int(rng.integers(-10, 10))
            col = (122 + v, 86 + v, 58 + v, 255)
        px(t, x, y, col)
t.save(os.path.join(A, "sprites", "tile.png"))

# ---------------- 雲 32x12 ----------------
cl = img(32, 12)
for y in range(12):
    for x in range(32):
        for cx, cy, r in ((9, 7, 5), (17, 5, 6), (24, 7, 5)):
            if (x - cx) ** 2 + (y - cy) ** 2 <= r * r and y <= 10:
                px(cl, x, y, (255, 255, 255, 255))
cl.save(os.path.join(A, "sprites", "cloud.png"))

# ---------------- 音效 ----------------
RATE = 44100


def save_wav(name, s):
    s = np.clip(s, -1, 1)
    data = (s * 32767).astype(np.int16)
    with wave.open(os.path.join(A, "audio", name), "wb") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(RATE)
        w.writeframes(data.tobytes())


def env(n, attack=0.005, release=0.5):
    t = np.arange(n) / RATE
    a = np.minimum(1, t / attack)
    return a * np.exp(-t / (release * (n / RATE)))


def square(freq, n):
    ph = np.cumsum(freq / RATE)
    return np.sign(np.sin(2 * np.pi * ph))


n = int(RATE * 0.18)
save_wav("jump.wav", 0.35 * square(np.linspace(300, 760, n), n) * env(n, release=0.4))

n = int(RATE * 0.35)
f = np.where(np.arange(n) < RATE * 0.07, 988, 1319)
save_wav("coin.wav", 0.3 * square(f, n) * env(n, release=0.45))

n = int(RATE * 0.12)
noise = np.random.default_rng(1).uniform(-1, 1, n)
thump = np.sin(2 * np.pi * np.cumsum(np.linspace(140, 50, n) / RATE))
save_wav("hit.wav", (0.5 * noise * env(n, 0.001, 0.15) + 0.8 * thump * env(n, 0.001, 0.4)))

# ---------------- 背景音樂：16 秒循環 chiptune（> 10 秒，測試串流）----------------
bpm, beats = 120, 32
beat = 60 / bpm
total = int(RATE * beat * beats)
out = np.zeros(total)
notes = {"C4": 261.63, "D4": 293.66, "E4": 329.63, "F4": 349.23, "G4": 392.0, "A4": 440.0, "B4": 493.88,
         "C5": 523.25, "D5": 587.33, "E5": 659.25, "G5": 783.99}
melody = ("E5 G5 E5 D5 C5 D5 E5 G5 A4 C5 D5 E5 D5 C5 A4 G4 " * 2).split()
bass = ("C4 C4 A4 A4 F4 F4 G4 G4 " * 4).split()
for i, nm in enumerate(melody):
    start, n = int(i * beat * RATE), int(beat * 0.9 * RATE)
    out[start:start + n] += 0.12 * square(np.full(n, notes[nm]), n) * env(n, 0.01, 0.6)
for i, nm in enumerate(bass):
    start, n = int(i * beat * RATE), int(beat * 0.95 * RATE)
    t = np.arange(n) / RATE
    tri = 2 * np.abs(2 * ((notes[nm] / 2 * t) % 1) - 1) - 1
    out[start:start + n] += 0.22 * tri * env(n, 0.01, 0.9)
for i in range(beats * 2):  # hi-hat
    start, n = int(i * beat / 2 * RATE), int(0.03 * RATE)
    out[start:start + n] += 0.05 * np.random.default_rng(i).uniform(-1, 1, n) * env(n, 0.001, 0.3)
stereo = np.stack([out, np.roll(out, 300)], axis=1)
tmp = os.path.join(A, "music", "bgm.wav")
with wave.open(tmp, "wb") as w:
    w.setnchannels(2)
    w.setsampwidth(2)
    w.setframerate(RATE)
    w.writeframes((np.clip(stereo, -1, 1) * 32767).astype(np.int16).tobytes())
subprocess.check_call(["oggenc", "-Q", "-q", "3", "-o", os.path.join(A, "music", "bgm.ogg"), tmp])
os.remove(tmp)
print("assets ok")
