/* On-screen text: short messages ("STATE 1 SAVED"), a persistent prompt (control remapping)
 * and the F1 help panel. Drawn onto a copy of the picture just before it is shown, so
 * screenshots and recordings never contain it.
 *
 * Font: 5x7 capitals, digits and some punctuation, drawn for this project. Each glyph is 7
 * rows of 5 characters ('#' = pixel). Lower case is shown as upper case. */
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include "osd.h"
#include "settings.h"

typedef struct { char c; const char *r[7]; } Glyph;
static const Glyph font[] = {
    {'A', {".###.", "#...#", "#...#", "#####", "#...#", "#...#", "#...#"}},
    {'B', {"####.", "#...#", "#...#", "####.", "#...#", "#...#", "####."}},
    {'C', {".###.", "#...#", "#....", "#....", "#....", "#...#", ".###."}},
    {'D', {"####.", "#...#", "#...#", "#...#", "#...#", "#...#", "####."}},
    {'E', {"#####", "#....", "#....", "####.", "#....", "#....", "#####"}},
    {'F', {"#####", "#....", "#....", "####.", "#....", "#....", "#...."}},
    {'G', {".###.", "#...#", "#....", "#.###", "#...#", "#...#", ".####"}},
    {'H', {"#...#", "#...#", "#...#", "#####", "#...#", "#...#", "#...#"}},
    {'I', {".###.", "..#..", "..#..", "..#..", "..#..", "..#..", ".###."}},
    {'J', {"..###", "...#.", "...#.", "...#.", "...#.", "#..#.", ".##.."}},
    {'K', {"#...#", "#..#.", "#.#..", "##...", "#.#..", "#..#.", "#...#"}},
    {'L', {"#....", "#....", "#....", "#....", "#....", "#....", "#####"}},
    {'M', {"#...#", "##.##", "#.#.#", "#.#.#", "#...#", "#...#", "#...#"}},
    {'N', {"#...#", "#...#", "##..#", "#.#.#", "#..##", "#...#", "#...#"}},
    {'O', {".###.", "#...#", "#...#", "#...#", "#...#", "#...#", ".###."}},
    {'P', {"####.", "#...#", "#...#", "####.", "#....", "#....", "#...."}},
    {'Q', {".###.", "#...#", "#...#", "#...#", "#.#.#", "#..#.", ".##.#"}},
    {'R', {"####.", "#...#", "#...#", "####.", "#.#..", "#..#.", "#...#"}},
    {'S', {".####", "#....", "#....", ".###.", "....#", "....#", "####."}},
    {'T', {"#####", "..#..", "..#..", "..#..", "..#..", "..#..", "..#.."}},
    {'U', {"#...#", "#...#", "#...#", "#...#", "#...#", "#...#", ".###."}},
    {'V', {"#...#", "#...#", "#...#", "#...#", "#...#", ".#.#.", "..#.."}},
    {'W', {"#...#", "#...#", "#...#", "#.#.#", "#.#.#", "#.#.#", ".#.#."}},
    {'X', {"#...#", "#...#", ".#.#.", "..#..", ".#.#.", "#...#", "#...#"}},
    {'Y', {"#...#", "#...#", ".#.#.", "..#..", "..#..", "..#..", "..#.."}},
    {'Z', {"#####", "....#", "...#.", "..#..", ".#...", "#....", "#####"}},
    {'0', {".###.", "#...#", "#..##", "#.#.#", "##..#", "#...#", ".###."}},
    {'1', {"..#..", ".##..", "..#..", "..#..", "..#..", "..#..", ".###."}},
    {'2', {".###.", "#...#", "....#", "...#.", "..#..", ".#...", "#####"}},
    {'3', {"####.", "....#", "....#", ".###.", "....#", "....#", "####."}},
    {'4', {"...#.", "..##.", ".#.#.", "#..#.", "#####", "...#.", "...#."}},
    {'5', {"#####", "#....", "####.", "....#", "....#", "#...#", ".###."}},
    {'6', {".###.", "#....", "#....", "####.", "#...#", "#...#", ".###."}},
    {'7', {"#####", "....#", "...#.", "..#..", ".#...", ".#...", ".#..."}},
    {'8', {".###.", "#...#", "#...#", ".###.", "#...#", "#...#", ".###."}},
    {'9', {".###.", "#...#", "#...#", ".####", "....#", "....#", ".###."}},
    {' ', {".....", ".....", ".....", ".....", ".....", ".....", "....."}},
    {'.', {".....", ".....", ".....", ".....", ".....", ".##..", ".##.."}},
    {',', {".....", ".....", ".....", ".....", ".##..", "..#..", ".#..."}},
    {':', {".....", ".##..", ".##..", ".....", ".##..", ".##..", "....."}},
    {'!', {"..#..", "..#..", "..#..", "..#..", "..#..", ".....", "..#.."}},
    {'?', {".###.", "#...#", "....#", "...#.", "..#..", ".....", "..#.."}},
    {'-', {".....", ".....", ".....", "#####", ".....", ".....", "....."}},
    {'+', {".....", "..#..", "..#..", "#####", "..#..", "..#..", "....."}},
    {'/', {"....#", "....#", "...#.", "..#..", ".#...", "#....", "#...."}},
    {'(', {"...#.", "..#..", ".#...", ".#...", ".#...", "..#..", "...#."}},
    {')', {".#...", "..#..", "...#.", "...#.", "...#.", "..#..", ".#..."}},
    {'=', {".....", ".....", "#####", ".....", "#####", ".....", "....."}},
    {'\'', {"..#..", "..#..", ".#...", ".....", ".....", ".....", "....."}},
    {'%', {"##..#", "##..#", "...#.", "..#..", ".#...", "#..##", "#..##"}},
    {'<', {"...#.", "..#..", ".#...", "#....", ".#...", "..#..", "...#."}},
    {'>', {".#...", "..#..", "...#.", "....#", "...#.", "..#..", ".#..."}},
    {'_', {".....", ".....", ".....", ".....", ".....", ".....", "#####"}},
    {'#', {".#.#.", ".#.#.", "#####", ".#.#.", "#####", ".#.#.", ".#.#."}},
    {'*', {".....", "#.#.#", ".###.", "#####", ".###.", "#.#.#", "....."}},
    {'[', {".###.", ".#...", ".#...", ".#...", ".#...", ".#...", ".###."}},
    {']', {".###.", "...#.", "...#.", "...#.", "...#.", "...#.", ".###."}},
    {'^', {"..#..", ".###.", "#####", "..#..", "..#..", "..#..", "....."}},
    {'|', {"..#..", "..#..", "..#..", "..#..", "..#..", "..#..", "..#.."}},
};
#define FONT_COUNT (sizeof font / sizeof font[0])

