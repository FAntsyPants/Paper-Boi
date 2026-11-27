"""Recursive-descent code tracer for Paperboy (68000).

Usage:  python -I tools/trace.py [--rom PATH] [--quiet]

Finds every instruction it can prove is code, starting from the 68000 vectors and the
annotations, then widens out with passes of decreasing certainty:
  1. direct      vectors + annotated functions, following branches and calls
  2. tables      computed jumps resolved by recognised jump-table patterns
  3. ramvars     routine pointers stored in RAM variables (move.l #rom,(var))
  4. codeptrs    ROM addresses used as immediates/lea targets in code   (on trial)
  5. dataptrs    long words in data that point at plausible code        (on trial)
Trial passes are rolled back if the new code fails to decode, runs into existing code
mid-instruction, into known data, or hits a 0000 opcode.

Writes build/trace.json (machine-readable map) and build/disasm.txt (listing; local only:
it contains the game's code, so never share it).
"""
import argparse
import hashlib
import json
import struct
import sys
import tomllib
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from m68k import DecodeError, decode  # noqa: E402

ROOT = Path(__file__).resolve().parent.parent
DEFAULT_ROM = ROOT / "rom" / "Paperboy (USA, Europe).md"
EXPECTED_SHA1 = "10faaf47e585423eec45285be4f5ce1015ae3386"
ANNOT = ROOT / "notes" / "annotations.toml"
OBSERVED = ROOT / "notes" / "observed.toml"
BUILD = ROOT / "build"

CERTAIN = ("vector", "annot", "observed", "direct", "table", "ramvar")


class Trial(Exception):
    pass


