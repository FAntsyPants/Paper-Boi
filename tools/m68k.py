"""Motorola 68000 instruction decoder for the Paperboy recomp tools.

decode(mem, addr, base=0) -> Insn   (raises DecodeError on anything a 68000 would not run)

An Insn carries its length, Motorola-syntax text, and control-flow facts the tracer needs:
  flow   : 'seq'    falls through
           'branch' conditional (target + fall through)       Bcc, DBcc
           'jump'   unconditional to a known target           BRA, JMP abs/pc
           'call'   subroutine call to a known target         BSR, JSR abs/pc
           'cjump'  computed jump (no fall through)           JMP (a0), JMP d(pc,d0)
           'ccall'  computed call (falls through)             JSR (a0)
           'ret'    RTS / RTE / RTR
           'trap'   TRAP #n / TRAPV / CHK (falls through)
           'stop'   ILLEGAL (does not continue)
  target : branch/jump/call destination (or None)
  src, dst : operand info dicts ({'m': mode, 'r': reg, ...}; see _ea)

Run this file directly to self-test.
"""

CC = ["t", "f", "hi", "ls", "cc", "cs", "ne", "eq", "vc", "vs", "pl", "mi", "ge", "lt", "gt", "le"]
SZ = {0: "b", 1: "w", 2: "l"}


class DecodeError(Exception):
    pass


def sx8(v):
    return v - 0x100 if v & 0x80 else v


def sx16(v):
    return v - 0x10000 if v & 0x8000 else v


def shex(v):
    return f"-${-v:x}" if v < 0 else f"${v:x}"


def areg(n):
    return "sp" if n == 7 else f"a{n}"


class Insn:
    __slots__ = ("addr", "length", "opcode", "mnem", "ops", "flow", "target", "src", "dst", "size")

    def __init__(self, addr):
        self.addr = addr
        self.flow = "seq"
        self.target = None
        self.src = None
        self.dst = None
        self.ops = ""
        self.size = None

    @property
    def end(self):
        return self.addr + self.length

    def text(self):
        return f"{self.mnem} {self.ops}".strip()

    def __repr__(self):
        return f"<{self.addr:06X} {self.text()}>"


class _Reader:
    def __init__(self, mem, addr, base):
        if addr & 1:
            raise DecodeError("odd address")
        self.mem, self.base, self.pc = mem, base, addr

    def w(self):
        o = self.pc - self.base
        if o < 0 or o + 2 > len(self.mem):
            raise DecodeError("outside memory")
        self.pc += 2
        return (self.mem[o] << 8) | self.mem[o + 1]

    def l(self):
        hi = self.w()
        return (hi << 16) | self.w()


def _allowed(mode, reg, cls, size):
    if mode == 7 and reg > 4:
        return False
    if mode == 1 and size == "b" and cls in ("all", "alt"):
        return False                     # byte access to an address register is illegal
    imm = mode == 7 and reg == 4
    pcrel = mode == 7 and reg in (2, 3)
    if cls == "all":
        return True
    if cls == "data":
        return mode != 1
    if cls == "datanoimm":
        return mode != 1 and not imm
    if cls == "mem":
        return mode >= 2
    if cls == "alt":
        return not (imm or pcrel)
    if cls == "dalt":
        return mode != 1 and not (imm or pcrel)
    if cls == "malt":
        return mode >= 2 and not (imm or pcrel)
    if cls == "ctrl":
        return mode in (2, 5, 6) or (mode == 7 and reg < 4)
    if cls == "ctrlpre":                 # movem registers -> memory
        return mode in (2, 4, 5, 6) or (mode == 7 and reg < 2)
    if cls == "ctrlpost":                # movem memory -> registers
        return mode in (2, 3, 5, 6) or (mode == 7 and reg < 4)
    raise ValueError(cls)


