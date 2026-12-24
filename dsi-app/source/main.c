/* DSi side of PC Panel: screens, buttons, SD card and Wi-Fi. */
#include <nds.h>
#include <dswifi9.h>
#include <fat.h>
#include <netinet/in.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <time.h>
#include "app.h"

#define PORT 8089
#define SAVE_FILE "/pcpanel.txt"

static int sock = -1, have_sd;
static uint16_t *vram_top, *vram_bot;

static void show(void)
{
    /* 32-bit copies: video memory doesn't accept single bytes */
    const uint32_t *a = (const uint32_t *)scr_top, *b = (const uint32_t *)scr_bot;
    volatile uint32_t *x = (volatile uint32_t *)vram_top, *y = (volatile uint32_t *)vram_bot;
    for (int i = 0; i < 256 * 192 / 2; i++) x[i] = a[i];
    for (int i = 0; i < 256 * 192 / 2; i++) y[i] = b[i];
}

void plat_send(uint32_t addr, const char *msg, int len)
{
    struct sockaddr_in to;
    memset(&to, 0, sizeof to);
    to.sin_family = AF_INET;
    to.sin_port = htons(PORT);
    to.sin_addr.s_addr = addr;
    sendto(sock, msg, len, 0, (struct sockaddr *)&to, sizeof to);
}

int plat_recv(uint32_t *addr, char *buf, int size)
{
    struct sockaddr_in from;
    socklen_t n = sizeof from;
    int got = recvfrom(sock, buf, size, 0, (struct sockaddr *)&from, &n);
    if (got > 0) *addr = from.sin_addr.s_addr;
    return got;
}

/* One line on the SD card: the PC's address, then the key it gave us */
void plat_save(uint32_t addr, const char *token)
{
    const uint8_t *b = (const uint8_t *)&addr;
    FILE *f = have_sd ? fopen(SAVE_FILE, "w") : NULL;
    if (!f) return;
    fprintf(f, "%d.%d.%d.%d %s\n", b[0], b[1], b[2], b[3], token);
    fclose(f);
}

static uint32_t load(char *token)
{
    int a, b, c, d;
    uint32_t addr = 0;
    FILE *f = have_sd ? fopen(SAVE_FILE, "r") : NULL;
    token[0] = 0;
    if (!f) return 0;
    if (fscanf(f, "%d.%d.%d.%d %79s", &a, &b, &c, &d, token) >= 4) {
        uint8_t raw[4] = {(uint8_t)a, (uint8_t)b, (uint8_t)c, (uint8_t)d};
        memcpy(&addr, raw, 4);
    }
    fclose(f);
    return addr;
}

static void notice(const char *title, const char *a, const char *b, const char *c)
{
    app_notice(title, a, b, c);
    cothread_yield_irq(IRQ_VBLANK);
    show();
}

/* Returns 0 if the user pressed START to leave */
static int join_wifi(void)
{
    notice("Joining Wi-Fi...", "This can take half a minute.", "", "");
    /* DSi mode is what makes WPA2 networks work */
    if (Wifi_InitDefault(WFC_CONNECT | WIFI_ATTEMPT_DSI_MODE)) return 1;
    for (;;) {
        notice("Couldn't join Wi-Fi",
               isDSiMode() ? "Check it in System Settings > Internet." : "Start this app in DSi mode.",
               "WPA2 needs connection 4, 5 or 6.", "A: try again    START: exit");
        for (;;) {
            cothread_yield_irq(IRQ_VBLANK);
            scanKeys();
            if (keysDown() & KEY_START) return 0;
            if (keysDown() & KEY_A) break;
        }
        notice("Joining Wi-Fi...", "This can take half a minute.", "", "");
        Wifi_AutoConnect();
        for (int i = 0; i < 60 * 30; i++) {
            cothread_yield_irq(IRQ_VBLANK);
            int s = Wifi_AssocStatus();
            if (s == ASSOCSTATUS_ASSOCIATED) return 1;
            if (s == ASSOCSTATUS_CANNOTCONNECT) break;
        }
    }
}

int main(int argc, char **argv)
{
    static const struct { int ds, app; } map[] = {
        {KEY_A, K_A}, {KEY_B, K_B}, {KEY_X, K_X}, {KEY_Y, K_Y}, {KEY_UP, K_UP}, {KEY_DOWN, K_DOWN},
        {KEY_LEFT, K_LEFT}, {KEY_RIGHT, K_RIGHT}, {KEY_L, K_L}, {KEY_R, K_R}, {KEY_SELECT, K_SELECT}};
    char token[80];
    (void)argc; (void)argv;

    defaultExceptionHandler();
    videoSetMode(MODE_5_2D);
    videoSetModeSub(MODE_5_2D);
    vramSetBankA(VRAM_A_MAIN_BG);
    vramSetBankC(VRAM_C_SUB_BG);
    lcdMainOnTop();
    vram_top = bgGetGfxPtr(bgInit(3, BgType_Bmp16, BgSize_B16_256x256, 0, 0));
    vram_bot = bgGetGfxPtr(bgInitSub(3, BgType_Bmp16, BgSize_B16_256x256, 0, 0));

    notice("Starting...", "", "", "");
    have_sd = fatInitDefault();
    if (!join_wifi()) return 0;

    int on = 1;
    sock = socket(AF_INET, SOCK_DGRAM, 0);
    if (sock < 0) {
        notice("Network problem", "Couldn't open a connection.", "START: exit", "");
        do { cothread_yield_irq(IRQ_VBLANK); scanKeys(); } while (!(keysDown() & KEY_START));
        return 0;
    }
    ioctl(sock, FIONBIO, &on);
    setsockopt(sock, SOL_SOCKET, SO_BROADCAST, &on, sizeof on);

    uint32_t saved = load(token);
    app_init((uint32_t)time(NULL) * 2654435761u, saved, token);

    int rejoin = 0;
    for (;;) {
        cothread_yield_irq(IRQ_VBLANK); /* also lets the Wi-Fi code run */
        scanKeys();
        int down = keysDown(), pressed = 0, tx = -1, ty = -1;
        if (down & KEY_START) break;
        for (unsigned i = 0; i < sizeof map / sizeof *map; i++)
            if (down & map[i].ds) pressed |= map[i].app;
        if (keysHeld() & KEY_TOUCH) {
            touchPosition t;
            touchRead(&t);
            tx = t.px; ty = t.py;
        }
        int status = Wifi_AssocStatus(), online = status == ASSOCSTATUS_ASSOCIATED;
        if (!online && (status == ASSOCSTATUS_DISCONNECTED || status == ASSOCSTATUS_CANNOTCONNECT)
            && ++rejoin >= 300) {
            rejoin = 0;
            Wifi_AutoConnect();
        }
        if (app_frame(pressed, tx, ty, online)) show();
    }
    return 0;
}
