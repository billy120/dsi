#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "app.h"
#include "ui.h"

#define BG     RGB(16, 20, 28)
#define PANEL  RGB(32, 42, 60)
#define BUTTON RGB(48, 62, 90)
#define PUSHED RGB(80, 130, 220)
#define WHITE  RGB(255, 255, 255)
#define SOFT   RGB(160, 178, 208)
#define TRACK  RGB(56, 70, 98)

uint16_t scr_top[256 * 192] __attribute__((aligned(32)));
uint16_t scr_bot[256 * 192] __attribute__((aligned(32)));

enum { FIND, PIN, RUN };
enum { F_ACK = 2, F_MSG, F_CLOCK, F_HOST, F_CPU, F_CPUT, F_GPU, F_GPUT, F_RAM, F_RAMT,
       F_CPUL, F_GPUL, F_RAML, F_DOWN, F_UP, F_APPS, F_COUNT };

#define HIST 57
#define QUEUE 8

static int state, tab, frame, dirty, was_down, held = -1;
static uint32_t nonce, peer, id;
static char token[80], host[32], pin[9], note[40];
static int pin_len = 4, pairing, silence, next_send;
static char queue[QUEUE][16];
static int queued, tries;
static char reply[600], *field[F_COUNT];
static int have_stats, note_until;
static signed char hist[2][HIST];
static char apps[6][12];

static const struct { const char *label, *action; } fixed[3][6] = {
    {{"Prev", "prev"}, {"Play", "play"}, {"Next", "next"},
     {"Vol -", "voldown"}, {"Mute", "mute"}, {"Vol +", "volup"}},
    {{0, "app1"}, {0, "app2"}, {0, "app3"}, {0, "app4"}, {0, "app5"}, {0, "app6"}},
    {{"Lock", "lock"}, {"Screen off", "screenoff"}, {"Desktop", "desktop"},
     {"Tasks", "tasks"}, {"Capture", "screenshot"}, {"Alt+Enter", "altenter"}},
};

static uint16_t heat(int level)
{
    return level == 2 ? RGB(255, 90, 80) : level == 1 ? RGB(255, 181, 46) : RGB(79, 208, 138);
}

static void copy(char *to, int size, const char *from)
{
    snprintf(to, size, "%s", from);
}

/* ------------------------------------------------------------ network */

static void transmit(uint32_t to, const char *kind, const char *arg)
{
    char m[160];
    int n = snprintf(m, sizeof m, "PCP1|%s|%08lx|%s|%lu|%s", token[0] ? token : "-",
                     (unsigned long)nonce, kind, (unsigned long)id, arg);
    plat_send(to, m, n);
}

static void enqueue(const char *action)
{
    if (state != RUN || queued >= QUEUE) return;
    if (!queued) { id++; tries = 0; next_send = 0; }
    copy(queue[queued++], sizeof queue[0], action);
}

static void dequeue(void)
{
    memmove(queue[0], queue[1], sizeof queue - sizeof queue[0]);
    if (--queued) { id++; tries = 0; next_send = 0; }
}

static int split(char *s, char **out, int max)
{
    int n = 0;
    out[n++] = s;
    for (; *s; s++)
        if (*s == '|') {
            *s = 0;
            if (n == max) break;
            out[n++] = s + 1;
        }
    return n;
}

static void go(int s)
{
    state = s; dirty = 1; next_send = 0; silence = 0; held = -1;
    queued = pairing = 0; pin[0] = 0;
    if (s != RUN) have_stats = 0;
}