def _ea(r, mode, reg, size, cls):
    """Decode one effective address, reading its extension words. Returns (text, info)."""
    if not _allowed(mode, reg, cls, size):
        raise DecodeError(f"bad addressing mode {mode}/{reg} for {cls}")
    info = {"m": mode, "r": reg}
    if mode == 0:
        return f"d{reg}", info
    if mode == 1:
        return areg(reg), info
    if mode == 2:
        return f"({areg(reg)})", info
    if mode == 3:
        return f"({areg(reg)})+", info
    if mode == 4:
        return f"-({areg(reg)})", info
    if mode == 5:
        d = sx16(r.w())
        info["disp"] = d
        return f"{shex(d)}({areg(reg)})", info
    if mode == 6 or (mode == 7 and reg == 3):
        extpc = r.pc
        ext = r.w()
        d = sx8(ext & 0xFF)
        xr = ((ext >> 12) & 7) + (8 if ext & 0x8000 else 0)
        xl = bool(ext & 0x800)
        info.update(disp=d, xreg=xr, xlong=xl)
        xs = (areg(xr - 8) if xr >= 8 else f"d{xr}") + (".l" if xl else ".w")
        if mode == 6:
            return f"{shex(d)}({areg(reg)},{xs})", info
        info["base"] = (extpc + d) & 0xFFFFFFFF
        return f"${info['base']:06x}(pc,{xs})", info
    if reg == 0:
        a = sx16(r.w()) & 0xFFFFFFFF
        info["abs"] = a
        return f"(${a & 0xFFFFFF:06x}).w", info
    if reg == 1:
        a = r.l()
        info["abs"] = a
        return f"(${a & 0xFFFFFF:06x}).l", info
    if reg == 2:
        extpc = r.pc
        a = (extpc + sx16(r.w())) & 0xFFFFFFFF
        info["pc"] = a
        return f"${a:06x}(pc)", info
    # immediate
    if size == "l":
        v = r.l()
    else:
        v = r.w()
        if size == "b":
            v &= 0xFF
    info["imm"] = v
    return f"#${v:x}", info


def _reglist(mask, predec):
    if predec:
        mask = int(f"{mask:016b}"[::-1], 2)
    names = [f"d{i}" for i in range(8)] + [areg(i) for i in range(8)]
    parts, i = [], 0
    while i < 16:
        if mask & (1 << i):
            j = i
            while j + 1 < 16 and (mask & (1 << (j + 1))) and (j + 1) != 8:
                j += 1
            parts.append(names[i] if i == j else f"{names[i]}-{names[j]}")
            i = j + 1
        else:
            i += 1
    return "/".join(parts) if parts else "#0"


