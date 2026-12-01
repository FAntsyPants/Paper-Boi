/* Paperboy native runtime: entry point and frame loop.
 *
 * Usage: paperboy [options]
 *   --rom PATH          ROM file. Default: "Paperboy (USA, Europe).md" next to the exe, then
 *                       ..\rom\ (source checkout), then any .md/.bin/.gen/.smd file next to the
 *                       exe that is the right ROM. A bare file name (drag a ROM onto the exe)
 *                       works like --rom. On Windows, if none is found, a file dialog asks for
 *                       it once and copies it next to the exe.
 *   --headless          no window; runs as fast as possible (default settings, ignores settings.ini)
 *   --frames N          stop after frame N
 *   --input "F:KEYS,..." from frame F hold KEYS (U D L R A B C S, '-' = none)
 *   --shot F:FILE.png   save a screenshot after frame F (repeatable)
 *   --scale N           window size multiplier (default 3)
 *   --log               print the program counter once a second, and unmapped bus accesses
 *   --no-runlog         do not write the runtime log (build\runlogs\run_<time>.json)
 *   --runlog            write it in a ROM-free build too (there it is off by default)
 *   --wav FILE.wav      record the sound (48 kHz stereo)
 *   --mute              no sound output (the sound chips still run)
 *   --record FILE       record the controller input to FILE (windowed sessions record to
 *                       build\recordings\rec_<time>.pbrec automatically; --no-record stops that)
 *   --replay FILE       play back a recording instead of live input (stops at its end)
 *   --save-state F:FILE save a state after frame F (testing)
 *   --load-state FILE   start from a saved state (frame numbers continue from it)
 *   --script-taps       (testing) send --input presses through tap assist, like live keys
 *   --widescreen        (testing) draw the wider picture in headless runs
 *   --widescreen-soft   (testing) the wider picture with faded sides
 *   --settings FILE     (testing) read/write this settings file instead of settings.ini
 *   --rec-dir DIR       (testing) put automatic recordings in DIR
 *   --window WxH        (testing) exact window size, e.g. a phone's shape
 * TOUCH_SCRIPT="N:fx:fy:d|m|u,..." (testing) presses the on-screen touch controls at shown frame N
 * Test hooks (environment): DISPLAY_SHOT=N:FILE.png saves what the window shows at shown frame N;
 * OSD_HELP=1 opens the help panel at start; REWIND_TEST=A-B holds rewind for shown frames A..B-1.
 *   --native MODE       off (interpreter only), on (translated code; default when built in),
 *                       shadow (translated code checked against the interpreter)
 *
 * Window keys (F1 shows them): F2 tap assist, F3 CRT filter, F4 widescreen, F5 save state,
 * F6 picture mode, F7/F8 save slot, F9 load state, F10 change controls, F11 or Alt+Enter
 * fullscreen, F12 screenshot, Esc quit; hold Backspace (or the left shoulder button) to rewind.
 */
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <SDL.h>
#include "genesis.h"
#include "m68k.h"
#include "recomp_rt_public.h"
#include "state.h"
#include "settings.h"
#include "osd.h"
#include "display.h"
#include "input.h"
#include "platform.h"
#include "romdialog.h"
#include "actions.h"
#include "touch.h"

#define ROM_CRC32 0x0A44819Bu

uint64_t g_cycles;
int      g_frame_no;
int      g_in_exec;

uint64_t cycles_now(void)
{
    return g_cycles + (g_in_exec ? (uint64_t)m68k_cycles_run() : 0);
}

static void run_cycles(int n)
{
    g_in_exec = 1;
    int done = g_native_mode ? native_run_slice(n) : m68k_execute(n);
    g_in_exec = 0;
    g_cycles += (uint64_t)done;
    sound_run(done);                     /* Z80, YM2612 and PSG catch up with the 68000 */
}

/* PC_SAMPLE=F (debug): from frame F, for 60 frames, count where the CPU is at every
 * half-line; print the busiest addresses at exit. Finds loops the game is stuck in. */
static int pc_sample_from = -1;
static unsigned pc_hits[0x10000];        /* index = pc >> 1 for ROM below $20000 */
static unsigned pc_other;

