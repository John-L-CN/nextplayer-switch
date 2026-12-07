// config.h — persisted settings (sdmc:/config/nextplayer-switch/config.ini)
#pragma once
#include <stdbool.h>

typedef struct {
    char    last_dir[512];     // last browsed folder
    char    resume_path[512];  // video with saved position
    double  resume_pos;        // seconds
    int     volume;            // 0..128 (SDL mixer-ish scale)
    int     speed_idx;         // playback_speed_t
    bool    show_hidden;       // list hidden dirs
} app_config_t;

extern app_config_t g_cfg;

void config_load(void);
void config_save(void);
// remember playback position for a path (called periodically)
void config_set_resume(const char *path, double pos);
void config_clear_resume(const char *path);