def decode(mem, addr, base=0):
    r = _reader = _Reader(mem, addr, base)
    op = r.w()
    i = Insn(addr)
    i.opcode = op
    mode, reg = (op >> 3) & 7, op & 7
    top = op >> 12
    rx = (op >> 9) & 7

    def done(mnem, ops="", flow="seq", target=None):
        i.mnem, i.ops, i.flow, i.target = mnem, ops, flow, target
        i.length = r.pc - addr
        if target is not None and (target & 1):
            raise DecodeError("odd branch target")
        return i

    def ea(m, g, size, cls):
        return _ea(r, m, g, size, cls)

    def bad():
        raise DecodeError(f"illegal opcode {op:04X}")

    # ---------------------------------------------------------------- 0: bits, immediates, movep
    if top == 0:
        if (op & 0x0138) == 0x0108:
            opm = (op >> 6) & 7
            d = sx16(r.w())
            s = "w" if opm in (4, 6) else "l"
            m = f"{shex(d)}({areg(reg)})"
            return done(f"movep.{s}", f"{m},d{rx}" if opm < 6 else f"d{rx},{m}")
        if op & 0x0100:
            t = (op >> 6) & 3
            s = "l" if mode == 0 else "b"
            txt, i.dst = ea(mode, reg, s, "data" if t == 0 else "dalt")
            return done(["btst", "bchg", "bclr", "bset"][t], f"d{rx},{txt}")
        if (op & 0x0F00) == 0x0800:
            t = (op >> 6) & 3
            n = r.w()
            if n & 0xFF00:
                bad()
            s = "l" if mode == 0 else "b"
            txt, i.dst = ea(mode, reg, s, "datanoimm" if t == 0 else "dalt")
            return done(["btst", "bchg", "bclr", "bset"][t], f"#{n & 0xFF},{txt}")
        kind = (op >> 9) & 7
        s = (op >> 6) & 3
        if kind in (4, 7) or s == 3:
            bad()
        name = {0: "ori", 1: "andi", 2: "subi", 3: "addi", 5: "eori", 6: "cmpi"}[kind]
        if kind in (0, 1, 5) and (op & 0x3F) == 0x3C:
            if s == 0:
                v = r.w()
                if v & 0xFF00:
                    bad()
                return done(f"{name}.b", f"#${v:x},ccr")
            if s == 1:
                v = r.w()
                return done(f"{name}.w", f"#${v:x},sr")
            bad()
        sz = SZ[s]
                    # immediate first, then destination
        imm, i.src = _ea(r, 7, 4, sz, "all")
        txt, i.dst = ea(mode, reg, sz, "dalt")
        i.size = sz
        return done(f"{name}.{sz}", f"{imm},{txt}")

    # ---------------------------------------------------------------- 1-3: move
    if top in (1, 2, 3):
        sz = {1: "b", 3: "w", 2: "l"}[top]
        i.size = sz
        stxt, i.src = ea(mode, reg, sz, "all")
        dm = (op >> 6) & 7
        if dm == 1:
            if sz == "b":
                bad()
            i.dst = {"m": 1, "r": rx}
            return done(f"movea.{sz}", f"{stxt},{areg(rx)}")
        dtxt, i.dst = ea(dm, rx, sz, "dalt")
        return done(f"move.{sz}", f"{stxt},{dtxt}")

    # ---------------------------------------------------------------- 4: miscellaneous
    if top == 4:
        if op & 0x0100:
            k = (op >> 6) & 3
            if k == 3:
                txt, i.src = ea(mode, reg, "l", "ctrl")
                i.dst = {"m": 1, "r": rx}
                return done("lea", f"{txt},{areg(rx)}")
            if k == 2:
                txt, i.src = ea(mode, reg, "w", "data")
                return done("chk.w", f"{txt},d{rx}", flow="trap")
            bad()
        hi8 = op & 0xFFC0
        s = (op >> 6) & 3
        if hi8 == 0x40C0:
            txt, i.dst = ea(mode, reg, "w", "dalt")
            return done("move.w", f"sr,{txt}")
        if hi8 == 0x44C0:
            txt, i.src = ea(mode, reg, "w", "data")
            return done("move.w", f"{txt},ccr")
        if hi8 == 0x46C0:
            txt, i.src = ea(mode, reg, "w", "data")
            return done("move.w", f"{txt},sr")
        g = op & 0xFF00
        if g in (0x4000, 0x4200, 0x4400, 0x4600) and s < 3:
            sz = SZ[s]
            i.size = sz
            txt, i.dst = ea(mode, reg, sz, "dalt")
            return done({0x4000: "negx", 0x4200: "clr", 0x4400: "neg", 0x4600: "not"}[g] + f".{sz}", txt)
        if hi8 == 0x4800:
            txt, i.dst = ea(mode, reg, "b", "dalt")
            return done("nbcd.b", txt)
        if hi8 == 0x4840:
            if mode == 0:
                return done("swap", f"d{reg}")
            txt, i.src = ea(mode, reg, "l", "ctrl")
            return done("pea", txt, )
        if hi8 in (0x4880, 0x48C0):
            sz = "w" if hi8 == 0x4880 else "l"
            if mode == 0:
                return done(f"ext.{sz}", f"d{reg}")
            mask = r.w()
            txt, i.dst = ea(mode, reg, sz, "ctrlpre")
            return done(f"movem.{sz}", f"{_reglist(mask, mode == 4)},{txt}")
        if op == 0x4AFC:
            return done("illegal", flow="stop")
        if hi8 == 0x4AC0:
            txt, i.dst = ea(mode, reg, "b", "dalt")
            return done("tas.b", txt)
        if g == 0x4A00 and s < 3:
            sz = SZ[s]
            i.size = sz
            txt, i.src = ea(mode, reg, sz, "dalt")
            return done(f"tst.{sz}", txt)
        if hi8 in (0x4C80, 0x4CC0):
            sz = "w" if hi8 == 0x4C80 else "l"
            mask = r.w()
            txt, i.src = ea(mode, reg, sz, "ctrlpost")
            return done(f"movem.{sz}", f"{txt},{_reglist(mask, False)}")
        if (op & 0xFFF0) == 0x4E40:
            return done("trap", f"#{op & 15}", flow="trap")
        if (op & 0xFFF8) == 0x4E50:
            d = sx16(r.w())
            return done("link", f"{areg(reg)},#{shex(d)}")
        if (op & 0xFFF8) == 0x4E58:
            return done("unlk", areg(reg))
        if (op & 0xFFF8) == 0x4E60:
            return done("move.l", f"{areg(reg)},usp")
        if (op & 0xFFF8) == 0x4E68:
            return done("move.l", f"usp,{areg(reg)}")
        if op == 0x4E70:
            return done("reset")
        if op == 0x4E71:
            return done("nop")
        if op == 0x4E72:
            return done("stop", f"#${r.w():x}")
        if op == 0x4E73:
            return done("rte", flow="ret")
        if op == 0x4E75:
            return done("rts", flow="ret")
        if op == 0x4E76:
            return done("trapv", flow="trap")
        if op == 0x4E77:
            return done("rtr", flow="ret")
        if hi8 in (0x4E80, 0x4EC0):
            call = hi8 == 0x4E80
            txt, i.src = ea(mode, reg, "l", "ctrl")
            t = i.src.get("abs", i.src.get("pc"))
            name = "jsr" if call else "jmp"
            if t is not None:
                return done(name, txt, flow="call" if call else "jump", target=t & 0xFFFFFF)
            return done(name, txt, flow="ccall" if call else "cjump")
        bad()

    # ---------------------------------------------------------------- 5: addq/subq/Scc/DBcc
    if top == 5:
        s = (op >> 6) & 3
        cc = (op >> 8) & 15
        if s == 3:
            if mode == 1:
                d = sx16(r.w())
                return done(f"db{CC[cc]}", f"d{reg},${(addr + 2 + d) & 0xFFFFFF:06x}",
                            flow="branch", target=(addr + 2 + d) & 0xFFFFFF)
            txt, i.dst = ea(mode, reg, "b", "dalt")
            return done(f"s{CC[cc]}", txt)
        sz = SZ[s]
        i.size = sz
        n = rx or 8
        txt, i.dst = ea(mode, reg, sz, "alt")
        return done(("subq" if op & 0x100 else "addq") + f".{sz}", f"#{n},{txt}")

    # ---------------------------------------------------------------- 6: branches
    if top == 6:
        cc = (op >> 8) & 15
        d = op & 0xFF
        if d == 0:
            d, suf = sx16(r.w()), ".w"
        else:
            d, suf = sx8(d), ".s"
        t = (addr + 2 + d) & 0xFFFFFF
        if cc == 0:
            return done("bra" + suf, f"${t:06x}", flow="jump", target=t)
        if cc == 1:
            return done("bsr" + suf, f"${t:06x}", flow="call", target=t)
        return done(f"b{CC[cc]}{suf}", f"${t:06x}", flow="branch", target=t)

    # ---------------------------------------------------------------- 7: moveq
    if top == 7:
        if op & 0x100:
            bad()
        i.src = {"m": 7, "r": 4, "imm": sx8(op & 0xFF) & 0xFFFFFFFF}
        i.dst = {"m": 0, "r": rx}
        return done("moveq", f"#{shex(sx8(op & 0xFF))},d{rx}")

    opm = (op >> 6) & 7

    # ---------------------------------------------------------------- 8: or/div/sbcd
    if top == 8:
        if opm in (3, 7):
            txt, i.src = ea(mode, reg, "w", "data")
            return done("divu.w" if opm == 3 else "divs.w", f"{txt},d{rx}", flow="trap")
        if opm == 4 and mode in (0, 1):
            return done("sbcd", f"-({areg(reg)}),-({areg(rx)})" if mode else f"d{reg},d{rx}")
        return _logic(r, i, op, "or", mode, reg, rx, opm, done)

    # ---------------------------------------------------------------- 9/D: sub/add
    if top in (9, 0xD):
        name = "sub" if top == 9 else "add"
        if opm in (3, 7):
            sz = "w" if opm == 3 else "l"
            txt, i.src = ea(mode, reg, sz, "all")
            i.dst = {"m": 1, "r": rx}
            return done(f"{name}a.{sz}", f"{txt},{areg(rx)}")
        if opm >= 4 and mode in (0, 1):
            sz = SZ[opm - 4]
            return done(f"{name}x.{sz}", f"-({areg(reg)}),-({areg(rx)})" if mode else f"d{reg},d{rx}")
        sz = SZ[opm & 3]
        i.size = sz
        if opm < 3:
            txt, i.src = ea(mode, reg, sz, "all")
            i.dst = {"m": 0, "r": rx}
            return done(f"{name}.{sz}", f"{txt},d{rx}")
        txt, i.dst = ea(mode, reg, sz, "malt")
        return done(f"{name}.{sz}", f"d{rx},{txt}")

    # ---------------------------------------------------------------- B: cmp/cmpa/cmpm/eor
    if top == 0xB:
        if opm in (3, 7):
            sz = "w" if opm == 3 else "l"
            txt, i.src = ea(mode, reg, sz, "all")
            return done(f"cmpa.{sz}", f"{txt},{areg(rx)}")
        sz = SZ[opm & 3]
        i.size = sz
        if opm < 3:
            txt, i.src = ea(mode, reg, sz, "all")
            return done(f"cmp.{sz}", f"{txt},d{rx}")
        if mode == 1:
            return done(f"cmpm.{sz}", f"({areg(reg)})+,({areg(rx)})+")
        txt, i.dst = ea(mode, reg, sz, "dalt")
        return done(f"eor.{sz}", f"d{rx},{txt}")

    # ---------------------------------------------------------------- C: and/mul/abcd/exg
    if top == 0xC:
        if opm in (3, 7):
            txt, i.src = ea(mode, reg, "w", "data")
            return done("mulu.w" if opm == 3 else "muls.w", f"{txt},d{rx}")
        if opm == 4 and mode in (0, 1):
            return done("abcd", f"-({areg(reg)}),-({areg(rx)})" if mode else f"d{reg},d{rx}")
        if opm == 5 and mode == 0:
            return done("exg", f"d{rx},d{reg}")
        if opm == 5 and mode == 1:
            return done("exg", f"{areg(rx)},{areg(reg)}")
        if opm == 6 and mode == 1:
            return done("exg", f"d{rx},{areg(reg)}")
        return _logic(r, i, op, "and", mode, reg, rx, opm, done)

    # ---------------------------------------------------------------- E: shifts and rotates
    if top == 0xE:
        names = ["as", "ls", "rox", "ro"]
        lr = "l" if op & 0x100 else "r"
        s = (op >> 6) & 3
        if s == 3:
            if op & 0x800:
                bad()
            txt, i.dst = ea(mode, reg, "w", "malt")
            return done(f"{names[rx & 3]}{lr}.w", txt)
        sz = SZ[s]
        cnt = f"d{rx}" if op & 0x20 else f"#{rx or 8}"
        return done(f"{names[(op >> 3) & 3]}{lr}.{sz}", f"{cnt},d{reg}")

    bad()   # A and F lines: unimplemented on the 68000


