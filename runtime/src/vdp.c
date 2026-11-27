/* Sega Genesis VDP: ports, DMA, interrupts and a per-scan-line renderer.
 *
 * Rendering happens at the start of each visible line with the state at that moment,
 * so mid-frame changes made from HBlank (scroll, colours) show up on the right lines.
 * Not yet emulated: shadow/highlight, interlace mode 2, sprite collision/overflow flags,
 * DMA bus stalls (DMA finishes instantly).
 */
#include <stdlib.h>
#include <string.h>
#include "genesis.h"
#include "state.h"
#include "m68k.h"

Vdp      g_vdp;
uint32_t g_frame[VISIBLE_LINES][SCREEN_W_MAX];
int      g_frame_width = 320;

#define R g_vdp.reg

void vdp_reset(void)
{
    memset(&g_vdp, 0, sizeof g_vdp);
    g_vdp.hint_counter = 0;
    g_vdp.vblank = 1;
}

/* ---------------------------------------------------------------- save states */
void vdp_state(Ser *s, int with_picture)
{
    ser(s, &g_vdp, sizeof g_vdp);
    if (with_picture) {
        ser(s, &g_frame_width, sizeof g_frame_width);
        ser(s, g_frame, sizeof g_frame);
    }
}

/* ---------------------------------------------------------------- interrupts */
void vdp_update_irq(void)
{
    int level = 0;
    if (g_vdp.vint_pending && (R[1] & 0x20))
        level = 6;
    else if (g_vdp.hint_pending && (R[0] & 0x10))
        level = 4;
    m68k_set_irq(level);
}

int vdp_int_ack(int level)
{
    runlog_irq();
    if (shadow_phase() == 2) {           /* shadow rerun: the native run already did this */
        shadow_replay_ack(level);
        return M68K_INT_ACK_AUTOVECTOR;
    }
    if (level == 6)
        g_vdp.vint_pending = 0;
    else if (level == 4)
        g_vdp.hint_pending = 0;
    vdp_update_irq();
    shadow_log_ack(level);
    return M68K_INT_ACK_AUTOVECTOR;
}

int vdp_cycles_into_line(void)
{
    int c = (int)(cycles_now() - g_vdp.line_start_cycle);
    return c < 0 ? 0 : c;
}

/* ---------------------------------------------------------------- memory writes */
static void write_target(uint16_t v)
{
    uint16_t a = g_vdp.addr;
    switch (g_vdp.code & 0x0F) {
    case 0x01:                                       /* VRAM */
        if (a & 1) v = (uint16_t)(v << 8 | v >> 8);
        g_vdp.vram[a & 0xFFFE] = v >> 8;
        g_vdp.vram[(a & 0xFFFE) | 1] = (uint8_t)v;
        break;
    case 0x03:                                       /* CRAM */
        g_vdp.cram[(a >> 1) & 0x3F] = v & 0x0EEE;
        break;
    case 0x05:                                       /* VSRAM */
        if (((a >> 1) & 0x3F) < 40)
            g_vdp.vsram[(a >> 1) & 0x3F] = v & 0x07FF;
        break;
    default:
        break;
    }
    g_vdp.addr = (uint16_t)(a + R[15]);
}

static void dma_68k(void)
{
    uint32_t len = R[19] | (R[20] << 8);
    uint32_t src = ((uint32_t)R[21] | (R[22] << 8) | ((R[23] & 0x7F) << 16)) << 1;
    if (len == 0) len = 0x10000;
    for (uint32_t n = 0; n < len; n++) {
        write_target(bus_read16(src));
        src = (src & 0xFE0000) | ((src + 2) & 0x1FFFF);   /* wraps inside a 128 KB window */
    }
    R[19] = R[20] = 0;
    R[21] = (uint8_t)(src >> 1);
    R[22] = (uint8_t)(src >> 9);
}

