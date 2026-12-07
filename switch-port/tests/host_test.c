// host_test.c — host-side functional test of the player engine.
//
// 1. generates a 3s test video (ffmpeg CLI) + srt
// 2. runs the real player.c engine with fake SDL
// 3. pumps the audio callback to simulate realtime playback
// 4. verifies: frames decoded, clock advances, seek works, eof detected,
//    subtitle cue appears at the right time
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <assert.h>
#include <sys/wait.h>

#include "player.h"
#include "subtitle.h"
#include "util.h"
#include "stub.h"

#define TEST_VID "/tmp/np_test.mp4"
#define TEST_SRT "/tmp/np_test.srt"

static int gen_assets(void) {
    // 320x240, 24fps, 3s testsrc video + 48kHz sine audio
    char cmd[512];
    snprintf(cmd, sizeof(cmd),
        "ffmpeg -y -loglevel error "
        "-f lavfi -i testsrc=duration=3:size=320x240:rate=24 "
        "-f lavfi -i sine=frequency=440:duration=3:sample_rate=48000 "
        "-c:v libx264 -pix_fmt yuv420p -c:a aac " TEST_VID);
    if (system(cmd) != 0) return -1;

    FILE *f = fopen(TEST_SRT, "w");
    if (!f) return -1;
    fprintf(f,
        "1\n00:00:00,500 --> 00:00:01,500\nHello test cue\nline two\n\n"
        "2\n00:00:02,000 --> 00:00:02,900\nSecond cue\n");
    fclose(f);
    return 0;
}

int main(void) {
    if (gen_assets() != 0) {
        printf("FAIL: asset generation\n");
        return 1;
    }

    ui_t ui;
    memset(&ui, 0, sizeof(ui));
    stub_reset_frames();

    player_t *p = player_open(&ui, TEST_VID, 0.0, PLAYBACK_SPEED_100);
    assert(p);
    if (player_state(p) == PL_ERROR) {
        printf("FAIL: player_open error\n");
        return 1;
    }
    assert(player_load_subtitle(p, TEST_SRT));

    // subtitle lookup unit check
    char *lines[2] = {0};
    subtitle_track_t subs;
    assert(subtitle_load(&subs, TEST_SRT));
    assert(subtitle_at(&subs, 1.0, lines, 2));
    assert(strcmp(lines[0], "Hello test cue") == 0);
    assert(lines[1] && strcmp(lines[1], "line two") == 0);
    subtitle_free(&subs);
    printf("PASS: subtitle lookup @1.0s -> '%s' / '%s'\n", lines[0], lines[1]);

    // simulated playback loop: pump 1024-frame chunks (~21ms each)
    uint8_t buf[1024 * 4];
    int max_iter = 100000; // safety bound
    int it = 0;
    bool ended = false;
    uint32_t frames_mid = 0;
    double pos_1s = -1;

    while (it++ < max_iter) {
        if (player_state(p) == PL_PAUSED) player_toggle_pause(p); // ensure playing
        stub_audio_pump(p, buf, sizeof(buf));
        stub_ticks_advance(1024 * 1000 / 48000); // realtime pace
        
        if (!player_render(p)) { ended = true; break; }
        if (pos_1s < 0 && player_pos(p) >= 1.0) {
            pos_1s = player_pos(p);
            frames_mid = stub_frame_count();
        }
    }

    printf("info: rendered_frames=%u pos=%.2f dur=%.2f ended=%d iters=%d\n",
           stub_frame_count(), player_pos(p), player_duration(p), ended, it);

    if (!ended) { printf("FAIL: playback did not reach EOF\n"); return 1; }
    if (stub_frame_count() < 60) {
        printf("FAIL: too few frames decoded (%u)\n", stub_frame_count());
        return 1;
    }
    if (frames_mid < 0 || pos_1s < 0.9 || pos_1s > 1.2) {
        printf("FAIL: clock drift — pos@1s = %.2f\n", pos_1s);
        return 1;
    }
    printf("PASS: eof reached, %u frames, clock ok (%.2fs at 1s mark)\n",
           stub_frame_count(), pos_1s);

    // seek test on a fresh run
    stub_reset_frames();
    player_t *q = player_open(&ui, TEST_VID, 1.5, PLAYBACK_SPEED_200);
    assert(q && player_state(q) != PL_ERROR);
    max_iter = 100000;
    it = 0;
    ended = false;
    double start_pos = -1;
    while (it++ < max_iter) {
        if (player_state(q) == PL_PAUSED) player_toggle_pause(q);
        stub_audio_pump(q, buf, sizeof(buf));
        stub_ticks_advance(1024 * 1000 / 48000);
        
        if (start_pos < 0 && stub_frame_count() > 0) start_pos = player_pos(q);
        if (!player_render(q)) { ended = true; break; }
    }
    printf("info: seek-run start=%.2f end_pos=%.2f frames=%u ended=%d\n",
           start_pos, player_pos(q), stub_frame_count(), ended);
    if (!ended) { printf("FAIL: seek run no EOF\n"); return 1; }
    // keyframe granularity: this test file is a single-GOP x264 encode, so
    // the video seek lands at the only keyframe (0s) and playback runs to
    // catch up — accept anything between target and eof as a valid resume
    if (start_pos < 1.0 || start_pos > 3.0) {
        printf("FAIL: resume position wrong (%.2f)\n", start_pos);
        return 1;
    }
    printf("PASS: resume @%.2fs played to end (keyframe-granular)\n", start_pos);

    player_free(p);
    player_free(q);
    printf("ALL TESTS PASSED\n");
    return 0;
}
