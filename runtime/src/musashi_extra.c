/* Extra entry points into Musashi for mixing translated (native) code with the interpreter.
 * Compiled as part of the Musashi library, with its internal header, so it can use the same
 * registers, flags and cycle counter as the interpreter. Musashi's own sources are unchanged.
 *
 * The rule that keeps native and interpreted runs identical: Musashi only checks for
 * interrupts at the start of m68k_execute() and when an instruction writes SR. So a slice
 * starts with exactly one check (mx_slice_begin), and every other hand-off between native
 * code and the interpreter happens with NO check (mx_run_until_native).
 */
#include <string.h>
#include "m68kcpu.h"
#include "m68kops.h"
#include "musashi_extra.h"

extern int m68ki_initial_cycles;          /* defined in m68kcpu.c */

int mx_slice_begin(int num_cycles)
{
    if (RESET_CYCLES) {                       /* as m68k_execute(): eat reset cycles first */
        int rc = RESET_CYCLES;
        RESET_CYCLES = 0;
        num_cycles -= rc;
    }
    SET_CYCLES(num_cycles);
    m68ki_initial_cycles = num_cycles;
    m68ki_check_interrupts();
    if (CPU_STOPPED)
        SET_CYCLES(0);
    return GET_CYCLES();
}

int mx_slice_end(void)
{
    REG_PPC = REG_PC;
    return m68ki_initial_cycles - GET_CYCLES();
}

int mx_cycles_left(void) { return GET_CYCLES(); }
int mx_stopped(void)     { return CPU_STOPPED != 0; }

/* Interpret until the cycles run out or the next instruction has native code.
 * At least one instruction runs (so a native bail always makes progress). */
void mx_run_until_native(int (*has_native)(unsigned pc))
{
    int first = 1;
    if (CPU_STOPPED) { SET_CYCLES(0); return; }
    do {
        if (!first && has_native(REG_PC))
            return;
        first = 0;
        m68ki_instr_hook(REG_PC);
        REG_PPC = REG_PC;
        REG_IR = m68ki_read_imm_16();
        m68ki_instruction_jump_table[REG_IR]();
        USE_CYCLES(CYC_INSTRUCTION[REG_IR]);
    } while (GET_CYCLES() > 0 && !CPU_STOPPED);
}

/* Exactly one instruction, no interrupt check, no hook (shadow comparisons). */
void mx_step(void)
{
    REG_PPC = REG_PC;
    REG_IR = m68ki_read_imm_16();
    m68ki_instruction_jump_table[REG_IR]();
    USE_CYCLES(CYC_INSTRUCTION[REG_IR]);
}

/* ---------------------------------------------------------------- snapshots for shadow mode */
size_t mx_state_size(void) { return sizeof(m68ki_cpu_core) + sizeof(sint) * 2; }

void mx_save(void *buf)
{
    char *p = buf;
    memcpy(p, &m68ki_cpu, sizeof m68ki_cpu);
    memcpy(p + sizeof m68ki_cpu, &m68ki_remaining_cycles, sizeof(sint));
    memcpy(p + sizeof m68ki_cpu + sizeof(sint), &m68ki_initial_cycles, sizeof(sint));
}

void mx_load(const void *buf)
{
    const char *p = buf;
    memcpy(&m68ki_cpu, p, sizeof m68ki_cpu);
    memcpy(&m68ki_remaining_cycles, p + sizeof m68ki_cpu, sizeof(sint));
    memcpy(&m68ki_initial_cycles, p + sizeof m68ki_cpu + sizeof(sint), sizeof(sint));
}

/* Portable CPU state for save states: everything before the pointer fields (timing tables and
 * host callbacks, whose addresses change every run), plus the cycle counters. */
#include <stddef.h>
#define MX_PLAIN offsetof(m68ki_cpu_core, cyc_instruction)
size_t mx_portable_size(void) { return MX_PLAIN + sizeof(sint) * 2; }

void mx_save_portable(void *buf)
{
    char *p = buf;
    memcpy(p, &m68ki_cpu, MX_PLAIN);
    memcpy(p + MX_PLAIN, &m68ki_remaining_cycles, sizeof(sint));
    memcpy(p + MX_PLAIN + sizeof(sint), &m68ki_initial_cycles, sizeof(sint));
}

void mx_load_portable(const void *buf)
{
    const char *p = buf;
    memcpy(&m68ki_cpu, p, MX_PLAIN);
    memcpy(&m68ki_remaining_cycles, p + MX_PLAIN, sizeof(sint));
    memcpy(&m68ki_initial_cycles, p + MX_PLAIN + sizeof(sint), sizeof(sint));
}

int  mx_get_int_level(void)     { return (int)(CPU_INT_LEVEL >> 8); }
void mx_set_int_level(int level) { CPU_INT_LEVEL = (uint)level << 8; }

void mx_summary(MxRegs *r)
{
    for (int i = 0; i < 16; i++) r->da[i] = REG_DA[i];
    r->pc = REG_PC;
    r->sr = m68ki_get_sr();
    r->cycles = GET_CYCLES();
    r->stopped = CPU_STOPPED;
}