static const Glyph *glyph(char c)
{
    if (c >= 'a' && c <= 'z') c = (char)(c - 32);
    for (size_t i = 0; i < FONT_COUNT; i++)
        if (font[i].c == c) return &font[i];
    return &font[FONT_COUNT - 1];      /* unknown character: '|' */
}

const char *const *osd_glyph_rows(char c)
{
    return glyph(c)->r;
}

int osd_font_check(void)
{
    int bad = 0;
    for (size_t i = 0; i < FONT_COUNT; i++)
        for (int r = 0; r < 7; r++)
            if (strlen(font[i].r[r]) != 5) {
                fprintf(stderr, "osd font: glyph '%c' row %d is not 5 wide\n", font[i].c, r);
                bad++;
            }
    return bad;
}

#define CW 6          /* character cell width (5 + gap) */
#define CH 9          /* line height (7 + gap) */

static void draw_text(uint32_t *pix, int w, int h, int stride, int x, int y, const char *s, uint32_t color)
{
    for (; *s; s++, x += CW) {
        const Glyph *g = glyph(*s);
        for (int r = 0; r < 7; r++)
            for (int c = 0; c < 5; c++)
                if (g->r[r][c] == '#') {
                    int px = x + c, py = y + r;
                    if (px >= 0 && py >= 0 && px + 1 < w && py + 1 < h) {
                        pix[(py + 1) * stride + px + 1] = 0x000000;   /* shadow */
                        pix[py * stride + px] = color;
                    }
                }
    }
}

static void darken(uint32_t *pix, int w, int h, int stride, int x0, int y0, int x1, int y1)
{
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > w) x1 = w;
    if (y1 > h) y1 = h;
    for (int y = y0; y < y1; y++)
        for (int x = x0; x < x1; x++)
            pix[y * stride + x] = (pix[y * stride + x] >> 2) & 0x3F3F3F;
}

/* ---------------------------------------------------------------- state */
static char message[96];
static int  message_frames;
static char prompt[2][96];
static int  help_on;

void osd_message(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(message, sizeof message, fmt, ap);
    va_end(ap);
    message_frames = 150;              /* 2.5 seconds */
}

