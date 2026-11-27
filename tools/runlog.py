"""Compare runtime logs with the tracer's map, and merge what was really seen into
notes/observed.toml (which trace.py treats as certain).

Reads every build/runlogs/run_*.json (one per play session; windowed and headless runs
both write one) and build/trace.json + build/disasm.txt from tools/trace.py.

Usage:  python -I tools/runlog.py           report and merge, then re-run trace.py yourself
        python -I tools/runlog.py --check   report only

Report:
  coverage           traced instructions that really ran
  mid-instruction    code that ran in the middle of a traced instruction (tracer wrong!)
  missed code        code that ran but the tracer never found
  ran in data        code that ran inside an annotated [[data]] range (annotation wrong!)
  speculative        guessed functions: confirmed (ran) or not seen yet
  jump targets       computed jump/call targets seen that the tracer did not predict
  RAM code           code that ran from work RAM
"""
import json
import sys
import tomllib
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
BUILD = ROOT / "build"
OBSERVED = ROOT / "notes" / "observed.toml"
ANNOT = ROOT / "notes" / "annotations.toml"


def load_logs():
    files = sorted((BUILD / "runlogs").glob("run_*.json"))
    ran, jumps, ram, frames = set(), {}, set(), 0
    for f in files:
        d = json.loads(f.read_text(encoding="utf-8"))
        frames += d["frames"]
        for s, e in d["rom_ran"]:
            ran.update(range(int(s, 16), int(e, 16), 2))
        for s, t in d["jumps"]:
            jumps.setdefault(int(s, 16), set()).add(int(t, 16))
        ram.update(int(a, 16) for a in d["ram_ran"])
    return files, ran, jumps, ram, frames


def main():
    check = "--check" in sys.argv
    files, ran, jumps, ram, frames = load_logs()
    if not files:
        sys.exit("No runtime logs in build/runlogs. Run the game first.")
    trace = json.loads((BUILD / "trace.json").read_text(encoding="utf-8"))
    insns = {int(a, 16): (n, p) for a, (n, p) in trace["instructions"].items()}
    owner = {}
    for a, (n, _) in insns.items():
        for b in range(a, a + n, 2):
            owner[b] = a
    annot = tomllib.loads(ANNOT.read_text(encoding="utf-8")) if ANNOT.exists() else {}
    data = [(d["start"], d["end"]) for d in annot.get("data", [])]

    print(f"Logs       : {len(files)} session(s), {frames:,} frames ({frames / 3600:.1f} min of play)")
    hit = [a for a in insns if a in ran]
    print(f"Coverage   : {len(hit):,} of {len(insns):,} traced instructions ran "
          f"({100 * len(hit) / len(insns):.1f}%)")

    mid = sorted(a for a in ran if a in owner and owner[a] != a)
    missed = sorted(a for a in ran if a not in owner)
    in_data = sorted(a for a in ran if any(s <= a < e for s, e in data))
    print(f"Mid-instr. : {len(mid)}" + ("  <-- tracer decoded these wrongly" if mid else ""))
    for a in mid[:20]:
        print(f"  ${a:06X} inside instruction at ${owner[a]:06X}")
    # starts of missed runs: a missed address whose previous word did not run
    missed_starts = [a for a in missed if a - 2 not in ran or a - 2 in owner]
    print(f"Missed     : {len(missed)} instruction words in {len(missed_starts)} piece(s)")
    for a in missed_starts[:30]:
        print(f"  ${a:06X}")
    print(f"Ran in data: {len(in_data)}" + ("  <-- a [[data]] annotation covers real code" if in_data else ""))
    for a in in_data[:10]:
        print(f"  ${a:06X}")

    spec = {int(a, 16): f for a, f in trace["functions"].items() if not f["certain"]}
    conf = sorted(a for a in spec if a in ran)
    notyet = sorted(a for a in spec if a not in ran)
    print(f"Speculative: {len(spec)} guessed functions, {len(conf)} confirmed, {len(notyet)} not seen yet")
    for a in conf:
        print(f"  confirmed  ${a:06X} ({spec[a]['pass']})")
    for a in notyet:
        print(f"  not seen   ${a:06X} ({spec[a]['pass']})")

    computed = {int(a, 16): {int(t, 16) for t in c["targets"]} for a, c in trace["computed"].items()}
    new_targets = {}
    for src, tgts in sorted(jumps.items()):
        if src not in computed:
            continue                     # direct jmp/jsr: target already known
        extra = tgts - computed[src]
        if extra:
            new_targets[src] = extra
    seen_sites = sum(1 for s in computed if s in jumps)
    print(f"Jump sites : {seen_sites} of {len(computed)} computed jumps/calls ran; "
          f"{len(new_targets)} went somewhere the tracer did not predict")
    for s, t in new_targets.items():
        print(f"  ${s:06X} -> " + " ".join(f"${x:06X}" for x in sorted(t)))
    print(f"RAM code   : {len(ram)} instruction words ran from RAM"
          + (": " + " ".join(f"${a:06X}" for a in sorted(ram)[:20]) if ram else ""))

    if check:
        return
    old = tomllib.loads(OBSERVED.read_text(encoding="utf-8")) if OBSERVED.exists() else {}
    code = {e["addr"] for e in old.get("code", [])} | set(missed_starts) | set(conf)
    jt = {e["addr"]: set(e["targets"]) for e in old.get("jumptarget", [])}
    for s, tgts in jumps.items():
        if s in computed:
            jt.setdefault(s, set()).update(tgts)
    lines = ["# Facts seen while the game ran (tools/runlog.py writes this; trace.py treats it as certain).",
             "# Do not edit by hand: put corrections in annotations.toml.", ""]
    for a in sorted(code):
        lines += ["[[code]]", f"addr = 0x{a:06X}", ""]
    for s in sorted(jt):
        lines += ["[[jumptarget]]", f"addr = 0x{s:06X}",
                  "targets = [" + ", ".join(f"0x{t:06X}" for t in sorted(jt[s])) + "]", ""]
    OBSERVED.write_text("\n".join(lines), encoding="utf-8")
    print(f"\nMerged into {OBSERVED.relative_to(ROOT)}: {len(code)} code entries, {len(jt)} jump sites. "
          "Re-run tools/trace.py.")


if __name__ == "__main__":
    main()
