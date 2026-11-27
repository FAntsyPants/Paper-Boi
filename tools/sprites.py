"""List the sprites (moving objects) in .vdp dumps, and where they sit horizontally.

Usage:  python -I tools/sprites.py DUMP.png.vdp [...]      (wildcards are expanded)

For each dump: how many sprites are on the visible lines, and how many lie partly or fully
outside the original 320-pixel picture (useful for widescreen: if the game never places
objects there, they pop in at the old edge).
"""
import glob
import sys


def sprites(path):
    d = open(path, "rb").read()
    reg, vram = d[:32], d[240:]
    width = 320 if reg[12] & 0x81 else 256
    base = ((reg[5] & 0x7E) << 9) if width == 320 else ((reg[5] & 0x7F) << 9)
    out, link = [], 0
    for _ in range(80):
        s = vram[(base + link * 8) & 0xFFFF:(base + link * 8) % 0x10000 + 8]
        y = ((s[0] << 8) | s[1]) & 0x3FF
        w = ((s[2] >> 2) & 3) + 1
        h = (s[2] & 3) + 1
        x = ((s[6] << 8) | s[7]) & 0x1FF
        out.append((x - 128, y - 128, w * 8, h * 8))
        link = s[3] & 0x7F
        if link == 0:
            break
    return width, out


def main():
    files = []
    for a in sys.argv[1:]:
        files += sorted(glob.glob(a)) or [a]
    for f in files:
        width, sp = sprites(f)
        vis = [s for s in sp if s[1] + s[3] > 0 and s[1] < 224 and s[0] > -128 + 1]
        part = [s for s in vis if s[0] < 0 < s[0] + s[2] or s[0] < width < s[0] + s[2]]
        outside = [s for s in vis if s[0] + s[2] <= 0 or s[0] >= width]
        xs = sorted(s[0] for s in vis)
        print(f"{f.split(chr(92))[-1]:22s} sprites {len(vis):2d}  crossing edge {len(part):2d}  "
              f"fully outside {len(outside):2d}  x range {xs[0] if xs else '-'}..{xs[-1] if xs else '-'}")


if __name__ == "__main__":
    main()
