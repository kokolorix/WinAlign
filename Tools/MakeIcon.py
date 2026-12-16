"""Renders WinAlign.ico, WinAlign48.png, WinAlign256.png and WinAlign.svg.

The picture: a window (navy frame, light blue title bar) with a green
crosshair through its centre, and a second window behind it on the right whose
top and right edges sit on two red guide lines.

Each icon size has its own layout on whole pixels, so straight edges stay
sharp instead of being scaled down from one large drawing. Only rounded
corners and buttons are smoothed. Small sizes leave out details.

    python Tools/MakeIcon.py [output folder]

Needs Pillow (pip install pillow).
"""

import io
import os
import struct
import sys

from PIL import Image, ImageDraw

NAVY = (0, 71, 107, 255)          # window frames and title bar buttons
TITLE = (200, 223, 245, 255)      # title bar
TITLE_SHADE = (135, 182, 221, 255)
HIGHLIGHT = (222, 244, 252, 255)  # inner light edge, large sizes only
WHITE = (255, 255, 255, 255)      # client area
GREEN = (0, 170, 0, 255)          # crosshair
RED = (255, 0, 0, 255)            # guide lines

# Per size, all in pixels; boxes are x0, y0, x1, y1 with x1, y1 exclusive.
#   big    the window being placed; the crosshair marks its centre
#   small  the window behind it on the right, snapped to both guides
#   o      frame width          sep  width of the line under the title bar
#   th     title bar height of big and small (without frame and line)
#   r      width of the red guides: one along the top of small, one along its right
#   c, g   crosshair thickness, gap between crosshair and big
#   rad    corner radius (1 = one pixel cut off, larger values are smoothed)
#   dots   size of the title bar buttons of big and small (0 = none)
#   hl     width of the inner highlight (0 = none)
LAYOUTS = {
    16:  dict(big=(2, 4, 11, 11),    small=(9, 6, 15, 12),     o=1, sep=1, th=(1, 1),   r=1, c=1, g=1, rad=1,  dots=(0, 0), hl=0),
    20:  dict(big=(2, 4, 15, 15),    small=(12, 7, 19, 15),    o=1, sep=1, th=(2, 1),   r=1, c=1, g=1, rad=1,  dots=(0, 0), hl=0),
    24:  dict(big=(2, 5, 17, 18),    small=(14, 8, 23, 18),    o=1, sep=1, th=(2, 1),   r=1, c=1, g=1, rad=1,  dots=(0, 0), hl=0),
    32:  dict(big=(3, 7, 23, 25),    small=(20, 10, 30, 23),   o=2, sep=1, th=(3, 2),   r=2, c=2, g=2, rad=1,  dots=(1, 0), hl=0),
    40:  dict(big=(4, 9, 30, 31),    small=(26, 13, 38, 29),   o=2, sep=1, th=(5, 3),   r=2, c=2, g=2, rad=2,  dots=(1, 1), hl=0),
    48:  dict(big=(6, 10, 36, 38),   small=(32, 15, 46, 34),   o=2, sep=2, th=(6, 4),   r=2, c=2, g=2, rad=3,  dots=(2, 2), hl=0),
    64:  dict(big=(9, 14, 49, 50),   small=(44, 20, 62, 45),   o=3, sep=2, th=(8, 5),   r=2, c=2, g=3, rad=4,  dots=(2, 1), hl=1),
    256: dict(big=(40, 56, 192, 200), small=(176, 82, 248, 178), o=9, sep=4, th=(29, 22), r=8, c=8, g=8, rad=16, dots=(9, 6), hl=5),
}

SS = 8  # supersampling, only matters for rounded corners


def rect(draw, x0, y0, x1, y1, color, radius=0, corners=None):
    """Fills [x0, x1) x [y0, y1) in icon pixels on the supersampled canvas."""
    if x1 <= x0 or y1 <= y0:
        return
    box = (x0 * SS, y0 * SS, x1 * SS - 1, y1 * SS - 1)
    if radius:
        draw.rounded_rectangle(box, radius * SS, fill=color, corners=corners)
    else:
        draw.rectangle(box, fill=color)


