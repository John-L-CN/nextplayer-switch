// ui.h — SDL2 window / font / drawing helpers
#pragma once
#include <SDL2/SDL.h>
#ifdef TEST_NO_TTF
typedef struct _TTF_Font TTF_Font;
#else
#include <SDL2/SDL_ttf.h>
#endif
#include <stdbool.h>

#define SCREEN_W 1280
#define SCREEN_H 720

// palette
#define COL_BG          24, 26, 32, 255
#define COL_BG_ALT      32, 34, 42, 255
#define COL_FG          232, 234, 240, 255
#define COL_DIM         140, 145, 158, 255
#define COL_ACCENT      74, 144, 226, 255   // Next Player blue
#define COL_SEL_BG      74, 144, 226, 60
#define COL_BAR_BG      60, 62, 72, 255
#define COL_SCRIM       0, 0, 0, 140

typedef struct {
    SDL_Window   *win;
    SDL_Renderer *ren;
    TTF_Font     *font;     // regular
    TTF_Font     *font_big; // larger, for titles
    TTF_Font     *font_sub; // subtitle-size
} ui_t;

bool ui_init(ui_t *ui);
void ui_quit(ui_t *ui);

// draw utf-8 text at x,y (top-left). returns rendered width, 0 on failure
int  ui_text(ui_t *ui, TTF_Font *f, int x, int y, const char *utf8, SDL_Color c);
// centered variant within [x, x+w]
int  ui_text_c(ui_t *ui, TTF_Font *f, int x, int y, int w, const char *utf8, SDL_Color c);
int  ui_text_w(TTF_Font *f, const char *utf8);

void ui_fill(SDL_Renderer *ren, int x, int y, int w, int h, SDL_Color c);
void ui_round_rect(SDL_Renderer *ren, int x, int y, int w, int h, int r, SDL_Color c);
void ui_progress_bar(SDL_Renderer *ren, int x, int y, int w, int h,
                     double pos, bool buffering);

// present frame & pump renderer bookkeeping
void ui_flip(ui_t *ui);
