"""New sign pictures in Holyland Mincho: for each sign, a 4x PNG (signs/mNNNN.png, 2048 x 1024) and the game's own
512 x 256 picture made from it (files/msg/mNNNN.tm2, the original's format and header), laid out where the Japanese
picture has its text, the lettering coloured from the original's own stroke colours, the arrows redrawn
(arrow_brush.png for the brush-lettered mine signs, arrow_plain.png for the rest) and lettered with the text.

    python3 make_signs.py OUT_DIR [ID ...]          the retranslation: signs/*.png and files/msg/*.tm2
    python3 make_signs.py --us OUT_DIR [ID ...]     the US text redrawn on the US layout: signs/*.png only
"""
import os, struct, sys
import numpy as np
from PIL import Image, ImageDraw, ImageFont, ImageFilter

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
from signs_data import S

FONT = os.path.join(HERE, 'HolylandMincho.ttf')
TILDE_FONT = os.path.join(HERE, 'DejaVuSerif.ttf')
# the US text where the US picture breaks its lines elsewhere than the text column
US_LINE_SIZES = {89: [1.35, 1.0]}  # (Treasury larger than the line under it)
US_BREAKS = {18: 'The Great Forest Warriors lay\nhere.\nMay they rest forever in peace.'}
# the extracted pictures (jp/, us/: mNNNN.png) and the US disc's msg/mNNNN.tm2 files (tm2/), beside this folder
SRC = os.environ.get('KF4_SIGNS_DIR', os.path.join(HERE, '..'))
TM2 = os.environ.get('KF4_SIGNS_TM2', os.path.join(SRC, 'tm2'))
K = 4
W, H = 512 * K, 256 * K
SKIP = {1, 2, 2016, 9999}
BRUSH = {10, 11, 14}  # the mine signs, brush-lettered: the brush arrow
WEIGHT = 0.022  # the strokes thickened by this much of the font's size (0 the font's own)


def load(disc, n):
    return np.array(Image.open(os.path.join(SRC, disc, 'm%04d.png' % n)).convert('RGBA'))


def ink_lines(a, gap=3):
    """The rows of ink as bands [(top, bottom)], small gaps closed"""
    rows = np.where((a[:, :, 3] > 40).sum(1) > 0)[0]
    if len(rows) == 0:
        return []
    bands, start, last = [], rows[0], rows[0]
    for r in rows[1:]:
        if r - last > gap:
            bands.append((start, last + 1))
            start = r
        last = r
    bands.append((start, last + 1))
    return [b for b in bands if b[1] - b[0] >= 4]


