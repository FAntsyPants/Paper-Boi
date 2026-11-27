/* Genesis memory map for the 68000.
 *   000000-3FFFFF  cartridge ROM
 *   A00000-A0FFFF  Z80 area (RAM at A00000-A01FFF, YM2612 at A04000-A04003)
 *   A10000-A1001F  I/O: version, controller ports
 *   A11100 / A11200  Z80 bus request / reset
 *   A14000         TMSS
 *   C00000-C0001F  VDP (and PSG at C00011)
 *   E00000-FFFFFF  64 KB work RAM, mirrored
 * The 68000 is big-endian; everything here is stored the way the 68000 sees it.
 */
#include <stdlib.h>
#include <string.h>
#include "genesis.h"
#include "m68k.h"
#include "musashi_extra.h"
#include "state.h"

uint8_t  g_rom[0x400000];
uint32_t g_rom_size;
uint8_t  g_ram[0x10000];
uint8_t  g_zram[0x2000];
uint8_t  g_pad[2];
unsigned g_pad_reads;                 /* times the game has read pad 1 (tap assist waits for this) */
int      g_bus_log = 0;

static uint8_t io_data[3], io_ctrl[3];
int g_z80_busreq, g_z80_reset = 1;    /* 1 = 68000 asked for the bus / Z80 held in reset */

static void set_z80_reset(int asserted)
{
    if (asserted != g_z80_reset) {
        g_z80_reset = asserted;
        sound_z80_reset_line(asserted);
    }
}

void bus_reset(void)
{
    memset(g_ram, 0, sizeof g_ram);
    memset(g_zram, 0, sizeof g_zram);
    memset(io_data, 0x7F, sizeof io_data);
    memset(io_ctrl, 0, sizeof io_ctrl);
    g_z80_busreq = 0;
    g_z80_reset = 1;
}

static void unmapped(const char *what, uint32_t a, uint32_t v)
{
    static int count;
    if (g_bus_log && count < 200) {
        count++;
        fprintf(stderr, "[bus] unmapped %s %06X = %X (pc %06X)\n", what, a, v, m68k_get_reg(NULL, M68K_REG_PPC));
    }
}

/* 3-button pad: the TH line (bit 6) selects which half of the buttons is visible. Active low. */
static uint8_t pad_read(int port)
{
    static int trace = -1;
    if (trace < 0) trace = getenv("PAD_TRACE") != NULL;
    if (port == 0) g_pad_reads++;
    if (trace && port == 0) {               /* PAD_TRACE=1 (debug): when does the game read pad 1? */
        static long long last = -1;
        long long f = (long long)(cycles_now() / (262 * 488));
        if (f != last) { fprintf(stderr, "[pad] read in frame %lld (pc %06X)\n", f, m68k_get_reg(NULL, M68K_REG_PPC)); last = f; }
    }
    uint8_t p = port < 2 ? g_pad[port] : 0;
    uint8_t th = (io_data[port] & io_ctrl[port] & 0x40) || !(io_ctrl[port] & 0x40);
    uint8_t in;
    if (th)
        in = 0x40 | (~((p & PAD_U ? 1 : 0) | (p & PAD_D ? 2 : 0) | (p & PAD_L ? 4 : 0) |
                       (p & PAD_R ? 8 : 0) | (p & PAD_B ? 16 : 0) | (p & PAD_C ? 32 : 0)) & 0x3F);
    else
        in = (~((p & PAD_U ? 1 : 0) | (p & PAD_D ? 2 : 0) | 4 | 8 |
                (p & PAD_A ? 16 : 0) | (p & PAD_S ? 32 : 0)) & 0x3F);
    if (port >= 2)
        in = 0x7F;
    return (io_data[port] & 0x80) | (io_data[port] & io_ctrl[port] & 0x7F) | (in & ~io_ctrl[port] & 0x7F);
}

static uint8_t io_read8(uint32_t a)
{
    switch (a & 0x1F) {
    case 0x01: return 0xA0;                         /* overseas, NTSC, no expansion unit */
    case 0x03: return pad_read(0);
    case 0x05: return pad_read(1);
    case 0x07: return pad_read(2);
    case 0x09: return io_ctrl[0];
    case 0x0B: return io_ctrl[1];
    case 0x0D: return io_ctrl[2];
    default:   return 0;
    }
}

static void io_write8(uint32_t a, uint8_t v)
{
    switch (a & 0x1F) {
    case 0x03: io_data[0] = v; break;
    case 0x05: io_data[1] = v; break;
    case 0x07: io_data[2] = v; break;
    case 0x09: io_ctrl[0] = v; break;
    case 0x0B: io_ctrl[1] = v; break;
    case 0x0D: io_ctrl[2] = v; break;
    default: break;
    }
}