static void dma_copy(void)
{
    uint32_t len = R[19] | (R[20] << 8);
    uint16_t src = (uint16_t)(R[21] | (R[22] << 8));
    if (len == 0) len = 0x10000;
    for (uint32_t n = 0; n < len; n++) {
        g_vdp.vram[g_vdp.addr ^ 1] = g_vdp.vram[src ^ 1];
        src++;
        g_vdp.addr = (uint16_t)(g_vdp.addr + R[15]);
    }
    R[19] = R[20] = 0;
    R[21] = (uint8_t)src;
    R[22] = (uint8_t)(src >> 8);
}

static void dma_fill(uint16_t v)
{
    uint32_t len = R[19] | (R[20] << 8);
    if (len == 0) len = 0x10000;
    write_target(v);                                 /* the first word is written normally */
    for (uint32_t n = 0; n < len; n++) {
        if ((g_vdp.code & 0x0F) == 0x01)
            g_vdp.vram[g_vdp.addr ^ 1] = v >> 8;
        else
            write_target(v);
        if ((g_vdp.code & 0x0F) == 0x01)
            g_vdp.addr = (uint16_t)(g_vdp.addr + R[15]);
    }
    R[19] = R[20] = 0;
}

/* ---------------------------------------------------------------- ports */
static void control_write(uint16_t v)
{
    if (g_vdp.pending) {
        g_vdp.pending = 0;
        g_vdp.addr = (uint16_t)((g_vdp.addr & 0x3FFF) | ((v & 3) << 14));
        g_vdp.code = (uint8_t)((g_vdp.code & 0x03) | ((v >> 2) & 0x3C));
        if ((g_vdp.code & 0x20) && (R[1] & 0x10)) {
            switch (R[23] >> 6) {
            case 0: case 1: dma_68k(); break;
            case 2: g_vdp.fill_pending = 1; break;
            case 3: dma_copy(); break;
            }
        }
        return;
    }
    if ((v & 0xC000) == 0x8000) {
        int r = (v >> 8) & 0x1F;
        if (r < 24) {
            R[r] = (uint8_t)v;
            if (r == 0 || r == 1) vdp_update_irq();
        }
        return;
    }
    g_vdp.addr = (uint16_t)((g_vdp.addr & 0xC000) | (v & 0x3FFF));
    g_vdp.code = (uint8_t)((g_vdp.code & 0x3C) | (v >> 14));
    g_vdp.pending = 1;
}

static void data_write(uint16_t v)
{
    g_vdp.pending = 0;
    if (g_vdp.fill_pending) {
        g_vdp.fill_pending = 0;
        dma_fill(v);
        return;
    }
    write_target(v);
}

static uint16_t data_read(void)
{
    uint16_t a = g_vdp.addr, v = 0;
    g_vdp.pending = 0;
    switch (g_vdp.code & 0x0F) {
    case 0x00: v = (uint16_t)(g_vdp.vram[a & 0xFFFE] << 8 | g_vdp.vram[(a & 0xFFFE) | 1]); break;
    case 0x08: v = g_vdp.cram[(a >> 1) & 0x3F]; break;
    case 0x04: v = ((a >> 1) & 0x3F) < 40 ? g_vdp.vsram[(a >> 1) & 0x3F] : 0; break;
    default: break;
    }
    g_vdp.addr = (uint16_t)(a + R[15]);
    return v;
}

static uint16_t status_read(void)
{
    int c = vdp_cycles_into_line();
    uint16_t s = 0x3400 | 0x0200;                    /* FIFO empty */
    g_vdp.pending = 0;
    if (g_vdp.vblank || !(R[1] & 0x40)) s |= 0x0008;
    if (c >= 400) s |= 0x0004;                       /* HBlank part of the line */
    if (g_vdp.vint_pending) s |= 0x0080;
    return s;
}

static uint16_t hv_read(void)
{
    int line = g_vdp.line;
    int v = line > 0xEA ? line - 6 : line;           /* NTSC V counter jumps EA -> E5 */
    int h = vdp_cycles_into_line() * 342 / CYCLES_PER_LINE;
    return (uint16_t)(((v & 0xFF) << 8) | ((h >> 1) & 0xFF));
}

