// ui.c — SDL2 setup, pl shared font via freetype, primitive drawing
#include "ui.h"
#include <switch.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

static void *g_font_data = NULL;
static size_t g_font_size = 0;
static bool g_pl_ready = false;

static bool load_shared_fonts(void) {
    Result rc;
    rc = plInitialize(PlServiceType_User);
    if (R_FAILED(rc)) return false;
    g_pl_ready = true;

    // ui language drives which shared fonts the OS hands out
    u64 lang = 0;
    setInitialize();
    setGetLanguageCode(&lang);
    setExit();

    PlFontData fonts[8];
    s32 total = 0;
    rc = plGetSharedFont(lang, fonts, 8, &total);
    if (R_FAILED(rc) || total <= 0) return false;

    // prefer a CJK font (ext simplified > simplified > traditional), else standard
    static const PlSharedFontType prio[] = {
        PlSharedFontType_ExtChineseSimplified,
        PlSharedFontType_ChineseSimplified,
        PlSharedFontType_ChineseTraditional,
        PlSharedFontType_Standard,
    };
    for (int p = 0; p < (int)(sizeof(prio) / sizeof(prio[0])); p++) {
        for (int i = 0; i < total; i++) {
            if (fonts[i].type != prio[p]) continue;
            void *copy = malloc(fonts[i].size);
            if (!copy) return false;
            memcpy(copy, fonts[i].address, fonts[i].size);
            g_font_data = copy;
            g_font_size = fonts[i].size;
            return true;
        }
    }
    return false;
}

bool ui_init(ui_t *ui) {
    memset(ui, 0, sizeof(*ui));
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_GAMECONTROLLER) != 0) {
        printf("SDL_Init failed: %s\n", SDL_GetError());
        return false;
    }
    ui->win = SDL_CreateWindow("nextplayer", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
                               SCREEN_W, SCREEN_H,
                               SDL_WINDOW_FULLSCREEN_DESKTOP);
    if (!ui->win) { printf("window failed: %s\n", SDL_GetError()); return false; }
    ui->ren = SDL_CreateRenderer(ui->win, -1,
        SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
    if (!ui->ren) {
        printf("accel renderer failed (%s), falling back to software\n", SDL_GetError());
        ui->ren = SDL_CreateRenderer(ui->win, -1, SDL_RENDERER_SOFTWARE);
    }
    if (!ui->ren) { printf("renderer failed: %s\n", SDL_GetError()); return false; }

    if (TTF_Init() != 0) { printf("TTF_Init failed\n"); return false; }
    if (!load_shared_fonts()) {
        printf("no shared font, text will be unavailable\n");
    } else if (g_font_data) {
        SDL_RWops *rw = SDL_RWFromMem(g_font_data, (int)g_font_size);
        ui->font     = TTF_OpenFontRW(rw, 0, 24);
        rw = SDL_RWFromMem(g_font_data, (int)g_font_size);
        ui->font_big = TTF_OpenFontRW(rw, 0, 40);
        rw = SDL_RWFromMem(g_font_data, (int)g_font_size);
        ui->font_sub = TTF_OpenFontRW(rw, 0, 28);
    }
    SDL_SetRenderDrawBlendMode(ui->ren, SDL_BLENDMODE_BLEND);
    return true;
}

void ui_quit(ui_t *ui) {
    if (ui->font)     TTF_CloseFont(ui->font);
    if (ui->font_big) TTF_CloseFont(ui->font_big);
    if (ui->font_sub) TTF_CloseFont(ui->font_sub);
    if (ui->ren) SDL_DestroyRenderer(ui->ren);
    if (ui->win) SDL_DestroyWindow(ui->win);
    TTF_Quit();
    if (g_pl_ready) { plExit(); g_pl_ready = false; }
    SDL_Quit();
}

int ui_text_w(TTF_Font *f, const char *utf8) {
    if (!f) return 0;
    int w = 0, h = 0;
    TTF_SizeUTF8(f, utf8, &w, &h);
    return w;
}

int ui_text(ui_t *ui, TTF_Font *f, int x, int y, const char *utf8, SDL_Color c) {
    if (!f || !utf8 || !*utf8) return 0;
    SDL_Surface *s = TTF_RenderUTF8_Blended(f, utf8, c);
    if (!s) return 0;
    SDL_Texture *t = SDL_CreateTextureFromSurface(ui->ren, s);
    SDL_Rect dst = { x, y, s->w, s->h };
    int w = s->w;
    SDL_FreeSurface(s);
    if (!t) return 0;
    SDL_RenderCopy(ui->ren, t, NULL, &dst);
    SDL_DestroyTexture(t);
    return w;
}

int ui_text_c(ui_t *ui, TTF_Font *f, int x, int y, int w, const char *utf8, SDL_Color c) {
    int tw = ui_text_w(f, utf8);
    int ox = x + (w - tw) / 2;
    if (ox < x) ox = x;
    return ui_text(ui, f, ox, y, utf8, c);
}

void ui_fill(SDL_Renderer *ren, int x, int y, int w, int h, SDL_Color c) {
    SDL_SetRenderDrawColor(ren, c.r, c.g, c.b, c.a);
    SDL_Rect r = { x, y, w, h };
    SDL_RenderFillRect(ren, &r);
}

void ui_round_rect(SDL_Renderer *ren, int x, int y, int w, int h, int r, SDL_Color c) {
    SDL_SetRenderDrawColor(ren, c.r, c.g, c.b, c.a);
    SDL_Rect r1 = { x + r, y, w - 2 * r, h };
    SDL_Rect r2 = { x, y + r, w, h - 2 * r };
    SDL_RenderFillRect(ren, &r1);
    SDL_RenderFillRect(ren, &r2);
    // crude quarter-circle corners via few rects
    for (int i = 0; i < r; i++) {
        int span = (int)(r * r - (r - i - 1) * (r - i - 1));
        span = span > r ? r : span;
        SDL_Rect a = { x + r - span, y + r - 1 - i, span, 1 };
        SDL_Rect b = { x + r - span, y + h - r + i, span, 1 };
        SDL_RenderFillRect(ren, &a);
        SDL_RenderFillRect(ren, &b);
    }
}

void ui_progress_bar(SDL_Renderer *ren, int x, int y, int w, int h,
                     double pos, bool buffering) {
    SDL_Color bg = { COL_BAR_BG };
    SDL_Color fg = { COL_ACCENT };
    ui_fill(ren, x, y, w, h, bg);
    int fw = (int)(w * pos);
    if (fw < 0) fw = 0;
    if (fw > w) fw = w;
    if (buffering) {
        SDL_Color dim = { COL_DIM };
        SDL_SetRenderDrawColor(ren, dim.r, dim.g, dim.b, dim.a);
        for (int i = 0; i < w; i += 12)
            SDL_RenderFillRect(ren, &(SDL_Rect){ x + i, y, 6, h });
        return;
    }
    ui_fill(ren, x, y, fw, h, fg);
    // knob
    SDL_SetRenderDrawColor(ren, fg.r, fg.g, fg.b, 255);
    SDL_Rect knob = { x + fw - 6, y - 4, 12, h + 8 };
    SDL_RenderFillRect(ren, &knob);
}

void ui_flip(ui_t *ui) {
    SDL_RenderPresent(ui->ren);
}
