/* Paperboy native runtime: entry point and frame loop.
 *
 * Usage: paperboy [options]
 *   --rom PATH          ROM file (default: ..\rom\Paperboy (USA, Europe).md next to the exe)
 *   --headless          no window; runs as fast as possible
 *   --frames N          stop after N frames
 *   --input "F:KEYS,ÃƒÆ’Ã†â€™Ãƒâ€ Ã¢â‚¬â„¢ÃƒÆ’Ã¢â‚¬Â ÃƒÂ¢Ã¢â€šÂ¬Ã¢â€žÂ¢ÃƒÆ’Ã†â€™ÃƒÂ¢Ã¢â€šÂ¬Ã‚Â ÃƒÆ’Ã‚Â¢ÃƒÂ¢Ã¢â‚¬Å¡Ã‚Â¬ÃƒÂ¢Ã¢â‚¬Å¾Ã‚Â¢ÃƒÆ’Ã†â€™Ãƒâ€ Ã¢â‚¬â„¢ÃƒÆ’Ã‚Â¢ÃƒÂ¢Ã¢â‚¬Å¡Ã‚Â¬Ãƒâ€šÃ‚Â ÃƒÆ’Ã†â€™Ãƒâ€šÃ‚Â¢ÃƒÆ’Ã‚Â¢ÃƒÂ¢Ã¢â€šÂ¬Ã…Â¡Ãƒâ€šÃ‚Â¬ÃƒÆ’Ã‚Â¢ÃƒÂ¢Ã¢â€šÂ¬Ã…Â¾Ãƒâ€šÃ‚Â¢ÃƒÆ’Ã†â€™Ãƒâ€ Ã¢â‚¬â„¢ÃƒÆ’Ã¢â‚¬Â ÃƒÂ¢Ã¢â€šÂ¬Ã¢â€žÂ¢ÃƒÆ’Ã†â€™Ãƒâ€šÃ‚Â¢ÃƒÆ’Ã‚Â¢ÃƒÂ¢Ã¢â€šÂ¬Ã…Â¡Ãƒâ€šÃ‚Â¬ÃƒÆ’Ã¢â‚¬Å¡Ãƒâ€šÃ‚Â ÃƒÆ’Ã†â€™Ãƒâ€ Ã¢â‚¬â„¢ÃƒÆ’Ã¢â‚¬Å¡Ãƒâ€šÃ‚Â¢ÃƒÆ’Ã†â€™Ãƒâ€šÃ‚Â¢ÃƒÆ’Ã‚Â¢ÃƒÂ¢Ã¢â‚¬Å¡Ã‚Â¬Ãƒâ€¦Ã‚Â¡ÃƒÆ’Ã¢â‚¬Å¡Ãƒâ€šÃ‚Â¬ÃƒÆ’Ã†â€™Ãƒâ€šÃ‚Â¢ÃƒÆ’Ã‚Â¢ÃƒÂ¢Ã¢â‚¬Å¡Ã‚Â¬Ãƒâ€¦Ã‚Â¾ÃƒÆ’Ã¢â‚¬Å¡Ãƒâ€šÃ‚Â¢ÃƒÆ’Ã†â€™Ãƒâ€ Ã¢â‚¬â„¢ÃƒÆ’Ã¢â‚¬Â ÃƒÂ¢Ã¢â€šÂ¬Ã¢â€žÂ¢ÃƒÆ’Ã†â€™ÃƒÂ¢Ã¢â€šÂ¬Ã‚Â ÃƒÆ’Ã‚Â¢ÃƒÂ¢Ã¢â‚¬Å¡Ã‚Â¬ÃƒÂ¢Ã¢â‚¬Å¾Ã‚Â¢ÃƒÆ’Ã†â€™Ãƒâ€ Ã¢â‚¬â„¢ÃƒÆ’Ã¢â‚¬Å¡Ãƒâ€šÃ‚Â¢ÃƒÆ’Ã†â€™Ãƒâ€šÃ‚Â¢ÃƒÆ’Ã‚Â¢ÃƒÂ¢Ã¢â‚¬Å¡Ã‚Â¬Ãƒâ€¦Ã‚Â¡ÃƒÆ’Ã¢â‚¬Å¡Ãƒâ€šÃ‚Â¬ÃƒÆ’Ã†â€™ÃƒÂ¢Ã¢â€šÂ¬Ã‚Â¦ÃƒÆ’Ã¢â‚¬Å¡Ãƒâ€šÃ‚Â¡ÃƒÆ’Ã†â€™Ãƒâ€ Ã¢â‚¬â„¢ÃƒÆ’Ã¢â‚¬Â ÃƒÂ¢Ã¢â€šÂ¬Ã¢â€žÂ¢ÃƒÆ’Ã†â€™Ãƒâ€šÃ‚Â¢ÃƒÆ’Ã‚Â¢ÃƒÂ¢Ã¢â€šÂ¬Ã…Â¡Ãƒâ€šÃ‚Â¬ÃƒÆ’Ã¢â‚¬Â¦Ãƒâ€šÃ‚Â¡ÃƒÆ’Ã†â€™Ãƒâ€ Ã¢â‚¬â„¢ÃƒÆ’Ã‚Â¢ÃƒÂ¢Ã¢â‚¬Å¡Ã‚Â¬Ãƒâ€¦Ã‚Â¡ÃƒÆ’Ã†â€™ÃƒÂ¢Ã¢â€šÂ¬Ã…Â¡ÃƒÆ’Ã¢â‚¬Å¡Ãƒâ€šÃ‚Â¢ÃƒÆ’Ã†â€™Ãƒâ€ Ã¢â‚¬â„¢ÃƒÆ’Ã¢â‚¬Â ÃƒÂ¢Ã¢â€šÂ¬Ã¢â€žÂ¢ÃƒÆ’Ã†â€™ÃƒÂ¢Ã¢â€šÂ¬Ã‚Â ÃƒÆ’Ã‚Â¢ÃƒÂ¢Ã¢â‚¬Å¡Ã‚Â¬ÃƒÂ¢Ã¢â‚¬Å¾Ã‚Â¢ÃƒÆ’Ã†â€™Ãƒâ€ Ã¢â‚¬â„¢ÃƒÆ’Ã‚Â¢ÃƒÂ¢Ã¢â‚¬Å¡Ã‚Â¬Ãƒâ€šÃ‚Â ÃƒÆ’Ã†â€™Ãƒâ€šÃ‚Â¢ÃƒÆ’Ã‚Â¢ÃƒÂ¢Ã¢â€šÂ¬Ã…Â¡Ãƒâ€šÃ‚Â¬ÃƒÆ’Ã‚Â¢ÃƒÂ¢Ã¢â€šÂ¬Ã…Â¾Ãƒâ€šÃ‚Â¢ÃƒÆ’Ã†â€™Ãƒâ€ Ã¢â‚¬â„¢ÃƒÆ’Ã¢â‚¬Â ÃƒÂ¢Ã¢â€šÂ¬Ã¢â€žÂ¢ÃƒÆ’Ã†â€™Ãƒâ€šÃ‚Â¢ÃƒÆ’Ã‚Â¢ÃƒÂ¢Ã¢â€šÂ¬Ã…Â¡Ãƒâ€šÃ‚Â¬ÃƒÆ’Ã¢â‚¬Â¦Ãƒâ€šÃ‚Â¡ÃƒÆ’Ã†â€™Ãƒâ€ Ã¢â‚¬â„¢ÃƒÆ’Ã‚Â¢ÃƒÂ¢Ã¢â‚¬Å¡Ã‚Â¬Ãƒâ€¦Ã‚Â¡ÃƒÆ’Ã†â€™ÃƒÂ¢Ã¢â€šÂ¬Ã…Â¡ÃƒÆ’Ã¢â‚¬Å¡Ãƒâ€šÃ‚Â¢ÃƒÆ’Ã†â€™Ãƒâ€ Ã¢â‚¬â„¢ÃƒÆ’Ã¢â‚¬Â ÃƒÂ¢Ã¢â€šÂ¬Ã¢â€žÂ¢ÃƒÆ’Ã†â€™ÃƒÂ¢Ã¢â€šÂ¬Ã‚Â ÃƒÆ’Ã‚Â¢ÃƒÂ¢Ã¢â‚¬Å¡Ã‚Â¬ÃƒÂ¢Ã¢â‚¬Å¾Ã‚Â¢ÃƒÆ’Ã†â€™Ãƒâ€ Ã¢â‚¬â„¢ÃƒÆ’Ã‚Â¢ÃƒÂ¢Ã¢â‚¬Å¡Ã‚Â¬Ãƒâ€¦Ã‚Â¡ÃƒÆ’Ã†â€™ÃƒÂ¢Ã¢â€šÂ¬Ã…Â¡ÃƒÆ’Ã¢â‚¬Å¡Ãƒâ€šÃ‚Â¢ÃƒÆ’Ã†â€™Ãƒâ€ Ã¢â‚¬â„¢ÃƒÆ’Ã¢â‚¬Â ÃƒÂ¢Ã¢â€šÂ¬Ã¢â€žÂ¢ÃƒÆ’Ã†â€™ÃƒÂ¢Ã¢â€šÂ¬Ã…Â¡ÃƒÆ’Ã¢â‚¬Å¡Ãƒâ€šÃ‚Â¢ÃƒÆ’Ã†â€™Ãƒâ€ Ã¢â‚¬â„¢ÃƒÆ’Ã¢â‚¬Å¡Ãƒâ€šÃ‚Â¢ÃƒÆ’Ã†â€™Ãƒâ€šÃ‚Â¢ÃƒÆ’Ã‚Â¢ÃƒÂ¢Ã¢â‚¬Å¡Ã‚Â¬Ãƒâ€¦Ã‚Â¡ÃƒÆ’Ã¢â‚¬Å¡Ãƒâ€šÃ‚Â¬ÃƒÆ’Ã†â€™ÃƒÂ¢Ã¢â€šÂ¬Ã‚Â¦ÃƒÆ’Ã¢â‚¬Å¡Ãƒâ€šÃ‚Â¡ÃƒÆ’Ã†â€™Ãƒâ€ Ã¢â‚¬â„¢ÃƒÆ’Ã‚Â¢ÃƒÂ¢Ã¢â‚¬Å¡Ã‚Â¬Ãƒâ€¦Ã‚Â¡ÃƒÆ’Ã†â€™ÃƒÂ¢Ã¢â€šÂ¬Ã…Â¡ÃƒÆ’Ã¢â‚¬Å¡Ãƒâ€šÃ‚Â¬ÃƒÆ’Ã†â€™Ãƒâ€ Ã¢â‚¬â„¢ÃƒÆ’Ã¢â‚¬Â ÃƒÂ¢Ã¢â€šÂ¬Ã¢â€žÂ¢ÃƒÆ’Ã†â€™Ãƒâ€šÃ‚Â¢ÃƒÆ’Ã‚Â¢ÃƒÂ¢Ã¢â€šÂ¬Ã…Â¡Ãƒâ€šÃ‚Â¬ÃƒÆ’Ã¢â‚¬Å¡Ãƒâ€šÃ‚Â¦ÃƒÆ’Ã†â€™Ãƒâ€ Ã¢â‚¬â„¢ÃƒÆ’Ã‚Â¢ÃƒÂ¢Ã¢â‚¬Å¡Ã‚Â¬Ãƒâ€¦Ã‚Â¡ÃƒÆ’Ã†â€™ÃƒÂ¢Ã¢â€šÂ¬Ã…Â¡ÃƒÆ’Ã¢â‚¬Å¡Ãƒâ€šÃ‚Â¡ÃƒÆ’Ã†â€™Ãƒâ€ Ã¢â‚¬â„¢ÃƒÆ’Ã¢â‚¬Â ÃƒÂ¢Ã¢â€šÂ¬Ã¢â€žÂ¢ÃƒÆ’Ã†â€™ÃƒÂ¢Ã¢â€šÂ¬Ã‚Â ÃƒÆ’Ã‚Â¢ÃƒÂ¢Ã¢â‚¬Å¡Ã‚Â¬ÃƒÂ¢Ã¢â‚¬Å¾Ã‚Â¢ÃƒÆ’Ã†â€™Ãƒâ€ Ã¢â‚¬â„¢ÃƒÆ’Ã¢â‚¬Å¡Ãƒâ€šÃ‚Â¢ÃƒÆ’Ã†â€™Ãƒâ€šÃ‚Â¢ÃƒÆ’Ã‚Â¢ÃƒÂ¢Ã¢â‚¬Å¡Ã‚Â¬Ãƒâ€¦Ã‚Â¡ÃƒÆ’Ã¢â‚¬Å¡Ãƒâ€šÃ‚Â¬ÃƒÆ’Ã†â€™ÃƒÂ¢Ã¢â€šÂ¬Ã‚Â¦ÃƒÆ’Ã¢â‚¬Å¡Ãƒâ€šÃ‚Â¡ÃƒÆ’Ã†â€™Ãƒâ€ Ã¢â‚¬â„¢ÃƒÆ’Ã¢â‚¬Â ÃƒÂ¢Ã¢â€šÂ¬Ã¢â€žÂ¢ÃƒÆ’Ã†â€™Ãƒâ€šÃ‚Â¢ÃƒÆ’Ã‚Â¢ÃƒÂ¢Ã¢â€šÂ¬Ã…Â¡Ãƒâ€šÃ‚Â¬ÃƒÆ’Ã¢â‚¬Â¦Ãƒâ€šÃ‚Â¡ÃƒÆ’Ã†â€™Ãƒâ€ Ã¢â‚¬â„¢ÃƒÆ’Ã‚Â¢ÃƒÂ¢Ã¢â‚¬Å¡Ã‚Â¬Ãƒâ€¦Ã‚Â¡ÃƒÆ’Ã†â€™ÃƒÂ¢Ã¢â€šÂ¬Ã…Â¡ÃƒÆ’Ã¢â‚¬Å¡Ãƒâ€šÃ‚Â¬ÃƒÆ’Ã†â€™Ãƒâ€ Ã¢â‚¬â„¢ÃƒÆ’Ã¢â‚¬Â ÃƒÂ¢Ã¢â€šÂ¬Ã¢â€žÂ¢ÃƒÆ’Ã†â€™ÃƒÂ¢Ã¢â€šÂ¬Ã‚Â ÃƒÆ’Ã‚Â¢ÃƒÂ¢Ã¢â‚¬Å¡Ã‚Â¬ÃƒÂ¢Ã¢â‚¬Å¾Ã‚Â¢ÃƒÆ’Ã†â€™Ãƒâ€ Ã¢â‚¬â„¢ÃƒÆ’Ã‚Â¢ÃƒÂ¢Ã¢â‚¬Å¡Ã‚Â¬Ãƒâ€šÃ‚Â ÃƒÆ’Ã†â€™Ãƒâ€šÃ‚Â¢ÃƒÆ’Ã‚Â¢ÃƒÂ¢Ã¢â€šÂ¬Ã…Â¡Ãƒâ€šÃ‚Â¬ÃƒÆ’Ã‚Â¢ÃƒÂ¢Ã¢â€šÂ¬Ã…Â¾Ãƒâ€šÃ‚Â¢ÃƒÆ’Ã†â€™Ãƒâ€ Ã¢â‚¬â„¢ÃƒÆ’Ã¢â‚¬Â ÃƒÂ¢Ã¢â€šÂ¬Ã¢â€žÂ¢ÃƒÆ’Ã†â€™ÃƒÂ¢Ã¢â€šÂ¬Ã…Â¡ÃƒÆ’Ã¢â‚¬Å¡Ãƒâ€šÃ‚Â¢ÃƒÆ’Ã†â€™Ãƒâ€ Ã¢â‚¬â„¢ÃƒÆ’Ã¢â‚¬Å¡Ãƒâ€šÃ‚Â¢ÃƒÆ’Ã†â€™Ãƒâ€šÃ‚Â¢ÃƒÆ’Ã‚Â¢ÃƒÂ¢Ã¢â€šÂ¬Ã…Â¡Ãƒâ€šÃ‚Â¬ÃƒÆ’Ã¢â‚¬Â¦Ãƒâ€šÃ‚Â¡ÃƒÆ’Ã†â€™ÃƒÂ¢Ã¢â€šÂ¬Ã…Â¡ÃƒÆ’Ã¢â‚¬Å¡Ãƒâ€šÃ‚Â¬ÃƒÆ’Ã†â€™Ãƒâ€ Ã¢â‚¬â„¢ÃƒÆ’Ã‚Â¢ÃƒÂ¢Ã¢â‚¬Å¡Ã‚Â¬Ãƒâ€šÃ‚Â¦ÃƒÆ’Ã†â€™ÃƒÂ¢Ã¢â€šÂ¬Ã…Â¡ÃƒÆ’Ã¢â‚¬Å¡Ãƒâ€šÃ‚Â¡ÃƒÆ’Ã†â€™Ãƒâ€ Ã¢â‚¬â„¢ÃƒÆ’Ã¢â‚¬Â ÃƒÂ¢Ã¢â€šÂ¬Ã¢â€žÂ¢ÃƒÆ’Ã†â€™ÃƒÂ¢Ã¢â€šÂ¬Ã‚Â ÃƒÆ’Ã‚Â¢ÃƒÂ¢Ã¢â‚¬Å¡Ã‚Â¬ÃƒÂ¢Ã¢â‚¬Å¾Ã‚Â¢ÃƒÆ’Ã†â€™Ãƒâ€ Ã¢â‚¬â„¢ÃƒÆ’Ã¢â‚¬Å¡Ãƒâ€šÃ‚Â¢ÃƒÆ’Ã†â€™Ãƒâ€šÃ‚Â¢ÃƒÆ’Ã‚Â¢ÃƒÂ¢Ã¢â‚¬Å¡Ã‚Â¬Ãƒâ€¦Ã‚Â¡ÃƒÆ’Ã¢â‚¬Å¡Ãƒâ€šÃ‚Â¬ÃƒÆ’Ã†â€™ÃƒÂ¢Ã¢â€šÂ¬Ã‚Â¦ÃƒÆ’Ã¢â‚¬Å¡Ãƒâ€šÃ‚Â¡ÃƒÆ’Ã†â€™Ãƒâ€ Ã¢â‚¬â„¢ÃƒÆ’Ã¢â‚¬Â ÃƒÂ¢Ã¢â€šÂ¬Ã¢â€žÂ¢ÃƒÆ’Ã†â€™Ãƒâ€šÃ‚Â¢ÃƒÆ’Ã‚Â¢ÃƒÂ¢Ã¢â€šÂ¬Ã…Â¡Ãƒâ€šÃ‚Â¬ÃƒÆ’Ã¢â‚¬Â¦Ãƒâ€šÃ‚Â¡ÃƒÆ’Ã†â€™Ãƒâ€ Ã¢â‚¬â„¢ÃƒÆ’Ã‚Â¢ÃƒÂ¢Ã¢â‚¬Å¡Ã‚Â¬Ãƒâ€¦Ã‚Â¡ÃƒÆ’Ã†â€™ÃƒÂ¢Ã¢â€šÂ¬Ã…Â¡ÃƒÆ’Ã¢â‚¬Å¡Ãƒâ€šÃ‚Â¦"  from frame F hold KEYS (U D L R A B C S, '-' = none)
 *   --shot F:FILE.png   save a screenshot after frame F (repeatable)
 *   --scale N           window scale (default 3)
 *   --log               print the program counter once a second, and unmapped bus accesses
 *   --no-runlog         do not write the runtime log (build\runlogs\run_<time>.json)
 *   --wav FILE.wav      record the sound (48 kHz stereo)
 *   --mute              no sound output (the sound chips still run)
 *   --record FILE       record the controller input to FILE (windowed sessions record to
 *                       build\recordings\rec_<time>.pbrec automatically; --no-record stops that)
 *   --replay FILE       play back a recording instead of live input (stops at its end)
 *   --script-taps       (testing) send --input presses through tap assist, like live keys
 *   --native MODE       off (interpreter only), on (translated code; default when built in),
 *                       shadow (translated code checked against the interpreter)
 *
 * Keys: arrows = D-pad, Z/X/C = A/B/C, Enter = Start, F2 = tap assist on/off,
 * F12 = screenshot, Esc = quit.
 * A game controller also works (A/B/X = A/B/C, Start).
 */