uint16_t vdp_read16(uint32_t a)
{
    switch (a & 0x1C) {
    case 0x00: return data_read();
    case 0x04: return status_read();
    case 0x08: case 0x0C: return hv_read();
    default: return 0;
    }
}

void vdp_write16(uint32_t a, uint16_t v)
{
    switch (a & 0x1C) {
    case 0x00: data_write(v); break;
    case 0x04: control_write(v); break;
    case 0x10: psg_write((uint8_t)v); break;
    default: break;                                  /* test register, unused */
    }
}

uint8_t vdp_read8(uint32_t a)
{
    uint16_t v = vdp_read16(a & ~1u);
    return (a & 1) ? (uint8_t)v : (uint8_t)(v >> 8);
}

void vdp_write8(uint32_t a, uint8_t v)
{
    if ((a & 0x1C) == 0x10) { if (a & 1) psg_write(v); return; }   /* PSG at C00011 */
    vdp_write16(a & ~1u, (uint16_t)(v << 8 | v));
}

/* ---------------------------------------------------------------- rendering */
static uint32_t rgb(uint16_t c)
{
    static const uint8_t lv[8] = {0, 52, 87, 116, 144, 172, 206, 255};
    return (uint32_t)lv[(c >> 1) & 7] << 16 | (uint32_t)lv[(c >> 5) & 7] << 8 | lv[(c >> 9) & 7];
}

/* Pixel of a tile: returns colour index 0-15 */
static inline int tile_pixel(int tile, int px, int py)
{
    uint8_t b = g_vdp.vram[((tile * 32) + py * 4 + (px >> 1)) & 0xFFFF];
    return (px & 1) ? (b & 15) : (b >> 4);
}

/* Each line buffer entry: bits 0-5 palette*16+index, bit 6 priority, bit 7 opaque */
static uint8_t lineA[SCREEN_W_MAX], lineB[SCREEN_W_MAX], lineS[SCREEN_W_MAX];

/* Widescreen (experimental): in 320-wide mode the line is drawn from screen x = -WS_EXTRA to
 * 320 + WS_EXTRA. Line buffers are indexed by i = x - x0. The game only plans for 320 pixels,
 * so the extra columns can show unfinished scenery or objects popping in. */
int g_widescreen;
int g_ws_fade;              /* soft edges: dim the side columns toward the outer edge */

/* Brightness (0-256) for side column d = 1..WS_EXTRA pixels away from the original picture:
 * a smooth curve from full brightness at the old edge to 40% at the outer edge. */
static int fade_level(int d)
{
    static int table[WS_EXTRA + 1], ready;
    if (!ready) {
        for (int i = 0; i <= WS_EXTRA; i++) {
            double t = (double)i / WS_EXTRA;
            double s = t * t * (3 - 2 * t);          /* smoothstep */
            table[i] = (int)(256 * (1.0 - 0.6 * s) + 0.5);
        }
        ready = 1;
    }
    return table[d < 0 ? 0 : d > WS_EXTRA ? WS_EXTRA : d];
}

/* Static screens (service report, menus): the side columns are almost all bare backdrop because
 * the game drew nothing there. Counted per frame; at the end of the picture such a frame gets
 * plain black side bars instead of a backdrop-coloured band. */
static int ws_side_pixels, ws_side_backdrop;

static void ws_finish_frame(void)
{
    if (ws_side_pixels && ws_side_backdrop * 10 > ws_side_pixels * 9)
        for (int y = 0; y < VISIBLE_LINES; y++) {
            uint32_t *row = g_frame[y];
            for (int x = 0; x < WS_EXTRA; x++) row[x] = 0;
            for (int x = WS_EXTRA + 320; x < 320 + 2 * WS_EXTRA; x++) row[x] = 0;
        }
    ws_side_pixels = ws_side_backdrop = 0;
}

