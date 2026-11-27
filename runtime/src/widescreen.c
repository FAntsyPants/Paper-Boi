/* Widescreen objects: draw the game's own objects in the extra side columns.
 *
 * Paperboy only puts objects in its sprite list while they are inside the original 320-pixel
 * picture, so in widescreen they would pop in at the old edge. The game itself is never changed.
 * Instead, a sandbox run of the game's own routines produces the extra sprites:
 *
 *   1. When the game is about to run its sprite-list builder ($001384, called from the VBlank
 *      handler), the whole machine is captured (save-state code).
 *   2. After the frame, the real machine is set aside and the captured one restored. The
 *      builder runs again on the interpreter with its screen limits widened by 52 pixels on each
 *      side in a temporary copy of its code (the origin is kept, so positions stay true).
 *      The graphics uploads it queues ($001746) are then run too, so the objects' tiles exist.
 *   3. The resulting sprite list and video memory are copied out, and the real machine is put
 *      back exactly. Game RAM, timing and sound never see any of this.
 *   4. The renderer draws only the parts of those sprites that fall in the side columns. The
 *      game shows a list two frames after building it, so the results are delayed to match.
 */
#include <stdlib.h>
#include <string.h>
#include "genesis.h"
#include "m68k.h"
#include "musashi_extra.h"
#include "state.h"

#define BUILDER      0x001384u
#define UPLOADER     0x001746u
#define SENTINEL     0x000200u     /* the soft-reset code's first instruction: harmless */
#define LIST_ADDR    0xFF23B2u
#define COUNT_ADDR   0xFFC002u
#define QUEUE_ADDR   0xFFC004u
#define PRIO_FLAG    0xFFC1D7u     /* 0: the game strips the priority bit when copying */
#define MAX_SPRITES  160

typedef struct { uint16_t w[4]; } Sprite;     /* SAT entry: y, size|link, attributes, x */

typedef struct {
    int     count;
    Sprite  spr[MAX_SPRITES];
    uint8_t vram[0x10000];
    int     valid;
} WsResult;

static WsResult res[3];             /* ring: results wait two frames, like the game's own list */
static int      res_head;
static uint8_t *capture;
static size_t   capture_len;
static int      captured;
int             g_ws_sandbox;       /* running inside the sandbox (runlog hook watches this) */
static int      sandbox_done;

/* Widen the builder's screen limits by WS_EXTRA on each side, keeping its screen origin, so every
 * sprite (including the paperboy, which has his own path) keeps its true position. */
static const struct { uint32_t addr; uint16_t value; } patches[] = {
    {0x001566, 0x0140 + WS_EXTRA},   /* one-piece objects:  cmp.w #$140,d1  (x < 320 -> 372)   */
    {0x00156E, 0xFFF0 - WS_EXTRA},   /*                     cmp.w #$fff0,d1 (x > -16 -> -68)   */
    {0x0015DC, 0x0140 + WS_EXTRA},   /* multi-part objects: cmp.w #$140,d4  (x < 320 -> 372)   */
    {0x0015E4, 0x4E71},              /*   ble.s (x + width > 0): made a nop; far-left parts are
                                          skipped by the renderer instead */
    {0x001616, 0x01C0 + WS_EXTRA},   /*   each 16x16 piece: cmp.w #$1c0,d0 (x+128 < 448 -> 500) */
};
#define NPATCH (int)(sizeof patches / sizeof patches[0])

static uint16_t rd16(uint32_t a) { return (uint16_t)(g_ram[a & 0xFFFF] << 8 | g_ram[(a + 1) & 0xFFFF]); }
static uint32_t rd32(uint32_t a) { return (uint32_t)rd16(a) << 16 | rd16(a + 2); }
static void     wr32(uint32_t a, uint32_t v)
{
    g_ram[a & 0xFFFF] = (uint8_t)(v >> 24); g_ram[(a + 1) & 0xFFFF] = (uint8_t)(v >> 16);
    g_ram[(a + 2) & 0xFFFF] = (uint8_t)(v >> 8); g_ram[(a + 3) & 0xFFFF] = (uint8_t)v;
}

/* Called just before the instruction at pc runs (native dispatcher or interpreter hook). */
void ws_check(unsigned pc)
{
    if (!g_widescreen || g_ws_sandbox || (pc & 0xFFFFFF) != BUILDER) return;
    free(capture);
    capture = state_capture(&capture_len, 0);
    captured = 1;
}

/* Interpreter hook inside the sandbox: stop when a routine returns to the sentinel. */
void ws_sandbox_insn(unsigned pc)
{
    if ((pc & 0xFFFFFF) == SENTINEL) { sandbox_done = 1; m68k_end_timeslice(); }
}

