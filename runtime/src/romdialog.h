/* Windows: ask for the ROM with a file dialog the first time (romdialog.c). */
#ifndef ROMDIALOG_H
#define ROMDIALOG_H
#include <stdint.h>

/* Show an Open dialog until the user picks a file whose CRC32 is crc (or cancels).
 * The ROM is copied to dest, so later launches find it there.
 * Returns 1 if dest now holds the ROM, 0 if cancelled or the copy failed. */
int rom_dialog_choose(const char *dest, uint32_t crc);

#endif