static void sample_pc(void)
{
    unsigned pc = m68k_get_reg(NULL, M68K_REG_PC) & 0xFFFFFF;
    if (pc < 0x20000) pc_hits[pc >> 1]++; else pc_other++;
}

static void print_pc_samples(void)
{
    fprintf(stderr, "PC samples (busiest first):\n");
    for (int k = 0; k < 20; k++) {
        unsigned best = 0, bi = 0;
        for (unsigned i = 0; i < 0x10000; i++) if (pc_hits[i] > best) { best = pc_hits[i]; bi = i; }
        if (!best) break;
        fprintf(stderr, "  %06X  %u\n", bi << 1, best);
        pc_hits[bi] = 0;
    }
    fprintf(stderr, "  other   %u\n", pc_other);
}

static void run_frame(int frame)
{
    int sample = pc_sample_from >= 0 && frame >= pc_sample_from && frame < pc_sample_from + 60;
    for (int line = 0; line < LINES_PER_FRAME; line++) {
        vdp_start_line(line);
        if (line == VISIBLE_LINES + 1)
            sound_z80_int(0);
        if (line == VISIBLE_LINES) {     /* VBlank flag is already on; the interrupt comes later */
            run_cycles(VINT_DELAY);
            vdp_raise_vint();
            sound_z80_int(1);
            run_cycles(400 - VINT_DELAY);
        } else
            run_cycles(400);             /* active part of the line */
        if (sample) sample_pc();
        vdp_hblank();
        run_cycles(CYCLES_PER_LINE - 400);
        if (sample) sample_pc();
    }
}

/* ---------------------------------------------------------------- input script */
typedef struct { int frame; uint8_t keys; } InputStep;
static InputStep *script;
static int script_len;

static uint8_t parse_keys(const char *s, const char *end)
{
    uint8_t k = 0;
    for (; s < end; s++)
        switch (*s) {
        case 'U': k |= PAD_U; break; case 'D': k |= PAD_D; break;
        case 'L': k |= PAD_L; break; case 'R': k |= PAD_R; break;
        case 'A': k |= PAD_A; break; case 'B': k |= PAD_B; break;
        case 'C': k |= PAD_C; break; case 'S': k |= PAD_S; break;
        default: break;
        }
    return k;
}

static void parse_script(const char *s)
{
    while (*s) {
        const char *colon = strchr(s, ':');
        if (!colon) break;
        const char *end = strchr(colon, ',');
        if (!end) end = colon + strlen(colon);
        script = realloc(script, sizeof *script * (size_t)(script_len + 1));
        script[script_len].frame = atoi(s);
        script[script_len].keys = parse_keys(colon + 1, end);
        script_len++;
        s = *end ? end + 1 : end;
    }
}

static int script_keys(int frame, uint8_t *keys)
{
    int found = 0;
    for (int i = 0; i < script_len; i++)
        if (script[i].frame <= frame) { *keys = script[i].keys; found = 1; }
    return found;
}

/* ---------------------------------------------------------------- shots */
typedef struct { int frame; char path[260]; } Shot;
static Shot shots[64];
static int nshots;

static void save_shot(const char *path)
{
    png_write(path, &g_frame[0][0], g_frame_width, VISIBLE_LINES, SCREEN_W_MAX);
    /* Debug dumps next to the picture: FILE.png.vdp (regs 32, CRAM 128, VSRAM 80, VRAM 64K)
     * and FILE.png.ram (64K work RAM). Local only: they contain game data. */
    char p[300];
    snprintf(p, sizeof p, "%s.vdp", path);
    FILE *f = fopen(p, "wb");
    if (f) {
        uint8_t cr[128], vs[80];
        for (int i = 0; i < 64; i++) { cr[i * 2] = g_vdp.cram[i] >> 8; cr[i * 2 + 1] = (uint8_t)g_vdp.cram[i]; }
        for (int i = 0; i < 40; i++) { vs[i * 2] = g_vdp.vsram[i] >> 8; vs[i * 2 + 1] = (uint8_t)g_vdp.vsram[i]; }
        fwrite(g_vdp.reg, 1, 32, f);
        fwrite(cr, 1, 128, f);
        fwrite(vs, 1, 80, f);
        fwrite(g_vdp.vram, 1, 0x10000, f);
        fclose(f);
    }
    snprintf(p, sizeof p, "%s.ram", path);
    f = fopen(p, "wb");
    if (f) { fwrite(g_ram, 1, sizeof g_ram, f); fclose(f); }
    fprintf(stderr, "saved %s\n", path);
}