def window(img, d, box, lay, th, dots, ndots):
    """A window: frame, title bar with buttons, separator line, client area."""
    x0, y0, x1, y1 = box
    o, sep, rad, hl = lay["o"], lay["sep"], lay["rad"], lay["hl"]
    smooth = rad if rad > 1 else 0
    rect(d, x0, y0, x1, y1, NAVY, smooth)
    ix0, iy0, ix1, iy1 = x0 + o, y0 + o, x1 - o, y1 - o
    inner = max(smooth - o, 0)
    # Title bar, its lower shade and highlight on large sizes.
    rect(d, ix0, iy0, ix1, iy0 + th, TITLE, inner, corners=(True, True, False, False))
    if hl:
        rect(d, ix0, iy0, ix1, iy0 + hl, HIGHLIGHT, inner, corners=(True, True, False, False))
        rect(d, ix0, iy0 + th - hl, ix1, iy0 + th, TITLE_SHADE)
    # Client area below the separator.
    cy0 = iy0 + th + sep
    rect(d, ix0, cy0, ix1, iy1, WHITE, inner, corners=(False, False, True, True))
    if hl:
        rect(d, ix0, cy0, ix1, cy0 + hl, HIGHLIGHT)
        rect(d, ix0, cy0, ix0 + hl, iy1, HIGHLIGHT, inner, corners=(False, False, False, True))
    # Buttons, right aligned, one button width apart.
    if dots:
        x = ix1 - 2 * dots
        y = iy0 + (th - dots) // 2
        for _ in range(ndots):
            if dots >= 4:
                d.ellipse((x * SS, y * SS, (x + dots) * SS - 1, (y + dots) * SS - 1), fill=NAVY)
            else:
                rect(d, x, y, x + dots, y + dots, NAVY)
            x -= 2 * dots
    return (ix0, cy0, ix1, iy1)


def cut_corners(img, box, size):
    """Clears the corner pixels of a frame drawn without smoothing."""
    x0, y0, x1, y1 = box
    for x, y in ((x0, y0), (x1 - 1, y0), (x0, y1 - 1), (x1 - 1, y1 - 1)):
        if 0 <= x < size and 0 <= y < size:
            img.paste((0, 0, 0, 0), (x * SS, y * SS, (x + 1) * SS, (y + 1) * SS))


def render(size):
    lay = LAYOUTS[size]
    img = Image.new("RGBA", (size * SS, size * SS), (0, 0, 0, 0))
    d = ImageDraw.Draw(img)
    r, c, g = lay["r"], lay["c"], lay["g"]
    sx0, sy0, sx1, sy1 = lay["small"]
    bx0, by0, bx1, by1 = lay["big"]
    assert sx1 + r == size, f"right guide not at the edge at {size}"

    # Guides along the top and the right of the small window.
    rect(d, 0, sy0 - r, size, sy0, RED)
    rect(d, sx1, 0, size, size, RED)

    window(img, d, lay["small"], lay, lay["th"][1], lay["dots"][1], 2)
    if lay["rad"] == 1:
        cut_corners(img, lay["small"], size)
    # The big window's left side and corners would be visible through the cut
    # corners of the small one, so it is drawn after.
    window(img, d, lay["big"], lay, lay["th"][0], lay["dots"][0], 3)
    if lay["rad"] == 1:
        cut_corners(img, lay["big"], size)

    # Crosshair through the big window's centre, outside the window only.
    w, h = bx1 - bx0, by1 - by0
    assert (w - c) % 2 == 0 and (h - c) % 2 == 0, f"crosshair not centred at {size}"
    mx, my = bx0 + (w - c) // 2, by0 + (h - c) // 2
    rect(d, mx, 0, mx + c, by0 - g, GREEN)
    rect(d, mx, by1 + g, mx + c, size, GREEN)
    rect(d, 0, my, bx0 - g, my + c, GREEN)
    if size >= 32:  # too busy across the small window below that
        rect(d, bx1 + g, my, sx1, my + c, GREEN)

    return img.reduce(SS)


