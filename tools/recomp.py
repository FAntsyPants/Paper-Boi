"""Static recompiler: turns the traced 68000 code into C (generated/*.c).

Usage:  python -I tools/recomp.py [--handlers-only]

Needs build/trace.json from tools/trace.py. Output goes to generated/ (never edit it, never
share it: it is derived from the ROM). Rebuild with `cmake --build build` afterwards.

Design (see the Obsidian note "Architecture"):
  * Translated code works directly on Musashi's registers, flags and cycle counter (it is
    compiled with Musashi's internal header), so handing over between native code and the
    interpreter needs no copying, and timing/interrupts stay identical.
  * One C function per unit: a routine plus every instruction reachable from it by branches.
    Every instruction is a label and a valid entry point: void u_XXXXXX(unsigned entry).
  * Before each instruction: if the time slice is used up, store PC and return (the
    interpreter's loop stops at the same instruction boundary).
  * Control flow (bra, Bcc, DBcc, bsr, jsr, jmp, rts) is real C: gotos inside the unit,
    and return-to-dispatcher (REG_PC set) for calls, returns and computed jumps.
  * Other instructions are either specialised C (SPECIALISED below, using Musashi's own flag
    macros) or a call to Musashi's handler for that exact opcode, which is exact by
    construction. After a handler call, if PC is not the next instruction (exception,
    interrupt taken on an SR write, STOP), return to the dispatcher.
"""
import argparse
import json
import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from m68k import CC, DecodeError, decode  # noqa: E402

ROOT = Path(__file__).resolve().parent.parent
ROM = ROOT / "rom" / "Paperboy (USA, Europe).md"
BUILD = ROOT / "build"
OUT = ROOT / "generated"
FILES = 8

COND = {"t": "1", "f": "0", "hi": "COND_HI()", "ls": "COND_LS()", "cc": "COND_CC()", "cs": "COND_CS()",
        "ne": "COND_NE()", "eq": "COND_EQ()", "vc": "COND_VC()", "vs": "COND_VS()", "pl": "COND_PL()",
        "mi": "COND_MI()", "ge": "COND_GE()", "lt": "COND_LT()", "gt": "COND_GT()", "le": "COND_LE()"}


def h(v):
    return f"0x{v & 0xFFFFFFFF:X}u"


class Unit:
    def __init__(self, entry):
        self.entry = entry
        self.addrs = []


