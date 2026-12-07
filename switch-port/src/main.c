// main.c — entry point: browser <-> player state machine
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <switch.h>

#include "ui.h"
#include "browser.h"
#include "player.h"
#include "config.h"
#include "util.h"

// ---------------------------------------------------------------- input
typedef struct {
    u64 down;           // buttons pressed this frame
    PadState pad;
} input_t;

static void input_init(input_t *in) {
    padConfigureInput(1, HidNpadStyleSet_NpadStandard);
    padInitializeDefault(&in->pad);
    hidInitializeTouchScreen();
}

static bool input_poll(input_t *in, HidTouchState *touch, int *touch_count) {
    padUpdate(&in->pad);
    static u64 prev = 0;
    u64 cur = padGetButtonsDown(&in->pad) | (padGetButtons(&in->pad) & 0); // edge only
    in->down = cur & ~prev;
    prev = padGetButtons(&in->pad);

    HidTouchScreenState ts = {0};
    hidGetTouchScreenStates(&ts, 1);
    *touch_count = ts.count;
    if (ts.count > 0) *touch = ts.touches[0];
    return true;
}

#define BTN_A      HidNpadButton_A
#define BTN_B      HidNpadButton_B
#define BTN_X      HidNpadButton_X
#define BTN_Y      HidNpadButton_Y
#define BTN_UP     HidNpadButton_AnyUp
#define BTN_DOWN   HidNpadButton_AnyDown
#define BTN_LEFT   HidNpadButton_AnyLeft
#define BTN_RIGHT  HidNpadButton_AnyRight
#define BTN_L      HidNpadButton_L
#define BTN_R      HidNpadButton_R
#define BTN_ZL     HidNpadButton_ZL
#define BTN_ZR     HidNpadButton_ZR
#define BTN_PLUS   HidNpadButton_Plus
#define BTN_MINUS  HidNpadButton_Minus

// ---------------------------------------------------------------- browser view
static void browser_draw(ui_t *ui, browser_t *br, const char *title) {
    SDL_SetRenderDrawColor(ui->ren, COL_BG);
    SDL_RenderClear(ui->ren);

    SDL_Color fg = { COL_FG }, dim = { COL_DIM }, sel = { COL_SEL_BG };
    SDL_Color accent = { COL_ACCENT }, sc = { COL_SCRIM };

    // top bar
    ui_fill(ui->ren, 0, 0, SCREEN_W, 64, sc);
    ui_text(ui, ui->font_big, 24, 12, title, accent);
    ui_text(ui, ui->font, SCREEN_W - 320, 20, "Next Player Switch", dim);

    int rows = 14;
    int row_h = 40;
    int top_y = 88;

    if (br->count == 0) {
        ui_text(ui, ui->font, 40, top_y + 40, "(empty — 没有视频文件)", dim);
        return;
    }
    if (br->sel < br->top) br->top = br->sel;
    if (br->sel >= br->top + rows) br->top = br->sel - rows + 1;

    for (int i = br->top; i < br->count && i < br->top + rows; i++) {
        entry_t *e = &br->entries[i];
        int y = top_y + (i - br->top) * row_h;
        if (i == br->sel) {
            ui_round_rect(ui->ren, 24, y - 4, SCREEN_W - 48, row_h - 4, 8, sel);
        }
        SDL_Color c = fg;
        if (e->type == ET_DIR) {
            ui_text(ui, ui->font, 40, y, "[DIR]", dim);
        } else {
            ui_text(ui, ui->font, 40, y, "  ▶ ", accent);
        }
        ui_text(ui, ui->font, 108, y, e->name, c);
    }

    // footer hints
    ui_fill(ui->ren, 0, SCREEN_H - 40, SCREEN_W, 40, sc);
    ui_text(ui, ui->font, 24, SCREEN_H - 32, "A 打开  B 返回上级", dim);
}

static void browser_adjust_sel(browser_t *br, int delta) {
    br->sel += delta;
    if (br->sel < 0) br->sel = 0;
    if (br->sel >= br->count) br->sel = br->count - 1;
}

