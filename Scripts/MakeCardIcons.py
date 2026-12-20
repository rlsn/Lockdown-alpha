"""Frames every card icon by its type (PO 2026-12-12, card icon candidate A): the outer shape tells the type at any size.

- Element cards (the five that give a skill its element): a circle plate in the element's colour, glyph tinted to match.
- Build cards (install on a skill): a dark rounded square with a purple outline.
- Body cards (install on the body only): a diamond plate with a magenta outline, glyph in magenta.

Playtest 2026-12-20 (构筑卡牌ui图标更简洁、形状区别大、小图标可识别): the three plates are a circle, a square and a diamond
(no longer a rounded square and a hexagon, which blur together at 26 px); every glyph is trimmed to its own drawing before
it is placed, so it fills its plate instead of floating in its source margins, and it carries a dark rim that keeps it off the
plate at small sizes.

Input: the unframed glyph of each card, SourceData/CardGlyphs/<icon_id>.png (any square RGBA). Output: the framed
128x128 RGBA SourceData/UI/Icons/<icon_id>.png, and its sha256 in SourceData/UI/ui_icons.json. Nothing is drawn by hand:
re-running the script reproduces every card icon. Import afterwards with Scripts/ImportDemoArt.ps1 -Mode ImportUI.

Usage: python -B Scripts/MakeCardIcons.py [--sheet <contact-sheet.png>]
"""
import argparse
import hashlib
import json
import math
import os
import sys

from PIL import Image, ImageChops, ImageDraw, ImageFilter

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
GLYPHS = os.path.join(ROOT, 'SourceData', 'CardGlyphs')
ICONS = os.path.join(ROOT, 'SourceData', 'UI', 'Icons')
MANIFEST = os.path.join(ROOT, 'SourceData', 'UI', 'ui_icons.json')
CONTENT = os.path.join(ROOT, 'SourceData', 'Demo', 'content.json')

S = 1024  # drawn at 8x, then reduced to the 128 px export for smooth edges
OUT = 128
PURPLE = (170, 110, 255)
MAGENTA = (255, 60, 150)
# The element a card gives its skill (its skill_element card's status op) and that element's colour.
ELEMENT_OPS = {'burn': (255, 120, 40), 'chill': (120, 220, 255), 'wet': (60, 140, 255), 'electrify': (255, 225, 60),
               'rot': (140, 210, 70)}


def card_kinds():
    """(icon id, kind, colour) for every card: kind is 'element', 'build' or 'body'."""
    with open(CONTENT, encoding='utf-8-sig') as f:
        content = json.load(f)
    icons = {row['id']: row.get('icon_id') for row in content['display']}
    out = []
    for card in content['cards']:
        icon = icons.get(card['id'])
        if not icon:
            sys.exit(f'card {card["id"]} has no display icon')
        ops = [e['op'] for e in card.get('effects', [])]
        element = next((ELEMENT_OPS[op] for op in ops if op in ELEMENT_OPS), None) if 'skill_element' in ops else None
        if element:
            out.append((icon, 'element', element))
        elif card['form'] == 'body':
            out.append((icon, 'body', MAGENTA))
        else:
            out.append((icon, 'build', PURPLE))
    return out


def tint(glyph, rgb):
    """The glyph's lights stay white and its darks ink; the midtones take the type's colour by their brightness."""
    lum = glyph.convert('L')
    light = lum.point(lambda v: 255 if v > 209 else 0)
    dark = lum.point(lambda v: 255 if v < 31 else 0)
    layers = []
    for channel, value in zip('RGB', rgb):
        mid = lum.point(lambda v, c=value: min(255, int(c * (0.45 + 0.75 * v / 255.0))))
        mid = Image.composite(Image.new('L', glyph.size, 255), mid, light)
        mid = Image.composite(Image.new('L', glyph.size, {'R': 12, 'G': 12, 'B': 18}[channel]), mid, dark)
        layers.append(mid)
    return Image.merge('RGBA', layers + [glyph.getchannel('A')])


def medallion(glyph):
    """A glyph painted edge to edge on its own square (its corners opaque) fades out in a soft disc, so no square shows."""
    alpha = glyph.getchannel('A')
    w, h = glyph.size
    corners = [alpha.getpixel((x, y)) for x in (0, w - 1) for y in (0, h - 1)]
    if sum(corners) / 4 < 128:
        return glyph
    disc = Image.new('L', glyph.size, 0)
    ImageDraw.Draw(disc).ellipse((w * 0.08, h * 0.08, w * 0.92, h * 0.92), fill=255)
    disc = disc.filter(ImageFilter.GaussianBlur(w * 0.04))
    glyph.putalpha(ImageChops.multiply(alpha, disc))
    return glyph


