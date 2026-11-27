/* Sound: the Z80 sound CPU, the PSG (SN76489-style tone/noise chip), mixing with the
 * YM2612 (ym_glue.cpp), resampling to 48 kHz, and an output buffer for SDL / WAV.
 *
 * Timing is driven by the 68000: after every 68000 slice, sound_run(cycles) advances
 * everything by the same amount of time, in master clocks (53.693175 MHz NTSC):
 *   68000 = master / 7,   Z80 = master / 15,   YM2612 sample = every 1008 master clocks
 *   (7 * 144, ~53,267 Hz),   PSG counters = master / 240.
 * The Z80 runs in chunks up to each YM sample, so the music program sees the YM timers
 * move at the right speed. No wall clock is involved: output is deterministic.
 *
 * Z80 memory map: 0000-3FFF RAM (8 KB, mirrored), 4000-5FFF YM2612, 6000 bank register,
 * 7F11 PSG, 8000-FFFF a 32 KB window into 68000 memory (bank * 32 KB).
 */
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "genesis.h"
#include "z80.h"
#include "state.h"

#define MASTER_PER_YM   1008
#define MASTER_PER_Z80  15
#define MASTER_PER_PSG  240
#define YM_RATE         (53693175.0 / MASTER_PER_YM)

static z80      cpu;
static int      z80_budget;             /* master clocks the Z80 may still run (can be < 0) */
static int      ym_phase;               /* master clocks since the last YM sample */
static uint16_t bank;                   /* 9-bit bank register: A15-A23 of the 68000 window */
static int      out_rate = 48000;

/* Debug switches (environment): SOUND_TRACE=1 prints Z80 reset changes and the first chip
 * writes with their frame number; SOUND_MUTE=1 mutes FM, 2 mutes PSG. */
static int      trace, mute_mask;
static int      ym_writes, psg_writes;
static int      cnt_ym68k, cnt_ymz80, cnt_psg, z80_steps_sec;
static double   frame_now(void) { return (double)cycles_now() / (262.0 * 488.0); }

/* ---------------------------------------------------------------- PSG */
static struct {
    uint16_t period[4];                 /* [3] = noise control */
    int      count[4];
    int      out[3];
    uint8_t  vol[4];                    /* attenuation 0 (loud) .. 15 (off) */
    uint16_t lfsr;
    int      noise_flip;
    int      latch;                     /* latched channel*2 + (1 = volume) */
    int      phase;                     /* master clocks toward the next PSG tick */
} psg;
static int psg_vol_table[16];

void psg_write(uint8_t v)
{
    if (trace && psg_writes++ < 8) fprintf(stderr, "[sound] frame %7.1f PSG write %02X\n", frame_now(), v);
    cnt_psg++;
    if (v & 0x80) {
        psg.latch = (v >> 4) & 7;
        int ch = psg.latch >> 1;
        if (psg.latch & 1)
            psg.vol[ch] = v & 15;
        else if (ch < 3)
            psg.period[ch] = (uint16_t)((psg.period[ch] & 0x3F0) | (v & 15));
        else {
            psg.period[3] = v & 7;
            psg.lfsr = 0x8000;
        }
    } else {
        int ch = psg.latch >> 1;
        if (psg.latch & 1)
            psg.vol[ch] = v & 15;
        else if (ch < 3)
            psg.period[ch] = (uint16_t)((psg.period[ch] & 0x00F) | ((v & 0x3F) << 4));
        else {
            psg.period[3] = v & 7;
            psg.lfsr = 0x8000;
        }
    }
}

static void psg_tick(void)
{
    for (int c = 0; c < 3; c++)
        if (--psg.count[c] <= 0) {
            psg.count[c] = psg.period[c] ? psg.period[c] : 1;
            psg.out[c] ^= 1;
        }
    if (--psg.count[3] <= 0) {
        static const int rates[3] = {0x10, 0x20, 0x40};
        int r = psg.period[3] & 3;
        psg.count[3] = r < 3 ? rates[r] : (psg.period[2] ? psg.period[2] : 1);
        psg.noise_flip ^= 1;
        if (psg.noise_flip) {
            int fb = (psg.period[3] & 4) ? ((psg.lfsr ^ (psg.lfsr >> 3)) & 1) : (psg.lfsr & 1);
            psg.lfsr = (uint16_t)((psg.lfsr >> 1) | (fb << 15));
        }
    }
}

