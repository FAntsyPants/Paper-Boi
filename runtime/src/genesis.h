/* Shared state and interfaces of the Paperboy native runtime. */
#ifndef GENESIS_H
#define GENESIS_H

#include <stdint.h>
#include <stdio.h>

#define LINES_PER_FRAME   262          /* NTSC */
#define CYCLES_PER_LINE   488          /* 68000 cycles per scan line (3420 master clocks / 7) */
#define VISIBLE_LINES     224
#define WS_EXTRA          52           /* widescreen: extra pixels drawn on each side */
#define SCREEN_W_MAX      (320 + 2 * WS_EXTRA)

/* ---------------------------------------------------------------- memory (bus.c) */
extern uint8_t  g_rom[0x400000];
extern uint32_t g_rom_size;
extern uint8_t  g_ram[0x10000];
extern uint8_t  g_zram[0x2000];       /* Z80 RAM (sound CPU not run until M3.5) */

/* Controller state, active high: bit 0 Up, 1 Down, 2 Left, 3 Right, 4 A, 5 B, 6 C, 7 Start */
enum { PAD_U = 1, PAD_D = 2, PAD_L = 4, PAD_R = 8, PAD_A = 16, PAD_B = 32, PAD_C = 64, PAD_S = 128 };
extern uint8_t g_pad[2];
extern unsigned g_pad_reads;          /* increases every time the game reads pad 1 */

void     bus_reset(void);
uint8_t  bus_read8(uint32_t a);
uint16_t bus_read16(uint32_t a);
void     bus_write8(uint32_t a, uint8_t v);
void     bus_write16(uint32_t a, uint16_t v);
extern int g_bus_log;                 /* print unmapped accesses (limited) */

/* ---------------------------------------------------------------- VDP (vdp.c) */
typedef struct {
    uint8_t  vram[0x10000];
    uint16_t cram[64];
    uint16_t vsram[40];
    uint8_t  reg[32];
    uint16_t addr;
    uint8_t  code;
    int      pending;                 /* first half of a two-word command was written */
    int      line;                    /* current scan line */
    int      hint_counter;
    int      vint_pending, hint_pending;
    int      vblank;                  /* status bit 3 */
    int      fill_pending;            /* DMA fill waits for a data-port write */
    uint64_t line_start_cycle;        /* total 68000 cycles at the start of this line */
} Vdp;
extern Vdp g_vdp;

extern uint32_t g_frame[VISIBLE_LINES][SCREEN_W_MAX];   /* 0x00RRGGBB */
extern int      g_frame_width;                          /* 256 or 320 (424 in widescreen) */
extern int      g_widescreen;                           /* draw the extra side columns */
extern int      g_ws_fade;                              /* ...faded toward the outer edge */

/* widescreen.c: the game's objects in the side columns (sandbox run of its sprite builder) */
extern int      g_ws_sandbox;
void            ws_check(unsigned pc);                  /* before each native entry / instruction */
void            ws_sandbox_insn(unsigned pc);
void            ws_after_frame(void);
void            ws_reset(void);                         /* after a state load or rewind */
int             ws_sprites(const uint16_t **list, const uint8_t **vram);

void     vdp_reset(void);
uint16_t vdp_read16(uint32_t a);
void     vdp_write16(uint32_t a, uint16_t v);
uint8_t  vdp_read8(uint32_t a);
void     vdp_write8(uint32_t a, uint8_t v);
void     vdp_start_line(int line);    /* render + timing at the start of a scan line */
void     vdp_raise_vint(void);        /* VBlank interrupt, VINT_DELAY cycles into line 224 */
#define  VINT_DELAY 112
void     vdp_hblank(void);            /* end of the active part of a line: HBlank interrupt */
int      vdp_int_ack(int level);      /* Musashi interrupt-acknowledge callback */
void     vdp_update_irq(void);
int      vdp_cycles_into_line(void);

/* ---------------------------------------------------------------- timing (main.c) */
extern uint64_t g_cycles;             /* 68000 cycles completed before the current slice */
extern int      g_in_exec;            /* inside m68k_execute() */
extern int      g_frame_no;           /* frames run so far (saved in states; scripts count from it) */
uint64_t        cycles_now(void);

/* ---------------------------------------------------------------- sound (sound.c, ym_glue.cpp) */
extern int g_z80_busreq;              /* 68000 holds the Z80 bus (Z80 stopped) */
extern int g_z80_reset;               /* Z80 (and YM2612) held in reset */
void     sound_init(int out_rate);
void     sound_run(int m68k_cycles);   /* advance Z80, YM2612 and PSG by this much 68000 time */
void     sound_z80_reset_line(int asserted);
void     sound_z80_int(int on);        /* VBlank interrupt line to the Z80 */
int      sound_take(int16_t *dst, int max_frames);   /* stereo frames at the output rate */
void     psg_write(uint8_t v);
void     sound_ym_write(int port, uint8_t v);   /* YM write with debug tracing */
void     sound_frame_done(int frame);
void          ym_reset(void);
void          ym_write(int port, unsigned char v);
unsigned char ym_read(int port);
void          ym_generate(int *left, int *right);

/* ---------------------------------------------------------------- native code (native.c) and shadow journal (bus.c) */
extern int  g_native_mode;             /* 0 off, 1 on, 2 shadow */
void        native_init(int mode);
int         native_run_slice(int cycles);
void        native_finish(void);
void        shadow_begin_record(void);
void        shadow_begin_replay(void);
const char *shadow_end(void);          /* NULL if native and interpreter agree */
int         shadow_phase(void);        /* 0 none, 1 native run, 2 interpreter rerun */
void        shadow_log_ack(int level);
void        shadow_replay_ack(int level);

/* ---------------------------------------------------------------- runlog.c */
void     runlog_irq(void);
void     runlog_write(const char *dir, int frames);
void     runlog_disable(void);

/* ---------------------------------------------------------------- png.c */
int      png_write(const char *path, const uint32_t *pix, int w, int h, int stride);
uint32_t crc32_buf(uint32_t crc, const uint8_t *p, size_t n);

#endif
