/* The game window (display.c). */
#ifndef DISPLAY_H
#define DISPLAY_H
#include <stdint.h>
#include <SDL.h>

int         display_init(int scale, int win_w, int win_h);   /* win_w/h > 0: exact window size */
void        display_set_fullscreen(int on);
void        display_present(const uint32_t *frame, int w, int h, int stride);
SDL_Window *display_window(void);
void        display_shutdown(void);
void        display_test_shot(int ow, int oh);

#endif