void osd_prompt(const char *line1, const char *line2)
{
    snprintf(prompt[0], sizeof prompt[0], "%s", line1 ? line1 : "");
    snprintf(prompt[1], sizeof prompt[1], "%s", line2 ? line2 : "");
}

void osd_toggle_help(void) { help_on = !help_on; }
int  osd_help_on(void)     { return help_on; }

static const char *scale_name(void)
{
    return g_set.scale_mode == SCALE_43_SHARP ? "4:3 SHARP"
         : g_set.scale_mode == SCALE_PIXEL_PERFECT ? "PIXEL PERFECT" : "STRETCH";
}

const char *osd_scale_name(void) { return scale_name(); }

static void draw_help(uint32_t *pix, int w, int h, int stride)
{
    char lines[20][64];
    int n = 0;
    snprintf(lines[n++], 64, "PAPERBOY - KEYS");
    snprintf(lines[n++], 64, " ");
    snprintf(lines[n++], 64, "F1  THIS HELP");
    snprintf(lines[n++], 64, "F2  TAP ASSIST: %s", g_set.tap_assist ? "ON" : "OFF");
    snprintf(lines[n++], 64, "F3  CRT FILTER: %s", g_set.crt ? "ON" : "OFF");
    snprintf(lines[n++], 64, "F4  WIDESCREEN: %s", g_set.widescreen == 0 ? "OFF"
                                                  : g_set.widescreen == 1 ? "ON" : "SOFT EDGES");
    snprintf(lines[n++], 64, "F5  SAVE STATE (SLOT %d)", g_set.slot);
    snprintf(lines[n++], 64, "F6  PICTURE: %s", scale_name());
    snprintf(lines[n++], 64, "F7/F8  SLOT DOWN/UP");
    snprintf(lines[n++], 64, "F9  LOAD STATE");
    snprintf(lines[n++], 64, "F10 CHANGE CONTROLS");
    snprintf(lines[n++], 64, "F11 OR ALT+ENTER  FULLSCREEN");
    snprintf(lines[n++], 64, "F12 SCREENSHOT   ESC QUIT");
    snprintf(lines[n++], 64, "REWIND: HOLD %s / %s", settings_key_name(g_set.key[B_REWIND]),
             settings_button_name(g_set.button[B_REWIND]));
    snprintf(lines[n++], 64, "  LET GO TO PLAY ON FROM THERE");
    snprintf(lines[n++], 64, "ACCELERATE: %s / %s", settings_key_name(g_set.key[B_ACCEL]),
             settings_button_name(g_set.button[B_ACCEL]));
    snprintf(lines[n++], 64, "BRAKE: %s / %s", settings_key_name(g_set.key[B_BRAKE]),
             settings_button_name(g_set.button[B_BRAKE]));
    snprintf(lines[n++], 64, "LEFT STICK STEERS");
    snprintf(lines[n++], 64, "CONTROLLER SELECT/BACK: MENU");
    int bw = 0;
    for (int i = 0; i < n; i++) { int l = (int)strlen(lines[i]) * CW; if (l > bw) bw = l; }
    int bh = n * CH;
    int x0 = (w - bw) / 2, y0 = (h - bh) / 2;
    darken(pix, w, h, stride, x0 - 6, y0 - 6, x0 + bw + 6, y0 + bh + 4);
    for (int i = 0; i < n; i++)
        draw_text(pix, w, h, stride, x0, y0 + i * CH, lines[i], i == 0 ? 0xFFE040 : 0xFFFFFF);
}

void osd_draw(uint32_t *pix, int w, int h, int stride)
{
    if (help_on)
        draw_help(pix, w, h, stride);
    if (prompt[0][0]) {
        size_t a = strlen(prompt[0]), b = strlen(prompt[1]);
        int l = (int)(a > b ? a : b) * CW;
        int x0 = (w - l) / 2, y0 = h / 2 - CH;
        darken(pix, w, h, stride, x0 - 6, y0 - 6, x0 + l + 6, y0 + 2 * CH + 4);
        draw_text(pix, w, h, stride, x0, y0, prompt[0], 0xFFE040);
        draw_text(pix, w, h, stride, x0, y0 + CH, prompt[1], 0xFFFFFF);
    }
    if (message_frames > 0) {
        message_frames--;
        int l = (int)strlen(message) * CW;
        darken(pix, w, h, stride, 2, h - CH - 6, 8 + l, h - 2);
        draw_text(pix, w, h, stride, 5, h - CH - 3, message, 0xFFFFFF);
    }
}