def trimmed(glyph):
    """The glyph cut to its drawn pixels (alpha over 24), centred on a square: its source margins no longer shrink it."""
    glyph = glyph.convert('RGBA')
    box = glyph.getchannel('A').point(lambda v: 255 if v > 24 else 0).getbbox()
    if not box:
        return glyph
    art = glyph.crop(box)
    side = max(art.size)
    out = Image.new('RGBA', (side, side), (0, 0, 0, 0))
    out.paste(art, ((side - art.size[0]) // 2, (side - art.size[1]) // 2))
    return out


def rimmed(art, width):
    """A dark rim of width px around the glyph's silhouette, under it, so a small icon still separates from its plate."""
    alpha = art.getchannel('A').point(lambda v: 255 if v > 40 else 0)
    # Grown at an eighth of the size (a wide max filter at full size is slow), then smoothed back up.
    small = alpha.resize((max(1, art.size[0] // 8), max(1, art.size[1] // 8)), Image.BILINEAR).point(lambda v: 255 if v > 0 else 0)
    small = small.filter(ImageFilter.MaxFilter(max(1, width // 8) * 2 + 1))
    grown = small.resize(art.size, Image.BILINEAR).filter(ImageFilter.GaussianBlur(width * 0.3))
    rim = Image.new('RGBA', art.size, (8, 8, 14, 0))
    rim.putalpha(grown)
    rim.alpha_composite(art)
    return rim


def diamond(inset):
    """The body plate: a square on its point, inset px inside the icon's edge (by its corners)."""
    c, r = S / 2, S / 2 - inset
    return [(c, c - r), (c + r, c), (c, c + r), (c - r, c)]


def hexagon(inset):
    k = S / 256.0
    pts = [(128, 6), (242, 50), (242, 150), (128, 250), (14, 150), (14, 50)]
    cx, cy = S / 2, S / 2
    out = []
    for x, y in pts:
        x, y = x * k, y * k
        d = math.hypot(x - cx, y - cy)
        out.append((cx + (x - cx) * (d - inset) / d, cy + (y - cy) * (d - inset) / d))
    return out


def frame(kind, rgb, glyph):
    k = S / 256.0
    im = Image.new('RGBA', (S, S), (0, 0, 0, 0))
    plate = Image.new('L', (S, S), 0)
    d, m = ImageDraw.Draw(im), ImageDraw.Draw(plate)
    if kind == 'element':
        box = (10 * k, 10 * k, S - 10 * k, S - 10 * k)
        d.ellipse(box, fill=tuple(int(v * 0.28) for v in rgb) + (255,))
        m.ellipse((22 * k, 22 * k, S - 22 * k, S - 22 * k), fill=255)
        scale, dy = 0.62, 0
    elif kind == 'build':
        box = (16 * k, 16 * k, S - 16 * k, S - 16 * k)
        d.rounded_rectangle(box, int(8 * k), fill=(30, 24, 48, 255))
        m.rounded_rectangle((26 * k, 26 * k, S - 26 * k, S - 26 * k), int(6 * k), fill=255)
        scale, dy = 0.74, 0
    else:
        d.polygon(diamond(4 * k), fill=(48, 14, 34, 255))
        m.polygon(diamond(20 * k), fill=255)
        scale, dy = 0.58, 0
    side = int(S * scale)
    art = rimmed(tint(medallion(trimmed(glyph).resize((side, side), Image.LANCZOS)), rgb), int(10 * k))
    layer = Image.new('RGBA', (S, S), (0, 0, 0, 0))
    layer.paste(art, ((S - side) // 2, int((S - side) // 2 + dy)))
    # The glyph stays inside the plate (a square painting would otherwise break the outline).
    layer.putalpha(ImageChops.multiply(layer.getchannel('A'), plate))
    im.alpha_composite(layer)
    if kind == 'element':
        d.ellipse(box, outline=rgb + (255,), width=int(12 * k))
    elif kind == 'build':
        d.rounded_rectangle(box, int(8 * k), outline=rgb + (255,), width=int(12 * k))
    else:
        p = diamond(10 * k)
        d.line(p + [p[0], p[1]], fill=rgb + (255,), width=int(12 * k), joint='curve')
    return im.resize((OUT, OUT), Image.LANCZOS)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--sheet', help='also write a contact sheet of every card icon at three sizes')
    args = parser.parse_args()
    cards = card_kinds()
    with open(MANIFEST, encoding='utf-8') as f:
        manifest = json.load(f)
    rows = {row['id']: row for row in manifest['icons']}
    made = []
    for icon, kind, rgb in cards:
        source = os.path.join(GLYPHS, icon + '.png')
        if not os.path.exists(source):
            sys.exit(f'missing glyph {source}')
        if icon not in rows:
            sys.exit(f'{icon} is not listed in ui_icons.json')
        out = frame(kind, rgb, Image.open(source))
        path = os.path.join(ICONS, icon + '.png')
        out.save(path, optimize=True)
        with open(path, 'rb') as f:
            rows[icon]['sha256'] = hashlib.sha256(f.read()).hexdigest()
        rows[icon]['width'] = rows[icon]['height'] = OUT
        made.append((icon, kind, out))
    with open(MANIFEST, 'w', encoding='utf-8', newline='\n') as f:
        json.dump(manifest, f, ensure_ascii=False, indent=2)
        f.write('\n')
    print(f'framed {len(made)} card icons: ' + ', '.join(f'{n} {k}' for k, n in
          sorted({k: sum(1 for _, kk, _ in made if kk == k) for _, k, _ in made}.items())))
    if args.sheet:
        sheet_of(made, args.sheet)


def sheet_of(made, path):
    order = {'element': 0, 'build': 1, 'body': 2}
    made = sorted(made, key=lambda m: (order[m[1]], m[0]))
    cols, cell = 12, 150
    rows = (len(made) + cols - 1) // cols
    sheet = Image.new('RGBA', (cols * cell, rows * (cell + 40)), (20, 23, 30, 255))
    d = ImageDraw.Draw(sheet)
    for i, (icon, kind, im) in enumerate(made):
        x, y = (i % cols) * cell, (i // cols) * (cell + 40)
        sheet.alpha_composite(im.resize((96, 96), Image.LANCZOS), (x + 4, y + 4))
        sheet.alpha_composite(im.resize((40, 40), Image.LANCZOS), (x + 104, y + 4))
        sheet.alpha_composite(im.resize((26, 26), Image.LANCZOS), (x + 111, y + 56))
        d.text((x + 4, y + 104), icon.replace('icon_', ''), fill=(210, 210, 220))
    sheet.convert('RGB').save(path)


if __name__ == '__main__':
    main()