/* ---------------------------------------------------------------- WAV recording */
static FILE    *wav;
static uint32_t wav_bytes;

static void wav_put32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24); }

static void wav_header(void)
{
    uint8_t h[44] = {'R','I','F','F',0,0,0,0,'W','A','V','E','f','m','t',' ',16,0,0,0,1,0,2,0,
                     0,0,0,0,0,0,0,0,4,0,16,0,'d','a','t','a',0,0,0,0};
    wav_put32(h + 4, 36 + wav_bytes);
    wav_put32(h + 24, 48000);
    wav_put32(h + 28, 48000 * 4);
    wav_put32(h + 40, wav_bytes);
    fseek(wav, 0, SEEK_SET);
    fwrite(h, 1, 44, wav);
    fseek(wav, 0, SEEK_END);
}

/* ---------------------------------------------------------------- input recordings
 * "PBREC1\0\0" + one byte per frame from power-on, or
 * "PBREC2\0\0" + u32 size + a save state + one byte per frame from that state's frame.
 * The byte is the pad state the game saw (after tap assist and analog steering), so a replay
 * is exact. A new PBREC2 segment starts after loading a state or rewinding. */
static FILE    *rec_out;
static int      rec_auto;
static char     rec_dir[1024];
static int      rec_seq;
static int      state_used;              /* a state was loaded at some point */
static uint8_t *rec_in;
static long     rec_in_len;
static int      rec_start;

static void rec_open(const char *path)
{
    rec_out = fopen(path, "wb");
    if (!rec_out) { fprintf(stderr, "Cannot write recording %s\n", path); return; }
    if (g_frame_no == 0 && !state_used) {
        fwrite("PBREC1\0\0", 1, 8, rec_out);
    } else {
        size_t len;
        uint8_t *b = state_capture(&len, 0);
        uint32_t n = (uint32_t)len;
        fwrite("PBREC2\0\0", 1, 8, rec_out);
        fwrite(&n, 4, 1, rec_out);
        fwrite(b, 1, len, rec_out);
        free(b);
    }
    fprintf(stderr, "recording input to %s\n", path);
}

static void rec_open_auto(void)
{
    char path[1200];
    time_t t = time(NULL);
    struct tm *lt = localtime(&t);
    snprintf(path, sizeof path, "%s/rec_%04d%02d%02d_%02d%02d%02d_%d.pbrec", rec_dir, lt->tm_year + 1900,
             lt->tm_mon + 1, lt->tm_mday, lt->tm_hour, lt->tm_min, lt->tm_sec, rec_seq++);
    rec_open(path);
}

static void rec_restart(void)
{
    if (!rec_auto) return;
    if (rec_out) fclose(rec_out);
    rec_out = NULL;
    rec_open_auto();
}

static int open_replay(const char *path)
{
    FILE *f = fopen(path, "rb");
    if (!f) { fprintf(stderr, "Cannot open recording %s\n", path); return -1; }
    char hdr[8];
    if (fread(hdr, 1, 8, f) != 8 || (memcmp(hdr, "PBREC1", 6) && memcmp(hdr, "PBREC2", 6))) {
        fprintf(stderr, "%s is not a Paperboy input recording\n", path);
        fclose(f);
        return -1;
    }
    if (!memcmp(hdr, "PBREC2", 6)) {
        uint32_t n = 0;
        if (fread(&n, 4, 1, f) != 1 || n > (64u << 20)) { fclose(f); return -1; }
        uint8_t *b = malloc(n);
        if (fread(b, 1, n, f) != n || state_restore(b, n)) {
            fprintf(stderr, "%s: its starting state cannot be loaded\n", path);
            free(b);
            fclose(f);
            return -1;
        }
        free(b);
        state_used = 1;
    }
    long here = ftell(f);
    fseek(f, 0, SEEK_END);
    rec_in_len = ftell(f) - here;
    fseek(f, here, SEEK_SET);
    rec_in = malloc((size_t)rec_in_len + 1);
    rec_in_len = (long)fread(rec_in, 1, (size_t)rec_in_len, f);
    fclose(f);
    rec_start = g_frame_no;
    fprintf(stderr, "replaying %s (frames %d-%ld)\n", path, rec_start, rec_start + rec_in_len);
    return 0;
}

