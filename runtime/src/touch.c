/* On-screen touch controls for phones, and a touch menu.
 *
 * Layout (landscape; sizes scale with the screen height H):
 *   left:        a floating D-pad (centre goes under the thumb if it lands outside the pad,
 *                and is dragged along if the thumb drifts past the edge). Sideways steers in proportion to how far the thumb is from the
 *                centre (like the analog stick: a small push presses the direction on some
 *                frames only). Up = speed up, down = brake.
 *   right:       A, B and C in a diagonal, like the Genesis pad, and START above them.
 *   top left:    MENU and REWIND (hold).
 * The menu pauses the game and shows big buttons for the things F-keys do on a PC.
 * "Auto" (default) shows the controls once the screen is touched and hides them again when a
 * game controller is used. Taps go through tap assist like key presses.
 */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "genesis.h"
#include "touch.h"
#include "actions.h"
#include "input.h"
#include "osd.h"
#include "settings.h"

enum { C_NONE, C_DPAD, C_A, C_B, C_C, C_START, C_MENU, C_REWIND, C_COUNT };

typedef struct { float x, y, r; } Circle;
typedef struct { float x, y, w, h; } Box;

static struct {
    Circle dpad, a, b, c;
    Box    start, menu, rewind;
    int    ow, oh;
} L;

typedef struct { SDL_FingerID id; int ctl; float x, y; int used; float ax, ay; } Finger;  /* ax,ay: D-pad centre */
#define MAXF 10
static Finger fingers[MAXF];

static int      menu_open, pending_action;
static uint32_t last_touch, last_pad;      /* SDL ticks of the last touch / controller use */
static int      touched_ever, forced;
static double   steer_acc;
static int      steer_dir;

/* ---------------------------------------------------------------- layout */
static void layout(int ow, int oh)
{
    float H = (float)oh;
    L.ow = ow;
    L.oh = oh;
    L.dpad = (Circle){0.05f * ow + 0.21f * H, 0.62f * H, 0.19f * H};
    float br = 0.085f * H;
    L.c = (Circle){ow - 0.13f * H, 0.45f * H, br};
    L.b = (Circle){ow - 0.31f * H, 0.62f * H, br};
    L.a = (Circle){ow - 0.49f * H, 0.80f * H, br};
    L.start = (Box){ow - 0.33f * H, 0.07f * H, 0.24f * H, 0.10f * H};
    L.menu = (Box){0.04f * H, 0.05f * H, 0.14f * H, 0.12f * H};
    L.rewind = (Box){0.22f * H, 0.05f * H, 0.14f * H, 0.12f * H};
}

static int in_circle(Circle c, float x, float y, float grow)
{
    float dx = x - c.x, dy = y - c.y, r = c.r * grow;
    return dx * dx + dy * dy <= r * r;
}

static int in_box(Box b, float x, float y)
{
    float m = 0.02f * L.oh;               /* a little forgiving around the edges */
    return x >= b.x - m && x < b.x + b.w + m && y >= b.y - m && y < b.y + b.h + m;
}

static int hit(float x, float y)
{
    if (in_box(L.menu, x, y)) return C_MENU;
    if (in_box(L.rewind, x, y)) return C_REWIND;
    if (in_box(L.start, x, y)) return C_START;
    if (in_circle(L.a, x, y, 1.3f)) return C_A;
    if (in_circle(L.b, x, y, 1.3f)) return C_B;
    if (in_circle(L.c, x, y, 1.3f)) return C_C;
    if (x < L.ow / 2) return C_DPAD;     /* anywhere on the left half steers */
    return C_NONE;
}

static int visible(void)
{
    if (g_set.touch_mode == 2) return 0;
    if (g_set.touch_mode == 1 || forced) return 1;
#ifdef __ANDROID__
    int touch_device = 1;
#else
    int touch_device = touched_ever;
#endif
    return touch_device && !(last_pad && last_pad > last_touch);
}

void touch_force_visible(int on) { forced = on; }

