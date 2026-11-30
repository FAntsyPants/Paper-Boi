/* Live controls (input.c). */
#ifndef INPUT_H
#define INPUT_H
#include <stdint.h>
#include <SDL.h>

void    input_init(void);
void    input_handle_event(const SDL_Event *e);
uint8_t input_poll(void);                 /* Genesis pad bits for this frame */
void    input_game_read_pad(void);        /* the game read the pad: taps have been seen */
void    input_tap_from_script(uint8_t fresh);   /* testing: scripted fresh presses */
uint8_t input_tap_latched(void);
int     input_rewind_held(void);
void    input_start_remap(void);
int     input_remapping(void);
void    input_frame_tick(void);
void    input_hold_until_release(void);   /* menu closed: ignore controls until all let go */
int     input_button_bound(int button);   /* a controller button is used by a binding */
void    input_test_events(unsigned shown);  /* test hook PAD_SCRIPT (virtual controller) */

#endif
