/* On-screen touch controls and the touch menu (touch.c). */
#ifndef TOUCH_H
#define TOUCH_H
#include <stdint.h>
#include <SDL.h>

void    touch_event(const SDL_Event *e);           /* fingers, plus controller use (for "auto") */
uint8_t touch_pad(void);                           /* Genesis pad bits from the on-screen controls */
int     touch_rewind_held(void);
int     touch_menu_open(void);
void    touch_menu_toggle(void);
int     touch_take_action(void);                   /* ACT_* chosen in the menu, or ACT_NONE */
void    touch_draw(SDL_Renderer *ren, int ow, int oh);   /* after the picture, before present */
void    touch_force_visible(int on);               /* testing on a PC: show the controls */
void    touch_test_events(unsigned shown);         /* test hook TOUCH_SCRIPT */

#endif
