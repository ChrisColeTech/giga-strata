"""Composes the README hero GIF (docs/images/readme/hero.gif) from a real recording of the app: the
Models screen, Qwen4-35B-A3B's model config set to a 1,048,576-token context (the memory plan
updates), Save, Serve, the Serving screen while the server loads, and the speed of the first
request. Every click is emphasised the way the nxrs README GIF does it: a 1.8x magnifier grows out
of the control (ease in/out) and shrinks back, a ring in the app's accent marks the control, and a
pointer glides in and pulses at the exact point. The load is sped up.

    python scripts/readme/hero_gif.py <capture dir> [--out GIF] [--fps 12] [--sheet PNG]

<capture dir> holds raw/f/%05d.png (the app window, 1926x1314: its 960x640 minimum size at
QT_SCALE_FACTOR=2, the native title bar included) and raw/app.mkv.times ('index<TAB>unix time' per
frame). How the recording is made: docs/README-MEDIA.md. Needs Pillow and ffmpeg (FFMPEG,
C:\\ffmpeg\\bin\\ffmpeg.exe or on PATH).
"""

import argparse
import bisect
import math
import os
import shutil
import subprocess
import sys
from pathlib import Path

from PIL import Image, ImageDraw, ImageFilter

FF = os.environ.get("FFMPEG") or (
    r"C:\ffmpeg\bin\ffmpeg.exe" if Path(r"C:\ffmpeg\bin\ffmpeg.exe").exists() else "ffmpeg")
W, H = 960, 640            # output
TOP = 31                   # the native title bar, cropped off
SW, SH = 1926, 1314 - TOP  # the space every coordinate below is in (the capture, title bar cropped)
ACCENT = (0x4F, 0xC1, 0xA8)  # Theme.accent
Z = 1.8                    # magnification
LW, LH = 480, 320          # the magnifier's full size in the output
M = 0.45                   # the magnifier's grow / shrink time


def r(x0, y0, x1, y1):  # a rectangle in capture coordinates, title bar included
    return (x0, y0 - TOP, x1, y1 - TOP)


# Controls, from the UI Automation rectangles the driver logged
CONFIG = r(1868, 386, 1920, 442)     # Qwen4-35B-A3B-Heretic-Q4_K_M: Model config
CUSTOM = r(881, 732, 1007, 780)      # Context: Custom
FIELD = r(454, 788, 646, 836)        # Context tokens
CONTEXT = r(454, 732, 1007, 836)     # Custom and the field: one magnifier for both
MEMORY = r(236, 380, 1700, 540)      # the plan's GPU0 / GPU1 / RAM bars
SAVE = r(1558, 1090, 1682, 1150)
SERVE = r(1688, 384, 1868, 444)      # the row's Serve
SERVING = r(3, 208, 131, 304)        # the rail's Serving
SPEED = r(150, 192, 720, 246)        # Speed: tok/s and prompt speed


def mid(rc):
    return ((rc[0] + rc[2]) / 2, (rc[1] + rc[3]) / 2)