/* ---------------------------------------------------------------- menu */
static int menu_items(char text[][48], int acts[])
{
    int n = 0;
    snprintf(text[n], 48, "RESUME"); acts[n++] = ACT_RESUME;
    snprintf(text[n], 48, "SAVE STATE  (SLOT %d)", g_set.slot); acts[n++] = ACT_SAVE;
    snprintf(text[n], 48, "LOAD STATE  (SLOT %d)", g_set.slot); acts[n++] = ACT_LOAD;
    snprintf(text[n], 48, "SLOT -"); acts[n++] = ACT_SLOT_DOWN;   /* drawn side by side */
    snprintf(text[n], 48, "SLOT +"); acts[n++] = ACT_SLOT_UP;
    snprintf(text[n], 48, "PICTURE: %s", osd_scale_name()); acts[n++] = ACT_PICTURE;
    snprintf(text[n], 48, "CRT FILTER: %s", g_set.crt ? "ON" : "OFF"); acts[n++] = ACT_CRT;
    snprintf(text[n], 48, "WIDESCREEN: %s", g_set.widescreen == 0 ? "OFF" : g_set.widescreen == 1 ? "ON" : "SOFT EDGES");
    acts[n++] = ACT_WIDE;
    snprintf(text[n], 48, "TAP ASSIST: %s", g_set.tap_assist ? "ON" : "OFF"); acts[n++] = ACT_TAP;
    snprintf(text[n], 48, "TOUCH CONTROLS: %s", g_set.touch_mode == 0 ? "AUTO" : g_set.touch_mode == 1 ? "ON" : "OFF");
    acts[n++] = ACT_TOUCH_MODE;
    snprintf(text[n], 48, "QUIT"); acts[n++] = ACT_QUIT;
    return n;
}

/* Box of menu item i (items 3 and 4, the slot buttons, share a row). */
static Box item_box(int i, int n)
{
    int rows = n - 1;
    float H = (float)L.oh, rh = H * 0.86f / rows, w = L.ow * 0.5f;
    if (w > H * 1.2f) w = H * 1.2f;
    float x = (L.ow - w) / 2, y0 = H * 0.07f;
    int row = i <= 3 ? i : i - 1;
    Box b = {x, y0 + row * rh, w, rh * 0.84f};
    if (i == 3) b.w = w / 2 - rh * 0.08f;
    if (i == 4) { b.x = x + w / 2 + rh * 0.08f; b.w = w / 2 - rh * 0.08f; }
    return b;
}

int  touch_menu_open(void)   { return menu_open; }
void touch_menu_toggle(void) { menu_open = !menu_open; }

int touch_take_action(void)
{
    int a = pending_action;
    pending_action = ACT_NONE;
    if (a == ACT_RESUME || a == ACT_QUIT) menu_open = 0;
    return a;
}

/* ---------------------------------------------------------------- events */
static Finger *find(SDL_FingerID id)
{
    for (int i = 0; i < MAXF; i++) if (fingers[i].used && fingers[i].id == id) return &fingers[i];
    return NULL;
}

static uint8_t ctl_bit(int ctl)
{
    return ctl == C_A ? PAD_A : ctl == C_B ? PAD_B : ctl == C_C ? PAD_C : ctl == C_START ? PAD_S : 0;
}