static uint32_t dim(uint32_t c, int k)
{
    uint32_t r = ((c >> 16) & 255) * (uint32_t)k >> 8, g = ((c >> 8) & 255) * (uint32_t)k >> 8, b = (c & 255) * (uint32_t)k >> 8;
    return r << 16 | g << 8 | b;
}

static void draw_plane(uint8_t *out, int line, int x0, int total, int base, int plane, int win_from, int win_to)
{
    static const int sizes[4] = {32, 64, 32, 128};
    int pw = sizes[R[16] & 3], ph = sizes[(R[16] >> 4) & 3];
    int hbase = (R[13] & 0x3F) << 10;
    int hidx;
    switch (R[11] & 3) {
    case 2: hidx = (line & ~7) * 4; break;
    case 3: hidx = line * 4; break;
    default: hidx = 0; break;
    }
    int ha = (hbase + hidx + plane * 2) & 0xFFFF;
    int hs = (g_vdp.vram[ha] << 8 | g_vdp.vram[ha + 1]) & 0x3FF;
    for (int i = 0; i < total; i++) {
        int x = i + x0;
        if (x >= win_from && x < win_to) continue;   /* covered by the window */
        int col = x < 0 ? 0 : x >> 4;
        if (col > 19) col = 19;
        int vs = (R[11] & 4) ? g_vdp.vsram[col * 2 + plane] : g_vdp.vsram[plane];
        int sx = (x - hs) & (pw * 8 - 1);
        int sy = (line + vs) & (ph * 8 - 1);
        int ea = (base + ((sy >> 3) * pw + (sx >> 3)) * 2) & 0xFFFF;
        uint16_t e = (uint16_t)(g_vdp.vram[ea] << 8 | g_vdp.vram[ea + 1]);
        int px = sx & 7, py = sy & 7;
        if (e & 0x0800) px = 7 - px;
        if (e & 0x1000) py = 7 - py;
        int c = tile_pixel(e & 0x7FF, px, py);
        if (c)
            out[i] = (uint8_t)(0x80 | ((e >> 15) << 6) | (((e >> 13) & 3) << 4) | c);
    }
}

static void draw_window(uint8_t *out, int line, int width, int from, int to, int x0)
{
    int ww = width == 320 ? 64 : 32;
    int base = width == 320 ? (R[3] & 0x3C) << 10 : (R[3] & 0x3E) << 10;
    out -= x0;                                       /* index by screen x */
    for (int x = from; x < to; x++) {
        int ea = (base + ((line >> 3) * ww + (x >> 3)) * 2) & 0xFFFF;
        uint16_t e = (uint16_t)(g_vdp.vram[ea] << 8 | g_vdp.vram[ea + 1]);
        int px = x & 7, py = line & 7;
        if (e & 0x0800) px = 7 - px;
        if (e & 0x1000) py = 7 - py;
        int c = tile_pixel(e & 0x7FF, px, py);
        out[x] = c ? (uint8_t)(0x80 | ((e >> 15) << 6) | (((e >> 13) & 3) << 4) | c) : 0;
    }
}

static void draw_sprites(int line, int width, int x0, int total)
{
    int base = width == 320 ? (R[5] & 0x7E) << 9 : (R[5] & 0x7F) << 9;
    int max_total = width == 320 ? 80 : 64, max_line = width == 320 ? 20 : 16;
    int link = 0, shown = 0, any_nonzero_x = 0, masked = 0;
    for (int n = 0; n < max_total; n++) {
        const uint8_t *s = &g_vdp.vram[(base + link * 8) & 0xFFFF];
        int y = ((s[0] << 8) | s[1]) & 0x3FF;
        int hsz = ((s[2] >> 2) & 3) + 1, vsz = (s[2] & 3) + 1;
        uint16_t e = (uint16_t)(s[4] << 8 | s[5]);
        int x = ((s[6] << 8) | s[7]) & 0x1FF;
        int row = line + 128 - y;
        if (row >= 0 && row < vsz * 8) {
            if (x == 0 && any_nonzero_x) masked = 1;
            if (x) any_nonzero_x = 1;
            if (++shown > max_line) break;
            if (!masked) {
                int py = (e & 0x1000) ? vsz * 8 - 1 - row : row;
                for (int cx = 0; cx < hsz; cx++) {
                    int tcx = (e & 0x0800) ? hsz - 1 - cx : cx;
                    int tile = ((e & 0x7FF) + tcx * vsz + (py >> 3)) & 0x7FF;
                    for (int px = 0; px < 8; px++) {
                        int si = x - 128 + cx * 8 + px - x0;
                        if (si < 0 || si >= total || (lineS[si] & 0x80)) continue;
                        int c = tile_pixel(tile, (e & 0x0800) ? 7 - px : px, py & 7);
                        if (c)
                            lineS[si] = (uint8_t)(0x80 | ((e >> 15) << 6) | (((e >> 13) & 3) << 4) | c);
                    }
                }
            }
        }
        link = s[3] & 0x7F;
        if (link == 0) break;
    }
}

