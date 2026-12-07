// player.h — ffmpeg playback engine
#pragma once
#include <stdbool.h>
#include <SDL2/SDL.h>
#include "ui.h"

typedef struct player player_t;

typedef enum {
    PL_IDLE = 0,
    PL_PLAYING,
    PL_PAUSED,
    PL_ERROR,
} player_state_t;

player_t *player_open(ui_t *ui, const char *path, double start_pos, int speed_idx);
void      player_free(player_t *p);

// call every frame from UI loop; renders video+osd into ui->ren
// returns false when playback ended (eof reached with nothing pending)
bool player_render(player_t *p);

void player_toggle_pause(player_t *p);
void player_seek(player_t *p, double delta);   // relative seconds
void player_seek_to(player_t *p, double pos);  // absolute seconds
void player_volume_step(player_t *p, int dir); // +/- (SDL volume 0..128)
void player_speed_step(player_t *p, int dir);

player_state_t player_state(const player_t *p);
double         player_pos(const player_t *p);
double         player_duration(const player_t *p);
int            player_volume(const player_t *p);
int            player_speed_idx(const player_t *p);
const char    *player_title(const player_t *p);

// subtitle: external srt with same basename, if any
bool player_load_subtitle(player_t *p, const char *srt_path);
