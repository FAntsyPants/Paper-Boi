/* Save states: one serializer used for both directions, so saving and loading can't drift. */
#ifndef STATE_H
#define STATE_H
#include <stddef.h>
#include <stdint.h>

typedef struct {
    uint8_t *buf;      /* saving: grows; loading: the data */
    size_t   pos, cap;
    int      loading;
    int      ok;       /* 0 after a read past the end */
} Ser;

void ser(Ser *s, void *p, size_t n);   /* copy n bytes out (saving) or in (loading) */

/* Each part of the machine (defined next to its own data). */
void bus_state(Ser *s);
void vdp_state(Ser *s, int with_picture);
void sound_state(Ser *s);

/* Whole machine. Returns a malloc'd buffer (free it) or loads one; 0 = success. */
uint8_t *state_capture(size_t *len, int with_picture);
int      state_restore(const uint8_t *buf, size_t len);
int      state_save_file(const char *path);
int      state_load_file(const char *path);

/* Rewind history (in memory). */
void     rewind_push(void);
int      rewind_pop(void);          /* restore the newest snapshot and forget it; -1 if none */
void     rewind_clear(void);
int      rewind_available(void);

#endif