void touch_event(const SDL_Event *e)
{
    if (e->type == SDL_CONTROLLERBUTTONDOWN ||
        (e->type == SDL_CONTROLLERAXISMOTION && abs(e->caxis.value) > 12000))
        last_pad = SDL_GetTicks() | 1;
    if (e->type != SDL_FINGERDOWN && e->type != SDL_FINGERUP && e->type != SDL_FINGERMOTION) return;
    if (!L.ow) return;                    /* not drawn yet: no layout */
    float x = e->tfinger.x * L.ow, y = e->tfinger.y * L.oh;
    last_touch = SDL_GetTicks() | 1;
    touched_ever = 1;

    if (e->type == SDL_FINGERDOWN) {
        if (menu_open) {
            char text[16][48];
            int acts[16], n = menu_items(text, acts);
            for (int i = 0; i < n; i++)
                if (in_box(item_box(i, n), x, y)) { pending_action = acts[i]; break; }
            return;
        }
        int ctl = hit(x, y);
        if (ctl == C_MENU) { menu_open = 1; return; }
        if (ctl == C_NONE) return;
        for (int i = 0; i < MAXF; i++)
            if (!fingers[i].used) {
                fingers[i] = (Finger){e->tfinger.fingerId, ctl, x, y, 1, L.dpad.x, L.dpad.y};
                /* Floating D-pad: landing outside the drawn pad puts its centre under the thumb */
                if (ctl == C_DPAD && !in_circle(L.dpad, x, y, 1.0f)) { fingers[i].ax = x; fingers[i].ay = y; }
                input_tap_from_script(ctl_bit(ctl));          /* tap assist, like a key press */
                break;
            }
    } else if (e->type == SDL_FINGERMOTION) {
        Finger *f = find(e->tfinger.fingerId);
        if (f) {
            f->x = x;
            f->y = y;
            if (f->ctl == C_DPAD) {           /* thumb drifted past the edge: drag the centre along */
                float dx = x - f->ax, dy = y - f->ay, d = sqrtf(dx * dx + dy * dy);
                float lim = 0.8f * L.dpad.r;  /* full lock: trailing here keeps easing back quick */
                if (d > lim) { f->ax = x - dx * lim / d; f->ay = y - dy * lim / d; }
            }
        }
    } else {
        Finger *f = find(e->tfinger.fingerId);
        if (f) f->used = 0;
    }
}

uint8_t touch_pad(void)
{
    uint8_t keys = 0;
    int steering = 0;
    if (menu_open) return 0;
    for (int i = 0; i < MAXF; i++) {
        Finger *f = &fingers[i];
        if (!f->used) continue;
        keys |= ctl_bit(f->ctl);
        if (f->ctl != C_DPAD) continue;
        float dx = (f->x - f->ax) / L.dpad.r, dy = (f->y - f->ay) / L.dpad.r;
        if (dy < -0.45f) keys |= PAD_U;
        if (dy > 0.45f) keys |= PAD_D;
        double m = (fabs(dx) - 0.2) / 0.6;            /* proportional steering, full at 80% */
        int dir = dx < 0 ? -1 : 1;
        if (m > 0) {
            steering = 1;
            if (dir != steer_dir) { steer_acc = 0; steer_dir = dir; }
            if (m > 0.999) m = 1;                     /* full lock (allow for rounding) */
            steer_acc += m;
            if (steer_acc >= 1.0) { steer_acc -= 1.0; keys |= dir < 0 ? PAD_L : PAD_R; }
        }
    }
    if (!steering) steer_acc = 0;
    return keys;
}

int touch_rewind_held(void)
{
    for (int i = 0; i < MAXF; i++) if (fingers[i].used && fingers[i].ctl == C_REWIND) return 1;
    return 0;
}

/* ---------------------------------------------------------------- drawing */
static void fill_circle(SDL_Renderer *ren, Circle c, SDL_Color col)
{
    enum { SEG = 48 };
    SDL_Vertex v[SEG + 2];
    int idx[SEG * 3];
    v[0] = (SDL_Vertex){{c.x, c.y}, col, {0, 0}};
    for (int i = 0; i <= SEG; i++) {
        double t = 2 * M_PI * i / SEG;
        v[i + 1] = (SDL_Vertex){{c.x + c.r * (float)cos(t), c.y + c.r * (float)sin(t)}, col, {0, 0}};
    }
    for (int i = 0; i < SEG; i++) { idx[i * 3] = 0; idx[i * 3 + 1] = i + 1; idx[i * 3 + 2] = i + 2; }
    SDL_RenderGeometry(ren, NULL, v, SEG + 2, idx, SEG * 3);
}

