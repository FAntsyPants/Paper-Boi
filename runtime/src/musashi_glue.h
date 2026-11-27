/* Settings for the Musashi 68000 core, force-included before its m68kconf.h.
 * Values are numbers because M68K_OPT_* are not defined yet at this point. */
#ifndef MUSASHI_GLUE_H
#define MUSASHI_GLUE_H

#define M68K_EMULATE_010            0
#define M68K_EMULATE_EC020          0
#define M68K_EMULATE_020            0
#define M68K_EMULATE_030            0
#define M68K_EMULATE_040            0
#define M68K_EMULATE_PMMU           0
#define M68K_EMULATE_INT_ACK        1   /* callback set with m68k_set_int_ack_callback() */
#define M68K_EMULATE_RESET          0
#define M68K_EMULATE_ADDRESS_ERROR  0
#define M68K_EMULATE_PREFETCH       0
#define M68K_SEPARATE_READS         0
#define M68K_MONITOR_PC             0
#define M68K_INSTRUCTION_HOOK       2   /* runtime log: runlog_insn() before every instruction */
#define M68K_INSTRUCTION_CALLBACK(pc) runlog_insn(pc)
void runlog_insn(unsigned int pc);

#endif