class Recomp:
    ALL_GROUPS = {"move", "test", "cmp", "arith", "logic", "misc", "bits", "shift", "mul", "movem", "scc",
                  "sys", "rare"}

    def __init__(self, rom, trace, handlers_only, groups=None):
        self.rom = rom
        self.handlers_only = handlers_only
        self.groups = set(groups) if groups else set(self.ALL_GROUPS)
        self.insns = {}
        for a in trace["instructions"]:
            a = int(a, 16)
            self.insns[a] = decode(rom, a)
        self.funcs = sorted(int(a, 16) for a in trace["functions"])
        self.stats = {"specialised": 0, "handler": 0, "flow": 0}
        self.handler_list = []
        self.need_check = False

    # ------------------------------------------------------------------ units
    def successors(self, i):
        f = i.flow
        out = []
        if f in ("seq", "branch", "call", "trap"):
            out.append(i.end)
        if f in ("branch", "jump") and i.target is not None:
            out.append(i.target)
        return [a for a in out if a in self.insns]

    def build_units(self):
        units, covered = [], set()
        seeds = list(self.funcs) + sorted(self.insns)
        for s in seeds:
            if s not in self.insns or (s in covered and s not in self.funcs):
                continue
            if s in covered:
                continue           # a function entry already inside another unit: reuse it
            u = Unit(s)
            seen, work = set(), [s]
            while work:
                a = work.pop()
                if a in seen:
                    continue
                seen.add(a)
                work.extend(self.successors(self.insns[a]))
            u.addrs = sorted(seen)
            covered |= seen
            units.append(u)
        return units

    # ------------------------------------------------------------------ effective addresses
    def ea_expr(self, info, i):
        """C expression for a control-flow effective address (jmp/jsr)."""
        m, r = info["m"], info["r"]
        if "abs" in info:
            return h(info["abs"])
        if "pc" in info:
            return h(info["pc"])
        if m == 2:
            return f"REG_A[{r}]"
        if m == 5:
            return f"(REG_A[{r}] + (uint){info['disp']})"
        idx = self.index_expr(info)
        if m == 6:
            return f"(REG_A[{r}] + (uint){info['disp']} + {idx})"
        if m == 7 and r == 3:
            return f"({h(info['base'])} + {idx})"
        raise ValueError(f"no control EA for mode {m}/{r}")

    @staticmethod
    def index_expr(info):
        x = info["xreg"]
        reg = f"REG_DA[{x}]"
        return reg if info["xlong"] else f"(uint)MAKE_INT_16({reg})"

    # ------------------------------------------------------------------ instructions
    def emit_insn(self, u_addrs, a):
        i = self.insns[a]
        op = i.opcode
        nxt = i.end
        cyc = f"CYC_INSTRUCTION[0x{op:04X}]"
        L = [f"L_{a:06X}: /* {i.text()} */",
             f"    if (GET_CYCLES() <= 0) {{ REG_PC = {h(a)}; return; }}",
             f"    REG_PPC = {h(a)}; g_nat_icount++;"]
        m = i.mnem
        f = i.flow

        def go(t):
            return f"goto L_{t:06X};" if t in u_addrs else f"{{ REG_PC = {h(t)}; return; }}"

        if f == "jump" and (m.startswith("bra") or m == "jmp"):
            self.stats["flow"] += 1
            L.append(f"    USE_CYCLES({cyc}); {go(i.target)}")
        elif f == "branch" and m.startswith("b"):
            self.stats["flow"] += 1
            cc = m[1:].split(".")[0]
            extra = "CYC_BCC_NOTAKE_B" if m.endswith(".s") else "CYC_BCC_NOTAKE_W"
            L.append(f"    if ({COND[cc]}) {{ USE_CYCLES({cyc}); {go(i.target)} }}")
            L.append(f"    USE_CYCLES({cyc} + {extra});")
        elif f == "branch" and m.startswith("db"):
            self.stats["flow"] += 1
            cc = m[2:]
            n = int(i.ops.split(",")[0][1:])
            L.append(f"    if (!({COND[cc]})) {{")
            L.append(f"        uint res = MASK_OUT_ABOVE_16(REG_D[{n}] - 1);")
            L.append(f"        REG_D[{n}] = MASK_OUT_BELOW_16(REG_D[{n}]) | res;")
            L.append(f"        if (res != 0xffff) {{ USE_CYCLES({cyc} + CYC_DBCC_F_NOEXP); {go(i.target)} }}")
            L.append(f"        USE_CYCLES({cyc} + CYC_DBCC_F_EXP);")
            L.append(f"    }} else USE_CYCLES({cyc});")
        elif f == "call" and m.startswith("bsr"):
            self.stats["flow"] += 1
            L.append(f"    m68ki_push_32({h(nxt)}); USE_CYCLES({cyc}); REG_PC = {h(i.target)}; return;")
        elif m in ("jsr", "jmp"):
            self.stats["flow"] += 1
            ea = self.ea_expr(i.src, i)
            if m == "jsr":
                L.append(f"    {{ uint ea = {ea}; m68ki_push_32({h(nxt)}); USE_CYCLES({cyc}); REG_PC = ea; return; }}")
            else:
                L.append(f"    {{ uint ea = {ea}; USE_CYCLES({cyc}); REG_PC = ea; return; }}")
        elif m == "rts":
            self.stats["flow"] += 1
            L.append(f"    REG_PC = m68ki_pull_32(); USE_CYCLES({cyc}); return;")
        else:
            self.need_check = False
            body = None if self.handlers_only else self.specialise(i)
            if body is not None:
                self.stats["specialised"] += 1
                if self.need_check:      # PC must hold the next instruction before the check below
                    L.append(f"    REG_PC = {h(nxt)};")
                L.extend("    " + b for b in body)
                L.append(f"    USE_CYCLES({cyc});")
                if self.need_check:      # SR write / exception: an interrupt or trap may have moved PC
                    L.append(f"    if (REG_PC != {h(nxt)} || CPU_STOPPED) return;")
            else:
                self.stats["handler"] += 1
                self.handler_list.append(f"${a:06X} {i.text()}")
                L.append(f"    REG_PC = {h(a + 2)}; REG_IR = 0x{op:04X}; "
                         f"m68ki_instruction_jump_table[0x{op:04X}](); USE_CYCLES({cyc});")
                L.append(f"    if (REG_PC != {h(nxt)} || CPU_STOPPED) return;")
            if i.flow in ("ret", "stop"):
                L.append("    return;")
            elif nxt not in u_addrs:
                L.append(f"    REG_PC = {h(nxt)}; return;")
        return L

    # ------------------------------------------------------------------ specialised instructions
    BITS = {"b": 8, "w": 16, "l": 32}

    def ea_pre(self, info, size, var):
        """Lines computing a memory effective address into `var`, in Musashi's order
        (post-increment / pre-decrement happen here)."""
        m, r = info["m"], info["r"]
        inc = 2 if (size == "b" and r == 7) else {"b": 1, "w": 2, "l": 4}[size]
        if m == 2:
            return [f"uint {var} = REG_A[{r}];"]
        if m == 3:
            return [f"uint {var} = REG_A[{r}]; REG_A[{r}] += {inc};"]
        if m == 4:
            return [f"REG_A[{r}] -= {inc}; uint {var} = REG_A[{r}];"]
        if m == 5:
            return [f"uint {var} = REG_A[{r}] + (uint)({info['disp']});"]
        if m == 6:
            return [f"uint {var} = REG_A[{r}] + {self.index_expr(info)} + (uint)({info['disp']});"]
        if "abs" in info:
            return [f"uint {var} = {h(info['abs'])};"]
        if "pc" in info:
            return [f"uint {var} = {h(info['pc'])};"]
        if m == 7 and r == 3:
            return [f"uint {var} = {h(info['base'])} + {self.index_expr(info)};"]
        raise ValueError("not a memory operand")

    def read_op(self, info, size, var):
        """(lines, expression) reading an operand of the given size."""
        bits = self.BITS[size]
        m, r = info["m"], info["r"]
        if m == 0:
            return [], f"MASK_OUT_ABOVE_{bits}(REG_D[{r}])" if bits < 32 else f"REG_D[{r}]"
        if m == 1:
            return [], f"MASK_OUT_ABOVE_{bits}(REG_A[{r}])" if bits < 32 else f"REG_A[{r}]"
        if "imm" in info:
            mask = (1 << bits) - 1
            return [], h(info["imm"] & mask)
        return self.ea_pre(info, size, var), f"m68ki_read_{bits}({var})"

    def write_op(self, info, size, var, value):
        bits = self.BITS[size]
        m, r = info["m"], info["r"]
        if m == 0:
            if bits == 32:
                return f"REG_D[{r}] = {value};"
            return f"REG_D[{r}] = MASK_OUT_BELOW_{bits}(REG_D[{r}]) | ({value});"
        return f"m68ki_write_{bits}({var}, {value});"

    @staticmethod
    def flags_logic(bits, res):
        return [f"FLAG_N = NFLAG_{bits}({res}); FLAG_Z = {res}; FLAG_C = CFLAG_CLEAR; FLAG_V = VFLAG_CLEAR;"]

    @staticmethod
    def flags_add(bits, x=True):
        c = "CFLAG_ADD_32(src, dst, res)" if bits == 32 else f"CFLAG_{bits}(res)"
        return [f"FLAG_N = NFLAG_{bits}(res); FLAG_V = VFLAG_ADD_{bits}(src, dst, res);",
                f"FLAG_X = FLAG_C = {c}; FLAG_Z = MASK_OUT_ABOVE_{bits}(res);"]

    @staticmethod
    def flags_sub(bits, x=True):
        c = "CFLAG_SUB_32(src, dst, res)" if bits == 32 else f"CFLAG_{bits}(res)"
        xc = "FLAG_X = FLAG_C" if x else "FLAG_C"
        return [f"FLAG_N = NFLAG_{bits}(res); FLAG_V = VFLAG_SUB_{bits}(src, dst, res);",
                f"{xc} = {c}; FLAG_Z = MASK_OUT_ABOVE_{bits}(res);"]

    def specialise(self, i):
        """Direct C for common instructions, mirroring Musashi's handlers. None = use handler."""
        m = i.mnem
        base, _, size = m.partition(".")
        g = self.groups
        try:
            if base in ("move", "movea") and "move" in g and i.src and i.dst and "sr" not in i.ops \
                    and "ccr" not in i.ops and "usp" not in i.ops:
                return self.sp_move(i, base, size)
            if base == "moveq" and "move" in g:
                r = i.dst["r"]
                v = i.src["imm"] & 0xFFFFFFFF
                return [f"{{ uint res = REG_D[{r}] = {h(v)}; FLAG_N = NFLAG_32(res); FLAG_Z = res; "
                        "FLAG_V = VFLAG_CLEAR; FLAG_C = CFLAG_CLEAR; }"]
            if base == "lea" and "move" in g:
                pre = self.ea_pre(i.src, "l", "ea")
                return ["{ " + " ".join(pre) + f" REG_A[{i.dst['r']}] = ea; }}"]
            if base in ("clr", "tst") and "test" in g:
                return self.sp_clr_tst(i, base, size)
            if base in ("cmp", "cmpi", "cmpa") and "cmp" in g:
                return self.sp_cmp(i, base, size)
            if base in ("add", "sub", "addi", "subi", "addq", "subq", "adda", "suba") and "arith" in g:
                return self.sp_arith(i, base, size)
            if base in ("and", "or", "eor", "andi", "ori", "eori", "not") and "logic" in g \
                    and not i.ops.endswith((",sr", ",ccr")):
                return self.sp_logic(i, base, size)
            if base in ("ext", "swap", "exg", "nop") and "misc" in g:
                return self.sp_misc(i, base, size)
            if base == "btst" and "bits" in g:
                return self.sp_btst(i)
            if base in ("lsl", "lsr", "asl", "asr") and "shift" in g and not (i.opcode & 0x20) \
                    and ((i.opcode >> 6) & 3) != 3:
                return self.sp_shift(i, base, size)
            if base == "mulu" and "mul" in g:
                return self.sp_mulu(i)
            if base == "movem" and "movem" in g:
                return self.sp_movem(i, size)
            if base.startswith("s") and base[1:] in COND and i.dst is not None and "scc" in g:
                return self.sp_scc(i, base[1:])
            if "sys" in g:
                r = self.sp_system(i, base, size)
                if r is not None:
                    return r
            if "rare" in g:
                return self.sp_rare(i, base, size)
        except ValueError:
            return None
        return None

    # ------------------------------------------------------------------ M5: the rarer instructions
    def priv(self, i, body):
        """Privileged instruction: body in supervisor mode, else the privilege-violation exception
        (as Musashi). Either may change PC (interrupt on SR write, exception), so check after."""
        self.need_check = True
        return [f"if (FLAG_S) {{ {' '.join(body)} }}",
                f"else {{ REG_IR = 0x{i.opcode:04X}; m68ki_exception_privilege_violation(); }}"]

    def sp_system(self, i, base, size):
        nxt = h(i.end)
        ops = i.ops
        if base == "move" and ops.endswith(",sr"):                    # move <ea>,sr
            pre, src = self.read_op(i.src, "w", "ea")
            return self.priv(i, pre + [f"uint new_sr = {src}; REG_PC = {nxt}; m68ki_set_sr(new_sr);"])
        if base == "move" and ops.startswith("sr,"):                  # move sr,<ea> (allowed in user mode on a 68000)
            d = i.dst
            if d["m"] == 0:
                return [f"REG_D[{d['r']}] = MASK_OUT_BELOW_16(REG_D[{d['r']}]) | m68ki_get_sr();"]
            return ["{ " + " ".join(self.ea_pre(d, "w", "ea") + ["m68ki_write_16(ea, m68ki_get_sr());"]) + " }"]
        if base in ("ori", "andi", "eori") and ops.endswith(",sr"):
            op = {"ori": "|", "andi": "&", "eori": "^"}[base]
            imm = int(ops.split(",")[0][2:], 16)
            return self.priv(i, [f"REG_PC = {nxt}; m68ki_set_sr(m68ki_get_sr() {op} 0x{imm:X});"])
        if base in ("ori", "andi", "eori") and ops.endswith(",ccr"):
            op = {"ori": "|", "andi": "&", "eori": "^"}[base]
            imm = int(ops.split(",")[0][2:], 16)
            return [f"m68ki_set_ccr(m68ki_get_ccr() {op} 0x{imm:X});"]
        if base == "rte":
            return self.priv(i, ["uint new_sr = m68ki_pull_16(); uint new_pc = m68ki_pull_32();",
                                 "m68ki_jump(new_pc); m68ki_set_sr(new_sr);",
                                 "CPU_INSTR_MODE = INSTRUCTION_YES; CPU_RUN_MODE = RUN_MODE_NORMAL;"])
        if base == "reset":
            return self.priv(i, ["m68ki_output_reset(); USE_CYCLES(CYC_RESET);"])
        if base == "move" and ops.endswith(",usp"):
            return self.priv(i, [f"REG_USP = REG_A[{i.opcode & 7}];"])
        return None

    def sp_rare(self, i, base, size):
        op = i.opcode
        r = op & 7
        if base == "link" and r != 7:
            d = struct.unpack_from(">h", self.rom, i.addr + 2)[0]
            return [f"m68ki_push_32(REG_A[{r}]); REG_A[{r}] = REG_A[7]; "
                    f"REG_A[7] = MASK_OUT_ABOVE_32(REG_A[7] + (uint)({d}));"]
        if base == "unlk" and r != 7:
            return [f"REG_A[7] = REG_A[{r}]; REG_A[{r}] = m68ki_pull_32();"]
        if base in ("rol", "ror") and not (op & 0x20) and ((op >> 6) & 3) != 3 and size in ("w", "l"):
            s = ((op >> 9) & 7) or 8
            if base == "ror" and size == "w":
                return [f"{{ uint *d = &REG_D[{r}]; uint src = MASK_OUT_ABOVE_16(*d); uint res = ROR_16(src, {s}); "
                        f"USE_CYCLES({s} << CYC_SHIFT); *d = MASK_OUT_BELOW_16(*d) | res; FLAG_N = NFLAG_16(res); "
                        f"FLAG_Z = res; FLAG_C = src << {9 - s}; FLAG_V = VFLAG_CLEAR; }}"]
            if base == "rol" and size == "w":
                return [f"{{ uint *d = &REG_D[{r}]; uint src = MASK_OUT_ABOVE_16(*d); uint res = ROL_16(src, {s}); "
                        f"USE_CYCLES({s} << CYC_SHIFT); *d = MASK_OUT_BELOW_16(*d) | res; FLAG_N = NFLAG_16(res); "
                        f"FLAG_Z = res; FLAG_C = src >> {8 - s}; FLAG_V = VFLAG_CLEAR; }}"]
            if base == "rol" and size == "l":
                return [f"{{ uint *d = &REG_D[{r}]; uint64 src = *d; uint res = ROL_32(src, {s}); "
                        f"USE_CYCLES({s} << CYC_SHIFT); *d = res; FLAG_N = NFLAG_32(res); "
                        f"FLAG_Z = res; FLAG_C = src >> {24 - s}; FLAG_V = VFLAG_CLEAR; }}"]
            return None
        if base == "lsl" and size == "l" and (op & 0x20) and ((op >> 6) & 3) != 3:
            dx = (op >> 9) & 7
            return [f"{{ uint *d = &REG_D[{r}]; uint shift = REG_D[{dx}] & 0x3f; uint src = *d; "
                    "uint res = MASK_OUT_ABOVE_32(src << shift); "
                    "if (shift != 0) { USE_CYCLES(shift << CYC_SHIFT); "
                    "if (shift < 32) { *d = res; FLAG_X = FLAG_C = (src >> (32 - shift)) << 8; FLAG_N = NFLAG_32(res); FLAG_Z = res; FLAG_V = VFLAG_CLEAR; } "
                    "else { *d = 0; FLAG_X = FLAG_C = ((shift == 32 ? src & 1 : 0)) << 8; FLAG_N = NFLAG_CLEAR; FLAG_Z = ZFLAG_SET; FLAG_V = VFLAG_CLEAR; } } "
                    "else { FLAG_C = CFLAG_CLEAR; FLAG_N = NFLAG_32(src); FLAG_Z = src; FLAG_V = VFLAG_CLEAR; } }"]
        if base == "neg":
            bits = self.BITS[size]
            pre, src = self.read_op(i.dst, size, "ea")
            c = "CFLAG_SUB_32(src, 0, res)" if bits == 32 else f"CFLAG_{bits}(res)"
            v = {8: "src & res", 16: "(src & res) >> 8", 32: "(src & res) >> 24"}[bits]
            L = pre + [f"uint src = {src}; uint res = 0 - src;",
                       f"FLAG_N = NFLAG_{bits}(res); FLAG_C = FLAG_X = {c}; FLAG_V = {v}; FLAG_Z = MASK_OUT_ABOVE_{bits}(res);",
                       self.write_op(i.dst, size, "ea", "FLAG_Z")]
            return ["{ " + " ".join(L) + " }"]
        if base in ("divu", "divs"):
            self.need_check = True
            pre, src = self.read_op(i.src, "w", "ea")
            dn = (op >> 9) & 7
            trap = (f"else {{ REG_PC = {h(i.end)}; REG_IR = 0x{op:04X}; "
                    "m68ki_exception_trap(EXCEPTION_ZERO_DIVIDE); }")
            if base == "divu":
                L = pre + [f"uint *d = &REG_D[{dn}]; uint src = {src};",
                           "if (src != 0) { uint quotient = *d / src; uint remainder = *d % src;",
                           "if (quotient < 0x10000) { FLAG_Z = quotient; FLAG_N = NFLAG_16(quotient); FLAG_V = VFLAG_CLEAR; FLAG_C = CFLAG_CLEAR;",
                           "*d = MASK_OUT_ABOVE_32(MASK_OUT_ABOVE_16(quotient) | (remainder << 16)); }",
                           "else FLAG_V = VFLAG_SET; }", trap]
            else:
                L = pre + [f"uint *d = &REG_D[{dn}]; sint src = MAKE_INT_16({src});",
                           "if (src != 0) {",
                           "if ((uint32)*d == 0x80000000 && src == -1) { FLAG_Z = 0; FLAG_N = NFLAG_CLEAR; FLAG_V = VFLAG_CLEAR; FLAG_C = CFLAG_CLEAR; *d = 0; }",
                           "else { sint quotient = MAKE_INT_32(*d) / src; sint remainder = MAKE_INT_32(*d) % src;",
                           "if (quotient == MAKE_INT_16(quotient)) { FLAG_Z = quotient; FLAG_N = NFLAG_16(quotient); FLAG_V = VFLAG_CLEAR; FLAG_C = CFLAG_CLEAR;",
                           "*d = MASK_OUT_ABOVE_32(MASK_OUT_ABOVE_16(quotient) | (remainder << 16)); }",
                           "else FLAG_V = VFLAG_SET; } }", trap]
            return ["{ " + " ".join(L) + " }"]
        if base == "muls":
            pre, src = self.read_op(i.src, "w", "ea")
            dn = (op >> 9) & 7
            L = pre + [f"uint x = MAKE_INT_16({src}); uint c = 0;",
                       "for (uint y = x, f = 0; y; y >>= 1) { if ((y & 1) != f) { c += 2; f = 1 - f; } } USE_CYCLES(c);",
                       f"uint res = MASK_OUT_ABOVE_32(x * MAKE_INT_16(MASK_OUT_ABOVE_16(REG_D[{dn}]))); REG_D[{dn}] = res;",
                       "FLAG_Z = res; FLAG_N = NFLAG_32(res); FLAG_V = VFLAG_CLEAR; FLAG_C = CFLAG_CLEAR;"]
            return ["{ " + " ".join(L) + " }"]
        if base in ("bset", "bclr", "bchg") and not (op & 0x100):     # #imm,<ea>
            bit = int(i.ops.split(",")[0][1:])
            d = i.dst
            change = {"bset": "src | mask", "bclr": "src & ~mask", "bchg": "src ^ mask"}[base]
            if d["m"] == 0:
                return [f"{{ uint mask = 1 << {bit & 0x1f}; uint src = REG_D[{d['r']}]; FLAG_Z = src & mask; "
                        f"REG_D[{d['r']}] = {change}; }}"]
            pre = self.ea_pre(d, "b", "ea")
            return ["{ " + " ".join([f"uint mask = 1 << {bit & 7};"] + pre +
                                    ["uint src = m68ki_read_8(ea); FLAG_Z = src & mask;",
                                     f"m68ki_write_8(ea, {change});"]) + " }"]
        if base in ("abcd", "sbcd") and (op & 8):                      # -(Ay),-(Ax)
            ry, rx = op & 7, (op >> 9) & 7
            src_pre = self.ea_pre({"m": 4, "r": ry}, "b", "eas")
            dst_pre = self.ea_pre({"m": 4, "r": rx}, "b", "ea")
            if base == "abcd":
                core = ["uint res = LOW_NIBBLE(src) + LOW_NIBBLE(dst) + XFLAG_AS_1(); FLAG_V = ~res;",
                        "if (res > 9) res += 6; res += HIGH_NIBBLE(src) + HIGH_NIBBLE(dst);",
                        "FLAG_X = FLAG_C = (res > 0x99) << 8; if (FLAG_C) res -= 0xa0;",
                        "FLAG_V &= res; FLAG_N = NFLAG_8(res); res = MASK_OUT_ABOVE_8(res); FLAG_Z |= res;"]
            else:
                core = ["uint res = LOW_NIBBLE(dst) - LOW_NIBBLE(src) - XFLAG_AS_1(); FLAG_V = ~res;",
                        "if (res > 9) res -= 6; res += HIGH_NIBBLE(dst) - HIGH_NIBBLE(src);",
                        "FLAG_X = FLAG_C = (res > 0x99) << 8; if (FLAG_C) res += 0xa0;",
                        "res = MASK_OUT_ABOVE_8(res); FLAG_V &= res; FLAG_N = NFLAG_8(res); FLAG_Z |= res;"]
            L = src_pre + ["uint src = m68ki_read_8(eas);"] + dst_pre + ["uint dst = m68ki_read_8(ea);"] + core
            L.append("m68ki_write_8(ea, res);")
            return ["{ " + " ".join(L) + " }"]
        return None

    def sp_move(self, i, base, size):
        bits = self.BITS[size]
        pre, src = self.read_op(i.src, size, "eas")
        L = pre + [f"uint res = {src};"]
        if base == "movea":
            v = "MAKE_INT_16(res)" if size == "w" else "res"
            L.append(f"REG_A[{i.dst['r']}] = {v};")
            return ["{ " + " ".join(L) + " }"]
        if i.dst["m"] != 0:
            L += self.ea_pre(i.dst, size, "ead")
        L.append(self.write_op(i.dst, size, "ead", "res"))
        L += self.flags_logic(bits, "res")
        return ["{ " + " ".join(L) + " }"]

    def sp_clr_tst(self, i, base, size):
        bits = self.BITS[size]
        if base == "clr":
            d = i.dst
            L = [] if d["m"] == 0 else self.ea_pre(d, size, "ea")
            L.append(self.write_op(d, size, "ea", "0"))
            L.append("FLAG_N = NFLAG_CLEAR; FLAG_V = VFLAG_CLEAR; FLAG_C = CFLAG_CLEAR; FLAG_Z = ZFLAG_SET;")
            return ["{ " + " ".join(L) + " }"]
        pre, src = self.read_op(i.src, size, "ea")
        return ["{ " + " ".join(pre + [f"uint res = {src};",
                                       f"FLAG_N = NFLAG_{bits}(res); FLAG_Z = res; FLAG_V = VFLAG_CLEAR; FLAG_C = CFLAG_CLEAR;"]) + " }"]

    def sp_cmp(self, i, base, size):
        if base == "cmpa":
            pre, src = self.read_op(i.src, size, "ea")
            s = f"MAKE_INT_16({src})" if size == "w" else src
            an = int(i.ops.rsplit(",", 1)[1].replace("sp", "a7")[1:])
            L = pre + [f"uint src = {s}; uint dst = REG_A[{an}]; uint res = dst - src;"]
            L += self.flags_sub(32, x=False)
            return ["{ " + " ".join(L) + " }"]
        bits = self.BITS[size]
        if base == "cmp":
            pre, src = self.read_op(i.src, size, "ea")
            dn = int(i.ops.rsplit(",", 1)[1][1:])
            L = pre + [f"uint src = {src}; uint dst = MASK_OUT_ABOVE_{bits}(REG_D[{dn}]); uint res = dst - src;"]
        else:  # cmpi #imm,<ea>
            src = h(i.src["imm"])
            pre, dst = self.read_op(i.dst, size, "ea")
            L = [f"uint src = {src};"] + pre + [f"uint dst = {dst}; uint res = dst - src;"]
        L += self.flags_sub(bits, x=False)
        return ["{ " + " ".join(L) + " }"]

    def sp_arith(self, i, base, size):
        add = base.startswith("add")
        if base in ("adda", "suba"):
            pre, src = self.read_op(i.src, size, "ea")
            s = f"MAKE_INT_16({src})" if size == "w" else src
            op = "+" if add else "-"
            return ["{ " + " ".join(pre + [f"uint src = {s};",
                                           f"REG_A[{i.dst['r']}] = MASK_OUT_ABOVE_32(REG_A[{i.dst['r']}] {op} src);"]) + " }"]
        bits = self.BITS[size]
        flags = self.flags_add(bits) if add else self.flags_sub(bits)
        expr = "src + dst" if add else "dst - src"
        if base in ("addq", "subq"):
            n = ((i.opcode >> 9) & 7) or 8
            d = i.dst
            if d["m"] == 1:
                op = "+" if add else "-"
                return [f"REG_A[{d['r']}] = MASK_OUT_ABOVE_32(REG_A[{d['r']}] {op} {n});"]
            pre, dst = self.read_op(d, size, "ea")
            L = [f"uint src = {n};"] + pre + [f"uint dst = {dst}; uint res = {expr};"] + flags
            L.append(self.write_op(d, size, "ea", f"MASK_OUT_ABOVE_{bits}(res)"))
            return ["{ " + " ".join(L) + " }"]
        if base in ("addi", "subi"):
            d = i.dst
            pre, dst = self.read_op(d, size, "ea")
            L = [f"uint src = {h(i.src['imm'])};"] + pre + [f"uint dst = {dst}; uint res = {expr};"] + flags
            L.append(self.write_op(d, size, "ea", f"MASK_OUT_ABOVE_{bits}(res)"))
            return ["{ " + " ".join(L) + " }"]
        # add/sub: <ea>,Dn  or  Dn,<ea>
        if i.dst is not None and i.dst.get("m") == 0 and i.src is not None and "imm" not in i.src \
                and ((i.opcode >> 8) & 1) == 0:
            pre, src = self.read_op(i.src, size, "ea")
            r = i.dst["r"]
            L = pre + [f"uint src = {src}; uint dst = MASK_OUT_ABOVE_{bits}(REG_D[{r}]); uint res = {expr};"] + flags
            L.append(self.write_op(i.dst, size, "ea", f"MASK_OUT_ABOVE_{bits}(res)"))
            return ["{ " + " ".join(L) + " }"]
        if (i.opcode >> 8) & 1 and i.dst is not None and i.dst["m"] >= 2:
            dn = (i.opcode >> 9) & 7
            pre = self.ea_pre(i.dst, size, "ea")
            L = pre + [f"uint src = MASK_OUT_ABOVE_{bits}(REG_D[{dn}]); uint dst = m68ki_read_{bits}(ea); uint res = {expr};"]
            L += flags
            L.append(f"m68ki_write_{bits}(ea, MASK_OUT_ABOVE_{bits}(res));")
            return ["{ " + " ".join(L) + " }"]
        if i.src is not None and i.src.get("m") == 0 and ((i.opcode >> 8) & 1) == 0:
            r = (i.opcode >> 9) & 7
            pre, src = self.read_op(i.src, size, "ea")
            L = pre + [f"uint src = {src}; uint dst = MASK_OUT_ABOVE_{bits}(REG_D[{r}]); uint res = {expr};"] + flags
            L.append(f"REG_D[{r}] = " + (f"MASK_OUT_BELOW_{bits}(REG_D[{r}]) | MASK_OUT_ABOVE_{bits}(res);"
                                        if bits < 32 else "res;"))
            return ["{ " + " ".join(L) + " }"]
        return None

    def sp_logic(self, i, base, size):
        bits = self.BITS[size]
        op = {"and": "&", "or": "|", "eor": "^"}[base.rstrip("i")] if base != "not" else None
        if base == "not":
            d = i.dst
            pre, dst = self.read_op(d, size, "ea")
            L = pre + [f"uint res = MASK_OUT_ABOVE_{bits}(~{dst});"] + self.flags_logic(bits, "res")
            L.append(self.write_op(d, size, "ea", "res"))
            return ["{ " + " ".join(L) + " }"]
        if base.endswith("i"):
            if "ccr" in i.ops or "sr" in i.ops.split(",")[-1]:
                return None
            d = i.dst
            pre, dst = self.read_op(d, size, "ea")
            L = [f"uint src = {h(i.src['imm'])};"] + pre + [f"uint res = MASK_OUT_ABOVE_{bits}({dst} {op} src);"]
            L += self.flags_logic(bits, "res")
            L.append(self.write_op(d, size, "ea", "res"))
            return ["{ " + " ".join(L) + " }"]
        dn = (i.opcode >> 9) & 7
        if (i.opcode >> 8) & 1:              # Dn,<ea>  (eor is always this form)
            d = i.dst
            pre = [] if d["m"] == 0 else self.ea_pre(d, size, "ea")
            dst = f"MASK_OUT_ABOVE_{bits}(REG_D[{d['r']}])" if d["m"] == 0 else f"m68ki_read_{bits}(ea)"
            L = pre + [f"uint res = MASK_OUT_ABOVE_{bits}({dst} {op} REG_D[{dn}]);"] + self.flags_logic(bits, "res")
            L.append(self.write_op(d, size, "ea", "res"))
            return ["{ " + " ".join(L) + " }"]
        pre, src = self.read_op(i.src, size, "ea")
        L = pre + [f"uint res = MASK_OUT_ABOVE_{bits}(REG_D[{dn}] {op} {src});"] + self.flags_logic(bits, "res")
        L.append(self.write_op({"m": 0, "r": dn}, size, "ea", "res"))
        return ["{ " + " ".join(L) + " }"]

    def sp_misc(self, i, base, size):
        r = i.opcode & 7
        if base == "nop":
            return []
        if base == "swap":
            return [f"{{ uint *d = &REG_D[{r}]; FLAG_Z = MASK_OUT_ABOVE_32(*d << 16); *d = (*d >> 16) | FLAG_Z; "
                    "FLAG_Z = *d; FLAG_N = NFLAG_32(*d); FLAG_C = CFLAG_CLEAR; FLAG_V = VFLAG_CLEAR; }"]
        if base == "ext":
            if size == "w":
                return [f"{{ uint *d = &REG_D[{r}]; *d = MASK_OUT_BELOW_16(*d) | MASK_OUT_ABOVE_8(*d) | "
                        "(GET_MSB_8(*d) ? 0xff00 : 0); FLAG_N = NFLAG_16(*d); FLAG_Z = MASK_OUT_ABOVE_16(*d); "
                        "FLAG_V = VFLAG_CLEAR; FLAG_C = CFLAG_CLEAR; }"]
            return [f"{{ uint *d = &REG_D[{r}]; *d = MASK_OUT_ABOVE_16(*d) | (GET_MSB_16(*d) ? 0xffff0000 : 0); "
                    "FLAG_N = NFLAG_32(*d); FLAG_Z = *d; FLAG_V = VFLAG_CLEAR; FLAG_C = CFLAG_CLEAR; }"]
        if base == "exg":
            rx, ry = (i.opcode >> 9) & 7, i.opcode & 7
            mode = (i.opcode >> 3) & 0x1F
            a, b = {0x08: (f"REG_D[{rx}]", f"REG_D[{ry}]"), 0x09: (f"REG_A[{rx}]", f"REG_A[{ry}]"),
                    0x11: (f"REG_D[{rx}]", f"REG_A[{ry}]")}[mode]
            return [f"{{ uint t = {a}; {a} = {b}; {b} = t; }}"]
        return None

    def sp_btst(self, i):
        d = i.dst
        if (i.opcode >> 8) & 1:              # btst Dn,<ea>
            dn = (i.opcode >> 9) & 7
            if d["m"] == 0:
                return [f"FLAG_Z = REG_D[{d['r']}] & (1 << (REG_D[{dn}] & 0x1f));"]
            pre, src = self.read_op(d, "b", "ea")
            return ["{ " + " ".join(pre + [f"FLAG_Z = {src} & (1 << (REG_D[{dn}] & 7));"]) + " }"]
        bit = int(i.ops.split(",")[0][1:])
        if d["m"] == 0:
            return [f"FLAG_Z = REG_D[{d['r']}] & (1 << {bit & 0x1f});"]
        pre, src = self.read_op(d, "b", "ea")
        return ["{ " + " ".join(pre + [f"FLAG_Z = {src} & (1 << {bit & 7});"]) + " }"]

    def sp_shift(self, i, base, size):
        bits = self.BITS[size]
        r = i.opcode & 7
        s = ((i.opcode >> 9) & 7) or 8
        src = f"MASK_OUT_ABOVE_{bits}(*d)" if bits < 32 else "*d"
        store = f"*d = MASK_OUT_BELOW_{bits}(*d) | res;" if bits < 32 else "*d = res;"
        L = [f"uint *d = &REG_D[{r}]; uint src = {src};", f"USE_CYCLES({s} << CYC_SHIFT);"]
        if base == "lsl":
            res = f"MASK_OUT_ABOVE_{bits}(src << {s})"
            c = {8: f"src << {s}", 16: f"src >> {8 - s}", 32: f"src >> {24 - s}"}[bits]
            L += [f"uint res = {res};", store, f"FLAG_N = NFLAG_{bits}(res); FLAG_Z = res;",
                  f"FLAG_X = FLAG_C = {c}; FLAG_V = VFLAG_CLEAR;"]
        elif base == "lsr":
            L += [f"uint res = src >> {s};", store, "FLAG_N = NFLAG_CLEAR; FLAG_Z = res;",
                  f"FLAG_X = FLAG_C = src << {9 - s}; FLAG_V = VFLAG_CLEAR;"]
        elif base == "asr":
            L += [f"uint res = src >> {s};", f"if (GET_MSB_{bits}(src)) res |= m68ki_shift_{bits}_table[{s}];",
                  store, f"FLAG_N = NFLAG_{bits}(res); FLAG_Z = res; FLAG_V = VFLAG_CLEAR;",
                  f"FLAG_X = FLAG_C = src << {9 - s};"]
        else:  # asl
            c = {8: f"src << {s}", 16: f"src >> {8 - s}", 32: f"src >> {24 - s}"}[bits]
            tail = f" && {s} < 8" if bits == 8 else ""
            L += [f"uint res = MASK_OUT_ABOVE_{bits}(src << {s});", store,
                  f"FLAG_N = NFLAG_{bits}(res); FLAG_Z = res; FLAG_X = FLAG_C = {c};",
                  f"src &= m68ki_shift_{bits}_table[{s + 1}];",
                  f"FLAG_V = (!(src == 0 || (src == m68ki_shift_{bits}_table[{s + 1}]{tail})))<<7;"]
        return ["{ " + " ".join(L) + " }"]

    def sp_mulu(self, i):
        pre, src = self.read_op(i.src, "w", "ea")
        dn = (i.opcode >> 9) & 7
        L = pre + [f"uint x = {src}; uint c = 0; for (uint y = x; y; y >>= 1) if (y & 1) c += 2; USE_CYCLES(c);",
                   f"uint res = x * MASK_OUT_ABOVE_16(REG_D[{dn}]); REG_D[{dn}] = res;",
                   "FLAG_Z = res; FLAG_N = NFLAG_32(res); FLAG_V = VFLAG_CLEAR; FLAG_C = CFLAG_CLEAR;"]
        return ["{ " + " ".join(L) + " }"]

    def sp_movem(self, i, size):
        bits = self.BITS[size]
        mask = struct.unpack_from(">H", self.rom, i.addr + 2)[0]
        to_mem = not (i.opcode & 0x400)
        info = i.dst if to_mem else i.src
        m, r = info["m"], info["r"]
        regs = [k for k in range(16) if mask & (1 << k)]
        cyc = f"USE_CYCLES({len(regs)} << CYC_MOVEM_{'W' if bits == 16 else 'L'});"
        if to_mem and m == 4:
            L = [f"uint ea = REG_A[{r}];"]
            for k in regs:
                reg = 15 - k
                if bits == 32:
                    L.append(f"ea -= 4; m68ki_write_16(ea + 2, REG_DA[{reg}] & 0xFFFF); "
                             f"m68ki_write_16(ea, (REG_DA[{reg}] >> 16) & 0xFFFF);")
                else:
                    L.append(f"ea -= 2; m68ki_write_16(ea, MASK_OUT_ABOVE_16(REG_DA[{reg}]));")
            L += [f"REG_A[{r}] = ea;", cyc]
            return ["{ " + " ".join(L) + " }"]
        if not to_mem and m == 3:
            L = [f"uint ea = REG_A[{r}];"]
        else:
            L = self.ea_pre(info, "l", "ea")
        step = bits // 8
        for k in regs:
            if to_mem:
                v = f"REG_DA[{k}]" if bits == 32 else f"MASK_OUT_ABOVE_16(REG_DA[{k}])"
                L.append(f"m68ki_write_{bits}(ea, {v}); ea += {step};")
            elif bits == 32:
                L.append(f"REG_DA[{k}] = m68ki_read_32(ea); ea += 4;")
            else:
                L.append(f"REG_DA[{k}] = MAKE_INT_16(MASK_OUT_ABOVE_16(m68ki_read_16(ea))); ea += 2;")
        if not to_mem and m == 3:
            L.append(f"REG_A[{r}] = ea;")
        L.append(cyc)
        return ["{ " + " ".join(L) + " }"]

    def sp_scc(self, i, cc):
        d = i.dst
        if d["m"] == 0:
            r = d["r"]
            if cc == "t":
                return [f"REG_D[{r}] |= 0xff;"]
            if cc == "f":
                return [f"REG_D[{r}] &= 0xffffff00;"]
            return [f"if ({COND[cc]}) {{ REG_D[{r}] |= 0xff; USE_CYCLES(CYC_SCC_R_TRUE); }} "
                    f"else REG_D[{r}] &= 0xffffff00;"]
        pre = self.ea_pre(d, "b", "ea")
        return ["{ " + " ".join(pre + [f"m68ki_write_8(ea, ({COND[cc]}) ? 0xff : 0);"]) + " }"]

    # ------------------------------------------------------------------ output
    def write(self):
        units = self.build_units()
        OUT.mkdir(exist_ok=True)
        for old in OUT.glob("*.c"):
            old.unlink()
        per = (len(units) + FILES - 1) // FILES
        header = ["/* Generated by tools/recomp.py from the Paperboy ROM: do not edit, do not share. */",
                  '#include "recomp_rt.h"', ""]
        for k in range(FILES):
            part = units[k * per:(k + 1) * per]
            lines = list(header)
            for u in part:
                addrs = set(u.addrs)
                lines.append(f"void u_{u.entry:06X}(unsigned entry)")
                lines.append("{")
                lines.append("    switch (entry & 0xFFFFFF) {")
                for a in u.addrs:
                    lines.append(f"    case 0x{a:06X}: goto L_{a:06X};")
                lines.append("    default: return;")
                lines.append("    }")
                for a in u.addrs:
                    lines.extend(self.emit_insn(addrs, a))
                lines.append("}")
                lines.append("")
            (OUT / f"units_{k}.c").write_text("\n".join(lines), encoding="utf-8")

        owner = {}
        for u in units:
            for a in u.addrs:
                owner.setdefault(a, u.entry)
        t = list(header)
        t += [f"void u_{u.entry:06X}(unsigned entry);" for u in units]
        t += ["", "const NatEntry nat_entries[] = {"]
        t += [f"    {{0x{a:06X}, u_{e:06X}}}," for a, e in sorted(owner.items())]
        t += ["};", f"const int nat_entry_count = {len(owner)};", ""]
        (OUT / "native_table.c").write_text("\n".join(t), encoding="utf-8")
        print(f"Units: {len(units)}, instructions: {len(owner)} "
              f"(specialised {self.stats['specialised']}, control flow {self.stats['flow']}, "
              f"Musashi handler {self.stats['handler']})")
        for line in self.handler_list[:20]:
            print("  still a handler call: " + line)
        return self.stats["handler"]


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--handlers-only", action="store_true", help="no specialised instructions")
    ap.add_argument("--strict", action="store_true", help="fail if any instruction still needs a Musashi handler")
    ap.add_argument("--groups", help="comma-separated instruction groups to specialise (default all): "
                                     + ",".join(sorted(Recomp.ALL_GROUPS)))
    args = ap.parse_args()
    rom = ROM.read_bytes()
    trace = json.loads((BUILD / "trace.json").read_text(encoding="utf-8"))
    left = Recomp(rom, trace, args.handlers_only, args.groups.split(",") if args.groups else None).write()
    if args.strict and left:
        sys.exit(f"--strict: {left} instruction(s) still need a Musashi handler")


if __name__ == "__main__":
    main()
