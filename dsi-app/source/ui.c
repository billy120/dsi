#include "ui.h"

void fill(uint16_t *s, int x, int y, int w, int h, uint16_t c)
{
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > SCR_W) w = SCR_W - x;
    if (y + h > SCR_H) h = SCR_H - y;
    for (int j = 0; j < h; j++)
        for (int i = 0; i < w; i++)
            s[(y + j) * SCR_W + x + i] = c;
}

/* Rectangle with slightly rounded corners */
void card(uint16_t *s, int x, int y, int w, int h, uint16_t c)
{
    fill(s, x + 2, y, w - 4, 1, c);
    fill(s, x + 1, y + 1, w - 2, 1, c);
    fill(s, x, y + 2, w, h - 4, c);
    fill(s, x + 1, y + h - 2, w - 2, 1, c);
    fill(s, x + 2, y + h - 1, w - 4, 1, c);
}

/* Printable ASCII, with DEL (127) standing in for the degree sign */
static const Glyph *glyph(const Font *f, char ch)
{
    unsigned char c = (unsigned char)ch;
    return &f->gl[(c < 32 || c > 127) ? '?' - 32 : c - 32];
}

int text_width(const Font *f, const char *t)
{
    int w = 0;
    while (*t) w += glyph(f, *t++)->adv;
    return w;
}

void text(uint16_t *s, const Font *f, int x, int y, uint16_t c, int align, const char *t)
{
    if (align == CENTER) x -= text_width(f, t) / 2;
    if (align == RIGHT) x -= text_width(f, t);
    int cr = c & 31, cg = (c >> 5) & 31, cb = (c >> 10) & 31;
    for (; *t; t++) {
        const Glyph *g = glyph(f, *t);
        const uint8_t *px = f->px + g->off;
        for (int i = 0, n = g->w * g->h; i < n; i++) {
            int a = (px[i >> 1] >> ((i & 1) * 4)) & 15;
            if (!a) continue;
            int dx = x + g->x + i % g->w, dy = y + g->y + i / g->w;
            if (dx < 0 || dy < 0 || dx >= SCR_W || dy >= SCR_H) continue;
            uint16_t *d = &s[dy * SCR_W + dx];
            int r = *d & 31, gr = (*d >> 5) & 31, b = (*d >> 10) & 31;
            r += (cr - r) * a / 15; gr += (cg - gr) * a / 15; b += (cb - b) * a / 15;
            *d = (uint16_t)(r | gr << 5 | b << 10 | 0x8000);
        }
        x += g->adv;
    }
}
