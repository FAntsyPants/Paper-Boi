"""Decode instructions at an address, linear sweep (for looking at gaps by hand).

Usage:  python -I tools/peek.py ADDR [COUNT]      ADDR in hex, e.g. 2C1A
"""
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from m68k import DecodeError, decode  # noqa: E402

ROM = Path(__file__).resolve().parent.parent / "rom" / "Paperboy (USA, Europe).md"


def main():
    rom = ROM.read_bytes()
    a = int(sys.argv[1], 16)
    n = int(sys.argv[2]) if len(sys.argv) > 2 else 16
    for _ in range(n):
        try:
            i = decode(rom, a)
            raw = rom[a:i.end].hex()
            print(f"{a:06X}  {raw:20s}  {i.text()}")
            a = i.end
        except DecodeError as e:
            print(f"{a:06X}  {rom[a:a + 2].hex():20s}  ?? {e}")
            a += 2


if __name__ == "__main__":
    main()
