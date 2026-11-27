"""Count differing pixels between two runtime screenshots (our own PNG writer's format),
split into left margin / original picture / right margin for widescreen shots.

Usage:  python -I tools/pngdiff.py A.png B.png [extra=52]
"""
import struct
import sys
import zlib


def load(path):
    d = open(path, "rb").read()
    pos, idat, w = 8, b"", 0
    while pos < len(d):
        n, typ = struct.unpack(">I4s", d[pos:pos + 8])
        body = d[pos + 8:pos + 8 + n]
        if typ == b"IHDR":
            w, h = struct.unpack(">II", body[:8])
        elif typ == b"IDAT":
            idat += body
        pos += 12 + n
    raw = zlib.decompress(idat)
    rows = [raw[y * (1 + 3 * w) + 1:(y + 1) * (1 + 3 * w)] for y in range(h)]
    return w, h, rows


def main():
    extra = int(sys.argv[3]) if len(sys.argv) > 3 else 52
    w1, h1, a = load(sys.argv[1])
    w2, h2, b = load(sys.argv[2])
    if (w1, h1) != (w2, h2):
        sys.exit(f"sizes differ: {w1}x{h1} vs {w2}x{h2}")
    left = mid = right = 0
    for y in range(h1):
        for x in range(w1):
            if a[y][x * 3:x * 3 + 3] != b[y][x * 3:x * 3 + 3]:
                if x < extra: left += 1
                elif x >= w1 - extra: right += 1
                else: mid += 1
    print(f"{sys.argv[1].split(chr(92))[-1]}: differing pixels  left {left}  middle {mid}  right {right}")


if __name__ == "__main__":
    main()