#include <stdlib.h>
#include <string.h>
#include <direct.h>
#include <time.h>
#include <SDL.h>
#include "genesis.h"
#include "m68k.h"
#include "recomp_rt_public.h"

#define ROM_CRC32 0x0A44819Bu

uint64_t g_cycles;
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

/* ---------------------------------------------------------------- live input and tap assist
 * Tap assist: a fresh press of a key or button stays pressed until the game has actually read
 * the controller once. Paperboy's menus and name entry read it only every 10-11 frames, and
 * only see buttons held at that instant, so quick taps were often missed. During play the game
 * reads every frame, so nothing changes there. Saved in build\settings.ini; F2 toggles it. */
static int      tap_assist = 1;
static uint8_t  tap_latched;           /* pressed since the game last read the pad */
static char settings_path[1024];

static const struct { SDL_Scancode key; SDL_GameControllerButton button; uint8_t bit; } key_map[] = {
    {SDL_SCANCODE_UP, SDL_CONTROLLER_BUTTON_DPAD_UP, PAD_U},
    {SDL_SCANCODE_DOWN, SDL_CONTROLLER_BUTTON_DPAD_DOWN, PAD_D},
    {SDL_SCANCODE_LEFT, SDL_CONTROLLER_BUTTON_DPAD_LEFT, PAD_L},
    {SDL_SCANCODE_RIGHT, SDL_CONTROLLER_BUTTON_DPAD_RIGHT, PAD_R},
    {SDL_SCANCODE_Z, SDL_CONTROLLER_BUTTON_A, PAD_A},
    {SDL_SCANCODE_X, SDL_CONTROLLER_BUTTON_B, PAD_B},
    {SDL_SCANCODE_C, SDL_CONTROLLER_BUTTON_X, PAD_C},
    {SDL_SCANCODE_RETURN, SDL_CONTROLLER_BUTTON_START, PAD_S},
};
#define KEY_COUNT (int)(sizeof key_map / sizeof key_map[0])

