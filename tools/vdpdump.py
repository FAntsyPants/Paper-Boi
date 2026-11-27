"""Explain a .vdp dump written next to a runtime screenshot (FILE.png.vdp).

Usage:  python -I tools/vdpdump.py FILE.png.vdp
"""
import sys


def main(path):
    d = open(path, "rb").read()
    reg, cram, vsram = d[:32], d[32:160], d[160:240]
    r = list(reg)
    print("registers: " + " ".join(f"{i:02d}:{v:02X}" for i, v in enumerate(r[:24])))
    width = 320 if r[12] & 0x81 else 256
    sizes = {0: 32, 1: 64, 3: 128}
    print(f"mode     : {width} wide, display {'on' if r[1] & 0x40 else 'OFF'}, "
          f"VBlank irq {'on' if r[1] & 0x20 else 'off'}, HBlank irq {'on' if r[0] & 0x10 else 'off'} "
          f"(every {r[10] + 1} lines), DMA {'on' if r[1] & 0x10 else 'off'}")
    print(f"interlace: {['off', 'normal', 'off', 'double'][(r[12] >> 1) & 3]}, "
          f"shadow/highlight {'ON' if r[12] & 8 else 'off'}, left column blank {'yes' if r[0] & 0x20 else 'no'}")
    print(f"planes   : A ${(r[2] & 0x38) << 10:04X}, B ${(r[4] & 7) << 13:04X}, "
          f"window ${(r[3] & 0x3E) << 10:04X}, sprites ${(r[5] & 0x7F) << 9:04X}, hscroll ${(r[13] & 0x3F) << 10:04X}")
    print(f"size     : {sizes.get(r[16] & 3, '?')} x {sizes.get((r[16] >> 4) & 3, '?')} cells; "
          f"hscroll {['full', '?', 'per 8 lines', 'per line'][r[11] & 3]}, "
          f"vscroll {'per 2 cells' if r[11] & 4 else 'full'}")
    print(f"window   : H {r[17]:02X}, V {r[18]:02X}; background colour {r[7] & 0x3F}; auto-increment {r[15]}")
    print("vsram    : " + " ".join(f"{vsram[i] << 8 | vsram[i + 1]:03X}" for i in range(0, 80, 2)))
    for p in range(4):
        print(f"palette {p}: " + " ".join(f"{cram[i] << 8 | cram[i + 1]:03X}" for i in range(p * 32, p * 32 + 32, 2)))


if __name__ == "__main__":
    main(sys.argv[1])
