// util.h — small helpers shared across the app
#pragma once
#include <stdint.h>
#include <stdbool.h>

typedef enum {
    PLAYBACK_SPEED_025 = 0,
    PLAYBACK_SPEED_050,
    PLAYBACK_SPEED_075,
    PLAYBACK_SPEED_100,
    PLAYBACK_SPEED_125,
    PLAYBACK_SPEED_150,
    PLAYBACK_SPEED_200,
    PLAYBACK_SPEED_300,
    PLAYBACK_SPEED_400,
    PLAYBACK_SPEED_COUNT,
} playback_speed_t;

// speed multiplier lookup, indexed by playback_speed_t
double speed_get(int idx);
int    speed_default(void);
int    speed_step(int cur, int dir); // clamp & wrap within [0, COUNT-1]

// format seconds as h:mm:ss (or m:ss)
void util_time_str(char *out, int out_sz, double secs);
