/* Where the runtime keeps its files, per platform. Paths use '/', which Windows accepts too. */
#include <stdio.h>
#include <string.h>
#include <SDL.h>
#include "platform.h"

#include <stdlib.h>
#include "genesis.h"
#ifdef _WIN32
#include <direct.h>
#include <io.h>
#else
#include <dirent.h>
#include <sys/stat.h>
#include <sys/types.h>
#endif

static char dir[1024];

const char *app_dir(void)
{
    if (dir[0]) return dir;
#ifdef __ANDROID__
    const char *ext = SDL_AndroidGetExternalStoragePath();       /* .../Android/data/<app>/files */
    if (!ext) ext = SDL_AndroidGetInternalStoragePath();
    snprintf(dir, sizeof dir, "%s/", ext ? ext : ".");
#else
    char *base = SDL_GetBasePath();
    snprintf(dir, sizeof dir, "%s", base ? base : "./");
    SDL_free(base);
#endif
    return dir;
}

void app_path(char *out, size_t n, const char *name)
{
    snprintf(out, n, "%s%s", app_dir(), name);
}

void make_dir(const char *path)
{
#ifdef _WIN32
    _mkdir(path);
#else
    mkdir(path, 0770);
#endif
}

void default_rom_path(char *out, size_t n)
{
#ifdef __ANDROID__
    app_path(out, n, "Paperboy (USA, Europe).md");               /* the ROM picker copies it there */
#else
    app_path(out, n, "Paperboy (USA, Europe).md");               /* next to the exe (downloads) */
    FILE *f = fopen(out, "rb");
    if (f) { fclose(f); return; }
    app_path(out, n, "../rom/Paperboy (USA, Europe).md");        /* build/../rom (source checkout) */
#endif
}

static int has_rom_ext(const char *name)
{
    const char *dot = strrchr(name, '.');
    if (!dot) return 0;
    char e[8] = "";
    for (int i = 0; i < 7 && dot[i + 1]; i++) e[i] = (char)(dot[i + 1] | 0x20);    /* lower case */
    return !strcmp(e, "md") || !strcmp(e, "bin") || !strcmp(e, "gen") || !strcmp(e, "smd");
}

static int file_crc_is(const char *path, uint32_t crc)
{
    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    static uint8_t buf[4 << 20];
    size_t got = fread(buf, 1, sizeof buf, f);
    fclose(f);
    return got > 0 && got < sizeof buf && crc32_buf(0, buf, got) == crc;
}

int find_rom_near_exe(char *out, size_t n, uint32_t crc)
{
#if defined(__ANDROID__)
    (void)out; (void)n; (void)crc;
    return 0;
#elif defined(_WIN32)
    char pattern[1100];
    app_path(pattern, sizeof pattern, "*");
    struct _finddata_t fd;
    intptr_t h = _findfirst(pattern, &fd);
    if (h == -1) return 0;
    int found = 0;
    do {
        if (!(fd.attrib & _A_SUBDIR) && has_rom_ext(fd.name)) {
            app_path(out, n, fd.name);
            if (file_crc_is(out, crc)) { found = 1; break; }
        }
    } while (_findnext(h, &fd) == 0);
    _findclose(h);
    return found;
#else
    DIR *dir = opendir(app_dir());
    if (!dir) return 0;
    struct dirent *e;
    int found = 0;
    while (!found && (e = readdir(dir)))
        if (has_rom_ext(e->d_name)) {
            app_path(out, n, e->d_name);
            found = file_crc_is(out, crc);
        }
    closedir(dir);
    return found;
#endif
}
