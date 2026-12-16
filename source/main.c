source/main.c
#include <nds.h>
#include <fat.h>
#include <stdio.h>
#include <time.h>

/* ---------- Colori ---------- */
/* Nelle bitmap a 16 bit il BIT(15) è obbligatorio, altrimenti il pixel è trasparente */
#define C15(r, g, b) (RGB15((r), (g), (b)) | BIT(15))

#define SCREEN_W 256
#define SCREEN_H 192

/* ---------- Schermo superiore (16 bit) ---------- */
static u16 *topFb;

static void fillRect16(int x, int y, int w, int h, u16 color)
{
    for (int j = y; j < y + h; j++) {
        if (j < 0 || j >= SCREEN_H) continue;
        for (int i = x; i < x + w; i++) {
            if (i < 0 || i >= SCREEN_W) continue;
            topFb[j * SCREEN_W + i] = color;
        }
    }
}

/* Sfondo a bande da 8 px: cielo (azzurro che scurisce) sopra, acqua sotto */
static u16 backgroundColorAt(int y)
{
    int band = y / 8;                       /* 0..23 */
    if (y < 128) {                          /* cielo: 16 bande */
        int g = 20 + band / 2;              /* 20..27 */
        int b = 31;
        int r = 8 + band / 2;               /* più chiaro verso l'orizzonte */
        return C15(r, g, b);
    } else {                                /* acqua: 8 bande */
        int k = band - 16;                  /* 0..7 */
        return C15(2, 14 - k, 24 - k);
    }
}

static void paintBackground(int y0, int y1)
{
    for (int y = y0; y < y1; y++) {
        u16 c = backgroundColorAt(y);
        for (int x = 0; x < SCREEN_W; x++)
            topFb[y * SCREEN_W + x] = c;
    }
}

/* ---------- Orologio a 7 segmenti ---------- */
#define DIG_W   26
#define DIG_H   46
#define DIG_T   6      /* spessore segmento */
#define DIG_GAP 4
#define COL_W   6

/* bit: a=1 b=2 c=4 d=8 e=16 f=32 g=64 */
static const u8 segMap[10] = {
    63, 6, 91, 79, 102, 109, 125, 7, 127, 111
};

static void drawDigit(int x, int y, int d, u16 color)
{
    u8 m = segMap[d];
    int hh = (DIG_H - 3 * DIG_T) / 2;   /* altezza segmenti verticali */

    if (m & 1)  fillRect16(x + DIG_T, y,                         DIG_W - 2 * DIG_T, DIG_T, color); /* a */
    if (m & 2)  fillRect16(x + DIG_W - DIG_T, y + DIG_T,         DIG_T, hh, color);                /* b */
    if (m & 4)  fillRect16(x + DIG_W - DIG_T, y + 2 * DIG_T + hh, DIG_T, hh, color);               /* c */
    if (m & 8)  fillRect16(x + DIG_T, y + DIG_H - DIG_T,        DIG_W - 2 * DIG_T, DIG_T, color); /* d */
    if (m & 16) fillRect16(x,         y + 2 * DIG_T + hh,        DIG_T, hh, color);                /* e */
    if (m & 32) fillRect16(x,         y + DIG_T,                 DIG_T, hh, color);                /* f */
    if (m & 64) fillRect16(x + DIG_T, y + DIG_T + hh,            DIG_W - 2 * DIG_T, DIG_T, color); /* g */
}

static void drawColon(int x, int y, u16 color)
{
    fillRect16(x, y + 12, COL_W, COL_W, color);
    fillRect16(x, y + DIG_H - 12 - COL_W, COL_W, COL_W, color);
}

/* Disegna HH:MM:SS centrato, con ombra pixel art */
static void drawClockPass(int ox, int oy, u16 color, int h, int m, int s)
{
    int total = 6 * DIG_W + 2 * COL_W + 7 * DIG_GAP;   /* 196 px */
    int x = (SCREEN_W - total) / 2 + ox;
    int y = 62 + oy;

    drawDigit(x, y, h / 10, color); x += DIG_W + DIG_GAP;
    drawDigit(x, y, h % 10, color); x += DIG_W + DIG_GAP;
    drawColon(x, y, color);         x += COL_W + DIG_GAP;
    drawDigit(x, y, m / 10, color); x += DIG_W + DIG_GAP;
    drawDigit(x, y, m % 10, color); x += DIG_W + DIG_GAP;
    drawColon(x, y, color);         x += COL_W + DIG_GAP;
    drawDigit(x, y, s / 10, color); x += DIG_W + DIG_GAP;
    drawDigit(x, y, s % 10, color);
}

static void drawClock(int h, int m, int s)
{
    paintBackground(52, 124);                          /* ripulisce solo la zona orologio */
    drawClockPass(3, 3, C15(2, 6, 14), h, m, s);       /* ombra */
    drawClockPass(0, 0, C15(31, 31, 31), h, m, s);     /* cifre */
}

