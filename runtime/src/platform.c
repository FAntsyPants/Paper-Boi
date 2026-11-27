/* Where the runtime keeps its files, per platform. Paths use '/', which Windows accepts too. */
#include <stdio.h>
#include <string.h>
#include <SDL.h>
#include "platform.h"

#ifdef _WIN32
#include <direct.h>
#else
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
    app_path(out, n, "Paperboy (USA, Europe).md");               /* copied there with adb */
#else
    app_path(out, n, "../rom/Paperboy (USA, Europe).md");        /* build/../rom */
#endif
}