static void ring(SDL_Renderer *ren, Circle c, SDL_Color col)
{
    enum { SEG = 64 };
    SDL_FPoint p[SEG + 1];
    SDL_SetRenderDrawColor(ren, col.r, col.g, col.b, col.a);
    for (int k = 0; k < 3; k++) {                 /* 3 px thick */
        for (int i = 0; i <= SEG; i++) {
            double t = 2 * M_PI * i / SEG;
            p[i] = (SDL_FPoint){c.x + (c.r - k) * (float)cos(t), c.y + (c.r - k) * (float)sin(t)};
        }
        SDL_RenderDrawLinesF(ren, p, SEG + 1);
    }
}

static void fill_box(SDL_Renderer *ren, Box b, SDL_Color col)
{
    SDL_FRect r = {b.x, b.y, b.w, b.h};
    SDL_SetRenderDrawColor(ren, col.r, col.g, col.b, col.a);
    SDL_RenderFillRectF(ren, &r);
}

static void text(SDL_Renderer *ren, float cx, float cy, float px, const char *s, SDL_Color col)
{
    float w = (float)strlen(s) * 6 * px - px, x0 = cx - w / 2, y0 = cy - 3.5f * px;
    SDL_SetRenderDrawColor(ren, col.r, col.g, col.b, col.a);
    for (int i = 0; s[i]; i++) {
        const char *const *g = osd_glyph_rows(s[i]);
        for (int r = 0; r < 7; r++)
            for (int c = 0; c < 5; c++)
                if (g[r][c] == '#') {
                    SDL_FRect q = {x0 + (i * 6 + c) * px, y0 + r * px, px, px};
                    SDL_RenderFillRectF(ren, &q);
                }
    }
}

/* Thick line from (x0,y0) to (x1,y1), as two triangles. */
static void thick_line(SDL_Renderer *ren, float x0, float y0, float x1, float y1, float t, SDL_Color col)
{
    float dx = x1 - x0, dy = y1 - y0, d = sqrtf(dx * dx + dy * dy);
    if (d <= 0) return;
    float nx = -dy / d * t / 2, ny = dx / d * t / 2;
    SDL_Vertex v[4] = {{{x0 + nx, y0 + ny}, col, {0, 0}}, {{x1 + nx, y1 + ny}, col, {0, 0}},
                       {{x1 - nx, y1 - ny}, col, {0, 0}}, {{x0 - nx, y0 - ny}, col, {0, 0}}};
    int idx[6] = {0, 1, 2, 0, 2, 3};
    SDL_RenderGeometry(ren, NULL, v, 4, idx, 6);
}

/* D-pad arrow: one chevron shape, pointing along (ux,uy), so all four match. */
static void chevron(SDL_Renderer *ren, float cx, float cy, float ux, float uy, float u, SDL_Color col)
{
    float px = -uy, py = ux;                      /* perpendicular */
    float tx = cx + ux * 1.5f * u, ty = cy + uy * 1.5f * u;
    float bx = cx - ux * 1.5f * u, by = cy - uy * 1.5f * u;
    thick_line(ren, bx + px * 3 * u, by + py * 3 * u, tx, ty, u, col);
    thick_line(ren, bx - px * 3 * u, by - py * 3 * u, tx, ty, u, col);
    fill_circle(ren, (Circle){tx, ty, u / 2}, col);   /* round the tip */
}

static int held(int ctl)
{
    for (int i = 0; i < MAXF; i++) if (fingers[i].used && fingers[i].ctl == ctl) return 1;
    return 0;
}