/* ---------------------------------------------------------------- misc */
static int load_rom(const char *path)
{
    FILE *f = fopen(path, "rb");
    if (!f) { fprintf(stderr, "Cannot open ROM: %s\n", path); return -1; }
    g_rom_size = (uint32_t)fread(g_rom, 1, sizeof g_rom, f);
    fclose(f);
    uint32_t crc = crc32_buf(0, g_rom, g_rom_size);
    if (crc != ROM_CRC32)
        fprintf(stderr, "Warning: this is not the Paperboy (USA, Europe) ROM the project is built for "
                        "(CRC32 %08X, expected %08X).\n", crc, ROM_CRC32);
    return 0;
}

static void exe_dir_path(char *out, size_t n, const char *name)
{
    app_path(out, n, name);              /* exe folder on Windows, app storage on Android */
}

static SDL_AudioDeviceID audio;

/* Collect this frame's sound; play it unless muted for rewinding/menus. */
static void sound_out(int play)
{
    static int16_t snd[4096 * 2];
    int n = sound_take(snd, 4096);
    if (wav && n) { fwrite(snd, 4, (size_t)n, wav); wav_bytes += (uint32_t)n * 4; }
    /* keep the queue short (~70 ms) so sound stays in step with the picture */
    if (play && audio && n && SDL_GetQueuedAudioSize(audio) < 48000 * 4 * 70 / 1000)
        SDL_QueueAudio(audio, snd, (Uint32)n * 4);
}

static void state_slot_path(char *out, size_t n, int slot)
{
    char name[64];
    snprintf(name, sizeof name, "states/slot%d.pbstate", slot);
    exe_dir_path(out, n, name);
}

/* ---------------------------------------------------------------- actions (keys and touch menu) */
static int quit, shot_no;

static void do_action(int act)
{
    char path[1200];
    switch (act) {
    case ACT_NONE:
        break;
    case ACT_RESUME:
        if (touch_menu_open()) touch_menu_toggle();
        break;
    case ACT_HELP:
        osd_toggle_help();
        break;
    case ACT_QUIT:
        quit = 1;
        break;
    case ACT_TAP:
        g_set.tap_assist = !g_set.tap_assist;
        osd_message("TAP ASSIST %s", g_set.tap_assist ? "ON" : "OFF");
        settings_save();
        break;
    case ACT_CRT:
        g_set.crt = !g_set.crt;
        osd_message("CRT FILTER %s", g_set.crt ? "ON" : "OFF");
        settings_save();
        break;
    case ACT_WIDE:
        g_set.widescreen = (g_set.widescreen + 1) % 3;
        osd_message(g_set.widescreen == 0 ? "WIDESCREEN OFF"
                    : g_set.widescreen == 1 ? "WIDESCREEN ON" : "WIDESCREEN + SOFT EDGES");
        settings_save();
        break;
    case ACT_PICTURE:
        g_set.scale_mode = (g_set.scale_mode + 1) % SCALE_MODES;
        osd_message("PICTURE: %s", osd_scale_name());
        settings_save();
        break;
    case ACT_SLOT_DOWN:
    case ACT_SLOT_UP:
        g_set.slot = (g_set.slot + (act == ACT_SLOT_UP ? 1 : 7)) % 9 + 1;
        osd_message("SAVE SLOT %d", g_set.slot);
        settings_save();
        break;
    case ACT_SAVE:
    case ACT_LOAD:
        if (rec_in) { osd_message("NOT WHILE REPLAYING"); break; }
        state_slot_path(path, sizeof path, g_set.slot);
        if (act == ACT_SAVE) {
            osd_message(state_save_file(path) ? "COULD NOT SAVE SLOT %d" : "STATE %d SAVED", g_set.slot);
        } else if (state_load_file(path)) {
            osd_message("SLOT %d IS EMPTY", g_set.slot);
        } else {
            state_used = 1;
            rewind_clear();
            ws_reset();
            if (audio) SDL_ClearQueuedAudio(audio);
            rec_restart();
            osd_message("STATE %d LOADED", g_set.slot);
        }
        break;
    case ACT_REMAP:
        input_start_remap();
        break;
    case ACT_FULLSCREEN:
        display_set_fullscreen(!g_set.fullscreen);
        settings_save();
        break;
    case ACT_SHOT: {
        char name[32];
        snprintf(name, sizeof name, "shot_%03d.png", shot_no++);
        app_path(path, sizeof path, name);   /* next to the exe / in app storage */
        save_shot(path);
        osd_message("SCREENSHOT %s", name);
        break;
    }
    case ACT_TOUCH_MODE:
        g_set.touch_mode = (g_set.touch_mode + 1) % 3;
        osd_message("TOUCH CONTROLS: %s", g_set.touch_mode == 0 ? "AUTO" : g_set.touch_mode == 1 ? "ON" : "OFF");
        settings_save();
        break;
    }
}

