/* Live controls: keyboard and game controller, through the bindings in settings.c.
 *
 *  - Analog steering: the left stick steers in proportion to how far it is pushed. The game
 *    only knows "left" or "right", so a half push presses the direction about half the frames
 *    (smooth, finer turns). Pushing the stick well up or down still means speed up / slow down.
 *  - Accelerate / Brake: extra bindings for Genesis Up / Down, by default the right / left
 *    trigger, so you can hold speed with a finger and steer with the stick.
 *  - Tap assist: a fresh press stays pressed until the game has read the controller once.
 *  - Remapping (F10): asks for each binding in turn; Tab skips, Esc cancels.
 */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <SDL.h>
#include "genesis.h"
#include "input.h"
#include "osd.h"
#include "settings.h"

static SDL_GameController *pad;
static SDL_JoystickID      pad_id = -1;
static uint8_t             tap_latched;
static double              steer_acc;
static int                 steer_dir;
static int                 trig_prev[2];
static int                 remap_index = -1;
static int                 remap_cooldown;
static Settings            remap_backup;

static void open_first_pad(void)
{
    for (int i = 0; i < SDL_NumJoysticks(); i++)
        if (SDL_IsGameController(i)) {
            pad = SDL_GameControllerOpen(i);
            if (pad) {
                pad_id = SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(pad));
                osd_message("CONTROLLER: %s", SDL_GameControllerName(pad) ? SDL_GameControllerName(pad) : "?");
                return;
            }
        }
}

void input_init(void)
{
    open_first_pad();
}

static int trigger_down(int which)
{
    SDL_GameControllerAxis ax = which == PADBTN_LEFT_TRIGGER ? SDL_CONTROLLER_AXIS_TRIGGERLEFT
                                                             : SDL_CONTROLLER_AXIS_TRIGGERRIGHT;
    return pad && SDL_GameControllerGetAxis(pad, ax) > 16000;
}

static int button_down(int b)
{
    if (!pad || b == PADBTN_NONE) return 0;
    if (b == PADBTN_LEFT_TRIGGER || b == PADBTN_RIGHT_TRIGGER) return trigger_down(b);
    return SDL_GameControllerGetButton(pad, (SDL_GameControllerButton)b);
}

static int bind_down(int i)
{
    const Uint8 *k = SDL_GetKeyboardState(NULL);
    if (g_set.key[i] && k[g_set.key[i]] && !(SDL_GetModState() & KMOD_ALT)) return 1;
    return button_down(g_set.button[i]);
}

/* ---------------------------------------------------------------- remapping */
static void remap_show(void)
{
    char l1[96];
    snprintf(l1, sizeof l1, "PRESS KEY OR BUTTON FOR %s", g_bind_label[remap_index]);
    osd_prompt(l1, "TAB = SKIP   ESC = CANCEL");
}

static void remap_next(void)
{
    remap_cooldown = 12;
    if (++remap_index >= B_COUNT) {
        remap_index = -1;
        osd_prompt("", "");
        settings_save();
        osd_message("CONTROLS SAVED");
        return;
    }
    remap_show();
}

void input_start_remap(void)
{
    remap_backup = g_set;
    remap_index = 0;
    remap_cooldown = 12;
    remap_show();
}

int input_remapping(void) { return remap_index >= 0; }

void input_frame_tick(void)
{
    if (remap_cooldown > 0) remap_cooldown--;
}

static void remap_event(const SDL_Event *e)
{
    if (e->type == SDL_KEYDOWN && !e->key.repeat) {
        SDL_Scancode s = e->key.keysym.scancode;
        if (s == SDL_SCANCODE_ESCAPE) {
            g_set = remap_backup;
            remap_index = -1;
            osd_prompt("", "");
            osd_message("CONTROLS UNCHANGED");
            return;
        }
        if (remap_cooldown) return;
        if (s == SDL_SCANCODE_TAB) { remap_next(); return; }
        g_set.key[remap_index] = s;
        remap_next();
    } else if (e->type == SDL_CONTROLLERBUTTONDOWN && !remap_cooldown) {
        g_set.button[remap_index] = e->cbutton.button;
        remap_next();
    } else if (e->type == SDL_CONTROLLERAXISMOTION && !remap_cooldown && e->caxis.value > 20000 &&
               (e->caxis.axis == SDL_CONTROLLER_AXIS_TRIGGERLEFT || e->caxis.axis == SDL_CONTROLLER_AXIS_TRIGGERRIGHT)) {
        g_set.button[remap_index] = e->caxis.axis == SDL_CONTROLLER_AXIS_TRIGGERLEFT ? PADBTN_LEFT_TRIGGER
                                                                                    : PADBTN_RIGHT_TRIGGER;
        remap_next();
    }
}

/* ---------------------------------------------------------------- events and polling */
void input_handle_event(const SDL_Event *e)
{
    if (e->type == SDL_CONTROLLERDEVICEADDED && !pad) open_first_pad();
    if (e->type == SDL_CONTROLLERDEVICEREMOVED && e->cdevice.which == pad_id) {
        SDL_GameControllerClose(pad);
        pad = NULL;
        pad_id = -1;
        osd_message("CONTROLLER DISCONNECTED");
        open_first_pad();
    }
    if (input_remapping()) { remap_event(e); return; }
    if (!g_set.tap_assist) return;
    /* fresh presses start a tap (this also catches taps shorter than one frame) */
    for (int i = 0; i < B_REWIND; i++) {
        if (e->type == SDL_KEYDOWN && !e->key.repeat && g_set.key[i] && (int)e->key.keysym.scancode == g_set.key[i]
            && !(e->key.keysym.mod & KMOD_ALT))
            tap_latched |= g_bind_pad[i];
        if (e->type == SDL_CONTROLLERBUTTONDOWN && g_set.button[i] == e->cbutton.button)
            tap_latched |= g_bind_pad[i];
    }
}