static int psg_level(void)
{
    int s = 0;
    for (int c = 0; c < 3; c++)
        if (psg.out[c] || psg.period[c] <= 1) s += psg_vol_table[psg.vol[c]];
    if (psg.lfsr & 1) s += psg_vol_table[psg.vol[3]];
    return s;
}

/* ---------------------------------------------------------------- output buffer */
#define OUT_CAP (48000 * 2)             /* one second of stereo frames */
static int16_t  outbuf[OUT_CAP * 2];
static int      out_head, out_count;

static double   rs_phase;               /* position between previous and current YM sample */
static double   rs_prev[2];
static double   dc_x[2], dc_y[2];

static void emit(double l, double r)
{
    double in[2] = {l, r};
    int16_t s[2];
    for (int c = 0; c < 2; c++) {
        double y = in[c] - dc_x[c] + 0.9995 * dc_y[c];   /* DC blocker */
        dc_x[c] = in[c];
        dc_y[c] = y;
        double v = y * 2.4;                                  /* master volume */
        s[c] = (int16_t)(v > 32767 ? 32767 : v < -32768 ? -32768 : v);
    }
    if (out_count == OUT_CAP) return;    /* nobody is reading: drop */
    int i = (out_head + out_count) % OUT_CAP;
    outbuf[i * 2] = s[0];
    outbuf[i * 2 + 1] = s[1];
    out_count++;
}

int sound_take(int16_t *dst, int max_frames)
{
    int n = out_count < max_frames ? out_count : max_frames;
    for (int k = 0; k < n; k++) {
        dst[k * 2] = outbuf[out_head * 2];
        dst[k * 2 + 1] = outbuf[out_head * 2 + 1];
        out_head = (out_head + 1) % OUT_CAP;
    }
    out_count -= n;
    return n;
}

/* One YM-rate sample: FM + PSG, then linear resampling to the output rate. */
static void make_sample(void)
{
    int l, r;
    ym_generate(&l, &r);
    if (mute_mask & 1) l = r = 0;
    int p = 0, ticks = 0;
    psg.phase += MASTER_PER_YM;
    while (psg.phase >= MASTER_PER_PSG) {
        psg.phase -= MASTER_PER_PSG;
        psg_tick();
        p += psg_level();
        ticks++;
    }
    if (ticks) p /= ticks;
    if (mute_mask & 2) p = 0;
    double cur[2] = {(double)l + p, (double)r + p};
    double step = YM_RATE / out_rate;    /* input samples per output sample */
    while (rs_phase < 1.0) {
        emit(rs_prev[0] + (cur[0] - rs_prev[0]) * rs_phase,
             rs_prev[1] + (cur[1] - rs_prev[1]) * rs_phase);
        rs_phase += step;
    }
    rs_phase -= 1.0;
    rs_prev[0] = cur[0];
    rs_prev[1] = cur[1];
}

/* ---------------------------------------------------------------- Z80 memory */
static uint8_t z80_read(void *u, uint16_t a)
{
    if (a < 0x4000) return g_zram[a & 0x1FFF];
    if (a < 0x6000) return ym_read(a & 3);
    if (a < 0x8000) return 0xFF;
    return bus_read8(((uint32_t)bank << 15) | (a & 0x7FFF));
}

static void z80_write(void *u, uint16_t a, uint8_t v)
{
    if (a < 0x4000) { g_zram[a & 0x1FFF] = v; return; }
    if (a < 0x6000) { sound_ym_write(a & 3, v); return; }
    if (a < 0x6100) { bank = (uint16_t)(((bank >> 1) | ((v & 1) << 8)) & 0x1FF); return; }
    if (a >= 0x7F10 && a < 0x7F18 && (a & 1)) { psg_write(v); return; }
    if (a >= 0x8000) bus_write8(((uint32_t)bank << 15) | (a & 0x7FFF), v);
}

static uint8_t z80_in(z80 *z, uint8_t port) { return 0xFF; }
static void z80_out(z80 *z, uint8_t port, uint8_t v) {}

static void z80_power(void)
{
    z80_init(&cpu);
    cpu.read_byte = z80_read;
    cpu.write_byte = z80_write;
    cpu.port_in = z80_in;
    cpu.port_out = z80_out;
    cpu.userdata = NULL;
    z80_budget = 0;
    bank = 0;
}

static int z80_running(void)
{
    return !g_z80_reset && !g_z80_busreq;
}

