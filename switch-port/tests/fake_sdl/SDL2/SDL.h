// tests/fake_sdl/SDL2/SDL.h — minimal SDL2 type/decl set for host testing
// of the player engine (no real SDL needed on the host).
#ifndef FAKE_SDL_H
#define FAKE_SDL_H
#include <stdint.h>
#include <stddef.h>

#define SDL_PIXELFORMAT_IYUV       (('I'<<0)|('Y'<<8)|('U'<<16)|('V'<<24))
#define SDL_TEXTUREACCESS_STREAMING 1
#define AUDIO_S16SYS 0x8010
#define SDL_AUDIO_ALLOW_FREQUENCY_CHANGE 0x00000001

typedef struct SDL_Texture SDL_Texture;
typedef struct SDL_Window SDL_Window;
typedef int SDL_AudioDeviceID;
typedef struct SDL_Color { uint8_t r, g, b, a; } SDL_Color;
typedef struct SDL_Renderer SDL_Renderer;
typedef struct SDL_Rect { int x, y, w, h; } SDL_Rect;
typedef void (*SDL_AudioCallback)(void *userdata, uint8_t *stream, int len);
typedef struct SDL_AudioSpec {
    int freq;
    uint16_t format;
    uint8_t channels;
    uint8_t silence;
    uint16_t samples;
    uint16_t padding;
    uint32_t size;
    SDL_AudioCallback callback;
    void *userdata;
} SDL_AudioSpec;

uint32_t SDL_GetTicks(void);
void     SDL_Delay(uint32_t ms);
const char *SDL_GetError(void);
int  SDL_OpenAudioDevice(const char *dev, int iscapture, const SDL_AudioSpec *want,
                         SDL_AudioSpec *have, int allowed);
void SDL_PauseAudioDevice(int id, int pause);
void SDL_CloseAudioDevice(int id);
int  SDL_UpdateYUVTexture(SDL_Texture *t, const SDL_Rect *r,
                          const uint8_t *Y, int Yp,
                          const uint8_t *U, int Up,
                          const uint8_t *V, int Vp);
SDL_Texture *SDL_CreateTexture(SDL_Renderer *r, uint32_t fmt, int access, int w, int h);
void SDL_DestroyTexture(SDL_Texture *t);
void SDL_SetTextureBlendMode(SDL_Texture *t, int m);
int  SDL_SetRenderDrawColor(SDL_Renderer *r, uint8_t a, uint8_t b, uint8_t c, uint8_t d);
int  SDL_RenderClear(SDL_Renderer *r);
int  SDL_RenderCopy(SDL_Renderer *r, SDL_Texture *t, const SDL_Rect *src, const SDL_Rect *dst);

// stub exports
int  stub_audio_paused(void);
void stub_audio_pump(void *userdata, uint8_t *stream, int len);
uint32_t stub_ticks(void);
void stub_ticks_advance(uint32_t ms);
uint32_t stub_frame_count(void);
void stub_reset_frames(void);

#endif