# Beats: len (s), map [(beat s, capture s)] (a hold where two keys share a capture time),
# lens [(open, close, rect it centres on)], rings [(on, off, rect)], clicks [(s, rect)],
# q (capture time stepped to q frames a second: cheap holds of a changing log).
BEATS = [
    # the Models screen; Qwen4's Model config
    dict(len=3.0, map=[(0, 7.2), (3.0, 9.8)],
         lens=[(0.8, 3.0, CONFIG)], rings=[(1.2, 2.6, CONFIG)], clicks=[(2.0, CONFIG)]),
    # the model config window: header, memory plan, parameters
    dict(len=2.4, map=[(0, 13.4), (2.4, 15.6)]),
    # Context: Custom, then 1048576 typed and committed
    dict(len=5.2, map=[(0, 16.6), (1.9, 17.55), (2.0, 18.2), (2.6, 21.6), (3.4, 22.6), (4.0, 23.0),
                       (4.1, 23.2), (5.2, 23.4)],
         lens=[(0.3, 5.2, CONTEXT)], rings=[(0.7, 2.0, CUSTOM), (2.2, 4.4, FIELD)],
         clicks=[(1.9, CUSTOM), (2.45, FIELD)]),
    # the plan updates: both GPUs fill with the 1M-token KV cache
    dict(len=3.0, map=[(0, 23.4), (0.6, 24.6), (3.0, 26.0)], rings=[(0.6, 2.8, MEMORY)]),
    # Save closes the window
    dict(len=2.8, map=[(0, 26.0), (1.9, 27.4), (2.8, 29.0)],
         lens=[(0.2, 2.4, SAVE)], rings=[(0.6, 2.0, SAVE)], clicks=[(1.9, SAVE)]),
    # Serve
    dict(len=2.8, map=[(0, 30.4), (1.9, 32.4), (2.8, 34.4)],
         lens=[(0.2, 2.6, SERVE)], rings=[(0.6, 2.0, SERVE)], clicks=[(1.9, SERVE)]),
    # the rail's Serving
    dict(len=2.6, map=[(0, 36.4), (1.9, 38.3), (1.95, 39.3), (2.6, 39.6)],
         lens=[(0.2, 2.4, SERVING)], rings=[(0.6, 2.0, SERVING)], clicks=[(1.9, SERVING)]),
    # the server loads (sped up ~3x) to Serving
    dict(len=3.0, map=[(0, 39.6), (3.0, 48.0)], q=6),
    # the first request: the speed
    dict(len=4.6, map=[(0, 53.5), (0.8, 54.6), (4.6, 59.0)], q=4, rings=[(0.9, 4.4, SPEED)]),
]


def ease(x):  # cubic in-out
    x = min(1.0, max(0.0, x))
    return 4 * x ** 3 if x < 0.5 else 1 - (-2 * x + 2) ** 3 / 2


def lerp_keys(keys, t):
    if t <= keys[0][0]:
        return keys[0][1]
    for (t0, a), (t1, b) in zip(keys, keys[1:]):
        if t <= t1:
            return a + (b - a) * ((t - t0) / (t1 - t0) if t1 > t0 else 1.0)
    return keys[-1][1]


class Source:
    """The capture's frames, by capture time (seconds from the first frame)."""

    def __init__(self, cap):
        rows = [l.split("\t") for l in (cap / "raw" / "app.mkv.times").read_text().splitlines()
                if l.strip()]
        base = float(rows[0][1])
        self.ts = [float(t) - base for _, t in rows]
        self.files = [cap / "raw" / "f" / f"{int(i) + 1:05d}.png" for i, _ in rows]
        self.cache = {}

    def at(self, t):
        f = self.files[max(0, bisect.bisect_right(self.ts, t) - 1)]
        if f not in self.cache:
            if len(self.cache) > 8:
                self.cache.clear()
            im = Image.open(f).convert("RGB")
            self.cache[f] = im.crop((0, TOP, SW, TOP + SH))
        return self.cache[f]


KX, KY = W / SW, H / SH  # capture -> output


def lens_geometry(rect, g):
    """Capture region and its output rectangle at grow factor g (0 = in place, 1 = full)."""
    cx, cy = mid(rect)
    rw, rh = LW / (Z * KX), LH / (Z * KY)
    x0 = min(max(cx - rw / 2, 0), SW - rw)
    y0 = min(max(cy - rh / 2, 0), SH - rh)
    nat = (x0 * KX, y0 * KY, rw * KX, rh * KY)
    m = 10
    fx = min(max((x0 + rw / 2) * KX - LW / 2, m), W - m - LW)
    fy = min(max((y0 + rh / 2) * KY - LH / 2, m), H - m - LH)
    full = (fx, fy, LW, LH)
    out = tuple(a + (b - a) * g for a, b in zip(nat, full))
    return (x0, y0, rw, rh), out