// ---------------------------------------------------------------- player view
static void player_draw_overlay(ui_t *ui, player_t *p, bool show_controls,
                                int show_ms) {
    char buf[64], buf2[64];
    SDL_Color fg = { COL_FG }, dim = { COL_DIM }, sc = { COL_SCRIM };

    if (player_state(p) == PL_ERROR) {
        ui_fill(ui->ren, 0, 0, SCREEN_W, SCREEN_H, sc);
        ui_text(ui, ui->font_big, 60, SCREEN_H / 2 - 30, "无法播放此文件", fg);
        ui_text(ui, ui->font, 60, SCREEN_H / 2 + 20, player_title(p), dim);
        return;
    }

    if (!show_controls) return;

    // bottom scrim
    int bar_y = SCREEN_H - 120;
    ui_fill(ui->ren, 0, bar_y, SCREEN_W, 120, sc);

    // title
    ui_text(ui, ui->font, 32, bar_y + 8, player_title(p), dim);

    // progress bar
    double dur = player_duration(p);
    double pos = player_pos(p);
    ui_progress_bar(ui->ren, 32, bar_y + 60, SCREEN_W - 64, 10,
                    dur > 0 ? pos / dur : 0.0, false);

    util_time_str(buf, sizeof(buf), pos);
    util_time_str(buf2, sizeof(buf2), dur);
    char line[136];
    snprintf(line, sizeof(line), "%s / %s", buf, buf2);
    ui_text(ui, ui->font, 32, bar_y + 80, line, fg);

    // right side state: speed + volume + pause
    char st[64];
    snprintf(st, sizeof(st), "%.2fx  vol %d%%  %s",
             speed_get(player_speed_idx(p)),
             player_volume(p) * 100 / 128,
             player_state(p) == PL_PAUSED ? "PAUSED" : "");
    int w = ui_text_w(ui->font, st);
    ui_text(ui, ui->font, SCREEN_W - 32 - w, bar_y + 80, st, fg);
}

// run one playback; returns when finished or user exits
static void run_player(ui_t *ui, input_t *in, browser_t *br, int entry_index,
                       app_config_t *cfg) {
    entry_t *e = &br->entries[entry_index];
    double resume = 0;
    if (strcmp(cfg->resume_path, e->path) == 0 && cfg->resume_pos > 3)
        resume = cfg->resume_pos;

    player_t *p = player_open(ui, e->path, resume, cfg->speed_idx);
    if (!p) return;

    bool show_ctl = true;
    uint32_t ctl_ticks = SDL_GetTicks();
    uint32_t last_save = 0;

    bool running = true;
    while (running && appletMainLoop()) {
        HidTouchState touch = {0};
        int tc = 0;
        input_poll(in, &touch, &tc);
        u64 d = in->down;

        if (d & BTN_B) { running = false; }
        if (d & BTN_A) { player_toggle_pause(p); show_ctl = true; ctl_ticks = SDL_GetTicks(); }
        if (d & BTN_LEFT)  { player_seek(p, -10); show_ctl = true; ctl_ticks = SDL_GetTicks(); }
        if (d & BTN_RIGHT) { player_seek(p, +10); show_ctl = true; ctl_ticks = SDL_GetTicks(); }
        if (d & BTN_X)     { player_seek(p, -30); show_ctl = true; ctl_ticks = SDL_GetTicks(); }
        if (d & BTN_Y)     { player_seek(p, +30); show_ctl = true; ctl_ticks = SDL_GetTicks(); }
        if (d & BTN_UP)    { player_volume_step(p, -1); show_ctl = true; ctl_ticks = SDL_GetTicks(); }
        if (d & BTN_DOWN)  { player_volume_step(p, +1); show_ctl = true; ctl_ticks = SDL_GetTicks(); }
        if (d & BTN_ZL)    { player_speed_step(p, -1); show_ctl = true; ctl_ticks = SDL_GetTicks(); }
        if (d & BTN_ZR)    { player_speed_step(p, +1); show_ctl = true; ctl_ticks = SDL_GetTicks(); }
        if (d & BTN_L)     { /* handled by caller: prev */ }
        if (d & BTN_R)     { /* handled by caller: next */ }

        // touch: left third -10s, right third +10s, middle toggle pause
        if (tc > 0) {
            if (touch.x < SCREEN_W / 3)      { player_seek(p, -10); }
            else if (touch.x > SCREEN_W * 2 / 3) { player_seek(p, +10); }
            else player_toggle_pause(p);
            show_ctl = true;
            ctl_ticks = SDL_GetTicks();
        }

        // periodic position save (every 5s)
        uint32_t now = SDL_GetTicks();
        if (now - last_save > 5000) {
            config_set_resume(e->path, player_pos(p));
            cfg->volume = player_volume(p);
            cfg->speed_idx = player_speed_idx(p);
            config_save();
            last_save = now;
        }

        if (!player_render(p)) {
            // finished — clear resume
            config_clear_resume(e->path);
            config_save();
            running = false;
        }

        if (show_ctl && SDL_GetTicks() - ctl_ticks > 3000) show_ctl = false;
        player_draw_overlay(ui, p, true, 0);
        ui_flip(ui);
    }

    // save position on exit
    config_set_resume(e->path, player_pos(p));
    config_save();
    player_free(p);
}

