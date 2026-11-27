"""Inspect a Sega Genesis / Mega Drive ROM: hashes, header, and 68000 vector table.

Usage:  python -I tools/rominfo.py [rom-file]
"""
import hashlib
import struct
import sys
import zlib
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
DEFAULT_ROM = ROOT / "rom" / "Paperboy (USA, Europe).md"
EXPECTED_SHA1 = "10faaf47e585423eec45285be4f5ce1015ae3386"   # No-Intro verified

VECTOR_NAMES = {
    0: "Initial SSP", 1: "Reset PC", 2: "Bus error", 3: "Address error",
    4: "Illegal instr", 5: "Divide by zero", 6: "CHK", 7: "TRAPV",
    8: "Privilege viol", 9: "Trace", 10: "Line-A", 11: "Line-F",
    24: "Spurious IRQ", 25: "IRQ1", 26: "IRQ2 (EXT/pad)", 27: "IRQ3",
    28: "IRQ4 (HBlank)", 29: "IRQ5", 30: "IRQ6 (VBlank)", 31: "IRQ7",
}


def text(rom, start, length):
    return rom[start:start + length].decode("ascii", "replace").strip()


def main(path):
    rom = open(path, "rb").read()
    if rom[0x100:0x104] not in (b"SEGA", b" SEG"):
        print("warning: no 'SEGA' at 0x100 (maybe an interleaved .smd dump?)")

    sha1 = hashlib.sha1(rom).hexdigest()
    print(f"File      : {path}")
    print(f"Size      : {len(rom):,} bytes ({len(rom) // 1024} KB)")
    print(f"CRC32     : {zlib.crc32(rom) & 0xFFFFFFFF:08X}")
    print(f"MD5       : {hashlib.md5(rom).hexdigest()}")
    print(f"SHA-1     : {sha1} ({'matches project ROM' if sha1 == EXPECTED_SHA1 else 'NOT the project ROM'})")
    print()
    print("-- Header --")
    print(f"System    : {text(rom, 0x100, 16)}")
    print(f"Copyright : {text(rom, 0x110, 16)}")
    print(f"Title (JP): {text(rom, 0x120, 48)}")
    print(f"Title (US): {text(rom, 0x150, 48)}")
    print(f"Serial    : {text(rom, 0x180, 14)}")
    stored = struct.unpack(">H", rom[0x18E:0x190])[0]
    calc = sum(struct.unpack(f">{(len(rom) - 0x200) // 2}H", rom[0x200:len(rom) & ~1])) & 0xFFFF
    print(f"Checksum  : stored {stored:04X}, computed {calc:04X} "
          f"({'OK' if stored == calc else 'MISMATCH'})")
    print(f"I/O       : {text(rom, 0x190, 16)}")
    rs, re_ = struct.unpack(">II", rom[0x1A0:0x1A8])
    ws, we = struct.unpack(">II", rom[0x1A8:0x1B0])
    print(f"ROM range : {rs:06X}-{re_:06X}")
    print(f"RAM range : {ws:06X}-{we:06X}")
    sram = rom[0x1B0:0x1BC]
    print(f"SRAM      : {'yes ' + sram[4:12].hex() if sram[:2] == b'RA' else 'none'}")
    print(f"Region    : {text(rom, 0x1F0, 3)}")
    print()
    print("-- 68000 vectors (a target shared by many vectors is shown once) --")
    vecs = struct.unpack(">64I", rom[:0x100])
    seen = {}
    for i, v in enumerate(vecs):
        seen.setdefault(v, []).append(i)
    shown = set()
    for i, v in enumerate(vecs):
        name = VECTOR_NAMES.get(i, f"TRAP #{i - 32}" if 32 <= i < 48 else f"vec {i}")
        if i in (0, 1, 26, 28, 30) or len(seen[v]) == 1:
            print(f"  {i:2d} {name:16s} -> {v:08X}")
            shown.add(i)
    for v, idx in seen.items():
        rest = [i for i in idx if i not in shown]
        if len(rest) > 1:
            print(f"  ({len(rest)} other vectors all point to {v:08X} - likely an error trap)")


if __name__ == "__main__":
    main(sys.argv[1] if len(sys.argv) > 1 else DEFAULT_ROM)