class Tracer:
    def __init__(self, rom, annot):
        self.rom = rom
        self.size = len(rom)
        self.insns = {}          # addr -> Insn
        self.owner = {}          # byte addr -> insn start (for every byte of every insn)
        self.origin = {}         # insn addr -> pass name that found it
        self.funcs = {}          # entry -> {"kind": ..., "callers": set}
        self.labels = set()      # branch targets
        self.computed = {}       # insn addr -> {"kind": "cjump"/"ccall", "resolved": [...], "how": str}
        self.data = set()        # annotated data byte ranges (start, end)
        self.notes = []
        self.annot = annot
        for d in annot.get("data", []):
            self.data.add((d["start"], d["end"]))
        self.tables = []         # resolved jump tables for the report

    # ------------------------------------------------------------------ helpers
    def in_rom(self, a):
        return 0x200 <= a < self.size and not (a & 1)

    def is_data(self, a):
        return any(s <= a < e for s, e in self.data)

    def read16(self, a):
        return struct.unpack_from(">H", self.rom, a)[0]

    def read32(self, a):
        return struct.unpack_from(">I", self.rom, a)[0]

    # ------------------------------------------------------------------ core walk
    def explore(self, seeds, pass_name, trial=False):
        """Walk code from seeds. seeds: list of (addr, kind) where kind is a function kind or None
        (plain label). On trial, any problem raises Trial and nothing is kept."""
        new_insns, new_owner, new_funcs, new_labels, new_comp = {}, {}, {}, set(), {}
        work = []
        for a, kind in seeds:
            work.append(a)
            if kind:
                new_funcs.setdefault(a, kind)

        def problem(msg):
            if trial:
                raise Trial(msg)
            self.notes.append(f"[{pass_name}] {msg}")

        def owner_of(a):
            return new_owner.get(a, self.owner.get(a))

        while work:
            a = work.pop()
            while True:
                if not self.in_rom(a):
                    problem(f"code leaves ROM at ${a:06X}")
                    break
                o = owner_of(a)
                if o is not None:
                    if o != a:
                        problem(f"jump into the middle of the instruction at ${o:06X} (target ${a:06X})")
                    break
                if self.is_data(a):
                    problem(f"code runs into annotated data at ${a:06X}")
                    break
                try:
                    i = decode(self.rom, a)
                except DecodeError as e:
                    problem(f"decode error at ${a:06X}: {e}")
                    break
                if trial and i.opcode == 0:
                    raise Trial(f"0000 opcode at ${a:06X}")
                clash = [b for b in range(a, i.end) if owner_of(b) is not None]
                if clash:
                    problem(f"instruction at ${a:06X} overlaps code at ${owner_of(clash[0]):06X}")
                    break
                new_insns[a] = i
                for b in range(a, i.end):
                    new_owner[b] = a
                f = i.flow
                if f in ("branch", "jump", "call") and i.target is not None:
                    t = i.target
                    if f == "call":
                        new_funcs.setdefault(t, "call")
                    else:
                        new_labels.add(t)
                    work.append(t)
                if f in ("cjump", "ccall"):
                    new_comp[a] = {"kind": f, "resolved": [], "how": None}
                if f in ("jump", "cjump", "ret", "stop"):
                    break
                a = i.end
        # commit
        for a, i in new_insns.items():
            self.insns[a] = i
            self.origin[a] = pass_name
        self.owner.update(new_owner)
        for a, k in new_funcs.items():
            self.funcs.setdefault(a, {"kind": k, "pass": pass_name})
        self.labels |= new_labels
        for a, c in new_comp.items():
            self.computed.setdefault(a, c)
        return len(new_insns)

    def try_explore(self, seeds, pass_name):
        try:
            return self.explore(seeds, pass_name, trial=True)
        except Trial as e:
            return -1 if str(e) else -1

    # ------------------------------------------------------------------ computed jumps
    def prev_insns(self, a, n=6):
        """Up to n instructions that run straight before a (same straight-line block)."""
        out = []
        cur = a
        for _ in range(n):
            for back in range(2, 12, 2):
                p = cur - back
                i = self.insns.get(p)
                if i is not None and i.end == cur:
                    break
            else:
                break
            if i.flow in ("jump", "cjump", "ret", "stop"):
                break
            out.append(i)
            cur = p
        return out

    def resolve(self, a):
        """Try to find the targets of the computed jump/call at a. Returns (targets, how) or None."""
        i = self.insns[a]
        ea = i.src
        prev = self.prev_insns(a)

        # A) jmp base(pc,dX) preceded by move.w base(pc,dX),dX : word offset table at base
        limit = self.range_limit(prev)
        if ea["m"] == 7 and ea["r"] == 3:
            base = ea["base"]
            for p in prev:
                s = p.src
                if (p.mnem == "move.w" and s and s.get("m") == 7 and s.get("r") == 3
                        and abs(s.get("base") - base) <= 8 and p.dst and p.dst.get("m") == 0):
                    return self.offset_table(s["base"], base, limit), "word offset table (pc)"
            return self.branch_table(base, limit), "branch table (pc)"

        # B) jmp/jsr d(aN,dX) where aN was loaded by lea table
        if ea["m"] == 6:
            an = ea["r"]
            base = self.lea_value(prev, an)
            if base is not None:
                base = (base + ea["disp"]) & 0xFFFFFF
                for p in prev:
                    s = p.src
                    if (p.mnem == "move.w" and s and s.get("m") == 6 and s.get("r") == an
                            and p.dst and p.dst.get("m") == 0):
                        tb = (base - ea["disp"] + s["disp"]) & 0xFFFFFF
                        return self.offset_table(tb, base), "word offset table (lea)"
                return self.branch_table(base), "branch table (lea)"

        # C) jmp/jsr (aN) with aN = long pointer from a table
        if ea["m"] in (2, 5):
            an = ea["r"]
            for p in prev:
                if p.dst and p.dst.get("m") == 1 and p.dst.get("r") == an:
                    s = p.src or {}
                    if p.mnem == "movea.l" and s.get("m") == 7 and s.get("r") == 3:
                        return self.long_table(s["base"]), "long pointer table (pc)"
                    if p.mnem == "movea.l" and s.get("m") == 6:
                        base = self.lea_value(prev[prev.index(p) + 1:], s["r"])
                        if base is not None:
                            return self.long_table((base + s["disp"]) & 0xFFFFFF), "long pointer table (lea)"
                    if p.mnem == "movea.l" and "abs" in s and (s["abs"] & 0xFFFFFF) >= 0xFF0000:
                        return None, f"ramvar ${s['abs'] & 0xFFFFFF:06X}"
                    if p.mnem == "lea" and ("abs" in s or "pc" in s):
                        t = s.get("abs", s.get("pc")) & 0xFFFFFF
                        return [t], "lea constant"
                    break
        return None, None

    def range_limit(self, prev):
        """Table size from a bounds check before the jump: cmpi #n,dX then bcc/bhs/bge (n entries)
        or bhi/bgt (n+1 entries). Returns 256 when there is none."""
        for k, p in enumerate(prev):
            if p.mnem.startswith("cmpi") and p.src and "imm" in p.src and k > 0:
                br = prev[k - 1]
                n = p.src["imm"]
                if br.mnem.startswith(("bcc", "bge")):
                    return min(n, 256)
                if br.mnem.startswith(("bhi", "bgt")):
                    return min(n + 1, 256)
        return 256

    def lea_value(self, prev, an):
        for p in prev:
            if p.dst and p.dst.get("m") == 1 and p.dst.get("r") == an:
                s = p.src or {}
                if p.mnem == "lea" and ("abs" in s or "pc" in s):
                    return s.get("abs", s.get("pc")) & 0xFFFFFF
                if p.mnem == "movea.l" and "imm" in s:
                    return s["imm"] & 0xFFFFFF
                return None
        return None

    def plausible(self, t):
        if not self.in_rom(t) or self.is_data(t):
            return False
        o = self.owner.get(t)
        if o is not None and o != t:
            return False
        try:
            i = decode(self.rom, t)
        except DecodeError:
            return False
        return i.opcode != 0

    def offset_table(self, tbl, base, limit=256):
        out, end = [], None
        for k in range(limit):
            p = tbl + 2 * k
            if end is not None and p >= end:
                break
            if p + 2 > self.size or (self.owner.get(p) is not None and k > 0):
                break
            t = (base + struct.unpack_from(">h", self.rom, p)[0]) & 0xFFFFFF
            if not self.plausible(t):
                break
            out.append(t)
            if t > tbl:
                end = t if end is None else min(end, t)
        self.tables.append({"addr": tbl, "kind": "word offsets", "base": base, "count": len(out)})
        return out

    def long_table(self, tbl, limit=256):
        out, end = [], None
        for k in range(limit):
            p = tbl + 4 * k
            if end is not None and p >= end:
                break
            if p + 4 > self.size or self.owner.get(p) is not None:
                break
            t = self.read32(p) & 0xFFFFFF
            if not self.plausible(t):
                break
            out.append(t)
            if t > tbl:
                end = t if end is None else min(end, t)
        self.tables.append({"addr": tbl, "kind": "long pointers", "count": len(out)})
        return out

    def branch_table(self, base, limit=256):
        """Consecutive bra.w / bra.s / jmp entries of one size starting at base."""
        out, step = [], None
        p = base
        for _ in range(limit):
            try:
                i = decode(self.rom, p)
            except DecodeError:
                break
            if i.flow != "jump" or (step is not None and i.length != step):
                break
            step = i.length
            out.append(p)
            p += step
        self.tables.append({"addr": base, "kind": "branch table", "count": len(out)})
        return out

    # ------------------------------------------------------------------ passes
    def run(self):
        vec = struct.unpack_from(">64I", self.rom, 0)
        seeds = []
        for n in range(1, 64):
            if n in (0,):
                continue
            t = vec[n] & 0xFFFFFF
            if self.in_rom(t):
                seeds.append((t, "vector"))
        for f in self.annot.get("function", []):
            seeds.append((f["addr"], "annot"))
        for f in self.load_observed():
            seeds.append((f, "observed"))
        self.explore(seeds, "direct")

        # jump tables, repeated until nothing new
        manual = {j["addr"]: j["targets"] for j in self.annot.get("jumptable", [])}
        seen = self.load_observed_jumps()
        while True:
            added = 0
            for a, c in sorted(self.computed.items()):
                if c["resolved"] or c["how"] == "unresolvable":
                    continue
                if a in manual:
                    targets, how = manual[a], "annotation"
                else:
                    targets, how = self.resolve(a)
                if a in seen:
                    extra = [t for t in seen[a] if t not in (targets or [])]
                    if extra:
                        targets = sorted(set(targets or []) | set(extra))
                        how = f"{how} + seen at runtime" if how and not how.startswith("ramvar") else "seen at runtime"
                if not targets:
                    c["how"] = how or None
                    if how and how.startswith("ramvar"):
                        c["ramvar"] = int(how.split("$")[1], 16)
                    continue
                c["resolved"], c["how"] = targets, how
                kind = "call" if c["kind"] == "ccall" else None
                added += self.explore([(t, kind or "jumptable") for t in targets], "table")
            added += self.ramvar_pass()
            if not added:
                break

        self.trial_pass("codeptrs", self.code_pointer_candidates())
        self.trial_pass("dataptrs", self.data_pointer_candidates())
        self.trial_pass("gapfill", self.gap_candidates())

    def gap_candidates(self, max_gap=0x1000):
        """Starts of small non-code gaps that sit between two pieces of code."""
        regs = self.regions()
        out = []
        for k in range(1, len(regs) - 1):
            s, e, code = regs[k]
            if not code and e - s <= max_gap and regs[k - 1][2] and regs[k + 1][2]:
                out.append(s)
        return out

    def ramvar_pass(self):
        """move.l #rom,(var) stores feed movea.l (var),aN / jsr (aN). Resolve those calls."""
        stores = {}
        for i in self.insns.values():
            if i.mnem == "move.l" and i.src and "imm" in i.src and i.dst and "abs" in i.dst:
                v = i.dst["abs"] & 0xFFFFFF
                t = i.src["imm"] & 0xFFFFFF
                if v >= 0xFF0000 and self.in_rom(t):
                    stores.setdefault(v, set()).add(t)
        added = 0
        for a, c in self.computed.items():
            v = c.get("ramvar")
            if v is None or v not in stores:
                continue
            new = sorted(stores[v] - set(c["resolved"]))
            if new:
                c["resolved"] = sorted(set(c["resolved"]) | set(new))
                c["how"] = f"ramvar ${v:06X}"
                added += self.explore([(t, "call" if c["kind"] == "ccall" else "jumptable") for t in new],
                                      "ramvar")
        return added

    def code_pointer_candidates(self):
        out = set()
        for i in self.insns.values():
            for info in (i.src, i.dst):
                if not info:
                    continue
                for k in ("imm", "abs", "pc"):
                    if k in info:
                        t = info[k] & 0xFFFFFFFF
                        if (k != "imm" or i.size == "l" or i.mnem in ("lea", "movea.l")) and t < self.size:
                            out.add(t)
        return sorted(t for t in out if self.in_rom(t) and t not in self.owner)

    def data_pointer_candidates(self):
        out = set()
        for p in range(0x200, self.size - 3, 2):
            if p in self.owner:
                continue
            t = self.read32(p)
            if 0x200 <= t < self.size and not (t & 1) and t not in self.owner:
                out.add(t)
        return sorted(out)

    def trial_pass(self, name, cands):
        kept = []
        for t in cands:
            if t in self.owner:
                continue
            if self.try_explore([(t, "speculative")], name) > 0:
                kept.append(t)
        self.notes.append(f"[{name}] {len(kept)} of {len(cands)} candidates kept: "
                          + " ".join(f"${t:06X}" for t in kept[:40]))

    def load_observed_jumps(self):
        if not OBSERVED.exists():
            return {}
        obs = tomllib.loads(OBSERVED.read_text(encoding="utf-8"))
        return {e["addr"]: e["targets"] for e in obs.get("jumptarget", [])}

    def load_observed(self):
        if not OBSERVED.exists():
            return []
        obs = tomllib.loads(OBSERVED.read_text(encoding="utf-8"))
        return [e["addr"] for e in obs.get("code", [])]

    # ------------------------------------------------------------------ output
    def regions(self):
        """Contiguous runs of code / non-code bytes."""
        out, a = [], 0x200
        while a < self.size:
            code = a in self.owner
            b = a
            while b < self.size and (b in self.owner) == code:
                b += 1
            out.append((a, b, code))
            a = b
        return out

    def write(self, quiet=False):
        BUILD.mkdir(exist_ok=True)
        code_bytes = len(self.owner)
        by_pass = {}
        for a, p in self.origin.items():
            by_pass[p] = by_pass.get(p, 0) + self.insns[a].length
        unresolved = {a: c for a, c in self.computed.items() if not c["resolved"]}
        report = {
            "rom_sha1": EXPECTED_SHA1,
            "code_bytes": code_bytes,
            "rom_bytes": self.size,
            "bytes_by_pass": by_pass,
            "functions": {f"{a:06X}": {"kind": f["kind"], "pass": f["pass"],
                                       "certain": self.origin.get(a) in CERTAIN}
                          for a, f in sorted(self.funcs.items())},
            "instructions": {f"{a:06X}": [i.length, self.origin[a]] for a, i in sorted(self.insns.items())},
            "computed": {f"{a:06X}": {"kind": c["kind"], "how": c["how"],
                                      "targets": [f"{t:06X}" for t in c["resolved"]]}
                         for a, c in sorted(self.computed.items())},
            "tables": [{**t, "addr": f"{t['addr']:06X}"} | ({"base": f"{t['base']:06X}"} if "base" in t else {})
                       for t in self.tables],
            "notes": self.notes,
        }
        (BUILD / "trace.json").write_text(json.dumps(report, indent=1), encoding="utf-8")

        with open(BUILD / "disasm.txt", "w", encoding="utf-8") as f:
            f.write("; Paperboy trace listing (generated by tools/trace.py: do not edit or share)\n")
            names = {f["addr"]: f["name"] for f in self.annot.get("function", []) if "name" in f}
            for s, e, code in self.regions():
                if not code:
                    f.write(f"\n; ---- data/unknown ${s:06X}-${e:06X} ({e - s} bytes)\n\n")
                    continue
                a = s
                while a < e:
                    i = self.insns[a]
                    if a in self.funcs:
                        k = self.funcs[a]["kind"]
                        f.write(f"\n; ==== {names.get(a, 'sub_%06X' % a)}  [{k}, {self.origin[a]}]\n")
                    elif a in self.labels:
                        f.write(f"loc_{a:06X}:\n")
                    note = ""
                    if a in self.computed:
                        c = self.computed[a]
                        note = (f"  ; -> {', '.join('$%06X' % t for t in c['resolved'])} ({c['how']})"
                                if c["resolved"] else f"  ; UNRESOLVED ({c['how']})")
                    tag = "" if self.origin[a] in CERTAIN else "  ; ?" + self.origin[a]
                    f.write(f"  {a:06X}  {i.text():40s}{note}{tag}\n")
                    a = i.end

        if not quiet:
            print(f"Code found : {code_bytes:,} of {self.size:,} bytes ({100 * code_bytes / self.size:.1f}%)")
            for p, n in sorted(by_pass.items(), key=lambda x: -x[1]):
                print(f"  {p:10s} {n:7,} bytes")
            print(f"Functions  : {len(self.funcs)}")
            print(f"Computed   : {len(self.computed)} jumps/calls, {len(unresolved)} unresolved")
            for a, c in sorted(unresolved.items()):
                print(f"  ${a:06X}  {self.insns[a].text():32s} {c['how'] or ''}")
            print(f"Problems   : {sum(1 for n in self.notes if 'candidates kept' not in n)}")
            for n in self.notes:
                print("  " + n)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--rom", default=str(DEFAULT_ROM))
    ap.add_argument("--quiet", action="store_true")
    args = ap.parse_args()
    rom = open(args.rom, "rb").read()
    if hashlib.sha1(rom).hexdigest() != EXPECTED_SHA1:
        sys.exit("This is not the Paperboy (USA, Europe) ROM the annotations are for.")
    annot = tomllib.loads(ANNOT.read_text(encoding="utf-8")) if ANNOT.exists() else {}
    t = Tracer(rom, annot)
    t.run()
    t.write(args.quiet)


if __name__ == "__main__":
    main()
