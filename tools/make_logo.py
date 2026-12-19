#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Draws the radio wheel tile (logo.png) and the README banner (docs/logo.png)."""
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont

ROOT = Path(__file__).resolve().parent.parent
FONT = "/usr/share/fonts/noto/NotoSans-Black.ttf"
PINK = (236, 64, 150, 255)
WHITE = (255, 255, 255, 255)


def wheel_tile():
    size = 512
    image = Image.new("RGBA", (size, size), (0, 0, 0, 0))
    draw = ImageDraw.Draw(image)
    draw.ellipse((16, 16, size - 16, size - 16), fill=PINK)
    font = ImageFont.truetype(FONT, 104)
    for line, y in (("NON", 150), ("STOP", 256), ("POP", 362)):
        draw.text((size / 2, y), line, font=font, fill=WHITE, anchor="mm")
    image.save(ROOT / "logo.png")


def readme_banner():
    font = ImageFont.truetype(FONT, 96)
    text = "Non-Stop-Pop FM"
    left, top, right, bottom = font.getbbox(text)
    image = Image.new("RGBA", (right - left + 48, bottom - top + 48), (0, 0, 0, 0))
    ImageDraw.Draw(image).text((24 - left, 24 - top), text, font=font, fill=PINK)
    (ROOT / "docs").mkdir(exist_ok=True)
    image.save(ROOT / "docs" / "logo.png")


if __name__ == "__main__":
    wheel_tile()
    readme_banner()