static int call(uint32_t entry)
{
    uint32_t sp = m68k_get_reg(NULL, M68K_REG_SP);
    sp -= 4;
    m68k_set_reg(M68K_REG_SP, sp);
    wr32(sp, SENTINEL);
    m68k_set_reg(M68K_REG_PC, entry);
    sandbox_done = 0;
    for (int i = 0; i < 40 && !sandbox_done; i++)
        m68k_execute(200000);
    return sandbox_done ? 0 : -1;
}

/* After each frame: run the sandbox if the builder ran this frame. */
void ws_after_frame(void)
{
    WsResult *r = &res[res_head];
    res_head = (res_head + 1) % 3;
    r->valid = 0;
    if (getenv("WS_DEBUG") && g_widescreen && !captured)
        fprintf(stderr, "[ws] frame %d: builder not seen\n", g_frame_no);
    if (!g_widescreen || !captured) return;
    captured = 0;

    size_t real_len;
    uint8_t *real = state_capture(&real_len, 0);
    uint16_t saved[NPATCH];
    if (state_restore(capture, capture_len) == 0) {
        g_ws_sandbox = 1;
        mx_set_int_level(0);
        for (int i = 0; i < NPATCH; i++) {
            uint32_t a = patches[i].addr;
            saved[i] = (uint16_t)(g_rom[a] << 8 | g_rom[a + 1]);
            g_rom[a] = (uint8_t)(patches[i].value >> 8);
            g_rom[a + 1] = (uint8_t)patches[i].value;
        }
        /* the builder was about to start: its return address is on the stack; send it to the
         * sentinel instead, and run it from its first instruction */
        uint32_t sp = m68k_get_reg(NULL, M68K_REG_SP);
        wr32(sp, SENTINEL);
        sandbox_done = 0;
        int ok = 1;
        for (int i = 0; i < 40 && !sandbox_done; i++)
            m68k_execute(200000);
        if (!sandbox_done) ok = 0;
        /* load the graphics the list needs (the game spreads this over frames; do it all now) */
        for (int k = 0; ok && k < 64 && rd32(QUEUE_ADDR); k++) {
            m68k_set_reg(M68K_REG_A0, 0xC00004);
            m68k_set_reg(M68K_REG_A1, 0xC00000);
            if (call(UPLOADER)) ok = 0;
        }
        if (ok) {
            int n = (int)(int16_t)rd16(COUNT_ADDR) - 1;
            if (n > MAX_SPRITES) n = MAX_SPRITES;
            r->count = n < 0 ? 0 : n;
            int strip = g_ram[PRIO_FLAG & 0xFFFF] == 0;
            for (int i = 0; i < r->count; i++) {
                for (int k = 0; k < 4; k++) r->spr[i].w[k] = rd16(LIST_ADDR + (uint32_t)i * 8 + (uint32_t)k * 2);
                if (strip) r->spr[i].w[2] &= 0x7FFF;
            }
            memcpy(r->vram, g_vdp.vram, sizeof r->vram);
            r->valid = 1;
        }
        for (int i = 0; i < NPATCH; i++) {
            g_rom[patches[i].addr] = (uint8_t)(saved[i] >> 8);
            g_rom[patches[i].addr + 1] = (uint8_t)saved[i];
        }
        g_ws_sandbox = 0;
        if (getenv("WS_DEBUG")) {
            int side = 0;
            for (int i = 0; i < r->count; i++) {
                int x = (int16_t)r->spr[i].w[3] - 128;
                if (x < 0 || x >= 320) side++;
            }
            fprintf(stderr, "[ws] frame %d: sandbox %s, %d sprites, %d in side columns, queue %08X\n",
                    g_frame_no, ok ? "done" : "DID NOT FINISH", r->count, side, rd32(QUEUE_ADDR));
        }
    } else if (getenv("WS_DEBUG"))
        fprintf(stderr, "[ws] frame %d: captured state would not load\n", g_frame_no);
    state_restore(real, real_len);
    free(real);
}

/* After a state load or rewind: forget objects from the old timeline. */
void ws_reset(void)
{
    for (int i = 0; i < 3; i++) res[i].valid = 0;
    captured = 0;
}

/* The result to show in the frame about to be drawn: built two frames ago. */
int ws_sprites(const uint16_t **list, const uint8_t **vram)
{
    static int off = -1;               /* WS_OBJECTS=0 (debug): no sandbox objects, for comparison */
    if (off < 0) off = getenv("WS_OBJECTS") && !strcmp(getenv("WS_OBJECTS"), "0");
    const WsResult *r = &res[(res_head + 1) % 3];     /* oldest of the three */
    if (!g_widescreen || !r->valid || off) return 0;
    *list = &r->spr[0].w[0];
    *vram = r->vram;
    return r->count;
}
