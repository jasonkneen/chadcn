"""Smoke test the shared Qt WebAssembly gallery using Playwright and Chrome."""
import re
from pathlib import Path

from playwright.sync_api import sync_playwright

URL = 'http://127.0.0.1:8790/'
CATALOG = Path(__file__).resolve().parents[1] / 'examples/wasm/werk/catalog.hpp'


def check(page):
    errors = []
    page.on('pageerror', lambda error: errors.append(str(error)))
    page.set_default_timeout(10000)
    page.goto(URL + '#werk-composer', wait_until='domcontentloaded')
    gallery = page.locator('#gallery')
    windows = gallery.locator('.qt-window:visible')
    page.wait_for_selector('#gallery canvas:visible, #status[role=alert]')
    assert not page.locator('#status').is_visible(), page.locator('#status').inner_text()
    entries = re.findall(r'\{"(werk-[\w-]+)", "[^"]+", "[^"]+", "([^"]+)"\}', CATALOG.read_text())
    names = [slug for slug, _ in entries]
    assert len(set(names)) == 29
    assert len({name for _, group in entries for name in group.split()}) == 113

    def settle():
        page.evaluate('() => new Promise(done => requestAnimationFrame(() => requestAnimationFrame(() => requestAnimationFrame(done))))')
        assert not errors, errors
        assert not page.locator('body > :not(#gallery) :is(button, input, select, textarea)').count()
        assert not page.locator('select').count(), 'Unexpected native HTML dropdown'

    def show(name):
        page.evaluate('slug => {location.hash = slug}', name)
        page.wait_for_selector(f'#gallery[data-page="{name}"] .qt-window:visible')
        settle()

    show('werk-composer')
    # The header, navigation and editor now share one full-window Qt canvas.
    page.mouse.click(635, 340)
    for token, accept in [('@', 'Enter'), ('/', 'Tab')]:
        page.keyboard.type(token)
        windows.nth(1).wait_for()
        popup = windows.nth(1).bounding_box()
        assert popup['width'] == 340 and popup['height'] > 100, popup
        assert 0 <= popup['x'] <= page.viewport_size['width'] - popup['width'] + 1
        assert 0 <= popup['y'] <= page.viewport_size['height'] - popup['height'] + 1
        page.keyboard.press('ArrowDown')
        page.keyboard.press(accept)
        windows.nth(1).wait_for(state='hidden')
    page.keyboard.type('@')
    windows.nth(1).wait_for()
    page.keyboard.press('Escape')
    windows.nth(1).wait_for(state='hidden')

    # Search and activate a Qt directory entry, not a DOM hash link.
    page.mouse.click(155, 195)
    page.keyboard.type('DiffViewer')
    page.keyboard.press('Enter')
    page.wait_for_selector('#gallery[data-page="werk-diff"]')
    page.mouse.click(155, 195)
    page.keyboard.press('Escape')
    page.mouse.click(1209, 28)
    page.wait_for_selector('body[data-mode="dark"]')

    def check_panes(mobile):
        # Compare the second editor itself, not a button's hover/focus outline.
        # Switching to Single must remove it, then Split must bring it back.
        x, y = (20, 320) if mobile else (330, 228)
        clip = {'x': x + (0 if mobile else 440), 'y': y + (330 if mobile else 75),
                'width': 260, 'height': 110}
        split = page.screenshot(clip=clip)
        page.mouse.click(x + (39 if mobile else 763), y + (57 if mobile else 44))
        settle()
        single = page.screenshot(clip=clip)
        assert single != split, 'Single did not merge the tabs'
        page.mouse.click(x + (92 if mobile else 816), y + (57 if mobile else 44))
        settle()
        assert page.screenshot(clip=clip) == split, 'Split did not restore the second editor'

    for width, height in [(1280, 950), (390, 844)]:
        page.set_viewport_size({'width': width, 'height': height})
        settle()
        captures = set()
        for slug in names + ['apps', 'studio', 'blocks', 'elements', 'themes', 'chat', 'components', 'component-card']:
            show(slug)
            if slug == 'werk-panes':
                check_panes(width < 500)
            image = page.screenshot(clip={'x': 0, 'y': 135, 'width': width, 'height': height - 135})
            assert image not in captures, f'{slug} did not paint a distinct Qt page'
            captures.add(image)
        print(f'{width}px: {len(captures)} Qt views including {len(names)} Werk previews')
    assert not errors, errors
    print('Qt search, theme, split editor and @ / completion checks passed')


if __name__ == '__main__':
    with sync_playwright() as pw:
        browser = pw.chromium.launch(channel='chrome', headless=True)
        try:
            check(browser.new_page(viewport={'width': 1280, 'height': 950}, reduced_motion='reduce'))
        finally:
            browser.close()
