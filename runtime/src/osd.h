/* On-screen text drawn over the picture (never into screenshots or recordings). */
#ifndef OSD_H
#define OSD_H
#include <stdint.h>

void        osd_message(const char *fmt, ...);          /* shown for 2.5 seconds, bottom left */
void        osd_prompt(const char *line1, const char *line2);   /* persistent; "" clears */
void        osd_toggle_help(void);
int         osd_help_on(void);
void        osd_draw(uint32_t *pix, int w, int h, int stride);  /* once per shown frame */
int         osd_font_check(void);                       /* number of malformed glyph rows */
const char *osd_scale_name(void);
const char *const *osd_glyph_rows(char c);              /* 7 rows of 5 chars, '#' = pixel */

#endif
