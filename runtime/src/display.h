/* The game window (display.c). */
#ifndef DISPLAY_H
#define DISPLAY_H
#include <stdint.h>
#include <SDL.h>

int         display_init(int scale);
void        display_set_fullscreen(int on);
void        display_present(const uint32_t *frame, int w, int h, int stride);
SDL_Window *display_window(void);
void        display_shutdown(void);
void        display_test_shot(int ow, int oh);

#endif
