/** Font generated from `gen_lookup.py -f gfx/Ubuntu-C.ttf -s 18 -o label -c ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789./-` */

#ifndef __FONT_LABEL_H__
#define __FONT_LABEL_H__

#include <stdint.h>

#define FONT_LABEL_MAX_GLYPH_HEIGHT (17)
#define FONT_LABEL_MAX_GLYPH_WIDTH  (12)
#define FONT_LABEL_MAX_DIGIT_WIDTH  (6)
#define FONT_LABEL_DOT_WIDTH        (2)
#define FONT_LABEL_SPACING          (2)
#define FONT_LABEL_SPACE_WIDTH      (4)

extern const uint32_t font_label_height;
extern const uint8_t font_label_widths[96];
extern const uint8_t font_label_sizes[96];
extern const uint16_t font_label_offsets[96];
extern const uint8_t font_label_pixdata[1152];

#endif // __FONT_LABEL_H__