static void run_z80(int master)
{
    if (!z80_running()) { z80_budget = 0; return; }
    z80_budget += master;
    while (z80_budget > 0) {
        unsigned long before = cpu.cyc;
        z80_step(&cpu);
        z80_steps_sec++;
        unsigned long used = cpu.cyc - before;
        if (!used) used = 4;
        z80_budget -= (int)used * MASTER_PER_Z80;
    }
}

/* ---------------------------------------------------------------- save states */
size_t ym_state_save(unsigned char *dst, size_t cap);
int    ym_state_load(const unsigned char *src, size_t n);

void sound_state(Ser *s)
{
    ser(s, &cpu, sizeof cpu);
    if (s->loading) {                  /* re-attach the memory callbacks (addresses change per run) */
        cpu.read_byte = z80_read;
        cpu.write_byte = z80_write;
        cpu.port_in = z80_in;
        cpu.port_out = z80_out;
        cpu.userdata = NULL;
    }
    ser(s, &z80_budget, sizeof z80_budget);
    ser(s, &ym_phase, sizeof ym_phase);
    ser(s, &bank, sizeof bank);
    ser(s, &psg, sizeof psg);
    ser(s, &rs_phase, sizeof rs_phase);
    ser(s, rs_prev, sizeof rs_prev);
    ser(s, dc_x, sizeof dc_x);
    ser(s, dc_y, sizeof dc_y);
    static unsigned char ym[65536];
    uint32_t n = 0;
    if (!s->loading) n = (uint32_t)ym_state_save(ym, sizeof ym);
    ser(s, &n, sizeof n);
    if (n > sizeof ym) { s->ok = 0; return; }
    ser(s, ym, n);
    if (s->loading && s->ok) {
        if (ym_state_load(ym, n)) s->ok = 0;
        out_head = out_count = 0;      /* sound already queued belongs to the old moment */
    }
}

/* ---------------------------------------------------------------- interface */
void sound_init(int rate)
{
    out_rate = rate;
    trace = getenv("SOUND_TRACE") ? atoi(getenv("SOUND_TRACE")) : 0;
    mute_mask = getenv("SOUND_MUTE") ? atoi(getenv("SOUND_MUTE")) : 0;
    memset(&psg, 0, sizeof psg);
    for (int c = 0; c < 4; c++) psg.vol[c] = 15;
    psg.lfsr = 0x8000;
    for (int i = 0; i < 15; i++) psg_vol_table[i] = (int)(2400.0 * pow(10.0, -0.1 * i));
    psg_vol_table[15] = 0;
    ym_reset();
    z80_power();
}

void sound_ym_write(int port, uint8_t v)
{
    if (trace > 1 && ym_writes++ < 8)
        fprintf(stderr, "[sound] frame %7.1f YM port %d = %02X (from %s)\n", frame_now(), port, v,
                g_in_exec ? "68000" : "Z80");
    if (g_in_exec) cnt_ym68k++; else cnt_ymz80++;
    ym_write(port, v);
}

/* Called once per frame: with SOUND_TRACE, a summary every 60 frames. */
void sound_frame_done(int frame)
{
    if (!trace || frame % 60 != 59) return;
    fprintf(stderr, "[sound] frames %5d-%5d: YM writes 68000 %5d, Z80 %5d; PSG writes %4d; Z80 %s, steps %d\n",
            frame - 59, frame, cnt_ym68k, cnt_ymz80, cnt_psg,
            g_z80_reset ? "in reset" : g_z80_busreq ? "bus held" : "running", z80_steps_sec);
    cnt_ym68k = cnt_ymz80 = cnt_psg = z80_steps_sec = 0;
}

void sound_z80_reset_line(int asserted)
{
    if (trace) fprintf(stderr, "[sound] frame %7.1f Z80 %s\n", frame_now(), asserted ? "held in reset" : "released");
    if (asserted) ym_reset();            /* the reset line also resets the YM2612 */
    else z80_power();
}

void sound_z80_int(int on)
{
    if (on && z80_running()) z80_gen_int(&cpu, 0xFF);
    else if (!on) cpu.int_pending = 0;   /* the VDP holds the Z80 interrupt about one line */
}

void sound_run(int m68k_cycles)
{
    int master = m68k_cycles * 7;
    while (master > 0) {
        int chunk = MASTER_PER_YM - ym_phase;
        if (chunk > master) chunk = master;
        run_z80(chunk);
        ym_phase += chunk;
        master -= chunk;
        if (ym_phase >= MASTER_PER_YM) {
            ym_phase -= MASTER_PER_YM;
            make_sample();
        }
    }
}
