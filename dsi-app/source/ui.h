#ifndef UI_H
#define UI_H
#include <stdint.h>

#define SCR_W 256
#define SCR_H 192
/* DS colours are 5 bits each; the top bit makes the pixel visible */
#define RGB(r, g, b) ((uint16_t)(((r) >> 3) | (((g) >> 3) << 5) | (((b) >> 3) << 10) | 0x8000))

typedef struct { uint16_t off; uint8_t w, h; int8_t x, y; uint8_t adv; } Glyph;
typedef struct { const uint8_t *px; const Glyph *gl; int height; } Font;
extern const Font font_small, font_mid, font_big;

enum { LEFT, CENTER, RIGHT };

void fill(uint16_t *s, int x, int y, int w, int h, uint16_t c);
void card(uint16_t *s, int x, int y, int w, int h, uint16_t c);
int text_width(const Font *f, const char *t);
/* x is the left edge, centre or right edge, depending on align */
void text(uint16_t *s, const Font *f, int x, int y, uint16_t c, int align, const char *t);
#endif
