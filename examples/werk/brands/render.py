# SPDX-License-Identifier: MIT
"""Rebuild marks.png from local checkouts only. See README.md for sources."""
import base64
from io import BytesIO
from pathlib import Path
import sys

from PIL import Image, ImageChops, ImageOps
from playwright.sync_api import sync_playwright

here = Path(__file__).resolve().parent
root = Path(sys.argv[1]) if len(sys.argv) > 1 else here.parents[3]
logos = root / 'werk/apps/desktop/src/renderer/src/assets/provider-logos'
extra = {
    'claude': root / 'opencode/packages/ui/src/assets/icons/file-types/claude.svg',
    'goose': root / 'goose/documentation/static/img/goose.svg',
    'qwen': root / 'qwen-code/packages/vscode-ide-companion/assets/sidebar-icon.svg',
}
keys = [line.split()[0] for line in (here / 'marks.txt').read_text().splitlines()]
columns, tile = 16, 96
atlas = Image.new('L', (columns * tile, ((len(keys) + columns - 1) // columns) * tile))

# SVG as an image (not document markup): no script execution or external resources.
render = '''async svg => {
    const img = new Image();
    img.src = 'data:image/svg+xml;base64,' + svg;
    await img.decode();
    const canvas = document.createElement('canvas');
    const scale = 512 / Math.max(img.naturalWidth, img.naturalHeight);
    canvas.width = Math.round(img.naturalWidth * scale);
    canvas.height = Math.round(img.naturalHeight * scale);
    canvas.getContext('2d').drawImage(img, 0, 0, canvas.width, canvas.height);
    return canvas.toDataURL().split(',')[1];
}'''

with sync_playwright() as playwright:
    browser = playwright.chromium.launch(channel='chrome')
    page = browser.new_page(offline=True)
    for i, key in enumerate(keys):
        src = extra.get(key, logos / (key + '.svg'))
        try:
            png = page.evaluate(render, base64.b64encode(src.read_bytes()).decode())
        except Exception as exc:
            raise RuntimeError(f'Cannot render {src}') from exc
        image = Image.open(BytesIO(base64.b64decode(png))).convert('RGBA')
        mask = image.getchannel('A')
        if key in {'zenmux', 'frogbot', 'orcarouter', 'atomic-chat'}:
            # White cutouts or an embedded raster with its own solid background.
            coverage = ImageOps.invert(image.convert('L')).point(lambda v: max(0, v - 10))
            mask = ImageOps.autocontrast(ImageChops.multiply(mask, coverage))
        if not mask.getbbox():
            raise ValueError(f'Empty mark: {key}')
        mask = ImageOps.contain(mask.crop(mask.getbbox()), (tile - 4, tile - 4), Image.Resampling.LANCZOS)
        x = (i % columns) * tile + (tile - mask.width) // 2
        y = (i // columns) * tile + (tile - mask.height) // 2
        atlas.paste(mask, (x, y))
    browser.close()

# Palette entries differ only by alpha: one byte per pixel, with full 8-bit coverage.
atlas.putpalette(bytes(256 * 3))
atlas.save(here / 'marks.png', transparency=bytes(range(256)), optimize=True)
print(f'{len(keys)} masks, {atlas.size}, {(here / "marks.png").stat().st_size:,} bytes')
