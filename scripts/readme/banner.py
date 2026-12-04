"""Draws the README banner and the GitHub social preview: the app icon (assets/app-icon.svg) and the
name Giga Strata on the app's background colour. The icon's shapes, the name and the colours are read
from the app's own files (the SVG, Theme.qml), so the images follow the app when those change.

    python scripts/readme/banner.py      # needs Pillow; writes docs/images/readme/*.png
"""

import re
import sys
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont

ROOT = Path(__file__).resolve().parents[2]
THEME = ROOT / "src" / "ui" / "qml" / "Theme.qml"
ICON = ROOT / "assets" / "app-icon.svg"
OUT = ROOT / "docs" / "images" / "readme"
FONT = Path("C:/Windows/Fonts/seguisb.ttf")  # Segoe UI Semibold: the app's face (Theme.uiFamily)


def token(name: str) -> str:
    """A `readonly property ... name: "<value>"` from Theme.qml."""
    text = THEME.read_text(encoding="utf-8")
    m = re.search(rf'readonly property \w+ {name}:\s*(?:qsTr\()?"([^"]+)"', text)
    if not m:
        sys.exit(f"{name} not found in {THEME}")
    return m.group(1)


def draw_icon(px: int) -> Image.Image:
    """The SVG's rounded rectangles drawn at px x px (it is nothing but <rect> elements)."""
    svg = ICON.read_text(encoding="utf-8")
    box = float(re.search(r'viewBox="0 0 ([\d.]+)', svg).group(1))
    ss = 4  # supersampled, then scaled down for smooth edges
    k = px * ss / box
    img = Image.new("RGBA", (px * ss, px * ss), (0, 0, 0, 0))
    d = ImageDraw.Draw(img)
    for attrs in re.findall(r"<rect ([^>]*)/>", svg):
        a = dict(re.findall(r'([\w-]+)="([^"]*)"', attrs))
        x, y, w, h, r = (float(a.get(n, 0)) * k for n in ("x", "y", "width", "height", "rx"))
        stroke = float(a.get("stroke-width", 0)) * k if "stroke" in a else 0
        d.rounded_rectangle((x, y, x + w, y + h), radius=r, fill=a.get("fill"),
                            outline=a.get("stroke"), width=round(stroke))
    return img.resize((px, px), Image.LANCZOS)


def draw(size: tuple[int, int], icon_h: int, text_h: int, path: Path) -> None:
    if not FONT.exists():
        sys.exit(f"{FONT} not found (Segoe UI Semibold)")
    word, bg, text = token("appName"), token("bg"), token("text1")
    img = Image.new("RGB", size, bg)
    icon = draw_icon(icon_h)

    # a font size whose capitals' ink is text_h tall
    font = ImageFont.truetype(str(FONT), 100)
    cap = font.getbbox("G")
    font = ImageFont.truetype(str(FONT), round(100 * text_h / (cap[3] - cap[1])))
    l, t, r, b = font.getbbox(word)
    gt, gb = font.getbbox("G")[1], font.getbbox("G")[3]  # centre on the capitals, not descenders

    between = round(icon_h * 0.28)
    total = icon_h + between + (r - l)
    x = (size[0] - total) / 2
    img.paste(icon, (round(x), (size[1] - icon_h) // 2), icon)
    d = ImageDraw.Draw(img)
    d.text((x + icon_h + between - l, (size[1] - (gb - gt)) / 2 - gt), word, font=font, fill=text)
    OUT.mkdir(parents=True, exist_ok=True)
    img.save(path, optimize=True)
    print(f"{path.relative_to(ROOT)}: {size[0]}x{size[1]}, {path.stat().st_size // 1024} KB")


if __name__ == "__main__":
    draw((1280, 400), 180, 84, OUT / "banner.png")
    draw((1280, 640), 232, 108, OUT / "social-preview.png")