/* After the menu closes, the button that closed it (or the D-pad used in it) may still be held:
 * the game sees nothing until every control is let go. */
static int hold_release;

void input_hold_until_release(void)
{
    hold_release = 1;
    tap_latched = 0;
}

static int anything_held(void)
{
    for (int i = 0; i <= B_REWIND; i++)
        if (bind_down(i)) return 1;
    if (pad && (abs(SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_LEFTX)) > 8000 ||
                abs(SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_LEFTY)) > 8000))
        return 1;
    return 0;
}

uint8_t input_poll(void)
{
    uint8_t keys = 0;
    if (input_remapping()) return 0;
    if (hold_release) {
        tap_latched = 0;
        if (anything_held()) return 0;
        hold_release = 0;
    }
    for (int i = 0; i < B_REWIND; i++)
        if (bind_down(i)) keys |= g_bind_pad[i];
    /* trigger taps (triggers are axes, so there is no button-down event to catch) */
    for (int t = 0; t < 2; t++) {
        int b = t ? PADBTN_RIGHT_TRIGGER : PADBTN_LEFT_TRIGGER;
        int down = trigger_down(b);
        if (down && !trig_prev[t] && g_set.tap_assist)
            for (int i = 0; i < B_REWIND; i++)
                if (g_set.button[i] == b) tap_latched |= g_bind_pad[i];
        trig_prev[t] = down;
    }
    if (pad && g_set.analog_steer) {
        double x = SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_LEFTX) / 32767.0;
        double y = SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_LEFTY) / 32767.0;
        const double dead = 0.25;
        double m = (fabs(x) - dead) / (1.0 - dead);
        int dir = x < 0 ? -1 : 1;
        if (m > 0) {
            if (dir != steer_dir) { steer_acc = 0; steer_dir = dir; }
            if (m > 1) m = 1;
            steer_acc += m;
            if (steer_acc >= 1.0) {
                steer_acc -= 1.0;
                keys |= dir < 0 ? PAD_L : PAD_R;
            }
        } else {
            steer_acc = 0;
        }
        if (y < -0.6) keys |= PAD_U;
        if (y > 0.6) keys |= PAD_D;
    }
    return keys | (g_set.tap_assist ? tap_latched : 0);
}

void input_game_read_pad(void)
{
    tap_latched = 0;
}

void input_tap_from_script(uint8_t fresh)
{
    if (g_set.tap_assist) tap_latched |= fresh;
}

uint8_t input_tap_latched(void)
{
    return g_set.tap_assist ? tap_latched : 0;
}

int input_rewind_held(void)
{
    return !input_remapping() && !hold_release && bind_down(B_REWIND);
}

/* Test hook PAD_SCRIPT="N:button:d|u,..." (button names as SDL writes them: a, b, back, start,
 * dpup, dpdown, ...): a virtual game controller presses (d) or lets go of (u) a button at shown
 * frame N. Lets a PC without a controller test the controller paths. */
void input_test_events(unsigned shown)
{
    static char *script;
    static int loaded;
    static SDL_Joystick *vjoy;
    if (!loaded) {
        loaded = 1;
        const char *s = getenv("PAD_SCRIPT");
        if (!s) return;
        script = SDL_strdup(s);
        SDL_VirtualJoystickDesc d;
        SDL_zero(d);
        d.version = SDL_VIRTUAL_JOYSTICK_DESC_VERSION;
        d.type = SDL_JOYSTICK_TYPE_GAMECONTROLLER;
        d.naxes = SDL_CONTROLLER_AXIS_MAX;
        d.nbuttons = SDL_CONTROLLER_BUTTON_MAX;
        d.name = "Test controller";
        int idx = SDL_JoystickAttachVirtualEx(&d);
        vjoy = idx >= 0 ? SDL_JoystickOpen(idx) : NULL;
        if (vjoy) {                     /* play with this one, even if a real controller is there */
            if (pad) SDL_GameControllerClose(pad);
            pad = SDL_GameControllerOpen(idx);
            pad_id = pad ? SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(pad)) : -1;
        }
        if (!vjoy) fprintf(stderr, "PAD_SCRIPT: no virtual controller: %s\n", SDL_GetError());
    }
    if (!script || !vjoy) return;
    for (char *p = script; p && *p;) {
        unsigned n;
        char name[32], kind;
        if (sscanf(p, "%u:%31[^:]:%c", &n, name, &kind) == 3 && n == shown) {
            SDL_GameControllerButton b = SDL_GameControllerGetButtonFromString(name);
            if (b != SDL_CONTROLLER_BUTTON_INVALID) SDL_JoystickSetVirtualButton(vjoy, b, kind == 'd');
        }
        p = strchr(p, ',');
        if (p) p++;
    }
}

int input_button_bound(int button)
{
    for (int i = 0; i < B_COUNT; i++)
        if (g_set.button[i] == button) return 1;
    return 0;
}
