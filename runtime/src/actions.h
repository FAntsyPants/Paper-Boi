/* Things the player can ask for, from a key (F1-F12) or the touch menu. main.c carries them out. */
#ifndef ACTIONS_H
#define ACTIONS_H

enum {
    ACT_NONE,
    ACT_HELP,          /* F1  */
    ACT_TAP,           /* F2  tap assist */
    ACT_CRT,           /* F3  */
    ACT_WIDE,          /* F4  widescreen off / on / soft */
    ACT_SAVE,          /* F5  */
    ACT_PICTURE,       /* F6  */
    ACT_SLOT_DOWN,     /* F7  */
    ACT_SLOT_UP,       /* F8  */
    ACT_LOAD,          /* F9  */
    ACT_REMAP,         /* F10 */
    ACT_FULLSCREEN,    /* F11 / Alt+Enter */
    ACT_SHOT,          /* F12 */
    ACT_QUIT,          /* Esc */
    ACT_TOUCH_MODE,    /* touch controls auto / on / off */
    ACT_RESUME,        /* close the touch menu */
};

#endif
