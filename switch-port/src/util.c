#include "util.h"
#include <stdio.h>
#include <string.h>

static const double s_speeds[PLAYBACK_SPEED_COUNT] = {
    0.25, 0.50, 0.75, 1.00, 1.25, 1.50, 2.00, 3.00, 4.00
};

double speed_get(int idx) {
    if (idx < 0 || idx >= PLAYBACK_SPEED_COUNT) return 1.0;
    return s_speeds[idx];
}

int speed_default(void) { return PLAYBACK_SPEED_100; }

int speed_step(int cur, int dir) {
    int nxt = cur + dir;
    if (nxt < 0) nxt = 0;
    if (nxt >= PLAYBACK_SPEED_COUNT) nxt = PLAYBACK_SPEED_COUNT - 1;
    return nxt;
}

void util_time_str(char *out, int out_sz, double secs) {
    if (secs < 0) secs = 0;
    long total = (long)secs;
    long h = total / 3600, m = (total % 3600) / 60, s = total % 60;
    if (h > 0)
        snprintf(out, out_sz, "%ld:%02ld:%02ld", h, m, s);
    else
        snprintf(out, out_sz, "%ld:%02ld", m, s);
}