/* Widescreen: the game's objects in the side columns, from the sandbox run (widescreen.c).
 * Only pixels outside the original 320 columns are drawn; inside, the game's own list rules. */
static void draw_ws_sprites(int line, int width, int x0, int total)
{
    const uint16_t *l;
    const uint8_t *vr;
    int n = ws_sprites(&l, &vr);
    for (int i = 0; i < n; i++, l += 4) {
        int y = l[0] & 0x3FF, size = l[1] >> 8;
        int hsz = ((size >> 2) & 3) + 1, vsz = (size & 3) + 1;
        uint16_t e = l[2];
        int x = (int16_t)l[3];                       /* signed: far-left parts must not wrap */
        int row = line + 128 - y;
        if (row < 0 || row >= vsz * 8) continue;
        if (x - 128 + hsz * 8 <= -WS_EXTRA || x - 128 >= width + WS_EXTRA) continue;
        int py = (e & 0x1000) ? vsz * 8 - 1 - row : row;
        for (int cx = 0; cx < hsz; cx++) {
            int tcx = (e & 0x0800) ? hsz - 1 - cx : cx;
            int tile = ((e & 0x7FF) + tcx * vsz + (py >> 3)) & 0x7FF;
            for (int px = 0; px < 8; px++) {
                int sx = x - 128 + cx * 8 + px;
                if (sx >= 0 && sx < width) continue;        /* inside: the game's own sprites */
                int si = sx - x0;
                if (si < 0 || si >= total || (lineS[si] & 0x80)) continue;
                int tpx = (e & 0x0800) ? 7 - px : px;
                uint8_t b = vr[(tile * 32 + (py & 7) * 4 + (tpx >> 1)) & 0xFFFF];
                int c = (tpx & 1) ? (b & 15) : (b >> 4);
                if (c)
                    lineS[si] = (uint8_t)(0x80 | ((e >> 15) << 6) | (((e >> 13) & 3) << 4) | c);
            }
        }
    }
}