/* ---------------------------------------------------------------- save states */
void bus_state(Ser *s)
{
    ser(s, g_ram, sizeof g_ram);
    ser(s, g_zram, sizeof g_zram);
    ser(s, io_data, sizeof io_data);
    ser(s, io_ctrl, sizeof io_ctrl);
    ser(s, &g_z80_busreq, sizeof g_z80_busreq);
    ser(s, &g_z80_reset, sizeof g_z80_reset);
}

/* ---------------------------------------------------------------- byte access */
uint8_t bus_read8(uint32_t a)
{
    a &= 0xFFFFFF;
    if (a < 0x400000)
        return a < g_rom_size ? g_rom[a] : 0xFF;
    if (a >= 0xE00000)
        return g_ram[a & 0xFFFF];
    if (a >= 0xC00000 && a < 0xC00020)
        return vdp_read8(a);
    if (a >= 0xA00000 && a < 0xA10000) {
        if (a >= 0xA04000 && a < 0xA06000) return ym_read(a & 3);
        if (!g_z80_busreq && !g_z80_reset) { unmapped("z80-busy read8", a, 0); return 0xFF; }
        if (a < 0xA04000) return g_zram[a & 0x1FFF];
        return 0xFF;
    }
    if (a >= 0xA10000 && a < 0xA10020)
        return io_read8(a);
    if (a == 0xA11100 || a == 0xA11101)
        return (a & 1) ? 0 : ((g_z80_busreq && !g_z80_reset) ? 0x00 : 0x01);
    unmapped("read8", a, 0);
    return 0;
}

void bus_write8(uint32_t a, uint8_t v)
{
    a &= 0xFFFFFF;
    if (a >= 0xE00000) { g_ram[a & 0xFFFF] = v; return; }
    if (a >= 0xC00000 && a < 0xC00020) { vdp_write8(a, v); return; }
    if (a >= 0xA00000 && a < 0xA10000) {
        if (a < 0xA04000) g_zram[a & 0x1FFF] = v;
        else if (a < 0xA06000) sound_ym_write(a & 3, v);
        return;
    }
    if (a >= 0xA10000 && a < 0xA10020) { io_write8(a, v); return; }
    if (a == 0xA11100) { g_z80_busreq = v & 1; return; }
    if (a == 0xA11200) { set_z80_reset(!(v & 1)); return; }
    if (a == 0xA11101 || a == 0xA11201) return;
    if (a >= 0xA14000 && a < 0xA14004) return;      /* TMSS */
    if (a >= 0xA130F0 && a < 0xA13100) return;      /* mapper registers (unused) */
    if (a < 0x400000) { unmapped("ROM write8", a, v); return; }
    unmapped("write8", a, v);
}

/* ---------------------------------------------------------------- word access */
uint16_t bus_read16(uint32_t a)
{
    a &= 0xFFFFFE;
    if (a < 0x400000)
        return a + 1 < g_rom_size ? (uint16_t)(g_rom[a] << 8 | g_rom[a + 1]) : 0xFFFF;
    if (a >= 0xE00000) {
        uint32_t o = a & 0xFFFF;
        return (uint16_t)(g_ram[o] << 8 | g_ram[o + 1]);
    }
    if (a >= 0xC00000 && a < 0xC00020)
        return vdp_read16(a);
    if (a >= 0xA00000 && a < 0xA10000) {
        uint8_t b = bus_read8(a);
        return (uint16_t)(b << 8 | b);
    }
    if (a == 0xA11100)
        return (uint16_t)((g_z80_busreq && !g_z80_reset) ? 0x0000 : 0x0100);
    if (a >= 0xA10000 && a < 0xA10020) {
        uint8_t b = io_read8(a | 1);
        return (uint16_t)(b << 8 | b);
    }
    unmapped("read16", a, 0);
    return 0;
}

void bus_write16(uint32_t a, uint16_t v)
{
    a &= 0xFFFFFE;
    if (a >= 0xE00000) {
        uint32_t o = a & 0xFFFF;
        g_ram[o] = v >> 8;
        g_ram[o + 1] = (uint8_t)v;
        return;
    }
    if (a >= 0xC00000 && a < 0xC00020) { vdp_write16(a, v); return; }
    if (a >= 0xA00000 && a < 0xA10000) { bus_write8(a, v >> 8); return; }   /* high byte only */
    if (a == 0xA11100) { g_z80_busreq = (v >> 8) & 1; return; }
    if (a == 0xA11200) { set_z80_reset(!((v >> 8) & 1)); return; }
    if (a >= 0xA10000 && a < 0xA10020) { io_write8(a | 1, (uint8_t)v); return; }
    if (a >= 0xA14000 && a < 0xA14004) return;
    unmapped("write16", a, v);
}

