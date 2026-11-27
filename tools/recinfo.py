"""Show the frame range of an input recording (.pbrec).

Usage:  python -I tools/recinfo.py FILE.pbrec      prints: START END
"""
import sys


def frame_range(path):
    data = open(path, "rb").read()
    if data[:6] == b"PBREC2":                 # starts from a saved state
        n = int.from_bytes(data[8:12], "little")
        st = data[12:12 + n]
        cpu_n = int.from_bytes(st[16:20], "little")
        off = 20 + cpu_n + 8                    # magic, crc, picture flag, cpu size, cpu, g_cycles
        start = int.from_bytes(st[off:off + 4], "little")
        return start, start + len(data) - 12 - n
    return 0, len(data) - 8


if __name__ == "__main__":
    s, e = frame_range(sys.argv[1])
    print(s, e)
