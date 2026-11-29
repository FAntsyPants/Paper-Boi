/* Where the runtime keeps its files, per platform (platform.c). */
#ifndef PLATFORM_H
#define PLATFORM_H
#include <stddef.h>
#include <stdint.h>

/* The folder for settings, states, recordings and logs, ending in '/'.
 *   Windows: the folder of paperboy.exe (build\)
 *   Android: the app's own storage folder, /sdcard/Android/data/<app>/files/
 *            (reachable over USB with adb; the ROM goes there too) */
const char *app_dir(void);

/* app_dir() + name, into out */
void        app_path(char *out, size_t n, const char *name);

/* Create a folder (no error if it exists). */
void        make_dir(const char *path);

/* Default ROM location. */
void        default_rom_path(char *out, size_t n);

/* Look in the exe's folder for a ROM file (.md .bin .gen .smd, any name) whose CRC32 is crc.
 * Returns 1 and the path in out if found. (Windows/desktop; downloads put the ROM there.) */
int         find_rom_near_exe(char *out, size_t n, uint32_t crc);

#endif