def _logic(r, i, op, name, mode, reg, rx, opm, done):
    if opm > 6:
        raise DecodeError("bad opmode")
    sz = SZ[opm & 3]
    i.size = sz
    if opm < 3:
        txt, i.src = _ea(r, mode, reg, sz, "data")
        return done(f"{name}.{sz}", f"{txt},d{rx}")
    txt, i.dst = _ea(r, mode, reg, sz, "malt")
    return done(f"{name}.{sz}", f"d{rx},{txt}")


# ------------------------------------------------------------------------- self-test
_TESTS = [
    # (address, hex bytes, expected text, expected flow, expected target)
    (0x200, "41F80000", "lea ($000000).w,a0", "seq", None),
    (0x204, "2E58", "movea.l (a0)+,sp", "seq", None),
    (0x206, "46FC2700", "move.w #$2700,sr", "seq", None),
    (0x20A, "4E70", "reset", "seq", None),
    (0x20C, "4ED0", "jmp (a0)", "cjump", None),
    (0x210, "60EE", "bra.s $000200", "jump", 0x200),
    (0x212, "4AB900A10008", "tst.l ($a10008).l", "seq", None),
    (0x218, "6606", "bne.s $000220", "branch", 0x220),
    (0x21A, "4A7900A1000C", "tst.w ($a1000c).l", "seq", None),
    (0x222, "4BFA007C", "lea $0002a0(pc),a5", "seq", None),
    (0x226, "4C9D00E0", "movem.w (a5)+,d5-d7", "seq", None),
    (0x22A, "4CDD1F00", "movem.l (a5)+,a0-a4", "seq", None),
    (0x1000, "4EB900001234", "jsr ($001234).l", "call", 0x1234),
    (0x1000, "61000010", "bsr.w $001012", "call", 0x1012),
    (0x1000, "51C8FFFE", "dbf d0,$001000", "branch", 0x1000),
    (0x1000, "7001", "moveq #$1,d0", "seq", None),
    (0x1000, "70FF", "moveq #-$1,d0", "seq", None),
    (0x1000, "D040", "add.w d0,d0", "seq", None),
    (0x1000, "303B0006", "move.w $001008(pc,d0.w),d0", "seq", None),
    (0x1000, "4EFB0002", "jmp $001004(pc,d0.w)", "cjump", None),
    (0x1000, "E548", "lsl.w #2,d0", "seq", None),
    (0x1000, "C141", "exg d0,d1", "seq", None),
    (0x1000, "0C400005", "cmpi.w #$5,d0", "seq", None),
    (0x1000, "08F9000300FF0000", "bset #3,($ff0000).l", "seq", None),
    (0x1000, "4840", "swap d0", "seq", None),
    (0x1000, "48C0", "ext.l d0", "seq", None),
    (0x1000, "48E7FFFE", "movem.l d0-d7/a0-a6,-(sp)", "seq", None),
    (0x1000, "4CDF7FFF", "movem.l (sp)+,d0-d7/a0-a6", "seq", None),
    (0x1000, "4E73", "rte", "ret", None),
    (0x1000, "4E75", "rts", "ret", None),
    (0x1000, "23FC1234567800FF1000", "move.l #$12345678,($ff1000).l", "seq", None),
    (0x1000, "31FC00018000", "move.w #$1,($ff8000).w", "seq", None),
    (0x1000, "4E90", "jsr (a0)", "ccall", None),
    (0x1000, "4EBA0010", "jsr $001012(pc)", "call", 0x1012),
    (0x1000, "C0FC0028", "mulu.w #$28,d0", "seq", None),
    (0x1000, "4AFC", "illegal", "stop", None),
    (0x1000, "E2490000", "lsr.w #1,d1", "seq", None),
    (0x1000, "0240000F", "andi.w #$f,d0", "seq", None),
    (0x1000, "4E4F", "trap #15", "trap", None),
    (0x1000, "2079FFFF8000", "movea.l ($ff8000).l,a0", "seq", None),
]
_BAD = ["FFFF", "A000", "4E74", "4AFB", "1048", "6001", "0E00", "42C0"]  # last: move from ccr (68010)


def selftest():
    ok = 0
    for addr, hx, text, flow, target in _TESTS:
        mem = bytes.fromhex(hx)
        try:
            i = decode(mem, addr, base=addr)
            good = (i.text() == text and i.flow == flow and i.target == target
                    and (i.length == len(mem) or hx.startswith("E249")))
        except DecodeError as e:
            good, i = False, e
        ok += good
        if not good:
            print(f"FAIL {hx}: got {i!r} ({getattr(i, 'flow', '')}), want {text!r} {flow}")
    print(f"decode tests: {ok}/{len(_TESTS)}")
    rej = 0
    for hx in _BAD:
        try:
            i = decode(bytes.fromhex(hx), 0x1000, base=0x1000)
            print(f"FAIL {hx} should be rejected, got {i!r}")
        except DecodeError:
            rej += 1
    print(f"reject tests: {rej}/{len(_BAD)}")
    return ok == len(_TESTS) and rej == len(_BAD)


if __name__ == "__main__":
    raise SystemExit(0 if selftest() else 1)