static void read_stats(void)
{
    if (queued && strtoul(field[F_ACK], 0, 10) == id) {
        if (field[F_MSG][0]) { copy(note, sizeof note, field[F_MSG]); note_until = frame + 150; }
        dequeue();
    }
    for (int i = 0; i < 2; i++) {
        memmove(hist[i], hist[i] + 1, HIST - 1);
        hist[i][HIST - 1] = (signed char)atoi(field[i ? F_GPU : F_CPU]);
    }
    memset(apps, 0, sizeof apps);
    char *p = field[F_APPS];
    for (int i = 0; i < 6 && *p; i++) {
        size_t n = strcspn(p, ";");
        snprintf(apps[i], sizeof apps[i], "%.*s", (int)n, p);
        p += n + (p[n] == ';');
    }
    have_stats = 1;
}

static void receive(void)
{
    static char buf[600];
    char *f[F_COUNT];
    uint32_t from;
    int n;
    while ((n = plat_recv(&from, buf, sizeof buf - 1)) > 0) {
        buf[n] = 0;
        char kind[8] = "";
        if (sscanf(buf, "PCP1|%7[A-Z]", kind) != 1) continue;
        if (state != FIND && from != peer) continue;
        if (!strcmp(kind, "STAT") && state == RUN) {
            memcpy(reply, buf, n + 1);
            if (split(reply, field, F_COUNT) < F_COUNT) { have_stats = 0; continue; }
            silence = 0; dirty = 1;
            read_stats();
            continue;
        }
        int c = split(buf, f, F_COUNT);
        if (!strcmp(kind, "HERE") && state == FIND && c >= 4) {
            peer = from;
            copy(host, sizeof host, f[2]);
            pin_len = atoi(f[3]);
            if (pin_len < 4 || pin_len > 8) pin_len = 4;
            copy(note, sizeof note, "Enter the PIN shown on your PC");
            go(token[0] ? RUN : PIN);
        } else if (!strcmp(kind, "PAIRED") && state == PIN && pairing && c >= 3) {
            copy(token, sizeof token, f[2]);
            plat_save(peer, token);
            note[0] = 0;
            go(RUN);
        } else if (!strcmp(kind, "NOPE") && state == PIN && pairing && c >= 3) {
            go(PIN);
            copy(note, sizeof note, f[2]);
        } else if (!strcmp(kind, "AUTH") && state == RUN) {
            token[0] = 0;
            copy(note, sizeof note, "Enter the PIN shown on your PC");
            go(PIN);
        }
    }
}

static void send_due(void)
{
    if (next_send-- > 0) return;
    if (state == FIND) {
        transmit(0xFFFFFFFFu, "FIND", "");
        if (peer) transmit(peer, "FIND", "");
        next_send = 60;
    } else if (state == PIN && pairing) {
        transmit(peer, "PAIR", pin);
        next_send = 60;
    } else if (state == RUN) {
        transmit(peer, "STAT", queued ? queue[0] : "");
        next_send = queued ? 20 : 60;
        if (queued && ++tries > 12) {
            queued = 0;
            copy(note, sizeof note, "PC didn't answer");
            note_until = frame + 150; dirty = 1;
        }
    }
}

/* ------------------------------------------------------------ drawing */

static void draw_load(int x, int which, const char *label, const char *temp, int level)
{
    char t[16];
    int now = hist[which][HIST - 1];
    card(scr_top, x, 24, 122, 104, PANEL);
    text(scr_top, &font_mid, x + 8, 29, SOFT, LEFT, label);
    text(scr_top, &font_mid, x + 114, 29, level ? heat(level) : WHITE, RIGHT, temp);
    snprintf(t, sizeof t, now < 0 ? "--" : "%d%%", now);
    text(scr_top, &font_big, x + 8, 46, WHITE, LEFT, t);
    fill(scr_top, x + 4, 122, HIST * 2, 1, TRACK);
    for (int i = 0; i < HIST; i++)
        if (hist[which][i] >= 0) {
            int h = 1 + hist[which][i] * 38 / 100;
            fill(scr_top, x + 4 + i * 2, 122 - h, 2, h, heat(level));
        }
}

