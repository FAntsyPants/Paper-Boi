/* Player settings and control bindings, saved in build\settings.ini as readable names. */
#ifndef SETTINGS_H
#define SETTINGS_H
#include <stdint.h>

enum {
    B_UP, B_DOWN, B_LEFT, B_RIGHT, B_A, B_B, B_C, B_START,
    B_ACCEL,          /* accelerate = Genesis Up (meant for a trigger or button) */
    B_BRAKE,          /* brake      = Genesis Down */
    B_REWIND,         /* hold to rewind (not a Genesis button) */
    B_COUNT
};

/* Controller "buttons" for the analog triggers (SDL treats them as axes). */
#define PADBTN_LEFT_TRIGGER  100
#define PADBTN_RIGHT_TRIGGER 101
#define PADBTN_NONE          (-1)

enum { SCALE_43_SHARP, SCALE_PIXEL_PERFECT, SCALE_STRETCH, SCALE_MODES };

typedef struct {
    int tap_assist;          /* hold quick taps until the game has read the controller */
    int scale_mode;          /* SCALE_* */
    int fullscreen;
    int crt;                 /* scanline filter */
    int widescreen;          /* 0 off, 1 wider picture, 2 wider picture with soft (faded) sides */
    int slot;                /* save-state slot 1-9 */
    int analog_steer;        /* left stick steers (proportional) */
    int touch_mode;          /* on-screen touch controls: 0 auto, 1 always, 2 off */
    int key[B_COUNT];        /* SDL_Scancode, 0 = none */
    int button[B_COUNT];     /* SDL_GameControllerButton, PADBTN_*_TRIGGER or PADBTN_NONE */
} Settings;

extern Settings            g_set;
extern const char *const   g_bind_label[B_COUNT];   /* "UP", "ACCELERATE", ... */
extern const uint8_t       g_bind_pad[B_COUNT];     /* Genesis pad bit, 0 for rewind */

void        settings_defaults(void);
void        settings_use_file(const char *path);   /* testing: use another settings file */
void        settings_load(void);      /* from settings.ini next to the exe (missing = defaults) */
void        settings_save(void);
const char *settings_key_name(int scancode);
const char *settings_button_name(int button);

#endif
