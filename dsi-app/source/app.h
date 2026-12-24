#ifndef APP_H
#define APP_H
#include <stdint.h>

/* Everything that isn't DSi hardware. main.c supplies the plat_ functions. */
enum { K_A = 1, K_B = 2, K_X = 4, K_Y = 8, K_UP = 16, K_DOWN = 32, K_LEFT = 64,
       K_RIGHT = 128, K_L = 256, K_R = 512, K_SELECT = 1024 };

/* addr is an IPv4 address in network byte order; 0xFFFFFFFF means everyone */
void plat_send(uint32_t addr, const char *msg, int len);
int plat_recv(uint32_t *addr, char *buf, int size); /* 0 or less when nothing is waiting */
void plat_save(uint32_t addr, const char *token);

void app_init(uint32_t random, uint32_t saved_addr, const char *saved_token);
/* Call 60 times a second. pressed: keys pressed this frame.
   tx, ty: where the stylus is, or -1. Returns 1 if the screens need copying. */
int app_frame(int pressed, int tx, int ty, int online);
void app_notice(const char *title, const char *line1, const char *line2, const char *line3);

extern uint16_t scr_top[256 * 192], scr_bot[256 * 192];
#endif