// ---------------------------------------------------------------- main loop
int main(void) {
    config_load();
    ui_t ui;
    if (!ui_init(&ui)) {
        printf("ui init failed\n");
        return 1;
    }
    input_t in;
    input_init(&in);

    browser_t br;
    browser_init(&br, g_cfg.last_dir);

    bool running = true;
    while (running && appletMainLoop()) {
        HidTouchState touch = {0};
        int tc = 0;
        input_poll(&in, &touch, &tc);
        u64 d = in.down;

        if (d & BTN_UP)    browser_adjust_sel(&br, -1);
        if (d & BTN_DOWN)  browser_adjust_sel(&br, +1);
        if (d & BTN_B)     browser_cd(&br, "..");
        if (d & BTN_Y)     browser_cd(&br, ".."); // alias
        if (d & BTN_PLUS)  running = false;       // exit app

        if (d & BTN_A && br.count > 0) {
            entry_t *e = &br.entries[br.sel];
            if (e->type == ET_DIR) {
                browser_cd(&br, e->name);
            } else {
                strncpy(g_cfg.last_dir, br.cwd, sizeof(g_cfg.last_dir) - 1);
                config_save();

                // play with playlist: index in current dir; L/R switch
                int idx = br.sel;
                bool stay = true;
                while (stay && appletMainLoop()) {
                    run_player(&ui, &in, &br, idx, &g_cfg);
                    // next in same dir (auto-advance), else back to browser
                    int next = -1;
                    if (idx + 1 < br.count && br.entries[idx + 1].type == ET_VIDEO)
                        next = idx + 1;
                    // check R pressed during exit frame
                    if (in.down & BTN_R && next >= 0) idx = next;
                    else stay = false;
                }
                browser_adjust_sel(&br, 0);
            }
        }

        // touch: tap row to select, tap again to open; drag scroll
        static int last_tap_row = -1;
        static int drag_y = -1;
        if (tc > 0) {
            if (drag_y < 0) drag_y = touch.y;
            if (touch.y > 80 && touch.y < SCREEN_H - 48) {
                int rows = 14, row_h = 40, top_y = 88;
                int row = br.top + (touch.y - top_y) / row_h;
                if (row >= br.top && row < br.top + rows && row < br.count) {
                    if (row == br.sel && row == last_tap_row && (d & BTN_A) == 0) {
                        // double tap = open (touch-only A)
                        entry_t *e = &br.entries[row];
                        if (e->type == ET_DIR) browser_cd(&br, e->name);
                        else if (e->type == ET_VIDEO) {
                            strncpy(g_cfg.last_dir, br.cwd, sizeof(g_cfg.last_dir) - 1);
                            config_save();
                            run_player(&ui, &in, &br, row, &g_cfg);
                        }
                        last_tap_row = -1;
                    } else {
                        br.sel = row;
                        last_tap_row = row;
                    }
                }
            }
        } else {
            drag_y = -1;
        }

        browser_draw(&ui, &br, br.cwd);
        ui_flip(&ui);
    }

    config_save();
    ui_quit(&ui);
    return 0;
}
