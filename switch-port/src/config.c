// config.c — tiny key=value ini, no external deps
#include "config.h"
#include "util.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <switch.h>

app_config_t g_cfg;

#define CFG_DIR  "sdmc:/config/nextplayer-switch"
#define CFG_PATH CFG_DIR "/config.ini"

static void set_defaults(void) {
    memset(&g_cfg, 0, sizeof(g_cfg));
    strcpy(g_cfg.last_dir, "sdmc:/");
    g_cfg.volume = 96;
    g_cfg.speed_idx = speed_default();
}

void config_load(void) {
    set_defaults();
    FILE *f = fopen(CFG_PATH, "r");
    if (!f) return;
    char line[1024];
    while (fgets(line, sizeof(line), f)) {
        char *eq = strchr(line, '=');
        if (!eq) continue;
        *eq = 0;
        char *k = line, *v = eq + 1;
        char *nl = strpbrk(v, "\r\n");
        if (nl) *nl = 0;
        if (!strcmp(k, "last_dir"))    strncpy(g_cfg.last_dir, v, sizeof(g_cfg.last_dir) - 1);
        if (!strcmp(k, "resume_path")) strncpy(g_cfg.resume_path, v, sizeof(g_cfg.resume_path) - 1);
        if (!strcmp(k, "resume_pos"))  g_cfg.resume_pos = atof(v);
        if (!strcmp(k, "volume"))      g_cfg.volume = atoi(v);
        if (!strcmp(k, "speed_idx"))   g_cfg.speed_idx = atoi(v);
    }
    fclose(f);
    if (g_cfg.speed_idx < 0 || g_cfg.speed_idx >= PLAYBACK_SPEED_COUNT) g_cfg.speed_idx = speed_default();
    if (g_cfg.volume < 0 || g_cfg.volume > 128) g_cfg.volume = 96;
}

void config_save(void) {
    mkdir(CFG_DIR, 0777);
    FILE *f = fopen(CFG_PATH, "w");
    if (!f) return;
    fprintf(f, "last_dir=%s\n", g_cfg.last_dir);
    fprintf(f, "resume_path=%s\n", g_cfg.resume_path);
    fprintf(f, "resume_pos=%.3f\n", g_cfg.resume_pos);
    fprintf(f, "volume=%d\n", g_cfg.volume);
    fprintf(f, "speed_idx=%d\n", g_cfg.speed_idx);
    fclose(f);
}

void config_set_resume(const char *path, double pos) {
    strncpy(g_cfg.resume_path, path, sizeof(g_cfg.resume_path) - 1);
    g_cfg.resume_pos = pos;
}

void config_clear_resume(const char *path) {
    if (strcmp(g_cfg.resume_path, path) == 0) {
        g_cfg.resume_path[0] = 0;
        g_cfg.resume_pos = 0.0;
    }
}
