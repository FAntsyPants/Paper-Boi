/* What the rest of the runtime may know about generated code (no Musashi internals here). */
#ifndef RECOMP_RT_PUBLIC_H
#define RECOMP_RT_PUBLIC_H

typedef void (*NatFn)(unsigned entry);
typedef struct { unsigned addr; NatFn fn; } NatEntry;

extern const NatEntry nat_entries[];
extern const int      nat_entry_count;
extern unsigned       g_nat_icount;      /* instructions run natively (shadow mode counts them) */

#endif