/* ---------------------------------------------------------------- shadow-mode journal
 * Phase 1 (native run): hardware accesses happen for real and are recorded; RAM writes
 * are logged with the old bytes. Phase 2 (interpreter rerun from the same state): native
 * RAM writes are undone first; hardware reads are answered from the recording and
 * hardware writes are compared, not performed. shadow_end() compares the results. */
typedef struct { uint32_t addr; uint8_t size, write; uint32_t val; int irq_after; } IoRec;   /* write: 0 read, 1 write, 2 interrupt ack */
typedef struct { uint16_t addr; uint8_t old; } RamRec;
#define IO_MAX  8192
#define RAM_MAX 131072
static IoRec   io_log[IO_MAX];
static int     io_n, io_pos, phase;
static RamRec  nat_ram[RAM_MAX], ref_ram[RAM_MAX];
static int     nat_n, ref_n;
static uint8_t nat_final[0x10000];
static uint32_t touched_gen[0x10000], gen = 1;
static uint32_t ref_gen[0x10000];
static uint8_t  ref_first[0x10000];       /* RAM value before the interpreter first wrote it */
static char    io_err[256];

void shadow_begin_record(void)
{
    phase = 1;
    io_n = io_pos = nat_n = ref_n = 0;
    io_err[0] = 0;
}

void shadow_begin_replay(void)
{
    gen++;
    for (int k = 0; k < nat_n; k++) {
        nat_final[nat_ram[k].addr] = g_ram[nat_ram[k].addr];
        touched_gen[nat_ram[k].addr] = gen;
    }
    for (int k = nat_n - 1; k >= 0; k--)
        g_ram[nat_ram[k].addr] = nat_ram[k].old;
    phase = 2;
}

const char *shadow_end(void)
{
    static char msg[512];
    msg[0] = 0;
    phase = 0;
    if (nat_n >= RAM_MAX || ref_n >= RAM_MAX || io_n >= IO_MAX)
        return "journal overflow (run too long to check)";
    for (int k = 0; k < nat_n; k++) {
        uint16_t a = nat_ram[k].addr;
        if (g_ram[a] != nat_final[a]) {
            snprintf(msg, sizeof msg, "RAM %06X native %02X interp %02X;", 0xFF0000 + a, nat_final[a], g_ram[a]);
            return msg;
        }
    }
    for (int k = 0; k < ref_n; k++) {
        uint16_t a = ref_ram[k].addr;    /* written only by the interpreter: native left the original */
        if (touched_gen[a] != gen && g_ram[a] != ref_first[a]) {
            snprintf(msg, sizeof msg, "RAM %06X native %02X interp %02X;", 0xFF0000 + a, ref_first[a], g_ram[a]);
            return msg;
        }
    }
    if (io_err[0]) return io_err;
    if (io_pos != io_n) {
        snprintf(msg, sizeof msg, "hardware accesses: native %d, interp %d;", io_n, io_pos);
        return msg;
    }
    return NULL;
}

static void log_ram(uint32_t a, int size)
{
    for (int k = 0; k < size; k++) {
        uint16_t o = (uint16_t)((a & 0xFFFF) + k);
        if (phase == 1 && nat_n < RAM_MAX) { nat_ram[nat_n].addr = o; nat_ram[nat_n++].old = g_ram[o]; }
        if (phase == 2) {
            if (ref_gen[o] != gen) { ref_gen[o] = gen; ref_first[o] = g_ram[o]; }
            if (ref_n < RAM_MAX) { ref_ram[ref_n].addr = o; ref_ram[ref_n++].old = g_ram[o]; }
        }
    }
}

static uint32_t io_read(uint32_t a, int size)
{
    if (phase == 1) {
        uint32_t v = size == 1 ? bus_read8(a) : size == 2 ? bus_read16(a)
                   : ((uint32_t)bus_read16(a) << 16) | bus_read16(a + 2);
        if (io_n < IO_MAX) io_log[io_n++] = (IoRec){a & 0xFFFFFF, (uint8_t)size, 0, v, mx_get_int_level()};
        return v;
    }
    if (io_pos < io_n && io_log[io_pos].addr == (a & 0xFFFFFF) && io_log[io_pos].size == size && !io_log[io_pos].write)
        return io_log[io_pos++].val;
    if (!io_err[0])
        snprintf(io_err, sizeof io_err, "hardware read %06X.%d #%d not done by native;", a & 0xFFFFFF, size, io_pos);
    return 0;
}

