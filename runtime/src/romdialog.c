/* Windows: ask for the ROM with a file dialog the first time (romdialog.h). */
#if defined(_WIN32) && !defined(__ANDROID__)
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <commdlg.h>
#include <stdio.h>
#include <stdlib.h>
#include "romdialog.h"

uint32_t crc32_buf(uint32_t crc, const uint8_t *p, size_t n);

static int ask(const wchar_t *text, UINT type)
{
    return MessageBoxW(NULL, text, L"Paper Boi", type | MB_SETFOREGROUND);
}

int rom_dialog_choose(const char *dest, uint32_t crc)
{
    static uint8_t buf[4 << 20];
    for (;;) {
        wchar_t file[MAX_PATH * 4] = L"";
        OPENFILENAMEW ofn = { 0 };
        ofn.lStructSize = sizeof ofn;
        ofn.lpstrFilter = L"Genesis ROM (*.md, *.bin, *.gen, *.smd)\0*.md;*.bin;*.gen;*.smd\0All files\0*.*\0";
        ofn.lpstrFile = file;
        ofn.nMaxFile = sizeof file / sizeof file[0];
        ofn.lpstrTitle = L"Choose your Paperboy (USA, Europe) Sega Genesis ROM";
        ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_HIDEREADONLY | OFN_NOCHANGEDIR;
        if (!GetOpenFileNameW(&ofn)) return 0;              /* cancelled */

        FILE *f = _wfopen(file, L"rb");
        size_t got = f ? fread(buf, 1, sizeof buf, f) : 0;
        if (f) fclose(f);
        if (got >= 4 && buf[0] == 'P' && buf[1] == 'K' && buf[2] == 3 && buf[3] == 4) {
            if (ask(L"That file is a zip. Please unzip it first, then choose the ROM file inside.",
                    MB_OKCANCEL | MB_ICONINFORMATION) != IDOK) return 0;
            continue;
        }
        if (got == 0 || got >= sizeof buf || crc32_buf(0, buf, got) != crc) {
            if (ask(L"That file isn't the Paperboy (USA, Europe) Sega Genesis ROM.\n\nChoose another file?",
                    MB_OKCANCEL | MB_ICONWARNING) != IDOK) return 0;
            continue;
        }
        FILE *o = fopen(dest, "wb");                        /* keep a copy next to the exe */
        int ok = o && fwrite(buf, 1, got, o) == got;
        if (o && fclose(o)) ok = 0;
        if (!ok) {
            remove(dest);
            ask(L"The ROM is right, but it couldn't be copied into the game's folder. "
                L"Move the game to a folder you can write to (such as Documents) and try again.",
                MB_OK | MB_ICONERROR);
            return 0;
        }
        return 1;
    }
}
#endif
