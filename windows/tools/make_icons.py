"""Generate CloudAx icons (Windows .ico + MSIX/Store PNG assets). Pure Python, no dependencies.

Usage:  python make_icons.py <windows-folder>
"""
import math
import os
import struct
import sys
import zlib

TOP = (0x3B, 0x82, 0xF6)
BOT = (0x06, 0xB6, 0xD4)


def sd_round_box(px, py, x0, y0, x1, y1, r):
    cx, cy = (x0 + x1) / 2, (y0 + y1) / 2
    hx, hy = (x1 - x0) / 2 - r, (y1 - y0) / 2 - r
    dx, dy = abs(px - cx) - hx, abs(py - cy) - hy
    out = math.hypot(max(dx, 0), max(dy, 0))
    return out + min(max(dx, dy), 0) - r


def sd_circle(px, py, cx, cy, r):
    return math.hypot(px - cx, py - cy) - r


def cloud(px, py):
    return min(
        sd_circle(px, py, 0.385, 0.535, 0.125),
        sd_circle(px, py, 0.545, 0.455, 0.170),
        sd_circle(px, py, 0.675, 0.565, 0.105),
        sd_round_box(px, py, 0.26, 0.52, 0.78, 0.69, 0.085),
    )


def sample(px, py, stroke, bg):
    """RGBA at unit coords. bg=False draws only the white glyph (for unplated assets)."""
    a = 0.0
    col = (255, 255, 255)
    if bg:
        if sd_round_box(px, py, 0.0, 0.0, 1.0, 1.0, 0.24) > 0:
            return (0, 0, 0, 0)
        t = (px + py) / 2
        col = tuple(TOP[i] + (BOT[i] - TOP[i]) * t for i in range(3))
        a = 1.0
    d = cloud(px, py)
    dots = min(sd_circle(px, py, 0.445, 0.605, 0.034), sd_circle(px, py, 0.595, 0.605, 0.034))
    bar = sd_round_box(px, py, 0.445, 0.592, 0.595, 0.618, 0.012)
    white = abs(d) < stroke / 2 or dots < 0 or bar < 0
    if white:
        return (255, 255, 255, 1.0)
    return (*col, a)


def render(w, h, glyph_box, bg=True, ss=4):
    """glyph_box = (x, y, size) in pixels where the square icon is drawn."""
    gx, gy, gs = glyph_box
    stroke = 0.085 if gs <= 24 else 0.065 if gs <= 48 else 0.055
    rows = []
    for y in range(h):
        row = bytearray()
        for x in range(w):
            r = g = b = a = 0.0
            for sy in range(ss):
                for sx in range(ss):
                    u = (x + (sx + 0.5) / ss - gx) / gs
                    v = (y + (sy + 0.5) / ss - gy) / gs
                    if 0 <= u <= 1 and 0 <= v <= 1:
                        cr, cg, cb, ca = sample(u, v, stroke, bg)
                    else:
                        cr = cg = cb = ca = 0
                    r += cr * ca
                    g += cg * ca
                    b += cb * ca
                    a += ca
            n = ss * ss
            if a > 0:
                row += bytes((int(r / a + 0.5), int(g / a + 0.5), int(b / a + 0.5), int(a / n * 255 + 0.5)))
            else:
                row += b"\0\0\0\0"
        rows.append(bytes(row))
    return rows


def png(w, h, rows):
    raw = b"".join(b"\0" + r for r in rows)

    def chunk(t, d):
        c = t + d
        return struct.pack(">I", len(d)) + c + struct.pack(">I", zlib.crc32(c) & 0xFFFFFFFF)

    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 6, 0, 0, 0))
            + chunk(b"IDAT", zlib.compress(raw, 9)) + chunk(b"IEND", b""))


def square(size, bg=True, pad=0.0):
    p = size * pad
    return png(size, size, render(size, size, (p, p, size - 2 * p), bg))


def ico(sizes):
    images = [square(s) for s in sizes]
    head = struct.pack("<HHH", 0, 1, len(sizes))
    offset = 6 + 16 * len(sizes)
    dirs = b""
    for s, data in zip(sizes, images):
        dirs += struct.pack("<BBBBHHII", s % 256, s % 256, 0, 0, 1, 32, len(data), offset)
        offset += len(data)
    return head + dirs + b"".join(images)


def main():
    root = sys.argv[1] if len(sys.argv) > 1 else os.path.join(os.path.dirname(__file__), "..")
    res = os.path.join(root, "res")
    assets = os.path.join(root, "packaging", "Assets")
    os.makedirs(assets, exist_ok=True)
    with open(os.path.join(res, "cloudax.ico"), "wb") as f:
        f.write(ico([16, 20, 24, 32, 40, 48, 64, 256]))
    files = {
        "StoreLogo.png": square(50),
        "Square44x44Logo.png": square(44),
        "Square44x44Logo.targetsize-24_altform-unplated.png": square(24),
        "Square44x44Logo.targetsize-48_altform-unplated.png": square(48),
        "Square44x44Logo.targetsize-256_altform-unplated.png": square(256),
        "Square150x150Logo.png": square(150, pad=0.18),
        "Wide310x150Logo.png": png(310, 150, render(310, 150, (110, 30, 90))),
        "Square310x310Logo.png": square(310, pad=0.2),
        "SplashScreen.png": png(620, 300, render(620, 300, (250, 90, 120))),
    }
    for name, data in files.items():
        with open(os.path.join(assets, name), "wb") as f:
            f.write(data)
    print("icons written")


if __name__ == "__main__":
    main()