static void tap_pressed(uint8_t bit)
{
    if (tap_assist) tap_latched |= bit;
}

/* Keys held now, plus taps the game has not read yet. */
static uint8_t live_keys(SDL_GameController *pad)
{
    uint8_t keys = 0;
    const Uint8 *k = SDL_GetKeyboardState(NULL);
    for (int i = 0; i < KEY_COUNT; i++) {
        if (k[key_map[i].key]) keys |= key_map[i].bit;
        if (pad && SDL_GameControllerGetButton(pad, key_map[i].button)) keys |= key_map[i].bit;
    }
    return keys | tap_latched;
}

static void load_settings(void)
{
    char *base = SDL_GetBasePath();
    snprintf(settings_path, sizeof settings_path, "%ssettings.ini", base ? base : "");
    SDL_free(base);
    FILE *f = fopen(settings_path, "r");
    if (!f) return;
    char line[128];
    while (fgets(line, sizeof line, f))
        if (!strncmp(line, "tap_assist=", 11)) tap_assist = atoi(line + 11) != 0;
    fclose(f);
}

static void save_settings(void)
{
    FILE *f = fopen(settings_path, "w");
    if (!f) return;
    fprintf(f, "tap_assist=%d\n", tap_assist);
    fclose(f);
}

static void set_title(SDL_Window *win)
{
    char t[160];
    snprintf(t, sizeof t, "Paperboy (native runtime) - F2: tap assist %s", tap_assist ? "ON" : "OFF");
    SDL_SetWindowTitle(win, t);
}