/* ---------------------------------------------------------------- main */
int main(int argc, char **argv)
{
    char rom_path[1024] = "";
    int headless = 0, max_frames = -1, scale = 3, log = 0, mute = 0;
    const char *wav_path = NULL, *record_path = NULL, *replay_path = NULL;
    const char *save_state_path = NULL, *load_state_path = NULL, *rec_dir_opt = NULL;
    int no_record = 0, script_taps = 0, save_state_frame = -1, widescreen_opt = 0, win_w = 0, win_h = 0;
    int native_mode = nat_entry_count > 0 ? 1 : 0;
    uint8_t prev_script = 0;
    int runlog_opt = nat_entry_count > 0;    /* ROM-free (download) builds: off unless --runlog */
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--rom") && i + 1 < argc) snprintf(rom_path, sizeof rom_path, "%s", argv[++i]);
        else if (!strcmp(argv[i], "--headless")) headless = 1;
        else if (!strcmp(argv[i], "--frames") && i + 1 < argc) max_frames = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--input") && i + 1 < argc) parse_script(argv[++i]);
        else if (!strcmp(argv[i], "--scale") && i + 1 < argc) scale = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--log")) log = 1;
        else if (!strcmp(argv[i], "--no-runlog")) runlog_opt = 0;
        else if (!strcmp(argv[i], "--runlog")) runlog_opt = 1;
        else if (!strcmp(argv[i], "--wav") && i + 1 < argc) wav_path = argv[++i];
        else if (!strcmp(argv[i], "--mute")) mute = 1;
        else if (!strcmp(argv[i], "--record") && i + 1 < argc) record_path = argv[++i];
        else if (!strcmp(argv[i], "--replay") && i + 1 < argc) replay_path = argv[++i];
        else if (!strcmp(argv[i], "--no-record")) no_record = 1;
        else if (!strcmp(argv[i], "--script-taps")) script_taps = 1;
        else if (!strcmp(argv[i], "--widescreen")) widescreen_opt = 1;
        else if (!strcmp(argv[i], "--widescreen-soft")) widescreen_opt = 2;
        else if (!strcmp(argv[i], "--settings") && i + 1 < argc) settings_use_file(argv[++i]);
        else if (!strcmp(argv[i], "--rec-dir") && i + 1 < argc) rec_dir_opt = argv[++i];
        else if (!strcmp(argv[i], "--window") && i + 1 < argc) sscanf(argv[++i], "%dx%d", &win_w, &win_h);
        else if (!strcmp(argv[i], "--load-state") && i + 1 < argc) load_state_path = argv[++i];
        else if (!strcmp(argv[i], "--save-state") && i + 1 < argc) {
            const char *s = argv[++i], *c = strchr(s, ':');
            if (c) { save_state_frame = atoi(s); save_state_path = c + 1; }
        }
        else if (!strcmp(argv[i], "--native") && i + 1 < argc) {
            const char *v = argv[++i];
            native_mode = !strcmp(v, "off") ? 0 : !strcmp(v, "shadow") ? 2 : 1;
            if (native_mode && nat_entry_count == 0) {
                fprintf(stderr, "This build has no translated code (run tools/recomp.py, then build).\n");
                native_mode = 0;
            }
        }
        else if (!strcmp(argv[i], "--shot") && i + 1 < argc && nshots < 64) {
            const char *s = argv[++i], *c = strchr(s, ':');
            if (c) { shots[nshots].frame = atoi(s); snprintf(shots[nshots].path, 260, "%s", c + 1); nshots++; }
        } else if (argv[i][0] != '-' && !rom_path[0]) {
            snprintf(rom_path, sizeof rom_path, "%s", argv[i]);   /* a ROM dragged onto the exe */
        } else { fprintf(stderr, "Unknown option: %s\n", argv[i]); return 1; }
    }
    if (!rom_path[0]) {
        default_rom_path(rom_path, sizeof rom_path);
        FILE *f = fopen(rom_path, "rb");
        if (f) fclose(f);
        else if (!find_rom_near_exe(rom_path, sizeof rom_path, ROM_CRC32)) {
#if defined(_WIN32) && !defined(__ANDROID__)
            /* first launch: ask for the ROM and keep a copy next to the exe */
            app_path(rom_path, sizeof rom_path, "Paperboy (USA, Europe).md");
            if (!headless && !rom_dialog_choose(rom_path, ROM_CRC32)) return 1;
#endif
        }
    }
    if (load_rom(rom_path)) {
        if (!headless) {                 /* say where the ROM should go, instead of closing silently */
            char msg[1400];
#ifdef __ANDROID__
            snprintf(msg, sizeof msg, "The Paperboy ROM was not found.\n\nPlease copy\n  Paperboy (USA, Europe).md\nto\n  %s",
                     rom_path);
#else
            snprintf(msg, sizeof msg, "The Paperboy ROM was not found.\n\nPut your Paperboy (USA, Europe) Sega Genesis "
                     "ROM file (unzipped, any name) in this folder:\n  %s\n\nor drag the ROM file onto paperboy.exe.",
                     app_dir());
#endif
            SDL_Log("%s", msg);
            SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Paperboy", msg, NULL);
        }
        return 1;
    }
    g_bus_log = log;
    if (getenv("PC_SAMPLE")) pc_sample_from = atoi(getenv("PC_SAMPLE"));
    if (osd_font_check()) return 1;

    /* Headless runs are tests: always the default settings, whatever settings.ini says. */
    if (headless) settings_defaults(); else settings_load();
    if (headless) g_set.widescreen = widescreen_opt;

    bus_reset();
    vdp_reset();
    m68k_init();
    m68k_set_cpu_type(M68K_CPU_TYPE_68000);
    m68k_set_int_ack_callback(vdp_int_ack);
    m68k_pulse_reset();
    sound_init(48000);
    native_init(native_mode);
    if (load_state_path) {
        if (state_load_file(load_state_path)) { fprintf(stderr, "Cannot load state %s\n", load_state_path); return 1; }
        state_used = 1;
        fprintf(stderr, "loaded state %s (frame %d)\n", load_state_path, g_frame_no);
    }
    if (replay_path) {
        if (open_replay(replay_path)) return 1;
        if (max_frames < 0) max_frames = rec_start + (int)rec_in_len;
    }
    if (wav_path) {
        wav = fopen(wav_path, "wb");
        if (wav) wav_header();
        else fprintf(stderr, "Cannot write %s\n", wav_path);
    }

    if (!headless) {
#ifdef __ANDROID__
        /* SDL's direct USB/Bluetooth controller driver trips a newer Android security rule
         * (RECEIVER_EXPORTED) and switches itself off with an error; controllers work through
         * Android's own input system instead, so don't start it. */
        SDL_SetHint(SDL_HINT_JOYSTICK_HIDAPI, "0");
#endif
        if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_GAMECONTROLLER | SDL_INIT_EVENTS) != 0) {
            fprintf(stderr, "SDL_Init failed: %s\n", SDL_GetError());
            return 1;
        }
        SDL_SetHint(SDL_HINT_GAMECONTROLLER_USE_BUTTON_LABELS, "0");
        if (display_init(scale, win_w, win_h)) { fprintf(stderr, "No window: %s\n", SDL_GetError()); return 1; }
        if (!mute) {
            SDL_AudioSpec want = {0}, have;
            want.freq = 48000;
            want.format = AUDIO_S16SYS;
            want.channels = 2;
            want.samples = 512;
            audio = SDL_OpenAudioDevice(NULL, 0, &want, &have, 0);
            if (!audio) fprintf(stderr, "No sound: %s\n", SDL_GetError());
            else SDL_PauseAudioDevice(audio, 0);
        }
        input_init();
        osd_message("F1 = HELP");
        if (getenv("OSD_HELP")) osd_toggle_help();
    }

    char dir[1024];
    exe_dir_path(dir, sizeof dir, "states");
    if (!headless) make_dir(dir);
    exe_dir_path(rec_dir, sizeof rec_dir, "recordings");
    if (rec_dir_opt) snprintf(rec_dir, sizeof rec_dir, "%s", rec_dir_opt);
    if (record_path) rec_open(record_path);
    else if (!headless && !replay_path && !no_record) {
        make_dir(rec_dir);
        rec_auto = 1;
        rec_open_auto();
    }
    char logdir[1024];
    exe_dir_path(logdir, sizeof logdir, "runlogs");
    if (runlog_opt) make_dir(logdir);
    else runlog_disable();

    int frames_run = 0, rewinding = 0;
    int rewind_test_from = 0, rewind_test_to = 0;     /* test hook REWIND_TEST=FROM-TO (shown frames) */
    if (getenv("REWIND_TEST")) sscanf(getenv("REWIND_TEST"), "%d-%d", &rewind_test_from, &rewind_test_to);
    unsigned shown = 0;
    uint64_t perf_freq = headless ? 1 : SDL_GetPerformanceFrequency();
    uint64_t next = headless ? 0 : SDL_GetPerformanceCounter();
    while (!quit && (max_frames < 0 || g_frame_no < max_frames)) {
        int frame = g_frame_no;
        uint8_t keys = 0;
        g_widescreen = g_set.widescreen != 0;
        g_ws_fade = g_set.widescreen == 2;

        if (!headless) {
            SDL_Event e;
            touch_test_events(shown);            /* test hook TOUCH_SCRIPT */
            input_test_events(shown);            /* test hook PAD_SCRIPT */
            while (SDL_PollEvent(&e)) {
                if (e.type == SDL_QUIT) quit = 1;
                if (e.type == SDL_APP_WILLENTERBACKGROUND) {   /* phone: the app may be closed later */
                    settings_save();
                    if (rec_out) fflush(rec_out);
                }
                if (e.type == SDL_KEYDOWN && !e.key.repeat && !input_remapping()) {
                    SDL_Keycode k = e.key.keysym.sym;
                    int alt = (e.key.keysym.mod & KMOD_ALT) != 0;
                    int act = ACT_NONE;
                    if (k == SDLK_ESCAPE) act = touch_menu_open() ? ACT_RESUME : osd_help_on() ? ACT_HELP : ACT_QUIT;
                    else if (k == SDLK_AC_BACK) touch_menu_toggle();      /* Android back gesture */
                    else if (k == SDLK_F1) act = ACT_HELP;
                    else if (k == SDLK_F2) act = ACT_TAP;
                    else if (k == SDLK_F3) act = ACT_CRT;
                    else if (k == SDLK_F4) act = ACT_WIDE;
                    else if (k == SDLK_F5) act = ACT_SAVE;
                    else if (k == SDLK_F6) act = ACT_PICTURE;
                    else if (k == SDLK_F7) act = ACT_SLOT_DOWN;
                    else if (k == SDLK_F8) act = ACT_SLOT_UP;
                    else if (k == SDLK_F9) act = ACT_LOAD;
                    else if (k == SDLK_F10) act = ACT_REMAP;
                    else if (k == SDLK_F11 || (k == SDLK_RETURN && alt)) act = ACT_FULLSCREEN;
                    else if (k == SDLK_F12) act = ACT_SHOT;
                    do_action(act);
                }
                touch_event(&e);
                input_handle_event(&e);
            }
            do_action(touch_take_action());
            if (quit) break;
            input_frame_tick();
            if (!rec_in) keys = (uint8_t)(input_poll() | touch_pad());
        }
        uint8_t sk = 0;
        script_keys(frame, &sk);
        if (script_taps) {                  /* test path: scripted presses count as live presses */
            input_tap_from_script((uint8_t)(sk & ~prev_script));
            prev_script = sk;
            keys |= sk | input_tap_latched();
        } else
            keys |= sk;
        if (rec_in) keys = frame - rec_start < rec_in_len ? rec_in[frame - rec_start] : 0;

        int emulate = 1;
        if (!headless && (input_remapping() || touch_menu_open())) emulate = 0;   /* paused in menus */
        int test_rewind = rewind_test_to > 0 && (int)shown >= rewind_test_from && (int)shown < rewind_test_to;
        if (!headless && !rec_in && !touch_menu_open() && (input_rewind_held() || touch_rewind_held() || test_rewind)) {
            emulate = 0;
            if (!rewinding) { rewinding = 1; if (audio) SDL_ClearQueuedAudio(audio); }
            if ((shown & 1) == 0) {           /* step back one snapshot every other shown frame */
                if (rewind_pop() == 0) {
                    ws_reset();
                    g_pad[0] = 0;
                    run_frame(g_frame_no);
                    g_frame_no++;
                    sound_out(0);
                    osd_message("<< REWINDING - LET GO TO PLAY");
                } else
                    osd_message("CAN'T GO FURTHER BACK - LET GO TO PLAY");
            }
        } else if (rewinding) {
            rewinding = 0;
            rec_restart();
            osd_message("PLAYING FROM HERE");
        }

        if (emulate) {
            g_pad[0] = keys;
            if (rec_out && (max_frames < 0 || frame < max_frames)) {
                fputc(keys, rec_out);
                if (frame % 60 == 0) fflush(rec_out);
            }
            unsigned reads_before = g_pad_reads;
            run_frame(frame);
            if (g_pad_reads != reads_before) input_game_read_pad();   /* the game has seen the taps */
            g_frame_no = frame + 1;
            frames_run++;
            if (!headless && frame % 4 == 0) rewind_push();
            sound_frame_done(frame);
            sound_out(!headless);
            ws_after_frame();                /* widescreen: objects for the side columns */
            if (frame == save_state_frame && save_state_path)
                fprintf(stderr, state_save_file(save_state_path) ? "Cannot save state %s\n" : "saved state %s\n",
                        save_state_path);
            for (int i = 0; i < nshots; i++)
                if (shots[i].frame == frame) save_shot(shots[i].path);
            if (log && frame % 60 == 0)
                fprintf(stderr, "[frame %5d] pc %06X sr %04X\n", frame,
                        m68k_get_reg(NULL, M68K_REG_PC), m68k_get_reg(NULL, M68K_REG_SR));
        }

        if (!headless) {
            display_present(&g_frame[0][0], g_frame_width, VISIBLE_LINES, SCREEN_W_MAX);
            shown++;
            /* hold 60 frames per second even if vsync is off or the display is faster */
            next += perf_freq / 60;
            uint64_t now = SDL_GetPerformanceCounter();
            if (now < next) SDL_Delay((Uint32)((next - now) * 1000 / perf_freq));
            else if (now - next > perf_freq / 10) next = now;
        }
    }
    if (rec_out) { fclose(rec_out); fprintf(stderr, "input recording closed\n"); }
    runlog_write(logdir, frames_run);
    native_finish();
    if (wav) { wav_header(); fclose(wav); fprintf(stderr, "sound saved to %s\n", wav_path); }
    if (pc_sample_from >= 0) print_pc_samples();
    if (!headless) { settings_save(); display_shutdown(); SDL_Quit(); }
    return 0;
}