static void draw_top(void)
{
    char t[64];
    fill(scr_top, 0, 0, SCR_W, SCR_H, BG);
    if (state != RUN || !have_stats) {
        text(scr_top, &font_big, 128, 50, WHITE, CENTER, "PC Panel");
        if (state == PIN) snprintf(t, sizeof t, "Found %s", host);
        else copy(t, sizeof t, state == FIND ? "Looking for your PC..." : "Connecting...");
        text(scr_top, &font_mid, 128, 96, SOFT, CENTER, t);
        if (state == FIND) {
            text(scr_top, &font_small, 128, 126, SOFT, CENTER, "Open PC Panel.exe on your PC.");
            text(scr_top, &font_small, 128, 142, SOFT, CENTER, "Both need to be on the same router.");
        }
        return;
    }
    text(scr_top, &font_small, 8, 5, SOFT, LEFT, field[F_HOST]);
    text(scr_top, &font_small, 248, 5, SOFT, RIGHT,
         silence > 240 ? "PC not answering" : field[F_CLOCK]);
    draw_load(4, 0, "CPU", field[F_CPUT], atoi(field[F_CPUL]));
    draw_load(130, 1, "GPU", field[F_GPUT], atoi(field[F_GPUL]));
    int ram = atoi(field[F_RAM]);
    if (ram < 0) ram = 0;
    if (ram > 100) ram = 100;
    card(scr_top, 4, 132, 248, 38, PANEL);
    text(scr_top, &font_mid, 12, 136, SOFT, LEFT, "RAM");
    snprintf(t, sizeof t, "%d%%", ram);
    text(scr_top, &font_mid, 56, 136, WHITE, LEFT, t);
    text(scr_top, &font_mid, 244, 136, WHITE, RIGHT, field[F_RAMT]);
    fill(scr_top, 12, 157, 232, 6, TRACK);
    fill(scr_top, 12, 157, 232 * ram / 100, 6, heat(atoi(field[F_RAML])));
    snprintf(t, sizeof t, "Down %s", field[F_DOWN]);
    text(scr_top, &font_small, 8, 175, SOFT, LEFT, t);
    snprintf(t, sizeof t, "Up %s", field[F_UP]);
    text(scr_top, &font_small, 248, 175, SOFT, RIGHT, t);
}

typedef struct { int x, y, w, h; } Box;

/* RUN: 0-2 are tabs, 3-8 the grid. PIN: 0-9 are digits 1-9 then 0, 10 is Clear. */
static Box box(int i)
{
    if (state == PIN) {
        int c = i == 10 ? 0 : i == 9 ? 1 : i % 3, r = i >= 9 ? 3 : i / 3;
        return (Box){4 + c * 84, 36 + r * 39, 80, 35};
    }
    if (i < 3) return (Box){4 + i * 84, 4, 80, 28};
    i -= 3;
    return (Box){4 + i % 3 * 84, 38 + i / 3 * 68, 80, 64};
}

static int boxes(void) { return state == PIN ? 11 : state == RUN ? 9 : 0; }

static const char *grid_label(int i)
{
    return tab == 1 ? apps[i] : fixed[tab][i].label;
}

static void draw_bottom(void)
{
    static const char *tabs[3] = {"Media", "Apps", "PC"};
    fill(scr_bot, 0, 0, SCR_W, SCR_H, BG);
    if (state == FIND) {
        text(scr_bot, &font_small, 128, 90, SOFT, CENTER, "START: exit");
        return;
    }
    for (int i = 0; i < boxes(); i++) {
        Box b = box(i);
        char d[2] = {(char)(i == 9 ? '0' : '1' + i), 0};
        const char *t = state == PIN ? (i == 10 ? "Clear" : d) : i < 3 ? tabs[i] : grid_label(i - 3);
        if (!t[0]) continue;
        int is_tab = state == RUN && i < 3;
        if (!is_tab || i == tab) card(scr_bot, b.x, b.y, b.w, b.h, held == i ? PUSHED : BUTTON);
        const Font *f = text_width(&font_mid, t) > b.w - 6 ? &font_small : &font_mid;
        text(scr_bot, f, b.x + b.w / 2, b.y + (b.h - f->height) / 2,
             is_tab && i != tab ? SOFT : WHITE, CENTER, t);
    }
    if (state == PIN) {
        char s[32] = "";
        for (int i = 0; i < pin_len; i++) strcat(s, i < (int)strlen(pin) ? "* " : "- ");
        if (pairing) text(scr_bot, &font_small, 128, 11, SOFT, CENTER, "Checking...");
        else if (pin[0]) text(scr_bot, &font_mid, 128, 9, WHITE, CENTER, s);
        else text(scr_bot, &font_small, 128, 11, SOFT, CENTER, note);
    } else
        text(scr_bot, &font_small, 128, 175, SOFT, CENTER, frame < note_until ? note : "START: exit");
}