/* ---------------------------------------------------------------- input recordings
 * File: "PBREC1\0\0" then one byte per frame = the pad state the game saw (after tap assist).
 * Written as the session goes, so a crash or a forced close still leaves a usable file. */
static FILE    *rec_out;
static uint8_t *rec_in;
static long     rec_in_len;

static int open_replay(const char *path)
{
    FILE *f = fopen(path, "rb");
    if (!f) { fprintf(stderr, "Cannot open recording %s\n", path); return -1; }
    char hdr[8];
    if (fread(hdr, 1, 8, f) != 8 || memcmp(hdr, "PBREC1", 6)) {
        fprintf(stderr, "%s is not a Paperboy input recording\n", path);
        fclose(f);
        return -1;
    }
    fseek(f, 0, SEEK_END);
    rec_in_len = ftell(f) - 8;
    fseek(f, 8, SEEK_SET);
    rec_in = malloc((size_t)rec_in_len + 1);
    rec_in_len = (long)fread(rec_in, 1, (size_t)rec_in_len, f);
    fclose(f);
    fprintf(stderr, "replaying %s (%ld frames)\n", path, rec_in_len);
    return 0;
}

static void open_record(const char *path)
{
    rec_out = fopen(path, "wb");
    if (!rec_out) { fprintf(stderr, "Cannot write recording %s\n", path); return; }
    fwrite("PBREC1\0\0", 1, 8, rec_out);
    fprintf(stderr, "recording input to %s\n", path);
}

