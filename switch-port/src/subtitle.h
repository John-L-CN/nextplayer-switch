// subtitle.h — minimal SRT (and basic VTT) support
#pragma once
#include <stdbool.h>
#include <stddef.h>

typedef struct {
    double start, end;
    char  *text;     // up to 2 lines joined with '\n' (utf-8)
} subtitle_cue_t;

typedef struct {
    subtitle_cue_t *cues;
    int count, cap;
} subtitle_track_t;

bool subtitle_load(subtitle_track_t *t, const char *path);
void subtitle_free(subtitle_track_t *t);
// get cue text at time t; splits into up to max_lines (pointers valid until
// next call). returns false if none
bool subtitle_at(subtitle_track_t *t, double tsec, char **lines, int max_lines);