static void io_write(uint32_t a, int size, uint32_t v)
{
    if (phase == 1) {
        if (size == 1) bus_write8(a, (uint8_t)v);
        else if (size == 2) bus_write16(a, (uint16_t)v);
        else { bus_write16(a, (uint16_t)(v >> 16)); bus_write16(a + 2, (uint16_t)v); }
        if (io_n < IO_MAX) io_log[io_n++] = (IoRec){a & 0xFFFFFF, (uint8_t)size, 1, v, mx_get_int_level()};
        return;
    }
    if (io_pos < io_n && io_log[io_pos].addr == (a & 0xFFFFFF) && io_log[io_pos].size == size
        && io_log[io_pos].write == 1 && io_log[io_pos].val == v) { mx_set_int_level(io_log[io_pos++].irq_after); return; }
    if (!io_err[0])
        snprintf(io_err, sizeof io_err, "hardware write %06X.%d = %X #%d differs from native;", a & 0xFFFFFF, size, v, io_pos);
}

int shadow_phase(void) { return phase; }

/* Interrupt acknowledge during a shadow check: recorded in phase 1 (after the VDP has
 * cleared the pending interrupt), replayed in phase 2 without touching the VDP again. */
void shadow_log_ack(int level)
{
    if (phase == 1 && io_n < IO_MAX) io_log[io_n++] = (IoRec){0, 0, 2, (uint32_t)level, mx_get_int_level()};
}

void shadow_replay_ack(int level)
{
    if (io_pos < io_n && io_log[io_pos].write == 2 && io_log[io_pos].val == (uint32_t)level) {
        mx_set_int_level(io_log[io_pos++].irq_after);
        return;
    }
    if (!io_err[0])
        snprintf(io_err, sizeof io_err, "interrupt %d taken by interp but not native #%d;", level, io_pos);
}

static inline int direct(uint32_t a)
{
    a &= 0xFFFFFF;
    return a < 0x400000 || a >= 0xE00000;
}

/* ---------------------------------------------------------------- Musashi callbacks */
unsigned int m68k_read_memory_8(unsigned int a)
{
    return (!phase || direct(a)) ? bus_read8(a) : io_read(a, 1);
}
unsigned int m68k_read_memory_16(unsigned int a)
{
    return (!phase || direct(a)) ? bus_read16(a) : io_read(a, 2);
}
unsigned int m68k_read_memory_32(unsigned int a)
{
    if (phase && !direct(a)) return io_read(a, 4);
    return ((unsigned)bus_read16(a) << 16) | bus_read16(a + 2);
}
void m68k_write_memory_8(unsigned int a, unsigned int v)
{
    if (phase && (a & 0xFFFFFF) >= 0xE00000) log_ram(a, 1);
    if (phase && !direct(a)) { io_write(a, 1, v & 0xFF); return; }
    bus_write8(a, (uint8_t)v);
}
void m68k_write_memory_16(unsigned int a, unsigned int v)
{
    if (phase && (a & 0xFFFFFF) >= 0xE00000) log_ram(a & ~1u, 2);
    if (phase && !direct(a)) { io_write(a, 2, v & 0xFFFF); return; }
    bus_write16(a, (uint16_t)v);
}
void m68k_write_memory_32(unsigned int a, unsigned int v)
{
    if (phase && (a & 0xFFFFFF) >= 0xE00000) { log_ram(a & ~1u, 2); log_ram((a + 2) & ~1u, 2); }
    if (phase && !direct(a)) { io_write(a, 4, v); return; }
    bus_write16(a, (uint16_t)(v >> 16));
    bus_write16(a + 2, (uint16_t)v);
}

/* The disassembler must not cause side effects: ROM and RAM only. */
static uint8_t peek8(uint32_t a)
{
    a &= 0xFFFFFF;
    if (a < g_rom_size) return g_rom[a];
    if (a >= 0xE00000) return g_ram[a & 0xFFFF];
    return 0;
}
unsigned int m68k_read_disassembler_8(unsigned int a)  { return peek8(a); }
unsigned int m68k_read_disassembler_16(unsigned int a) { return (unsigned)peek8(a) << 8 | peek8(a + 1); }
unsigned int m68k_read_disassembler_32(unsigned int a)
{
    return (unsigned)m68k_read_disassembler_16(a) << 16 | m68k_read_disassembler_16(a + 2);
}