/* ---------------------------------------------------------------- main */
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

int main(int argc, char **argv)
{
    char rom_path[1024] = "";
    int headless = 0, max_frames = -1, scale = 3, log = 0, mute = 0;
    const char *wav_path = NULL, *record_path = NULL, *replay_path = NULL;
    int no_record = 0, script_taps = 0;
    uint8_t prev_script = 0;
    int native_mode = nat_entry_count > 0 ? 1 : 0;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--rom") && i + 1 < argc) snprintf(rom_path, sizeof rom_path, "%s", argv[++i]);
        else if (!strcmp(argv[i], "--headless")) headless = 1;
        else if (!strcmp(argv[i], "--frames") && i + 1 < argc) max_frames = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--input") && i + 1 < argc) parse_script(argv[++i]);
        else if (!strcmp(argv[i], "--scale") && i + 1 < argc) scale = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--log")) log = 1;
        else if (!strcmp(argv[i], "--no-runlog")) runlog_disable();
        else if (!strcmp(argv[i], "--wav") && i + 1 < argc) wav_path = argv[++i];
        else if (!strcmp(argv[i], "--mute")) mute = 1;
        else if (!strcmp(argv[i], "--record") && i + 1 < argc) record_path = argv[++i];
        else if (!strcmp(argv[i], "--replay") && i + 1 < argc) replay_path = argv[++i];
        else if (!strcmp(argv[i], "--no-record")) no_record = 1;
        else if (!strcmp(argv[i], "--script-taps")) script_taps = 1;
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
        } else { fprintf(stderr, "Unknown option: %s\n", argv[i]); return 1; }
    }
    if (!rom_path[0]) {
        char *base = SDL_GetBasePath();
        snprintf(rom_path, sizeof rom_path, "%s..\\rom\\Paperboy (USA, Europe).md", base ? base : "");
        SDL_free(base);
    }
    if (load_rom(rom_path)) return 1;
    if (replay_path) {
        if (open_replay(replay_path)) return 1;
        if (max_frames < 0) max_frames = (int)rec_in_len;
    }
    load_settings();
    g_bus_log = log;
    if (getenv("PC_SAMPLE")) pc_sample_from = atoi(getenv("PC_SAMPLE"));

    bus_reset();
    vdp_reset();
    m68k_init();
    m68k_set_cpu_type(M68K_CPU_TYPE_68000);
    m68k_set_int_ack_callback(vdp_int_ack);
    m68k_pulse_reset();
    sound_init(48000);
    native_init(native_mode);
    if (wav_path) {
        wav = fopen(wav_path, "wb");
        if (wav) wav_header();
        else fprintf(stderr, "Cannot write %s\n", wav_path);
    }

    SDL_Window *win = NULL;
    SDL_Renderer *ren = NULL;
    SDL_Texture *tex = NULL;
    SDL_GameController *pad = NULL;
    SDL_AudioDeviceID audio = 0;
    if (!headless) {
        if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_GAMECONTROLLER | SDL_INIT_EVENTS) != 0) {
            fprintf(stderr, "SDL_Init failed: %s\n", SDL_GetError());
            return 1;
        }
        win = SDL_CreateWindow("Paperboy (native runtime)", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
                               320 * scale, 224 * scale, SDL_WINDOW_RESIZABLE);
        ren = SDL_CreateRenderer(win, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
        SDL_RenderSetLogicalSize(ren, 320, 224);
        tex = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, SCREEN_W_MAX, VISIBLE_LINES);
        SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "0");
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
        set_title(win);
    }
    if (!record_path && !headless && !replay_path && !no_record) {
        static char auto_rec[1024];
        char *base = SDL_GetBasePath();
        time_t t = time(NULL);
        struct tm *lt = localtime(&t);
        char dir[900];
        snprintf(dir, sizeof dir, "%srecordings", base ? base : "");
        SDL_free(base);
        _mkdir(dir);
        snprintf(auto_rec, sizeof auto_rec, "%s\\rec_%04d%02d%02d_%02d%02d%02d.pbrec", dir, lt->tm_year + 1900,
                 lt->tm_mon + 1, lt->tm_mday, lt->tm_hour, lt->tm_min, lt->tm_sec);
        record_path = auto_rec;
    }
    if (record_path) open_record(record_path);

    char logdir[1024];
    {
        char *base = SDL_GetBasePath();
        snprintf(logdir, sizeof logdir, "%srunlogs", base ? base : "");
        SDL_free(base);
        _mkdir(logdir);
    }
    int frames_run = 0;
    uint64_t perf_freq = headless ? 1 : SDL_GetPerformanceFrequency();
    uint64_t next = headless ? 0 : SDL_GetPerformanceCounter();
    int shot_no = 0;
    for (int frame = 0; max_frames < 0 || frame < max_frames; frame++) {
        uint8_t keys = 0;
        if (!headless) {
            SDL_Event e;
            while (SDL_PollEvent(&e)) {
                if (e.type == SDL_QUIT) max_frames = frame;
                if (e.type == SDL_KEYDOWN && e.key.keysym.sym == SDLK_ESCAPE) max_frames = frame;
                if (e.type == SDL_KEYDOWN && e.key.keysym.sym == SDLK_F12) {
                    char p[64];
                    snprintf(p, sizeof p, "shot_%03d.png", shot_no++);
                    save_shot(p);
                }
                if (e.type == SDL_CONTROLLERDEVICEADDED && !pad) pad = SDL_GameControllerOpen(e.cdevice.which);
                if (e.type == SDL_KEYDOWN && e.key.keysym.sym == SDLK_F2 && !e.key.repeat) {
                    tap_assist = !tap_assist;
                    tap_latched = 0;
                    save_settings();
                    set_title(win);
                }
                /* fresh presses start the tap-assist window (also catches taps shorter than a frame) */
                if (e.type == SDL_KEYDOWN && !e.key.repeat)
                    for (int i = 0; i < KEY_COUNT; i++)
                        if (e.key.keysym.scancode == key_map[i].key) tap_pressed(key_map[i].bit);
                if (e.type == SDL_CONTROLLERBUTTONDOWN)
                    for (int i = 0; i < KEY_COUNT; i++)
                        if (e.cbutton.button == key_map[i].button) tap_pressed(key_map[i].bit);
            }
            if (!replay_path) keys = live_keys(pad);
        }
        uint8_t sk = 0;
        script_keys(frame, &sk);
        if (script_taps) {                  /* test path: scripted presses count as live presses */
            for (int b = 0; b < 8; b++)
                if ((sk & (1 << b)) && !(prev_script & (1 << b))) tap_pressed((uint8_t)(1 << b));
            prev_script = sk;
            keys |= sk | tap_latched;
        } else
            keys |= sk;
        if (rec_in) keys = frame < rec_in_len ? rec_in[frame] : 0;
        g_pad[0] = keys;
        if (rec_out && (max_frames < 0 || frame < max_frames)) {
            fputc(keys, rec_out);
            if (frame % 60 == 0) fflush(rec_out);
        }
        if (max_frames >= 0 && frame >= max_frames) break;

        unsigned reads_before = g_pad_reads;
        run_frame(frame);
        if (g_pad_reads != reads_before) tap_latched = 0;    /* the game has seen the taps */
        frames_run = frame + 1;
        sound_frame_done(frame);

        {   /* sound: about 800 stereo frames per video frame */
            static int16_t snd[4096 * 2];
            int n = sound_take(snd, 4096);
            if (wav && n) { fwrite(snd, 4, (size_t)n, wav); wav_bytes += (uint32_t)n * 4; }
            /* keep the queue short (~70 ms) so sound stays in step with the picture */
            if (audio && n && SDL_GetQueuedAudioSize(audio) < 48000 * 4 * 70 / 1000)
                SDL_QueueAudio(audio, snd, (Uint32)n * 4);
        }

        for (int i = 0; i < nshots; i++)
            if (shots[i].frame == frame) save_shot(shots[i].path);
        if (log && frame % 60 == 0)
            fprintf(stderr, "[frame %5d] pc %06X sr %04X\n", frame,
                    m68k_get_reg(NULL, M68K_REG_PC), m68k_get_reg(NULL, M68K_REG_SR));

        if (!headless) {
            SDL_UpdateTexture(tex, NULL, g_frame, SCREEN_W_MAX * 4);
            SDL_Rect src = {0, 0, g_frame_width, VISIBLE_LINES};
            SDL_RenderClear(ren);
            SDL_RenderCopy(ren, tex, &src, NULL);
            SDL_RenderPresent(ren);
            /* hold 60 frames per second even if vsync is off or the display is faster */
            next += perf_freq / 60;
            uint64_t now = SDL_GetPerformanceCounter();
            if (now < next) SDL_Delay((Uint32)((next - now) * 1000 / perf_freq));
            else if (now - next > perf_freq / 10) next = now;
        }
    }
    if (rec_out) { fclose(rec_out); fprintf(stderr, "input recording: %d frames\n", frames_run); }
    runlog_write(logdir, frames_run);
    native_finish();
    if (wav) { wav_header(); fclose(wav); fprintf(stderr, "sound saved to %s\n", wav_path); }
    if (pc_sample_from >= 0) print_pc_samples();
    if (!headless) SDL_Quit();
    return 0;
}