/* ---------- Schermo inferiore (8 bit + console) ---------- */
static u8 *subFb;

/* Indici di palette (>= 32 per non toccare quelli della console) */
enum {
    PAL_WALL = 32, PAL_DOCK, PAL_BORDER,
    PAL_ICON0, PAL_ICON1, PAL_ICON2, PAL_ICON3
};

static void fillRect8(int x, int y, int w, int h, u8 color)
{
    for (int j = y; j < y + h; j++) {
        if (j < 0 || j >= SCREEN_H) continue;
        for (int i = x; i < x + w; i++) {
            if (i < 0 || i >= SCREEN_W) continue;
            subFb[j * SCREEN_W + i] = color;
        }
    }
}

typedef struct { int x, y, w, h; u8 color; const char *name; } Icon;

static const Icon icons[4] = {
    {  48,  16, 64, 48, PAL_ICON0, "Icona 1 (rossa)"   },
    { 144,  16, 64, 48, PAL_ICON1, "Icona 2 (verde)"   },
    {  48,  80, 64, 48, PAL_ICON2, "Icona 3 (blu)"     },
    { 144,  80, 64, 48, PAL_ICON3, "Icona 4 (gialla)"  },
};

static void drawIcons(void)
{
    fillRect8(0, 0, SCREEN_W, SCREEN_H, PAL_WALL);       /* sfondo */
    fillRect8(0, 160, SCREEN_W, 32, PAL_DOCK);           /* dock (placeholder) */
    fillRect8(0, 160, SCREEN_W, 2, PAL_BORDER);

    for (int i = 0; i < 4; i++) {
        const Icon *ic = &icons[i];
        fillRect8(ic->x - 2, ic->y - 2, ic->w + 4, ic->h + 4, PAL_BORDER);
        fillRect8(ic->x, ic->y, ic->w, ic->h, ic->color);
    }
}

static int hitTest(int px, int py)
{
    for (int i = 0; i < 4; i++) {
        const Icon *ic = &icons[i];
        if (px >= ic->x && px < ic->x + ic->w &&
            py >= ic->y && py < ic->y + ic->h)
            return i;
    }
    return -1;
}

/* ---------- main ---------- */
int main(void)
{
    /* --- Schermo superiore --- */
    videoSetMode(MODE_5_2D);
    vramSetBankA(VRAM_A_MAIN_BG);
    int bgTop = bgInit(3, BgType_Bmp16, BgSize_B16_256x256, 0, 0);
    topFb = (u16 *)bgGetGfxPtr(bgTop);
    paintBackground(0, SCREEN_H);

    /* --- Schermo inferiore --- */
    videoSetModeSub(MODE_5_2D);
    vramSetBankC(VRAM_C_SUB_BG);

    /* Console sul layer 0: tile a 0 KB, mappa a 62 KB (mapBase 31) */
    consoleInit(NULL, 0, BgType_Text4bpp, BgSize_T_256x256, 31, 0, false, true);

    /* Bitmap 8 bit sul layer 3: parte da 64 KB (mapBase 4 x 16 KB) */
    int bgSub = bgInitSub(3, BgType_Bmp8, BgSize_B8_256x256, 4, 0);
    subFb = (u8 *)bgGetGfxPtr(bgSub);

    BG_PALETTE_SUB[PAL_WALL]   = RGB15(6, 8, 14);
    BG_PALETTE_SUB[PAL_DOCK]   = RGB15(3, 4, 8);
    BG_PALETTE_SUB[PAL_BORDER] = RGB15(31, 31, 31);
    BG_PALETTE_SUB[PAL_ICON0]  = RGB15(28, 6, 6);
    BG_PALETTE_SUB[PAL_ICON1]  = RGB15(6, 24, 8);
    BG_PALETTE_SUB[PAL_ICON2]  = RGB15(6, 12, 28);
    BG_PALETTE_SUB[PAL_ICON3]  = RGB15(28, 24, 4);

    drawIcons();
    iprintf("\x1b[17;0H%-32s", "Tocca un'icona");

    /* --- Loop principale --- */
    int lastSec = -1;
    touchPosition touch;

    while (1) {
        swiWaitForVBlank();
        scanKeys();

        /* Orologio: ridisegna solo quando cambia il secondo */
        time_t now = time(NULL);
        struct tm *t = localtime(&now);
        if (t && t->tm_sec != lastSec) {
            lastSec = t->tm_sec;
            drawClock(t->tm_hour, t->tm_min, t->tm_sec);
        }

        /* Touch: solo al momento della pressione */
        if (keysDown() & KEY_TOUCH) {
            touchRead(&touch);
            int hit = hitTest(touch.px, touch.py);
            if (hit >= 0)
                iprintf("\x1b[17;0HPremuta: %-22s", icons[hit].name);
            else
                iprintf("\x1b[17;0H%-32s", "Nessuna icona");
        }
    }

    return 0;
}
