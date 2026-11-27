/* Compare instruction lengths from tools/m68k.py with Musashi's disassembler.
 * Usage: dasmcheck ROM < list     (list: one "ADDR LENGTH" pair per line, hex address, decimal length)
 * Prints each disagreement and a summary; exit code 1 if any.
 */
#include <stdio.h>
#include <stdlib.h>
#include "m68k.h"

static unsigned char rom[0x400000];
static unsigned rom_size;

static unsigned rd8(unsigned a) { a &= 0xFFFFFF; return a < rom_size ? rom[a] : 0; }
unsigned int m68k_read_disassembler_8(unsigned int a) { return rd8(a); }
unsigned int m68k_read_disassembler_16(unsigned int a) { return rd8(a) << 8 | rd8(a + 1); }
unsigned int m68k_read_disassembler_32(unsigned int a)
{
    return m68k_read_disassembler_16(a) << 16 | m68k_read_disassembler_16(a + 2);
}
/* The CPU core is linked in too, so it needs memory callbacks even though they are unused here. */
unsigned int m68k_read_memory_8(unsigned int a) { return rd8(a); }
unsigned int m68k_read_memory_16(unsigned int a) { return m68k_read_disassembler_16(a); }
unsigned int m68k_read_memory_32(unsigned int a) { return m68k_read_disassembler_32(a); }
void m68k_write_memory_8(unsigned int a, unsigned int v) {}
void m68k_write_memory_16(unsigned int a, unsigned int v) {}
void m68k_write_memory_32(unsigned int a, unsigned int v) {}
void runlog_insn(unsigned int pc) {}          /* the CPU core's instruction hook (unused here) */

int main(int argc, char **argv)
{
    if (argc < 2) { fprintf(stderr, "usage: dasmcheck ROM < list\n"); return 2; }
    FILE *f = fopen(argv[1], "rb");
    if (!f) { perror(argv[1]); return 2; }
    rom_size = (unsigned)fread(rom, 1, sizeof rom, f);
    fclose(f);
    unsigned addr, len, n = 0, bad = 0;
    char text[256];
    while (scanf("%x %u", &addr, &len) == 2) {
        unsigned m = m68k_disassemble(text, addr, M68K_CPU_TYPE_68000);
        n++;
        if (m != len) {
            bad++;
            if (bad <= 50) printf("%06X  python %u  musashi %u  (%s)\n", addr, len, m, text);
        }
    }
    printf("checked %u instructions, %u length disagreements\n", n, bad);
    return bad ? 1 : 0;
}
