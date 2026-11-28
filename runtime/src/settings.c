/* Player settings, stored as "name=value" lines in build\settings.ini next to the exe.
 * Bindings use SDL's own key and button names (e.g. "key.accelerate=Left Shift",
 * "button.accelerate=righttrigger"), so the file can also be edited by hand. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <SDL.h>
#include "genesis.h"
#include "settings.h"
#include "platform.h"

Settings g_set;
static char path[1024];

const char *const g_bind_label[B_COUNT] = {
    "UP", "DOWN", "LEFT", "RIGHT", "A", "B", "C", "START", "ACCELERATE", "BRAKE", "REWIND (HOLD)"
};
const uint8_t g_bind_pad[B_COUNT] = {
    PAD_U, PAD_D, PAD_L, PAD_R, PAD_A, PAD_B, PAD_C, PAD_S, PAD_U, PAD_D, 0
};
static const char *const ids[B_COUNT] = {
    "up", "down", "left", "right", "a", "b", "c", "start", "accelerate", "brake", "rewind"
};

void settings_defaults(void)
{
    static const int keys[B_COUNT] = {
        SDL_SCANCODE_UP, SDL_SCANCODE_DOWN, SDL_SCANCODE_LEFT, SDL_SCANCODE_RIGHT,
        SDL_SCANCODE_Z, SDL_SCANCODE_X, SDL_SCANCODE_C, SDL_SCANCODE_RETURN,
        SDL_SCANCODE_LSHIFT, SDL_SCANCODE_LCTRL, SDL_SCANCODE_BACKSPACE
    };
    static const int buttons[B_COUNT] = {
        SDL_CONTROLLER_BUTTON_DPAD_UP, SDL_CONTROLLER_BUTTON_DPAD_DOWN,
        SDL_CONTROLLER_BUTTON_DPAD_LEFT, SDL_CONTROLLER_BUTTON_DPAD_RIGHT,
        SDL_CONTROLLER_BUTTON_A, SDL_CONTROLLER_BUTTON_B, SDL_CONTROLLER_BUTTON_X,
        SDL_CONTROLLER_BUTTON_START, PADBTN_RIGHT_TRIGGER, PADBTN_LEFT_TRIGGER,
        SDL_CONTROLLER_BUTTON_LEFTSHOULDER
    };
    memset(&g_set, 0, sizeof g_set);
    g_set.tap_assist = 1;
    g_set.scale_mode = SCALE_43_SHARP;
    g_set.slot = 1;
    g_set.analog_steer = 1;
    for (int b = 0; b < B_COUNT; b++) { g_set.key[b] = keys[b]; g_set.button[b] = buttons[b]; }
}

const char *settings_key_name(int scancode)
{
    if (!scancode) return "none";
    const char *n = SDL_GetScancodeName((SDL_Scancode)scancode);
    return n && *n ? n : "?";
}

const char *settings_button_name(int button)
{
    if (button == PADBTN_LEFT_TRIGGER) return "lefttrigger";
    if (button == PADBTN_RIGHT_TRIGGER) return "righttrigger";
    if (button < 0) return "none";
    const char *n = SDL_GameControllerGetStringForButton((SDL_GameControllerButton)button);
    return n ? n : "none";
}

static int parse_button(const char *v)
{
    if (!strcmp(v, "lefttrigger")) return PADBTN_LEFT_TRIGGER;
    if (!strcmp(v, "righttrigger")) return PADBTN_RIGHT_TRIGGER;
    if (!strcmp(v, "none")) return PADBTN_NONE;
    SDL_GameControllerButton b = SDL_GameControllerGetButtonFromString(v);
    return b == SDL_CONTROLLER_BUTTON_INVALID ? PADBTN_NONE : (int)b;
}

void settings_use_file(const char *p)
{
    snprintf(path, sizeof path, "%s", p);
}

void settings_load(void)
{
    settings_defaults();
    if (!path[0]) app_path(path, sizeof path, "settings.ini");
    FILE *f = fopen(path, "r");
    if (!f) return;
    char line[256];
    while (fgets(line, sizeof line, f)) {
        line[strcspn(line, "\r\n")] = 0;
        char *eq = strchr(line, '=');
        if (!eq) continue;
        *eq = 0;
        const char *k = line, *v = eq + 1;
        if (!strcmp(k, "tap_assist")) g_set.tap_assist = atoi(v) != 0;
        else if (!strcmp(k, "scale_mode")) g_set.scale_mode = atoi(v) % SCALE_MODES;
        else if (!strcmp(k, "fullscreen")) g_set.fullscreen = atoi(v) != 0;
        else if (!strcmp(k, "crt")) g_set.crt = atoi(v) != 0;
        else if (!strcmp(k, "widescreen")) { int w = atoi(v); g_set.widescreen = w < 0 ? 0 : w > 2 ? 2 : w; }
        else if (!strcmp(k, "slot")) { int s = atoi(v); g_set.slot = s >= 1 && s <= 9 ? s : 1; }
        else if (!strcmp(k, "analog_steer")) g_set.analog_steer = atoi(v) != 0;
        else if (!strcmp(k, "touch_mode")) { int t = atoi(v); g_set.touch_mode = t < 0 || t > 2 ? 0 : t; }
        else for (int b = 0; b < B_COUNT; b++) {
            char name[64];
            snprintf(name, sizeof name, "key.%s", ids[b]);
            if (!strcmp(k, name)) g_set.key[b] = strcmp(v, "none") ? (int)SDL_GetScancodeFromName(v) : 0;
            snprintf(name, sizeof name, "button.%s", ids[b]);
            if (!strcmp(k, name)) g_set.button[b] = parse_button(v);
        }
    }
    fclose(f);
}

void settings_save(void)
{
    FILE *f = fopen(path, "w");
    if (!f) return;
    fprintf(f, "tap_assist=%d\nscale_mode=%d\nfullscreen=%d\ncrt=%d\nwidescreen=%d\nslot=%d\nanalog_steer=%d\ntouch_mode=%d\n",
            g_set.tap_assist, g_set.scale_mode, g_set.fullscreen, g_set.crt, g_set.widescreen, g_set.slot,
            g_set.analog_steer, g_set.touch_mode);
    for (int b = 0; b < B_COUNT; b++) {
        fprintf(f, "key.%s=%s\n", ids[b], settings_key_name(g_set.key[b]));
        fprintf(f, "button.%s=%s\n", ids[b], settings_button_name(g_set.button[b]));
    }
    fclose(f);
}