def bmp_entry(img):
    """32-bit DIB with AND mask, as classic icon entries are stored."""
    w, h = img.size
    header = struct.pack("<IiiHHIIiiII", 40, w, h * 2, 1, 32, 0, 0, 0, 0, 0, 0)
    px = img.tobytes("raw", "BGRA")
    rows = [px[y * w * 4:(y + 1) * w * 4] for y in range(h)][::-1]
    stride = ((w + 31) // 32) * 4
    mask = bytearray()
    for y in range(h - 1, -1, -1):
        row = bytearray(stride)
        for x in range(w):
            if img.getpixel((x, y))[3] == 0:
                row[x // 8] |= 0x80 >> (x % 8)
        mask += row
    return header + b"".join(rows) + bytes(mask)


def ico(images):
    """Icon file: BMP entries below 256, PNG for 256 (as Windows itself does)."""
    entries = []
    for size, img in sorted(images.items()):
        if size >= 256:
            buf = io.BytesIO()
            img.save(buf, "PNG", optimize=True)
            entries.append((size, buf.getvalue()))
        else:
            entries.append((size, bmp_entry(img)))
    out = struct.pack("<HHH", 0, 1, len(entries))
    offset = 6 + 16 * len(entries)
    for size, data in entries:
        dim = 0 if size >= 256 else size
        out += struct.pack("<BBBBHHII", dim, dim, 0, 0, 1, 32, len(data), offset)
        offset += len(data)
    return out + b"".join(data for _, data in entries)


def hexcolor(c):
    return "#{:02X}{:02X}{:02X}".format(*c[:3])


def svg():
    """The 256 layout as SVG, for documentation and further editing."""
    lay = LAYOUTS[256]
    out = []

    def r(x0, y0, x1, y1, color, rad=0, top=True, bottom=True):
        if x1 <= x0 or y1 <= y0:
            return
        if not rad:
            out.append(f'  <rect x="{x0}" y="{y0}" width="{x1 - x0}" height="{y1 - y0}" fill="{hexcolor(color)}"/>')
            return
        t, b_ = (rad if top else 0), (rad if bottom else 0)
        out.append(f'  <path d="M{x0} {y0 + t}A{t} {t} 0 0 1 {x0 + t} {y0}H{x1 - t}A{t} {t} 0 0 1 {x1} {y0 + t}'
                   f'V{y1 - b_}A{b_} {b_} 0 0 1 {x1 - b_} {y1}H{x0 + b_}A{b_} {b_} 0 0 1 {x0} {y1 - b_}Z" '
                   f'fill="{hexcolor(color)}"/>')

    def win(box, th, dots, n):
        x0, y0, x1, y1 = box
        o, sep, rad, hl = lay["o"], lay["sep"], lay["rad"], lay["hl"]
        inner = rad - o
        r(x0, y0, x1, y1, NAVY, rad)
        ix0, iy0, ix1, iy1 = x0 + o, y0 + o, x1 - o, y1 - o
        r(ix0, iy0, ix1, iy0 + th, TITLE, inner, bottom=False)
        r(ix0, iy0, ix1, iy0 + hl, HIGHLIGHT, inner, bottom=False)
        r(ix0, iy0 + th - hl, ix1, iy0 + th, TITLE_SHADE)
        cy0 = iy0 + th + sep
        r(ix0, cy0, ix1, iy1, WHITE, inner, top=False)
        r(ix0, cy0, ix1, cy0 + hl, HIGHLIGHT)
        r(ix0, cy0, ix0 + hl, iy1 - inner, HIGHLIGHT)
        x, y = ix1 - 2 * dots, iy0 + (th - dots) // 2
        for _ in range(n):
            out.append(f'  <circle cx="{x + dots / 2}" cy="{y + dots / 2}" r="{dots / 2}" fill="{hexcolor(NAVY)}"/>')
            x -= 2 * dots

    size, rw, c, g = 256, lay["r"], lay["c"], lay["g"]
    sx0, sy0, sx1, sy1 = lay["small"]
    bx0, by0, bx1, by1 = lay["big"]
    r(0, sy0 - rw, size, sy0, RED)
    r(sx1, 0, size, size, RED)
    win(lay["small"], lay["th"][1], lay["dots"][1], 2)
    win(lay["big"], lay["th"][0], lay["dots"][0], 3)
    mx, my = bx0 + (bx1 - bx0 - c) // 2, by0 + (by1 - by0 - c) // 2
    r(mx, 0, mx + c, by0 - g, GREEN)
    r(mx, by1 + g, mx + c, size, GREEN)
    r(0, my, bx0 - g, my + c, GREEN)
    r(bx1 + g, my, sx1, my + c, GREEN)
    return "\n".join([
        '<!-- Generated by Tools/MakeIcon.py; edit LAYOUTS there instead. -->',
        '<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 256 256" width="256" height="256">',
        *out, '</svg>', ''])


def main():
    out = sys.argv[1] if len(sys.argv) > 1 else os.path.join(os.path.dirname(__file__), "..")
    images = {s: render(s) for s in LAYOUTS}
    with open(os.path.join(out, "WinAlign.ico"), "wb") as f:
        f.write(ico(images))
    images[48].save(os.path.join(out, "WinAlign48.png"))
    images[256].save(os.path.join(out, "WinAlign256.png"))
    with open(os.path.join(out, "WinAlign.svg"), "w", newline="\n") as f:
        f.write(svg())


if __name__ == "__main__":
    main()
