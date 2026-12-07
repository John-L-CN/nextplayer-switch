// sdl_stub.c — minimal SDL2 stubs so the player engine can be tested on host
// without a display. Clock advances are driven manually by the test harness.
#include <SDL2/SDL.h>
#include "../src/ui.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <stdint.h>

static uint32_t fake_ticks = 0;
uint32_t g_frames_pub = 0;

uint32_t SDL_GetTicks(void) { return fake_ticks; }
void SDL_Delay(uint32_t ms) { fake_ticks += ms; }

// ---- audio: store callback, test harness pumps it
static SDL_AudioCallback g_cb = NULL;
static int g_audio_paused = 0;

int SDL_OpenAudioDevice(const char *dev, int iscapture, const SDL_AudioSpec *want,
                        SDL_AudioSpec *have, int allowed) {
    (void)dev; (void)iscapture;
    if (have) {
        *have = *want;
        have->freq = want->freq; // no change allowed
        have->size = want->samples * 4;
    }
    g_cb = want->callback;
    g_audio_paused = 1;
    return 1; // fake device id
}

void SDL_PauseAudioDevice(int id, int pause) {
    (void)id;
    g_audio_paused = pause;
}

void SDL_CloseAudioDevice(int id) { (void)id; g_cb = NULL; }

int stub_audio_paused(void) { return g_audio_paused; }
SDL_AudioCallback stub_audio_cb(void) { return g_cb; }

// ---- video/texture stubs
int SDL_UpdateYUVTexture(SDL_Texture *t, const SDL_Rect *r,
                         const uint8_t *Y, int Yp, const uint8_t *U, int Up,
                         const uint8_t *V, int Vp) {
    (void)t; (void)r;
    extern uint32_t g_frames_pub; g_frames_pub++;
    // announce every 90 frames
    if (g_frames_pub % 90 == 1) printf("[stub] video frame #%u Y=%p U=%p V=%p\n", g_frames_pub, (const void*)Y, (const void*)U, (const void*)V);
    return 0;
}

SDL_Texture *SDL_CreateTexture(SDL_Renderer *r, uint32_t fmt, int access, int w, int h) {
    (void)r; (void)fmt; (void)access; (void)w; (void)h;
    return (SDL_Texture *)0x1234;
}
void SDL_DestroyTexture(SDL_Texture *t) { (void)t; }
void SDL_SetTextureBlendMode(SDL_Texture *t, int m) { (void)t; (void)m; }

// ---- test harness exports
void stub_audio_pump(void *userdata, uint8_t *stream, int len) {
    if (g_cb) g_cb(userdata, stream, len);
}

uint32_t stub_ticks(void) { return fake_ticks; }
void stub_ticks_advance(uint32_t ms) { fake_ticks += ms; }

uint32_t stub_frame_count(void) { return g_frames_pub; }
void stub_reset_frames(void) { g_frames_pub = 0; }
const char *SDL_GetError(void) { return "stub"; }


// ---- ui.c no-op replacements for host test
int ui_text_w(TTF_Font *f, const char *utf8) { (void)f; (void)utf8; return 0; }
int ui_text(ui_t *ui, TTF_Font *f, int x, int y, const char *utf8, SDL_Color c) {
    (void)ui; (void)f; (void)x; (void)y; (void)utf8; (void)c; return 0;
}
int ui_text_c(ui_t *ui, TTF_Font *f, int x, int y, int w, const char *utf8, SDL_Color c) {
    (void)ui; (void)f; (void)x; (void)y; (void)w; (void)utf8; (void)c; return 0;
}
void ui_fill(SDL_Renderer *ren, int x, int y, int w, int h, SDL_Color c) {
    (void)ren; (void)x; (void)y; (void)w; (void)h; (void)c;
}
void ui_round_rect(SDL_Renderer *ren, int x, int y, int w, int h, int r, SDL_Color c) {
    (void)ren; (void)x; (void)y; (void)w; (void)h; (void)r; (void)c;
}
void ui_progress_bar(SDL_Renderer *ren, int x, int y, int w, int h,
                     double pos, bool buffering) {
    (void)ren; (void)x; (void)y; (void)w; (void)h; (void)pos; (void)buffering;
}
void ui_flip(ui_t *ui) { (void)ui; }
int SDL_SetRenderDrawColor(SDL_Renderer *r, uint8_t a, uint8_t b, uint8_t c, uint8_t d) {
    (void)r; (void)a; (void)b; (void)c; (void)d; return 0;
}
int SDL_RenderClear(SDL_Renderer *r) { (void)r; return 0; }
int SDL_RenderCopy(SDL_Renderer *r, SDL_Texture *t, const SDL_Rect *src, const SDL_Rect *dst) {
    (void)r; (void)t; (void)src; (void)dst; return 0;
}
