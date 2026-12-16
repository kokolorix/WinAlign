"""Renders WinAlign.ico, WinAlign48.png, WinAlign256.png and WinAlign.svg.

Each icon size has its own layout on whole pixels, so straight edges stay
sharp instead of being scaled down from one large drawing. Only rounded
corners are smoothed. Small sizes leave out details.

    python Tools/MakeIcon.py [output folder]

Needs Pillow (pip install pillow).
"""

import io
import os
import struct
import sys

from PIL import Image, ImageDraw

BLUE = (28, 111, 232, 255)      # frame and title bar, the app's guide colour
WHITE = (255, 255, 255, 255)    # client area
TITLE_DOT = (190, 216, 250, 255)
GREEN = (22, 163, 74, 255)      # crosshair
RED = (229, 57, 53, 255)        # aligned edge

# Per size, all in pixels:
#   red    x of the red edge and its width; it runs from y0 to y1 (exclusive)
#   win    window x0, y0, x1, y1 (exclusive); its left side is the red edge
#   frame  width of the blue frame (right and bottom), title bar height
#   cross  thickness, gap between arm end and frame, gap in the middle
#   radius corner radius of the window (0 = square)
#   dots   size of the title bar buttons (0 = none)
#   ring   outer radius of the ring around the crosshair (absent = none)
LAYOUTS = {
    16:  dict(red=(0, 2, 1, 15),    win=(0, 3, 16, 13),    frame=(1, 2),   cross=(1, 1, 0),    radius=0,  dots=0),
    20:  dict(red=(0, 2, 1, 19),    win=(0, 4, 20, 17),    frame=(1, 3),   cross=(1, 1, 0),    radius=0,  dots=0),
    24:  dict(red=(0, 2, 2, 22),    win=(0, 5, 23, 19),    frame=(1, 3),   cross=(2, 1, 0),    radius=0,  dots=0),
    32:  dict(red=(0, 3, 2, 30),    win=(0, 7, 31, 26),    frame=(2, 5),   cross=(2, 2, 0),    radius=2,  dots=0),
    40:  dict(red=(1, 3, 3, 37),    win=(1, 8, 38, 31),    frame=(2, 7),   cross=(2, 2, 0),    radius=2,  dots=0),
    48:  dict(red=(2, 4, 4, 44),    win=(2, 10, 46, 38),   frame=(2, 8),   cross=(2, 2, 0),    radius=3,  dots=2),
    64:  dict(red=(2, 5, 4, 60),    win=(2, 13, 61, 50),   frame=(3, 9),   cross=(3, 3, 0),    radius=4,  dots=3),
    256: dict(red=(8, 18, 16, 240), win=(8, 53, 248, 203), frame=(10, 34), cross=(12, 12, 0), radius=14, dots=10, ring=30),
}

SS = 8  # supersampling, only matters for rounded corners


def rect(draw, x0, y0, x1, y1, color, radius=0, corners=None):
    """Fills [x0, x1) x [y0, y1) in icon pixels on the supersampled canvas."""
    box = (x0 * SS, y0 * SS, x1 * SS - 1, y1 * SS - 1)
    if radius:
        draw.rounded_rectangle(box, radius * SS, fill=color, corners=corners)
    else:
        draw.rectangle(box, fill=color)