void app_notice(const char *title, const char *a, const char *b, const char *c)
{
    const char *line[3] = {a, b, c};
    fill(scr_top, 0, 0, SCR_W, SCR_H, BG);
    fill(scr_bot, 0, 0, SCR_W, SCR_H, BG);
    text(scr_top, &font_big, 128, 40, WHITE, CENTER, "PC Panel");
    text(scr_top, &font_mid, 128, 84, WHITE, CENTER, title);
    for (int i = 0; i < 3; i++) text(scr_top, &font_small, 128, 112 + i * 16, SOFT, CENTER, line[i]);
    dirty = 1;
}

/* ------------------------------------------------------------ input */

static void tap(int i)
{
    if (state == PIN) {
        size_t n = strlen(pin);
        if (pairing) return;
        if (i == 10) { pin[0] = 0; return; }
        if ((int)n < pin_len) { pin[n] = (char)(i == 9 ? '0' : '1' + i); pin[n + 1] = 0; }
        if ((int)strlen(pin) == pin_len) { pairing = 1; id++; next_send = 0; }
    } else if (i < 3) tab = i;
    else if (grid_label(i - 3)[0]) enqueue(fixed[tab][i - 3].action);
}

void app_init(uint32_t random, uint32_t saved_addr, const char *saved_token)
{
    nonce = random;
    peer = saved_addr;
    copy(token, sizeof token, saved_token);
    memset(hist, -1, sizeof hist);
    go(FIND);
}

int app_frame(int pressed, int tx, int ty, int online)
{
    static const struct { int key; const char *action; } keys[] = {
        {K_A, "key:A"}, {K_B, "key:B"}, {K_X, "key:X"}, {K_Y, "key:Y"}, {K_UP, "key:UP"},
        {K_DOWN, "key:DOWN"}, {K_LEFT, "key:LEFT"}, {K_RIGHT, "key:RIGHT"}, {K_SELECT, "key:SELECT"}};
    frame++;
    if (tx >= 0 && !was_down)
        for (int i = 0; i < boxes(); i++) {
            Box b = box(i);
            if (tx >= b.x && tx < b.x + b.w && ty >= b.y && ty < b.y + b.h) {
                tap(i);
                held = i; dirty = 1;
                break;
            }
        }
    if (tx < 0 && held >= 0) { held = -1; dirty = 1; }
    was_down = tx >= 0;
    if (state == RUN) {
        for (unsigned i = 0; i < sizeof keys / sizeof *keys; i++)
            if (pressed & keys[i].key) enqueue(keys[i].action);
        if (pressed & K_L) { tab = (tab + 2) % 3; dirty = 1; }
        if (pressed & K_R) { tab = (tab + 1) % 3; dirty = 1; }
    }
    if (online) { receive(); send_due(); }
    if (state == RUN) {
        silence++;
        if (silence == 241 || frame == note_until) dirty = 1;
        if (silence > 600) go(FIND);
    }
    if (!dirty) return 0;
    draw_top();
    draw_bottom();
    dirty = 0;
    return 1;
}