def cursor_poly(x, y, s):
    pts = [(0, 0), (0, 17), (4.5, 13), (7.5, 20), (10.5, 18.8), (7.6, 12.2), (13, 12.2)]
    return [(x + px * s, y + py * s) for px, py in pts]


def render(t, beat, im):
    """One output frame: the capture fitted to the output, the magnifier, ring, pointer and pulse."""
    fr = im.resize((W, H), Image.LANCZOS)
    tf = lambda p: (p[0] * KX, p[1] * KY)  # capture -> output, outside a magnifier
    S = 2  # overlays are drawn at 2x and scaled down (smooth edges)
    ov = Image.new("RGBA", (W * S, H * S), (0, 0, 0, 0))
    drew = False
    for on, off, rect in beat.get("lens", []):
        if not on <= t <= off:
            continue
        g = ease(min((t - on) / M, (off - t) / M))
        if g <= 0:
            continue
        drew = True
        (sx, sy, sw, sh), (ox, oy, ow, oh) = lens_geometry(rect, g)
        mag = im.resize((round(ow), round(oh)), Image.LANCZOS, box=(sx, sy, sx + sw, sy + sh))
        shadow = Image.new("RGBA", ov.size, (0, 0, 0, 0))
        ImageDraw.Draw(shadow).rounded_rectangle(
            ((ox - 4) * S, (oy + 2) * S, (ox + ow + 4) * S, (oy + oh + 8) * S), radius=16,
            fill=(0, 0, 0, int(150 * g)))
        fr = Image.alpha_composite(
            fr.convert("RGBA"), shadow.filter(ImageFilter.GaussianBlur(12)).resize((W, H), Image.LANCZOS))
        fr = fr.convert("RGB")
        fr.paste(mag, (round(ox), round(oy)))
        ImageDraw.Draw(ov).rounded_rectangle(
            (ox * S, oy * S, (ox + ow) * S, (oy + oh) * S), radius=8,
            outline=ACCENT + (int(230 * g),), width=4)
        tf = lambda p, sx=sx, sy=sy, sw=sw, sh=sh, ox=ox, oy=oy, ow=ow, oh=oh: (
            ox + (p[0] - sx) * ow / sw, oy + (p[1] - sy) * oh / sh)
    tr = lambda p: tuple(v * S for v in tf(p))
    for on, off, rc in beat.get("rings", []):
        a = min(ease((t - on) / 0.25), ease((off - t) / 0.25))
        if a <= 0:
            continue
        drew = True
        pad = 8
        (ax, ay), (bx, by) = tr((rc[0] - pad, rc[1] - pad)), tr((rc[2] + pad, rc[3] + pad))
        glow = Image.new("RGBA", ov.size, (0, 0, 0, 0))
        ImageDraw.Draw(glow).rounded_rectangle((ax, ay, bx, by), radius=14,
                                               outline=ACCENT + (int(160 * a),), width=12)
        ov = Image.alpha_composite(ov, glow.filter(ImageFilter.GaussianBlur(7)))
        ImageDraw.Draw(ov).rounded_rectangle((ax, ay, bx, by), radius=14,
                                             outline=ACCENT + (int(255 * a),), width=6)
    for tc, rc in beat.get("clicks", []):
        if not tc - 0.75 <= t <= tc + 0.55:
            continue
        drew = True
        px, py = tr(mid(rc))
        d = ImageDraw.Draw(ov)
        if t >= tc:  # the pulse: a flash and two expanding rings at the point
            for lag in (0.0, 0.15):
                u = (t - tc - lag) / 0.45
                if 0 <= u <= 1:
                    rad = 10 + 64 * ease(u)
                    d.ellipse((px - rad, py - rad, px + rad, py + rad),
                              outline=ACCENT + (int(255 * (1 - u)),), width=6)
            u = (t - tc) / 0.25
            if u <= 1:
                rad = 20 - 10 * u
                d.ellipse((px - rad, py - rad, px + rad, py + rad), fill=ACCENT + (int(210 * (1 - u)),))
        u = ease((t - (tc - 0.75)) / 0.55)
        fade = max(0.0, min(1.0, (t - (tc - 0.75)) / 0.2, (tc + 0.55 - t) / 0.2))
        cx, cy = px + 110 * (1 - u), py + 80 * (1 - u)
        s = 2.4 * (0.82 if tc <= t < tc + 0.15 else 1.0)
        al = int(255 * fade)
        sh = Image.new("RGBA", ov.size, (0, 0, 0, 0))
        ImageDraw.Draw(sh).polygon(cursor_poly(cx + 3, cy + 4, s), fill=(0, 0, 0, int(al * 0.5)))
        ov = Image.alpha_composite(ov, sh.filter(ImageFilter.GaussianBlur(3)))
        ImageDraw.Draw(ov).polygon(cursor_poly(cx, cy, s), fill=(255, 255, 255, al),
                                   outline=(10, 10, 10, al), width=3)
    if drew:
        fr = Image.alpha_composite(fr.convert("RGBA"), ov.resize((W, H), Image.LANCZOS)).convert("RGB")
    return fr