void touch_draw(SDL_Renderer *ren, int ow, int oh)
{
    layout(ow, oh);
    SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND);
    const SDL_Color white = {255, 255, 255, 200}, idle = {255, 255, 255, 40}, down = {255, 255, 255, 110},
                    shade = {0, 0, 0, 170}, yellow = {255, 224, 64, 230};
    float px = oh / 160.0f;                       /* font pixel size */

    if (menu_open) {
        fill_box(ren, (Box){0, 0, (float)ow, (float)oh}, shade);
        char t[16][48];
        int acts[16], n = menu_items(t, acts);
        for (int i = 0; i < n; i++) {
            Box b = item_box(i, n);
            fill_box(ren, b, i == 0 ? (SDL_Color){60, 110, 200, 220} : (SDL_Color){50, 50, 60, 220});
            text(ren, b.x + b.w / 2, b.y + b.h / 2, px * 1.1f, t[i], i == 0 ? yellow : white);
        }
        return;
    }
    if (!visible()) return;

    /* D-pad: ring, four arrows, and a knob where the thumb is. While held it is drawn where its
     * centre floats to; let go and it returns home. */
    Circle pad = L.dpad;
    const Finger *pf = NULL;
    for (int i = 0; i < MAXF; i++)
        if (fingers[i].used && fingers[i].ctl == C_DPAD) { pf = &fingers[i]; pad.x = pf->ax; pad.y = pf->ay; break; }
    fill_circle(ren, pad, idle);
    ring(ren, pad, (SDL_Color){255, 255, 255, 90});
    float u = px * 1.2f, o = pad.r * 0.7f;
    chevron(ren, pad.x, pad.y - o, 0, -1, u, white);
    chevron(ren, pad.x, pad.y + o, 0, 1, u, white);
    chevron(ren, pad.x - o, pad.y, -1, 0, u, white);
    chevron(ren, pad.x + o, pad.y, 1, 0, u, white);
    if (pf) {
        float dx = pf->x - pad.x, dy = pf->y - pad.y, d = sqrtf(dx * dx + dy * dy);
        if (d > pad.r) { dx *= pad.r / d; dy *= pad.r / d; }
        fill_circle(ren, (Circle){pad.x + dx, pad.y + dy, pad.r * 0.35f}, down);
    }

    /* A, B, C */
    const struct { Circle c; int ctl; const char *l; } bt[3] = {{L.a, C_A, "A"}, {L.b, C_B, "B"}, {L.c, C_C, "C"}};
    for (int i = 0; i < 3; i++) {
        fill_circle(ren, bt[i].c, held(bt[i].ctl) ? down : idle);
        ring(ren, bt[i].c, (SDL_Color){255, 255, 255, 90});
        text(ren, bt[i].c.x, bt[i].c.y, px * 2.0f, bt[i].l, white);
    }

    /* START, MENU, REWIND */
    const struct { Box b; int ctl; const char *l; } bx[3] = {{L.start, C_START, "START"},
                                                             {L.menu, C_MENU, "MENU"},
                                                             {L.rewind, C_REWIND, "<<"}};
    for (int i = 0; i < 3; i++) {
        fill_box(ren, bx[i].b, held(bx[i].ctl) ? down : idle);
        text(ren, bx[i].b.x + bx[i].b.w / 2, bx[i].b.y + bx[i].b.h / 2, px, bx[i].l, white);
    }
}

/* ---------------------------------------------------------------- test hook
 * TOUCH_SCRIPT="N:fx:fy:d,N:fx:fy:u,..." pushes a finger down (d), move (m) or up (u) at shown
 * frame N, at fx,fy in 0..1 of the window. Finger id 1. Lets a PC test press on-screen controls. */
void touch_test_events(unsigned shown)
{
    static char *script;
    static int loaded;
    if (!loaded) {
        loaded = 1;
        const char *s = getenv("TOUCH_SCRIPT");
        if (s) { script = strdup(s); forced = 1; }
    }
    if (!script) return;
    for (char *p = script; p && *p;) {
        unsigned n;
        float fx, fy;
        char kind;
        if (sscanf(p, "%u:%f:%f:%c", &n, &fx, &fy, &kind) == 4 && n == shown) {
            SDL_Event ev;
            memset(&ev, 0, sizeof ev);
            ev.type = kind == 'd' ? SDL_FINGERDOWN : kind == 'u' ? SDL_FINGERUP : SDL_FINGERMOTION;
            ev.tfinger.fingerId = 1;
            ev.tfinger.x = fx;
            ev.tfinger.y = fy;
            SDL_PushEvent(&ev);
        }
        p = strchr(p, ',');
        if (p) p++;
    }
}
