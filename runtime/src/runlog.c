/* Runtime log: which instructions really ran, and where computed jumps/calls really went.
 *
 * Musashi calls runlog_insn(pc) before every instruction. We keep:
 *   - a bitmap of ROM instruction starts that ran, and a set of RAM addresses that ran
 *   - for every jmp/jsr (opcode 4E80-4EFF), the set of addresses it led to
 *   - the interrupt handlers entered and the address each interrupted
 * On exit the log is written to build/runlogs/run_<time>.json (one file per session, so
 * no play session is lost); tools/runlog.py merges them into notes/observed.toml.
 */
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "genesis.h"

#define ROM_LIMIT 0x80000

static uint8_t ran_rom[ROM_LIMIT / 2];       /* 1 per word address */
static uint8_t ran_ram[0x10000 / 2];

typedef struct { uint32_t src, dst; } Edge;
static Edge  *edges;
static size_t nedges, cap_edges;

static uint32_t prev_pc = 0xFFFFFFFF;
static uint16_t prev_op;
static int      irq_taken;                    /* an interrupt happened between two instructions */
static int      enabled = 1;
static uint64_t instructions;

static void add_edge(uint32_t s, uint32_t d)
{
    for (size_t i = 0; i < nedges; i++)        /* few distinct jmp/jsr sites: linear is fine */
        if (edges[i].src == s && edges[i].dst == d) return;
    if (nedges == cap_edges) {
        cap_edges = cap_edges ? cap_edges * 2 : 256;
        edges = realloc(edges, cap_edges * sizeof *edges);
    }
    edges[nedges].src = s;
    edges[nedges].dst = d;
    nedges++;
}

void runlog_irq(void)
{
    irq_taken = 1;
}

void runlog_insn(unsigned int pc)
{
    if (g_ws_sandbox) { ws_sandbox_insn(pc); return; }   /* widescreen sandbox: not the real game */
    ws_check(pc);
    if (!enabled) return;
    pc &= 0xFFFFFF;
    instructions++;
    if (pc < ROM_LIMIT) ran_rom[pc >> 1] = 1;
    else if (pc >= 0xFF0000) ran_ram[(pc & 0xFFFF) >> 1] = 1;
    if (irq_taken) {
        irq_taken = 0;
        if (prev_pc != 0xFFFFFFFF) add_edge(0x1000000 | prev_pc, pc);   /* "interrupted at" marker */
    } else if (prev_pc != 0xFFFFFFFF && (prev_op & 0xFF80) == 0x4E80) {
        add_edge(prev_pc, pc);                                        /* jmp / jsr target */
    }
    prev_pc = pc;
    prev_op = bus_read16(pc);                  /* ROM/RAM read: no side effects there */
}

void runlog_write(const char *dir, int frames)
{
    if (!enabled || !instructions) return;
    char path[512];
    time_t t = time(NULL);
    struct tm *lt = localtime(&t);
    snprintf(path, sizeof path, "%s/run_%04d%02d%02d_%02d%02d%02d.json", dir,
             lt->tm_year + 1900, lt->tm_mon + 1, lt->tm_mday, lt->tm_hour, lt->tm_min, lt->tm_sec);
    FILE *f = fopen(path, "w");
    if (!f) { fprintf(stderr, "runlog: cannot write %s\n", path); return; }
    fprintf(f, "{\n \"rom_crc32\": \"0A44819B\",\n \"frames\": %d,\n \"instructions\": %llu,\n",
            frames, (unsigned long long)instructions);
    /* ROM: runs of executed word addresses as [start, end) pairs */
    fprintf(f, " \"rom_ran\": [");
    int first = 1;
    for (uint32_t w = 0; w < ROM_LIMIT / 2; w++) {
        if (!ran_rom[w]) continue;
        uint32_t s = w;
        while (w < ROM_LIMIT / 2 && ran_rom[w]) w++;
        fprintf(f, "%s[\"%06X\",\"%06X\"]", first ? "" : ",", s * 2, w * 2);
        first = 0;
    }
    fprintf(f, "],\n \"ram_ran\": [");
    first = 1;
    for (uint32_t w = 0; w < 0x8000; w++)
        if (ran_ram[w]) { fprintf(f, "%s\"%06X\"", first ? "" : ",", 0xFF0000 + w * 2); first = 0; }
    fprintf(f, "],\n \"jumps\": [");
    first = 1;
    for (size_t i = 0; i < nedges; i++)
        if (!(edges[i].src & 0x1000000)) {
            fprintf(f, "%s[\"%06X\",\"%06X\"]", first ? "" : ",", edges[i].src, edges[i].dst);
            first = 0;
        }
    fprintf(f, "],\n \"interrupts\": [");
    first = 1;
    for (size_t i = 0; i < nedges; i++)
        if (edges[i].src & 0x1000000) {
            fprintf(f, "%s[\"%06X\",\"%06X\"]", first ? "" : ",", edges[i].src & 0xFFFFFF, edges[i].dst);
            first = 0;
        }
    fprintf(f, "]\n}\n");
    fclose(f);
    fprintf(stderr, "runtime log written to %s\n", path);
}

void runlog_disable(void)
{
    enabled = 0;
}