def render(size):
    lay = LAYOUTS[size]
    img = Image.new("RGBA", (size * SS, size * SS), (0, 0, 0, 0))
    d = ImageDraw.Draw(img)

    wx0, wy0, wx1, wy1 = lay["win"]
    fw, th = lay["frame"]
    rad = lay["radius"]
    rx, rw, ry0, ry1 = lay["red"]
    assert rx == wx0, "the red line is the window's left edge"

    # Window: blue body, white client area inset by the frame and title bar.
    rect(d, wx0, wy0, wx1, wy1, BLUE, rad, corners=(False, True, True, False))
    cx0, cy0, cx1, cy1 = wx0 + rw, wy0 + th, wx1 - fw, wy1 - fw
    rect(d, cx0, cy0, cx1, cy1, WHITE)

    # Title bar buttons on the right.
    ds = lay["dots"]
    if ds:
        gap = ds
        x = wx1 - fw - gap - ds
        y = wy0 + (th - ds) // 2
        for _ in range(3):
            rect(d, x, y, x + ds, y + ds, TITLE_DOT)
            x -= ds + gap

    # Crosshair centred in the client area.
    ct, margin, hole = lay["cross"]
    w, h = cx1 - cx0, cy1 - cy0
    assert (w - ct) % 2 == 0 and (h - ct) % 2 == 0, f"crosshair not centred at {size}"
    mx, my = cx0 + (w - ct) // 2, cy0 + (h - ct) // 2
    # Vertical arms fill the height; horizontal arms are half as long again,
    # matching the wide window without running to its sides.
    arm = (h - ct) // 2 - margin
    harm = min((w - ct) // 2 - margin, (arm * 3 + 1) // 2)
    hx0, hx1 = mx - harm, mx + ct + harm
    vy0, vy1 = my - arm, my + ct + arm
    ring = lay.get("ring", 0)
    if ring:
        # Ring of radius `ring` (outer edge) around the centre, line width ct.
        ccx, ccy = (mx + ct / 2) * SS, (my + ct / 2) * SS
        d.ellipse((ccx - ring * SS, ccy - ring * SS, ccx + ring * SS - 1, ccy + ring * SS - 1),
                  outline=GREEN, width=ct * SS)
    if hole:
        rect(d, hx0, my, mx - hole // 2, my + ct, GREEN)
        rect(d, mx + ct + hole // 2, my, hx1, my + ct, GREEN)
        rect(d, mx, vy0, mx + ct, my - hole // 2, GREEN)
        rect(d, mx, my + ct + hole // 2, mx + ct, vy1, GREEN)
    else:
        rect(d, hx0, my, hx1, my + ct, GREEN)
        rect(d, mx, vy0, mx + ct, vy1, GREEN)

    # Red aligned edge: the left side of the window, extended as a guide.
    rect(d, rx, ry0, rx + rw, ry1, RED, min(rad, rw // 2) if size >= 48 else 0)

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
    wx0, wy0, wx1, wy1 = lay["win"]
    fw, th = lay["frame"]
    rx, rw, ry0, ry1 = lay["red"]
    ct, margin, _ = lay["cross"]
    cx0, cy0, cx1, cy1 = wx0 + rw, wy0 + th, wx1 - fw, wy1 - fw
    mx, my = (cx0 + cx1) / 2, (cy0 + cy1) / 2
    arm = (cy1 - cy0 - ct) // 2 - margin
    harm = (arm * 3 + 1) // 2
    ds, rad, ring = lay["dots"], lay["radius"], lay["ring"]
    dots = []
    x = wx1 - fw - 2 * ds
    for _ in range(3):
        dots.append(f'  <rect x="{x}" y="{wy0 + (th - ds) // 2}" width="{ds}" height="{ds}" fill="{hexcolor(TITLE_DOT)}"/>')
        x -= 2 * ds
    return "\n".join([
        '<!-- Generated by Tools/MakeIcon.py; edit LAYOUTS there instead. -->',
        '<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 256 256" width="256" height="256">',
        f'  <path d="M{wx0} {wy0}H{wx1 - rad}A{rad} {rad} 0 0 1 {wx1} {wy0 + rad}V{wy1 - rad}'
        f'A{rad} {rad} 0 0 1 {wx1 - rad} {wy1}H{wx0}Z" fill="{hexcolor(BLUE)}"/>',
        f'  <rect x="{cx0}" y="{cy0}" width="{cx1 - cx0}" height="{cy1 - cy0}" fill="{hexcolor(WHITE)}"/>',
        *dots,
        f'  <g stroke="{hexcolor(GREEN)}" stroke-width="{ct}" fill="none">',
        f'    <line x1="{mx - harm - ct / 2}" y1="{my}" x2="{mx + harm + ct / 2}" y2="{my}"/>',
        f'    <line x1="{mx}" y1="{my - arm - ct / 2}" x2="{mx}" y2="{my + arm + ct / 2}"/>',
        f'    <circle cx="{mx}" cy="{my}" r="{ring - ct / 2}"/>',
        '  </g>',
        f'  <rect x="{rx}" y="{ry0}" width="{rw}" height="{ry1 - ry0}" rx="{rw / 2}" fill="{hexcolor(RED)}"/>',
        '</svg>',
        '',
    ])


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