def contact_sheet(frames, fps, out, step):
    picks = list(range(0, len(frames), step))
    cols, tw, th = 6, 320, round(320 * H / W)
    sheet = Image.new("RGB", (cols * tw, math.ceil(len(picks) / cols) * th))
    d = ImageDraw.Draw(sheet)
    for k, i in enumerate(picks):
        x, y = (k % cols) * tw, (k // cols) * th
        sheet.paste(Image.open(frames[i]).resize((tw, th), Image.LANCZOS), (x, y))
        d.rectangle((x, y, x + 40, y + 12), fill=(0, 0, 0))
        d.text((x + 3, y + 1), f"{i / fps:.1f}s", fill=(255, 255, 0))
    sheet.save(out)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("cap", type=Path)
    ap.add_argument("--out", type=Path)
    ap.add_argument("--fps", type=float, default=12)
    ap.add_argument("--sheet", type=Path, help="also write a contact sheet of every half second")
    ap.add_argument("--dither", default="bayer:bayer_scale=4")
    a = ap.parse_args()
    src, fps = Source(a.cap), a.fps
    work = a.cap / "compose"
    shutil.rmtree(work, ignore_errors=True)
    (work / "f").mkdir(parents=True)
    frames = []
    for bi, b in enumerate(BEATS):
        for j in range(round(b["len"] * fps)):
            t = j / fps
            tq = math.floor(t * b["q"]) / b["q"] if "q" in b else t
            fr = render(t, b, src.at(lerp_keys(b["map"], tq)))
            frames.append(work / "f" / f"{len(frames):05d}.png")
            fr.save(frames[-1])
        print(f"beat {bi} {b['len']}s -> {len(frames)} frames", flush=True)
    out = a.out or a.cap / "hero.gif"
    pal, seq = work / "palette.png", str(work / "f" / "%05d.png")
    subprocess.run([FF, "-loglevel", "error", "-y", "-framerate", str(fps), "-i", seq, "-vf",
                    "palettegen=max_colors=256:stats_mode=full", str(pal)], check=True)
    subprocess.run([FF, "-loglevel", "error", "-y", "-framerate", str(fps), "-i", seq, "-i", str(pal),
                    "-lavfi", f"paletteuse=dither={a.dither}:diff_mode=rectangle", "-loop", "0",
                    str(out)], check=True)
    print(f"gif {out}: {len(frames)} frames, {len(frames) / fps:.1f} s, {os.path.getsize(out)} bytes")
    if a.sheet:
        contact_sheet(frames, fps, a.sheet, int(fps / 2))


if __name__ == "__main__":
    sys.exit(main())