def layout(n, lines_en, ref='jp'):
    """Where the Japanese picture has its text: the block's middle, its line pitch, how it is aligned"""
    a = load(ref, n)
    bands = ink_lines(a)
    ink = a[:, :, 3] > 40
    cols = np.where(ink.any(0))[0]
    rows = np.where(ink.any(1))[0]
    x0, x1, y0, y1 = cols[0], cols[-1] + 1, rows[0], rows[-1] + 1
    heights = sorted(b - t for t, b in bands)
    glyph = heights[len(heights) // 2] if heights else 30  # a typical line's height (a kanji's)
    lefts, mids = [], []
    for t, b in bands:
        c = np.where(ink[t:b].any(0))[0]
        lefts.append(c[0])
        mids.append((c[0] + c[-1]) / 2)
    left = len(bands) > 1 and np.std(lefts) + 2 < np.std(mids)
    return dict(cx=(x0 + x1) / 2, cy=(y0 + y1) / 2, x0=x0, glyph=glyph, left=left, block_h=y1 - y0,
                block_w=x1 - x0, bands=len(bands))


def stroke_colours(n, ref='jp'):
    im = load(ref, n).reshape(-1, 4)
    core = im[im[:, 3] >= 120][:, :3]
    if len(core) < 50:
        core = im[im[:, 3] > 40][:, :3]
    return core[np.argsort(core.astype(float).mean(1))]


def texture(cols, seed):
    """Noise through the original's stroke colours, darkest to lightest; streaked across as the originals are"""
    rng = np.random.default_rng(seed)
    coarse = Image.fromarray((rng.random((H // 24, W // 64)) * 255).astype('uint8')).resize((W, H), Image.BICUBIC)
    fine = Image.fromarray((rng.random((H // 3, W // 12)) * 255).astype('uint8')).resize((W, H), Image.BICUBIC)
    t = np.array(coarse, float) * 0.55 + np.array(fine, float) * 0.45
    t = (t - t.min()) / (t.max() - t.min() + 1e-9)
    idx = np.clip((t * (len(cols) - 1)).astype(int), 0, len(cols) - 1)
    return cols[idx].astype(float)


_ARROW = {}


def arrow_mask(n, which, width):
    """The redrawn arrow for sign n, pointing `which` way, `width` pixels wide, as coverage (L)"""
    style = 'arrow_brush' if n in BRUSH else 'arrow_plain'
    if style not in _ARROW:
        _ARROW[style] = Image.open(os.path.join(HERE, style + '.png')).convert('L')
    art = _ARROW[style]
    art = art.resize((max(1, int(width)), max(1, int(art.height * width / art.width))), Image.LANCZOS)
    return art.transpose(Image.FLIP_LEFT_RIGHT) if which == '\u2190' else art


def make(n, text, ref='jp'):
    lines = text.split('\n')
    L = layout(n, lines, ref)
    reach = 1.75 if ref == 'us' else 1.25  # an arrow's length in letter sizes (the US pictures' are longer)
    # the font's size: the Japanese line's height for the capitals, smaller for a wordy sign so it fits
    px = L['glyph'] * 1.0
    pitch = px * 1.32
    f = ImageFont.truetype(FONT, int(px * K))

    def width(line):
        return sum(f.getlength(c) for c in line) / K

    if ref == 'us':  # (the US text redrawn where the US picture has it: as wide as its widest line, or as tall)
        def span(size):  # (the lettering's real extent: its widest line, its first line's top to its last's foot)
            g = ImageFont.truetype(FONT, int(size * K))
            w = max(sum(g.getlength(c) for c in l.replace('\u2190', '').replace('\u2192', '')) / K +
                    (size * (reach + 0.3) if ('\u2190' in l or '\u2192' in l) else 0) for l in lines if l)
            ink = [(i, g.getbbox(l.strip('\u2190\u2192 '))) for i, l in enumerate(lines) if l.strip('\u2190\u2192 ')]
            first, last = ink[0], ink[-1]
            h = size * 1.32 * (last[0] - first[0]) + (last[1][3] - first[1][1]) / K
            return w, h
        for _ in range(3):
            w, h = span(px)
            px *= min(L['block_w'] / w, L['block_h'] / h)
        pitch = px * 1.32
    for _ in range(40):
        f = ImageFont.truetype(FONT, int(px * K))
        widest = max(width(l.replace('←', '').replace('→', '')) + (px * (reach + 0.3) if ('←' in l or '→' in l) else 0)
                     for l in lines if l)
        tall = pitch * len(lines)
        if widest <= 488 and tall <= 244:
            break
        px *= 0.95
        pitch = px * 1.32
    sw = max(1, int(round(px * K * WEIGHT)))
    mask = Image.new('L', (W, H), 0)
    d = ImageDraw.Draw(mask)
    arrows = []
    asc = f.getbbox('H')[1]  # the capitals' top below the drawing point
    cap = f.getbbox('H')[3] - asc
    y = (L['cy'] - pitch * len(lines) / 2 + (pitch - cap / K) / 2) * K - asc
    sizes = US_LINE_SIZES.get(n, []) if ref == 'us' else []
    for i_line, line in enumerate(lines):
        grow = sizes[i_line] if i_line < len(sizes) else 1.0  # (a line lettered larger, as the picture has it)
        fl = ImageFont.truetype(FONT, int(px * K * grow)) if grow != 1.0 else f
        arrow_w = px * reach * K
        has_l, has_r = line.startswith('←'), line.endswith('→')
        body = line.strip('←→ ').strip()
        bw = sum(fl.getlength(c) for c in body) + (arrow_w + px * 0.3 * K) * (has_l + has_r)
        if L['left'] and len(lines) > 1:
            x = L['x0'] * K
        else:
            x = L['cx'] * K - bw / 2
        if has_l:
            arrows.append(('←', x, y + asc, arrow_w, cap))
            x += arrow_w + px * 0.3 * K
        for c in body:
            if c == '~':  # (the font's tilde sits high, like an apostrophe: a serif one at the middle of the line)
                t = ImageFont.truetype(TILDE_FONT, int(px * K))
                d.text((x, y + asc + cap * 0.6 - (t.getbbox('~')[1] + t.getbbox('~')[3]) / 2),
                       c, fill=255, font=t, stroke_width=sw, stroke_fill=255)
                x += t.getlength(c)
                continue
            d.text((x, y - (fl.getbbox('H')[3] - f.getbbox('H')[3])), c, fill=255, font=fl, stroke_width=sw,
                   stroke_fill=255)  # (a larger line keeps its foot where the line's is)
            x += fl.getlength(c)
        if has_r:
            arrows.append(('→', x + px * 0.3 * K, y + asc, arrow_w, cap))
        y += pitch * K
    for which, x, ytop, aw, cap in arrows:  # (lettered with the text: the same texture, rim and edge)
        art = arrow_mask(n, which, aw)
        at = (int(x), int(ytop + cap * 0.55 - art.height / 2))
        layer = Image.new('L', (W, H), 0)
        layer.paste(art, at)
        mask = Image.fromarray(np.maximum(np.array(mask), np.array(layer)))
    tex = texture(stroke_colours(n, ref), n)
    m = np.array(mask, float) / 255
    rim = max(3, int(round(px * K * 0.05)) | 1)  # (the darker edge as wide for the letters' size: odd, for MinFilter)
    inner = np.array(mask.filter(ImageFilter.MinFilter(rim)), float) / 255
    shade = 0.70 + 0.30 * inner  # (darker at the strokes' edges, as the originals)
    rgb = np.clip(tex * shade[..., None], 0, 255)
    out = Image.fromarray(np.dstack([rgb, m * 255]).astype('uint8'), 'RGBA')
    return out


def to_tm2(n, big):
    """The game's picture: the 4x picture made 512 x 256 and given the original's format (its header kept)"""
    orig = open(os.path.join(TM2, 'm%04d.tm2' % n), 'rb').read()
    psize = struct.unpack_from('<I', orig, 4)[0]
    tex0 = struct.unpack_from('<Q', orig, 0x10)[0]
    psm = (tex0 >> 20) & 0x3F
    clut_len = len(orig) - 0x20 - psize
    small = big.resize((512, 256), Image.LANCZOS)
    colours = 16 if psm == 0x14 else 256
    q = small.quantize(colors=colours, method=Image.Quantize.FASTOCTREE, dither=Image.Dither.NONE)
    pal = q.getpalette(rawmode='RGBA')[:colours * 4] if hasattr(q, 'getpalette') else None
    pal = (pal + [0] * (colours * 4))[:colours * 4]
    idx = np.array(q, dtype=np.uint8).reshape(-1)
    if psm == 0x14:
        px = (idx[0::2] & 15) | ((idx[1::2] & 15) << 4)
        pixels = px.astype(np.uint8).tobytes()
    else:
        pixels = idx.tobytes()
    clut = []
    for i in range(colours):
        r, g, b, a = pal[i * 4:i * 4 + 4]
        clut.append((r, g, b, (a * 128 + 127) // 255))
    if colours == 256:  # (the GS's CLUT order: entries 8-15 and 16-23 of every 32 swapped)
        sw = list(clut)
        for i in range(256):
            j = i + 8 if (i & 0x18) == 0x08 else i - 8 if (i & 0x18) == 0x10 else i
            sw[i] = clut[j]
        clut = sw
    clut_bytes = b''.join(bytes(c) for c in clut)
    clut_bytes = (clut_bytes + b'\0' * clut_len)[:clut_len]
    assert len(pixels) == psize, (len(pixels), psize)
    return orig[:0x20] + pixels + clut_bytes


if __name__ == '__main__':
    args = sys.argv[1:]
    us = args[:1] == ['--us']
    if us:
        args = args[1:]
    out = args[0]
    want = {int(x) for x in args[1:]}
    os.makedirs(out + '/signs', exist_ok=True)
    if not us:
        os.makedirs(out + '/files/msg', exist_ok=True)
    for n, jp, us_text, mod, note in S:
        text = US_BREAKS.get(n, us_text) if us else mod
        if n in SKIP or not text or text.startswith('(left in') or (want and n not in want):
            continue
        big = make(n, text, 'us' if us else 'jp')
        big.save('%s/signs/m%04d.png' % (out, n), optimize=True)
        if not us:
            open('%s/files/msg/m%04d.tm2' % (out, n), 'wb').write(to_tm2(n, big))
    print('made', out)
