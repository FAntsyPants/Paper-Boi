/* Extra Musashi entry points (musashi_extra.c). Plain C types only: safe to include anywhere. */
#ifndef MUSASHI_EXTRA_H
#define MUSASHI_EXTRA_H
#include <stddef.h>

typedef struct {
    unsigned da[16], pc, sr;
    int cycles;
    unsigned stopped;
} MxRegs;

int    mx_slice_begin(int num_cycles);     /* start a slice: one interrupt check; returns cycles left */
int    mx_slice_end(void);                 /* cycles used by the slice */
int    mx_cycles_left(void);
int    mx_stopped(void);
void   mx_run_until_native(int (*has_native)(unsigned pc));
void   mx_step(void);
size_t mx_state_size(void);
void   mx_save(void *buf);
void   mx_load(const void *buf);
void   mx_summary(MxRegs *r);
size_t mx_portable_size(void);          /* CPU state for save states (no pointers) */
void   mx_save_portable(void *buf);
void   mx_load_portable(const void *buf);
int    mx_get_int_level(void);           /* interrupt line level as the CPU sees it */
void   mx_set_int_level(int level);

#endif