static void render_line(int line)
{
    int width = (R[12] & 0x81) ? 320 : 256;
    int ws = g_widescreen && width == 320;
    int x0 = ws ? -WS_EXTRA : 0, total = width - 2 * x0;
    g_frame_width = total;
    uint32_t *out = g_frame[line];
    uint32_t bg = rgb(g_vdp.cram[R[7] & 0x3F]);
    if (!(R[1] & 0x40)) {                            /* display off */
        for (int x = 0; x < SCREEN_W_MAX; x++) out[x] = bg;
        return;
    }
    memset(lineA, 0, sizeof lineA);
    memset(lineB, 0, sizeof lineB);
    memset(lineS, 0, sizeof lineS);

    /* window: vertical range (reg 18) or horizontal range (reg 17) */
    int wv = (R[18] & 0x1F) * 8, wh = (R[17] & 0x1F) * 16;
    int in_wv = (R[18] & 0x80) ? line >= wv : line < wv;
    int wfrom = 0, wto = 0;
    if (in_wv) { wfrom = 0; wto = width; }
    else if (R[17] & 0x80) { wfrom = wh; wto = width; }
    else { wfrom = 0; wto = wh; }
    if (wfrom > width) wfrom = width;
    if (wto > width) wto = width;

    /* VDP_LAYERS (debug): bit 0 plane B, 1 plane A, 2 window, 3 sprites; default all */
    static int layers = -1;
    if (layers < 0) { const char *e = getenv("VDP_LAYERS"); layers = e ? atoi(e) : 15; }
    if (layers & 1) draw_plane(lineB, line, x0, total, (R[4] & 0x07) << 13, 1, 0, 0);
    if (layers & 2) draw_plane(lineA, line, x0, total, (R[2] & 0x38) << 10, 0, wfrom, wto);
    if ((layers & 4) && wto > wfrom) draw_window(lineA, line, width, wfrom, wto, x0);
    if (layers & 8) draw_sprites(line, width, x0, total);
    if ((layers & 8) && ws) draw_ws_sprites(line, width, x0, total);

    for (int x = 0; x < total; x++) {
        uint8_t pick = 0;
        uint8_t b = lineB[x], a = lineA[x], s = lineS[x];
        /* low B < low A < low S < high B < high A < high S */
        if ((b & 0x80) && !(b & 0x40)) pick = b;
        if ((a & 0x80) && !(a & 0x40)) pick = a;
        if ((s & 0x80) && !(s & 0x40)) pick = s;
        if ((b & 0xC0) == 0xC0) pick = b;
        if ((a & 0xC0) == 0xC0) pick = a;
        if ((s & 0xC0) == 0xC0) pick = s;
        out[x] = pick ? rgb(g_vdp.cram[pick & 0x3F]) : bg;
        if (ws && (x < -x0 || x >= -x0 + width)) {   /* side columns: how much is bare backdrop? */
            ws_side_pixels++;
            if (!pick) ws_side_backdrop++;
        }
    }
    if ((R[0] & 0x20) && !ws)                        /* blank the leftmost 8 pixels */
        for (int x = 0; x < 8; x++) out[x] = bg;
    if (ws && in_wv && (layers & 4)) {               /* full-width window line (score bar): the */
        uint32_t left = out[-x0], right = out[-x0 + width - 1];   /* window has nothing at the */
        for (int x = 0; x < -x0; x++) out[x] = left;               /* sides, so extend its edges */
        for (int x = -x0 + width; x < total; x++) out[x] = right;
    }
    if (ws && g_ws_fade)                             /* soft edges */
        for (int i = 0; i < -x0; i++) {
            out[i] = dim(out[i], fade_level(-x0 - i));
            out[total - 1 - i] = dim(out[total - 1 - i], fade_level(-x0 - i));
        }
    for (int x = total; x < SCREEN_W_MAX; x++) out[x] = 0;
}

/* ---------------------------------------------------------------- timing */
void vdp_start_line(int line)
{
    g_vdp.line = line;
    g_vdp.line_start_cycle = cycles_now();
    if (line < VISIBLE_LINES)
        render_line(line);
    if (line == VISIBLE_LINES) {
        g_vdp.vblank = 1;                            /* the interrupt follows a little later */
        ws_finish_frame();                           /* picture complete: static-screen side bars */
    }
    if (line == 0)
        g_vdp.vblank = 0;
}

/* Real hardware raises the VBlank interrupt ~788 master clocks (~112 CPU cycles) after the
 * VBlank status flag turns on. Code that polls the flag with interrupts enabled relies on
 * that gap (Paperboy's screen wipe at $002F5A does). */
void vdp_raise_vint(void)
{
    g_vdp.vint_pending = 1;
    vdp_update_irq();
}

void vdp_hblank(void)
{
    int line = g_vdp.line;
    if (line <= VISIBLE_LINES) {
        if (--g_vdp.hint_counter < 0) {
            g_vdp.hint_counter = R[10];
            g_vdp.hint_pending = 1;
            vdp_update_irq();
        }
    } else {
        g_vdp.hint_counter = R[10];
    }
}
