/* The game window: fullscreen, scaling modes and the CRT filter.
 *
 * Every shown frame: copy the picture, draw the on-screen text on the copy, upload it, then
 *   1. scale it up by a whole number with sharp pixels into a "prescale" texture,
 *   2. (CRT filter) darken the lower part of every original scan line in that texture,
 *   3. draw the prescale texture into the window:
 *        4:3 SHARP      the shape a TV showed (Genesis pixels are not square), smooth scaling
 *                       from the sharp prescale, so edges stay crisp without uneven pixels
 *        PIXEL PERFECT  square pixels, whole-number scale only, centred
 *        STRETCH        fill the window
 */
#include <stdlib.h>
#include <string.h>
#include <SDL.h>
#include "genesis.h"
#include "display.h"
#include "osd.h"
#include "settings.h"
#include "touch.h"

static SDL_Window   *win;
static SDL_Renderer *ren;
static SDL_Texture  *frame_tex, *pre_tex;
static int           pre_w, pre_h;
static uint32_t      disp[VISIBLE_LINES * SCREEN_W_MAX];

SDL_Window *display_window(void) { return win; }

int display_init(int scale, int win_w, int win_h)
{
#ifdef __ANDROID__
    /* Phones: always full screen, sideways. (SDL treats a resizable window as "any orientation",
     * which overrides the manifest, so say it here.) */
    SDL_SetHint(SDL_HINT_ORIENTATIONS, "LandscapeLeft LandscapeRight");
    win = SDL_CreateWindow("Paperboy", 0, 0, 0, 0, SDL_WINDOW_FULLSCREEN_DESKTOP | SDL_WINDOW_ALLOW_HIGHDPI);
#else
    win = SDL_CreateWindow("Paperboy", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
                           win_w > 0 ? win_w : 320 * scale, win_h > 0 ? win_h : 240 * scale,
                           SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI);
#endif
    if (!win) return -1;
    ren = SDL_CreateRenderer(win, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC |
                                      SDL_RENDERER_TARGETTEXTURE);
    if (!ren) return -1;
    frame_tex = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING,
                                  SCREEN_W_MAX, VISIBLE_LINES);
    SDL_SetTextureScaleMode(frame_tex, SDL_ScaleModeNearest);
    display_set_fullscreen(g_set.fullscreen);
    return 0;
}

void display_set_fullscreen(int on)
{
    g_set.fullscreen = on;
#ifdef __ANDROID__
    (void)on;                                    /* always full screen on a phone */
#else
    SDL_SetWindowFullscreen(win, on ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0);
#endif
}

void display_present(const uint32_t *frame, int w, int h, int stride)
{
    for (int y = 0; y < h; y++)
        memcpy(&disp[y * SCREEN_W_MAX], &frame[y * stride], (size_t)w * 4);
    osd_draw(disp, w, h, SCREEN_W_MAX);
    SDL_Rect src = {0, 0, w, h};
    SDL_UpdateTexture(frame_tex, &src, disp, SCREEN_W_MAX * 4);

    int ow, oh;
    SDL_GetRendererOutputSize(ren, &ow, &oh);
    /* A full-width picture (256 or 320) filled a 4:3 TV; widescreen keeps the same pixel shape. */
    double aspect = 4.0 / 3.0 * w / (w == 256 ? 256.0 : 320.0);
    SDL_Rect dst;
    int k;
    if (g_set.scale_mode == SCALE_PIXEL_PERFECT) {
        k = ow / w < oh / h ? ow / w : oh / h;
        if (k < 1) k = 1;
        dst = (SDL_Rect){(ow - w * k) / 2, (oh - h * k) / 2, w * k, h * k};
    } else {
        if (g_set.scale_mode == SCALE_STRETCH) {
            dst = (SDL_Rect){0, 0, ow, oh};
        } else {
            int dh = oh, dw = (int)(dh * aspect + 0.5);
            if (dw > ow) { dw = ow; dh = (int)(dw / aspect + 0.5); }
            dst = (SDL_Rect){(ow - dw) / 2, (oh - dh) / 2, dw, dh};
        }
        k = (dst.h + h - 1) / h;           /* round up, then scale down smoothly: crisp */
        if (k > 8) k = 8;
        if (k < 1) k = 1;
    }
    if (g_set.crt && k < 3) k = 3;         /* scanlines need a few rows per line */

    if (!pre_tex || pre_w != w * k || pre_h != h * k) {
        if (pre_tex) SDL_DestroyTexture(pre_tex);
        pre_w = w * k;
        pre_h = h * k;
        pre_tex = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_TARGET, pre_w, pre_h);
    }
    SDL_SetTextureScaleMode(pre_tex, g_set.scale_mode == SCALE_PIXEL_PERFECT && !g_set.crt
                                         ? SDL_ScaleModeNearest : SDL_ScaleModeLinear);
    SDL_SetRenderTarget(ren, pre_tex);
    SDL_RenderCopy(ren, frame_tex, &src, NULL);
    if (g_set.crt) {
        int dark = k / 3 > 0 ? k / 3 : 1;   /* bottom third of each original line */
        SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND);
        SDL_SetRenderDrawColor(ren, 0, 0, 0, 150);
        for (int y = 0; y < h; y++) {
            SDL_Rect r = {0, y * k + k - dark, pre_w, dark};
            SDL_RenderFillRect(ren, &r);
        }
    }
    SDL_SetRenderTarget(ren, NULL);
    SDL_SetRenderDrawColor(ren, 0, 0, 0, 255);
    SDL_RenderClear(ren);
    SDL_RenderCopy(ren, pre_tex, NULL, &dst);
    touch_draw(ren, ow, oh);                     /* on-screen controls / touch menu, full resolution */
    display_test_shot(ow, oh);
    SDL_RenderPresent(ren);
}

/* Test hook: DISPLAY_SHOT=N:FILE.png saves the finished window picture at shown frame N. */
void display_test_shot(int ow, int oh)
{
    static int count = -1, target = -1;
    static char file[512];
    if (target < 0) {
        const char *e = getenv("DISPLAY_SHOT");
        const char *c = e ? strchr(e, ':') : NULL;
        target = c ? atoi(e) : 1 << 30;
        if (c) snprintf(file, sizeof file, "%s", c + 1);
    }
    if (++count != target) return;
    uint32_t *pix = malloc((size_t)ow * oh * 4);
    if (pix && SDL_RenderReadPixels(ren, NULL, SDL_PIXELFORMAT_ARGB8888, pix, ow * 4) == 0)
        png_write(file, pix, ow, oh, ow);
    free(pix);
}

void display_shutdown(void)
{
    if (pre_tex) SDL_DestroyTexture(pre_tex);
    if (frame_tex) SDL_DestroyTexture(frame_tex);
    if (ren) SDL_DestroyRenderer(ren);
    if (win) SDL_DestroyWindow(win);
}
