/* Whole-machine save states.
 *
 * Layout: "PBSTATE1" + ROM CRC32 + sections written by each part of the machine through ser().
 * Only plain data is stored. Musashi's CPU block ends with pointers (timing tables and host
 * callbacks) whose addresses change every run, so musashi_extra.c saves only the part before
 * them; the Z80 core's memory callbacks are re-attached after loading in sound.c.
 */
#include <stdlib.h>
#include <string.h>
#include "genesis.h"
#include "musashi_extra.h"
#include "state.h"

#define ROM_CRC32 0x0A44819Bu

void ser(Ser *s, void *p, size_t n)
{
    if (s->loading) {
        if (s->pos + n > s->cap) { s->ok = 0; memset(p, 0, n); return; }
        memcpy(p, s->buf + s->pos, n);
    } else {
        if (s->pos + n > s->cap) {
            size_t c = s->cap ? s->cap * 2 : 262144;
            while (c < s->pos + n) c *= 2;
            s->buf = realloc(s->buf, c);
            s->cap = c;
        }
        memcpy(s->buf + s->pos, p, n);
    }
    s->pos += n;
}

static void machine(Ser *s, int with_picture)
{
    char magic[8];
    memcpy(magic, "PBSTATE1", 8);
    uint32_t crc = ROM_CRC32;
    uint32_t pic = (uint32_t)with_picture;
    ser(s, magic, 8);
    ser(s, &crc, 4);
    if (s->loading && (memcmp(magic, "PBSTATE1", 8) || crc != ROM_CRC32)) { s->ok = 0; return; }
    ser(s, &pic, 4);

    /* CPU */
    static uint8_t cpu[1024];
    uint32_t n = (uint32_t)mx_portable_size();
    ser(s, &n, 4);
    if (n > sizeof cpu || (s->loading && n != mx_portable_size())) { s->ok = 0; return; }
    if (!s->loading) mx_save_portable(cpu);
    ser(s, cpu, n);
    if (s->loading && s->ok) mx_load_portable(cpu);

    ser(s, &g_cycles, sizeof g_cycles);
    ser(s, &g_frame_no, sizeof g_frame_no);
    bus_state(s);
    vdp_state(s, (int)pic);
    sound_state(s);
}

uint8_t *state_capture(size_t *len, int with_picture)
{
    Ser s = {0};
    s.ok = 1;
    machine(&s, with_picture);
    *len = s.pos;
    return s.buf;
}

int state_restore(const uint8_t *buf, size_t len)
{
    /* A damaged state could fail halfway; keep the current machine to put back if it does. */
    size_t blen;
    uint8_t *backup = state_capture(&blen, 1);
    Ser s = {0};
    s.buf = (uint8_t *)buf;
    s.cap = len;
    s.loading = 1;
    s.ok = 1;
    machine(&s, 0);
    if (!s.ok) {
        Ser b = {0};
        b.buf = backup;
        b.cap = blen;
        b.loading = 1;
        b.ok = 1;
        machine(&b, 0);
    }
    free(backup);
    return s.ok ? 0 : -1;
}

/* ---------------------------------------------------------------- rewind history
 * A ring of snapshots (no picture: the frame is redrawn by running one frame after loading). */
#define REWIND_SLOTS 300                   /* one every 4 frames: 20 seconds */
static uint8_t *ring[REWIND_SLOTS];
static size_t   ring_len[REWIND_SLOTS];
static int      ring_head, ring_count;

void rewind_push(void)
{
    size_t len;
    uint8_t *b = state_capture(&len, 0);
    free(ring[ring_head]);
    ring[ring_head] = b;
    ring_len[ring_head] = len;
    ring_head = (ring_head + 1) % REWIND_SLOTS;
    if (ring_count < REWIND_SLOTS) ring_count++;
}

int rewind_pop(void)
{
    if (!ring_count) return -1;
    ring_head = (ring_head + REWIND_SLOTS - 1) % REWIND_SLOTS;
    ring_count--;
    int rc = state_restore(ring[ring_head], ring_len[ring_head]);
    free(ring[ring_head]);
    ring[ring_head] = NULL;
    return rc;
}

void rewind_clear(void)
{
    for (int i = 0; i < REWIND_SLOTS; i++) { free(ring[i]); ring[i] = NULL; }
    ring_head = ring_count = 0;
}

int rewind_available(void) { return ring_count; }

int state_save_file(const char *path)
{
    size_t len;
    uint8_t *b = state_capture(&len, 1);
    FILE *f = fopen(path, "wb");
    if (!f) { free(b); return -1; }
    size_t w = fwrite(b, 1, len, f);
    fclose(f);
    free(b);
    return w == len ? 0 : -1;
}

int state_load_file(const char *path)
{
    FILE *f = fopen(path, "rb");
    if (!f) return -1;
    fseek(f, 0, SEEK_END);
    long len = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (len <= 16) { fclose(f); return -1; }
    uint8_t *b = malloc((size_t)len);
    size_t r = fread(b, 1, (size_t)len, f);
    fclose(f);
    /* validate the header before touching the machine */
    if (r != (size_t)len || memcmp(b, "PBSTATE1", 8)) { free(b); return -1; }
    int rc = state_restore(b, (size_t)len);
    free(b);
    return rc;
}
