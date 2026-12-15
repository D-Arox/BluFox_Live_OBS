# SPDX-License-Identifier: GPL-2.0-or-later
# Renders the installer's images (installer/windows/images) from the fox mark
# in src/ui/icons/fox.png, at every Windows DPI step Inno Setup 6.7 knows.
# Needs Python 3, Pillow and Playwright with Chromium:
#   pip install pillow playwright && playwright install chromium
#   python3 installer/windows/make-images.py
# The generated PNGs are committed, so building the installer needs none of this.
import asyncio
import base64
import io
import os

from PIL import Image, ImageDraw
from playwright.async_api import async_playwright

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, 'images')
FOX = os.path.join(HERE, '..', '..', 'src', 'ui', 'icons', 'fox.png')
fox_b64 = base64.b64encode(open(FOX, 'rb').read()).decode()

BG = '#151922'      # WizardBackColor
HEADER = '#10131a'  # the inner pages' header band
# Inno Setup 6.6+ client area per DPI (WizardBackImageFile table; 497:360).
SIZES = {100: (596, 432), 125: (796, 576), 150: (994, 720), 175: (1193, 864),
         200: (1272, 922), 225: (1471, 1066), 250: (1630, 1148)}
# The welcome image area is 164 of 497 wide; the header 58 of the 432 px
# client at 100 % (MainPanel, not scaled by WizardSizePercent).
COLUMN = 164 / 497
HEADER_AT_100 = 58 / 432


def banner_html(w, h):
    col = round(w * COLUMN)
    k = h / 432  # 1 at 100 %
    return f'''<!doctype html><html><body style="margin:0">
<div style="position:relative;width:{w}px;height:{h}px;background:{BG};overflow:hidden">
 <div style="position:absolute;left:0;top:0;width:{col}px;height:{h}px;overflow:hidden;
   background: radial-gradient(120% 70% at 30% 75%, rgba(255,106,61,.38) 0%, rgba(255,106,61,0) 60%),
               radial-gradient(90% 60% at 80% 10%, rgba(90,144,189,.35) 0%, rgba(90,144,189,0) 60%), #0c1220">
  <img src="data:image/png;base64,{fox_b64}" style="position:absolute;left:{round(col*0.12)}px;top:{round(h*0.2)}px;width:{round(col*0.76)}px;height:{round(col*0.76)}px">
  <div style="position:absolute;left:{round(20*k)}px;bottom:{round(70*k)}px;font-family:'Inter Display','Inter',sans-serif;font-weight:700;font-size:{round(23*k)}px;letter-spacing:-0.01em;color:#fff;white-space:nowrap">BluFox <span style="color:#ff6a3d">Live</span></div>
  <div style="position:absolute;left:{round(20*k)}px;bottom:{round(52*k)}px;font-family:'Inter',sans-serif;font-size:{round(11.5*k)}px;color:#c5d3e4;white-space:nowrap">for OBS Studio</div>
 </div>
</div></body></html>'''


async def render(html, w, h, path):
    async with async_playwright() as p:
        b = await p.chromium.launch()
        pg = await b.new_page(viewport={'width': w, 'height': h})
        await pg.set_content(html)
        await pg.wait_for_timeout(200)
        await pg.screenshot(path=path, clip={'x': 0, 'y': 0, 'width': w, 'height': h})
        await b.close()


def inner(w, h, path):
    im = Image.new('RGB', (w, h), BG)
    ImageDraw.Draw(im).rectangle([0, 0, w, round(h * HEADER_AT_100) - 1], fill=HEADER)
    im.save(path, optimize=True)


def circle(size, kind):
    s = size * 4
    im = Image.new('RGBA', (s, s), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    if kind == 'done' or kind == 'tick':
        d.ellipse([0, 0, s - 1, s - 1], fill='#5fd38d')
        w = max(2, round(s * (0.09 if kind == 'tick' else 0.1)))
        pts = [(s * 0.28, s * 0.52), (s * 0.44, s * 0.68), (s * 0.73, s * 0.34)]
        d.line(pts, fill='#0b1a10', width=w, joint='curve')
    elif kind == 'now':
        w = round(s * 2 / 22)
        d.ellipse([w / 2, w / 2, s - w / 2, s - w / 2], outline='#3d8af7', width=w)
        r = s * 4 / 22
        d.ellipse([s / 2 - r, s / 2 - r, s / 2 + r, s / 2 + r], fill='#3d8af7')
    else:
        w = round(s * 2 / 22)
        d.ellipse([w / 2, w / 2, s - w / 2, s - w / 2], outline='#454b5a', width=w)
    return im.resize((size, size), Image.LANCZOS)


async def main():
    os.makedirs(OUT, exist_ok=True)
    for pct, (w, h) in SIZES.items():
        await render(banner_html(w, h), w, h, os.path.join(OUT, f'back-welcome-{pct}.png'))
        inner(w, h, os.path.join(OUT, f'back-inner-{pct}.png'))
    fox = Image.open(FOX).convert('RGBA')
    # WizardSmallImageFile: the fox mark, 58 px at 100 %.
    for pct, px in {100: 58, 125: 77, 150: 97, 175: 116, 200: 124, 225: 143, 250: 159}.items():
        fox.resize((px, px), Image.LANCZOS).save(os.path.join(OUT, f'live-mark-{pct}.png'), optimize=True)
    # Step marks (22 px) and the finish tick (56 px), at 1x, 2x and 3x.
    for scale in (1, 2, 3):
        for kind in ('done', 'now', 'todo'):
            circle(22 * scale, kind).save(os.path.join(OUT, f'step-{kind}-{scale}x.png'))
        circle(56 * scale, 'tick').save(os.path.join(OUT, f'tick-{scale}x.png'))
    # SetupIconFile: the fox on a dark rounded square, 16 to 256 px.
    icon = Image.new('RGBA', (256, 256), (0, 0, 0, 0))
    ImageDraw.Draw(icon).rounded_rectangle([0, 0, 255, 255], radius=56, fill='#160e14')
    icon.alpha_composite(fox.resize((196, 196), Image.LANCZOS), (30, 30))
    icon.save(os.path.join(OUT, 'blufox-live.ico'), sizes=[(16, 16), (24, 24), (32, 32), (48, 48), (64, 64), (128, 128), (256, 256)])


asyncio.run(main())
