/* Running translated (native) code alongside the Musashi interpreter.
 *
 * Modes (--native off|on|shadow):
 *   off     Musashi only (m68k_execute), the reference.
 *   on      each slice: one interrupt check, then translated code wherever it exists and
 *           the interpreter elsewhere, switching back as soon as translated code is available.
 *   shadow  like "on", but every native run is checked: run native (recording hardware
 *           accesses and RAM writes), rewind, run the same number of instructions on the
 *           interpreter (replaying the hardware reads), and compare registers, flags, cycles,
 *           RAM and hardware writes. Mismatches go to build/shadow_report.txt; the
 *           interpreter's result is kept, so the game always continues correctly.
 * NATIVE_PROFILE=1: at exit, build/native_profile.txt lists where the interpreter still ran.
 */
#include <stdlib.h>
#include <string.h>
#include "genesis.h"
#include "m68k.h"
#include "musashi_extra.h"
#include "recomp_rt_public.h"

int      g_native_mode;
unsigned g_nat_icount;

static NatFn table[0x80000 / 2];

/* ---------------------------------------------------------------- profile */
static unsigned *prof;                 /* interpreted instructions per ROM word address */
static unsigned  prof_ram;

static int has_native(unsigned pc)
{
    pc &= 0xFFFFFF;
    return pc < 0x80000 && table[pc >> 1] != NULL;
}

static int has_native_profiled(unsigned pc)
{
    int n = has_native(pc);
    if (!n && prof) {                  /* called before every interpreted instruction but the first */
        pc &= 0xFFFFFF;
        if (pc < 0x80000) prof[pc >> 1]++; else prof_ram++;
    }
    return n;
}

/* ---------------------------------------------------------------- shadow bookkeeping */
static void    *snap;
static FILE    *report;
static unsigned shadow_runs, shadow_bad;
static int      shadow_ok_print;

static void shadow_report(unsigned entry, unsigned n, const char *what)
{
    shadow_bad++;
    if (!report) report = fopen("shadow_report.txt", "w");
    if (report && shadow_bad <= 200)
        fprintf(report, "MISMATCH entry %06X after %u instructions (frame ~%llu): %s\n", entry, n,
                (unsigned long long)(cycles_now() / (262 * 488)), what);
}

static void shadow_run(NatFn fn, unsigned pc)
{
    MxRegs nat, ref;
    char msg[512];
    mx_save(snap);
    shadow_begin_record();
    unsigned start = g_nat_icount;
    fn(pc);
    unsigned n = g_nat_icount - start;
    mx_summary(&nat);
    shadow_begin_replay();             /* undoes native RAM writes, keeps them for comparison */
    mx_load(snap);
    for (unsigned k = 0; k < n; k++)
        mx_step();
    mx_summary(&ref);
    const char *io = shadow_end();     /* compares RAM and hardware accesses */
    shadow_runs++;
    if (n == 0) return;
    msg[0] = 0;
    for (int r = 0; r < 16; r++)
        if (nat.da[r] != ref.da[r])
            snprintf(msg + strlen(msg), sizeof msg - strlen(msg), " %c%d native %08X interp %08X;",
                     r < 8 ? 'D' : 'A', r & 7, nat.da[r], ref.da[r]);
    if (nat.pc != ref.pc)
        snprintf(msg + strlen(msg), sizeof msg - strlen(msg), " PC native %06X interp %06X;", nat.pc, ref.pc);
    if (nat.sr != ref.sr)
        snprintf(msg + strlen(msg), sizeof msg - strlen(msg), " SR native %04X interp %04X;", nat.sr, ref.sr);
    if (nat.cycles != ref.cycles)
        snprintf(msg + strlen(msg), sizeof msg - strlen(msg), " cycles left native %d interp %d;", nat.cycles, ref.cycles);
    if (nat.stopped != ref.stopped)
        snprintf(msg + strlen(msg), sizeof msg - strlen(msg), " stopped differs;");
    if (io)
        snprintf(msg + strlen(msg), sizeof msg - strlen(msg), " %s", io);
    if (msg[0])
        shadow_report(pc, n, msg);
}

/* ---------------------------------------------------------------- public */
void native_init(int mode)
{
    g_native_mode = mode;
    for (int k = 0; k < nat_entry_count; k++) {
        unsigned a = nat_entries[k].addr & 0xFFFFFF;
        if (a < 0x80000) table[a >> 1] = nat_entries[k].fn;
    }
    if (mode == 2) snap = malloc(mx_state_size());
    if (mode && getenv("NATIVE_PROFILE")) prof = calloc(0x80000 / 2, sizeof *prof);
    if (mode) fprintf(stderr, "native code: %d instructions translated, mode %s\n", nat_entry_count,
                      mode == 2 ? "shadow" : "on");
}

int native_run_slice(int cycles)
{
    mx_slice_begin(cycles);
    while (mx_cycles_left() > 0 && !mx_stopped()) {
        unsigned pc = m68k_get_reg(NULL, M68K_REG_PC) & 0xFFFFFF;
        NatFn fn = pc < 0x80000 ? table[pc >> 1] : NULL;
        if (fn) {
            ws_check(pc);
            if (g_native_mode == 2) shadow_run(fn, pc);
            else fn(pc);
        } else {
            if (prof) { if (pc < 0x80000) prof[pc >> 1]++; else prof_ram++; }
            mx_run_until_native(prof ? has_native_profiled : has_native);
        }
    }
    return mx_slice_end();
}

void native_finish(void)
{
    if (g_native_mode == 2) {
        fprintf(stderr, "shadow: %u native runs checked, %u MISMATCH\n", shadow_runs, shadow_bad);
        if (report) fclose(report);
        else remove("shadow_report.txt");
    }
    if (prof) {
        FILE *f = fopen("native_profile.txt", "w");
        unsigned long long total = prof_ram;
        for (unsigned i = 0; i < 0x40000; i++) total += prof[i];
        if (f) {
            fprintf(f, "Interpreted instructions in native mode: %llu (RAM: %u)\n", total, prof_ram);
            for (int k = 0; k < 40; k++) {
                unsigned best = 0, bi = 0;
                for (unsigned i = 0; i < 0x40000; i++) if (prof[i] > best) { best = prof[i]; bi = i; }
                if (!best) break;
                fprintf(f, "  %06X  %u\n", bi << 1, best);
                prof[bi] = 0;
            }
            fclose(f);
        }
        fprintf(stderr, "native profile: %llu interpreted instructions (see native_profile.txt)\n", total);
    }
    (void)shadow_ok_print;
}
