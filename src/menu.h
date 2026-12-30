#pragma once
#include <wchar.h>
#define COUNTER_COLOUR 0x96989c // RGB, the same in the menu and over the game
enum { COUNTER_SQUARE, COUNTER_FPS, COUNTER_OFF, COUNTER_MODES };
struct Settings {
    int fg;      // on when the game starts
    int counter; // COUNTER_*
    int corner;  // bit 0: right, bit 1: bottom
    int sharp;   // percent, -1: what the game asks for
    int fsr;     // 4 or 3, 0: never chosen
    int limit;   // 1: no more frames than the display can show
    int lang;    // 1 Italian, 2 English, 0: as Windows
};
struct FgStatus { bool on, broken; int real, shown; double gpu; }; // shown: 0 when no frame is generated
extern "C" {
extern volatile Settings cfg;
extern char fsrVersion[32]; // in use
extern volatile int displayHz; // of the display the game is on, 0: not known yet
int menu_key(const wchar_t *name); // 0: not valid
void menu_load(const wchar_t *dir);
void menu_start(void);
int counter_image(unsigned *px, int w, int h, float size, int real, int shown); // white on black; returns the width used
FgStatus fg_status(void);
void fg_set(bool on);
}
