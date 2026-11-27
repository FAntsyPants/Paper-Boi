"""Lockstep test: the same scripted session with translated code on and off must give
identical results: sound (WAV) and, at every checkpoint, screenshot, RAM and video memory.

Usage:  python -I tools/lockstep.py [--frames N] [--mode on|shadow] [--script NAME]
        python -I tools/lockstep.py --latest [--mode shadow]      newest recorded play session
        python -I tools/lockstep.py --replay FILE.pbrec [--mode shadow]

Scripts: "level" (default: menu, start, play, crash, game over, restart),
         "menu" (menu options, two players).
Runs build/paperboy.exe headless with --no-runlog. Prints RESULT: IDENTICAL or the first
difference. Shadow mode also prints the shadow summary (expect 0 MISMATCH), and also checks
plain "on" mode: shadow keeps the interpreter's result, so on its own it can hide a native bug
from the comparison.
"""
import argparse
import hashlib
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
BUILD = ROOT / "build"
EXE = BUILD / "paperboy.exe"

SCRIPTS = {
    "level": "650:S,660:-,900:S,910:-,1100:S,1110:-,1300:S,1310:-,1900:U,2000:UA,2010:U,2200:UL,"
             "2300:B,2310:-,2400:UR,2600:A,2610:-,9000:S,9010:-,9400:S,9410:-,9800:S,9810:-,"
             "10200:S,10210:-,10600:S,10610:-",
    "menu": "650:S,660:-,700:D,705:-,710:D,715:-,720:S,730:-,760:R,765:-,800:U,805:-,810:U,815:-,"
            "820:S,830:-,1000:S,1010:-,1200:S,1210:-,1400:S,1410:-,1700:RA,1710:R,2000:LB,2010:L,2300:-",
}


def run(mode, frames, inputs, tag, start=0):
    out = BUILD / "lockstep"
    out.mkdir(exist_ok=True)
    step = max(500, (frames - start) // 32 + 1)    # at most 32 checkpoints
    checkpoints = list(range(start + step, frames, step))
    args = [str(EXE), "--headless", "--no-runlog", "--native", mode, "--frames", str(frames),
            *inputs, "--wav", str(out / f"{tag}.wav")]
    for f in checkpoints:
        args += ["--shot", f"{f}:{out / f'{tag}_{f}.png'}"]
    r = subprocess.run(args, cwd=BUILD, capture_output=True, text=True)
    return checkpoints, out, r.stderr


def digest(p):
    return hashlib.sha1(p.read_bytes()).hexdigest() if p.exists() else "missing"


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--frames", type=int, default=12000)
    ap.add_argument("--mode", default="on")
    ap.add_argument("--script", default="level")
    ap.add_argument("--replay", help="an input recording (.pbrec) instead of a script")
    ap.add_argument("--latest", action="store_true", help="the newest recording in build/recordings")
    a = ap.parse_args()
    if a.latest:
        recs = sorted((BUILD / "recordings").glob("*.pbrec"), key=lambda p: p.stat().st_mtime)
        if not recs:
            sys.exit("No recordings in build/recordings (play the game in its window first).")
        a.replay = str(recs[-1])
    start = 0
    if a.replay:
        rec = Path(a.replay)
        data = rec.read_bytes()
        if data[:6] == b"PBREC2":            # starts from a saved state: read its frame number
            n = int.from_bytes(data[8:12], "little")
            st = data[12:12 + n]
            cpu_n = int.from_bytes(st[16:20], "little")
            off = 20 + cpu_n + 8               # magic, crc, picture flag, cpu size, cpu, g_cycles
            start = int.from_bytes(st[off:off + 4], "little")
            length = len(data) - 12 - n
        else:
            length = len(data) - 8
        a.frames = start + length
        inputs = ["--replay", str(rec.resolve())]
        label = f"recording {rec.name}"
        print(f"Checking {rec.name}: frames {start}-{a.frames} ({length / 3600:.1f} min)")
    else:
        inputs = ["--input", SCRIPTS[a.script]]
        label = f"{a.script} script"
    script = inputs
    cps, out, _ = run("off", a.frames, script, "off", start)
    modes = ["on", "shadow"] if a.mode == "shadow" else [a.mode]
    diffs = []
    for mode in modes:
        _, _, err = run(mode, a.frames, script, mode, start)
        for line in err.splitlines():
            if line.startswith("shadow"):
                print(line)
                if " 0 MISMATCH" not in line:
                    diffs.append("shadow mode found mismatches (build/shadow_report.txt)")
        if digest(out / "off.wav") != digest(out / f"{mode}.wav"):
            diffs.append(f"{mode}: sound (WAV) differs")
        for f in cps:
            for ext in (".png", ".png.ram", ".png.vdp"):
                if digest(out / f"off_{f}{ext}") != digest(out / f"{mode}_{f}{ext}"):
                    diffs.append(f"{mode}: frame {f}: {ext[1:]} differs")
            if len(diffs) > 3:
                break
    print(f"Compared {len(cps)} checkpoints over {a.frames} frames ({label}), plus the WAV, "
          f"for mode(s): {', '.join(modes)}.")
    if diffs:
        print("RESULT: DIFFERENT")
        for d in diffs[:10]:
            print("  " + d)
        sys.exit(1)
    print("RESULT: IDENTICAL")


if __name__ == "__main__":
    main()
