// player.c — ffmpeg demux/decode threads + SDL2 YUV render + SDL audio clock
//
// Clock model: SDL audio callback is the master clock. The swr output rate is
// scaled by playback speed (out_rate = device_freq * speed), so consumed
// samples map back to *file time* directly — video PTS pacing is a plain
// comparison against the clock. Speed changes rebuild swr (slight pitch shift,
// acceptable for v0.1, documented in PORT_NOTES).
#include "player.h"
#include "util.h"
#include "subtitle.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <pthread.h>
#include <unistd.h>

#include <libavformat/avformat.h>
#include <libavcodec/avcodec.h>
#include <libswscale/swscale.h>
#include <libswresample/swresample.h>
#include <libavutil/opt.h>

// ---------------------------------------------------------------- queues
typedef struct pkt_node { AVPacket *pkt; struct pkt_node *next; } pkt_node;
typedef struct {
    pkt_node *head, *tail;
    int count, cap;
    pthread_mutex_t mu;
    pthread_cond_t  cv;
    bool closed;
} pktq_t;

typedef struct frm_node { AVFrame *frame; double pts; struct frm_node *next; } frm_node;
typedef struct {
    frm_node *head, *tail;
    int count, cap;
    pthread_mutex_t mu;
    pthread_cond_t  cv_notempty, cv_notfull;
    bool closed;
} frmq_t;

static void q_mu_init(pthread_mutex_t *m, pthread_cond_t *a, pthread_cond_t *b) {
    pthread_mutex_init(m, NULL);
    if (a) pthread_cond_init(a, NULL);
    if (b) pthread_cond_init(b, NULL);
}

static void pktq_init(pktq_t *q, int cap) {
    q->head = q->tail = NULL; q->count = 0; q->cap = cap; q->closed = false;
    q_mu_init(&q->mu, &q->cv, NULL);
}
static void pktq_push(pktq_t *q, AVPacket *pkt) {
    pthread_mutex_lock(&q->mu);
    while (q->count >= q->cap && !q->closed)
        pthread_cond_wait(&q->cv, &q->mu);
    if (q->closed) {
        if (pkt) av_packet_free(&pkt);
        pthread_mutex_unlock(&q->mu);
        return;
    }
    pkt_node *n = malloc(sizeof(*n));
    n->pkt = pkt; n->next = NULL;
    if (q->tail) q->tail->next = n; else q->head = n;
    q->tail = n; q->count++;
    pthread_cond_signal(&q->cv);
    pthread_mutex_unlock(&q->mu);
}
// pop one packet; if wait, blocks until available or closed; NULL otherwise
static AVPacket *pktq_pop(pktq_t *q, bool wait) {
    pthread_mutex_lock(&q->mu);
    if (wait) {
        while (!q->head && !q->closed)
            pthread_cond_wait(&q->cv, &q->mu);
    }
    pkt_node *n = q->head;
    if (!n) { pthread_mutex_unlock(&q->mu); return NULL; }
    AVPacket *pkt = n->pkt;
    q->head = n->next;
    if (!q->head) q->tail = NULL;
    q->count--;
    pthread_cond_signal(&q->cv);
    pthread_mutex_unlock(&q->mu);
    free(n);
    return pkt;
}
static void pktq_flush(pktq_t *q) {
    pthread_mutex_lock(&q->mu);
    pkt_node *n = q->head;
    while (n) {
        pkt_node *next = n->next;
        if (n->pkt) av_packet_free(&n->pkt);
        free(n);
        n = next;
    }
    q->head = q->tail = NULL; q->count = 0;
    pthread_cond_signal(&q->cv);
    pthread_mutex_unlock(&q->mu);
}
static void pktq_close(pktq_t *q) {
    pthread_mutex_lock(&q->mu);
    q->closed = true;
    pkt_node *n = q->head;
    while (n) {
        pkt_node *next = n->next;
        if (n->pkt) av_packet_free(&n->pkt);
        free(n);
        n = next;
    }
    q->head = q->tail = NULL; q->count = 0;
    pthread_cond_broadcast(&q->cv);
    pthread_mutex_unlock(&q->mu);
}

static void frmq_init(frmq_t *q, int cap) {
    q->head = q->tail = NULL; q->count = 0; q->cap = cap; q->closed = false;
    q_mu_init(&q->mu, &q->cv_notempty, &q->cv_notfull);
}
static void frmq_push(frmq_t *q, AVFrame *f, double pts) {
    pthread_mutex_lock(&q->mu);
    while (q->count >= q->cap && !q->closed)
        pthread_cond_wait(&q->cv_notfull, &q->mu);
    if (q->closed) {
        if (f) av_frame_free(&f);
        pthread_mutex_unlock(&q->mu);
        return;
    }
    frm_node *n = malloc(sizeof(*n));
    n->frame = f; n->pts = pts; n->next = NULL;
    if (q->tail) q->tail->next = n; else q->head = n;
    q->tail = n; q->count++;
    pthread_cond_signal(&q->cv_notempty);
    pthread_mutex_unlock(&q->mu);
}
// pop node (NULL if empty). caller frees: av_frame_free(&n->frame); free(n)
static frm_node *frmq_pop(frmq_t *q) {
    pthread_mutex_lock(&q->mu);
    frm_node *n = q->head;
    if (n) {
        q->head = n->next;
        if (!q->head) q->tail = NULL;
        q->count--;
        pthread_cond_signal(&q->cv_notfull);
    }
    pthread_mutex_unlock(&q->mu);
    return n;
}
static int frmq_count(frmq_t *q) {
    pthread_mutex_lock(&q->mu);
    int c = q->count;
    pthread_mutex_unlock(&q->mu);
    return c;
}
static void frmq_clear(frmq_t *q) {
    pthread_mutex_lock(&q->mu);
    frm_node *n = q->head;
    while (n) {
        frm_node *next = n->next;
        if (n->frame) av_frame_free(&n->frame);
        free(n);
        n = next;
    }
    q->head = q->tail = NULL; q->count = 0;
    pthread_cond_signal(&q->cv_notfull);
    pthread_mutex_unlock(&q->mu);
}
static void frmq_close(frmq_t *q) {
    pthread_mutex_lock(&q->mu);
    q->closed = true;
    frm_node *n = q->head;
    while (n) {
        frm_node *next = n->next;
        if (n->frame) av_frame_free(&n->frame);
        free(n);
        n = next;
    }
    q->head = q->tail = NULL; q->count = 0;
    pthread_cond_broadcast(&q->cv_notempty);
    pthread_cond_broadcast(&q->cv_notfull);
    pthread_mutex_unlock(&q->mu);
}

// ---------------------------------------------------------------- audio ring
#define AUDIO_RING_FRAMES (48000 * 4) // stereo frames ≈ 4 s
typedef struct {
    int16_t *data;             // interleaved stereo s16
    int cap, rd, wr;
    pthread_mutex_t mu;
    pthread_cond_t  cv_space;
    bool closed;
} audio_ring_t;

static void ring_init(audio_ring_t *r) {
    r->cap = AUDIO_RING_FRAMES;
    r->data = malloc(r->cap * 2 * sizeof(int16_t));
    r->rd = r->wr = 0;
    r->closed = false;
    pthread_mutex_init(&r->mu, NULL);
    pthread_cond_init(&r->cv_space, NULL);
}
static int ring_used(audio_ring_t *r) {
    return (r->wr - r->rd + r->cap) % r->cap;
}
static void ring_clear(audio_ring_t *r) {
    pthread_mutex_lock(&r->mu);
    r->rd = r->wr = 0;
    pthread_cond_signal(&r->cv_space);
    pthread_mutex_unlock(&r->mu);
}
static void ring_destroy(audio_ring_t *r) {
    free(r->data);
    r->data = NULL;
}
static void ring_close(audio_ring_t *r) {
    pthread_mutex_lock(&r->mu);
    r->closed = true;
    pthread_cond_broadcast(&r->cv_space);
    pthread_mutex_unlock(&r->mu);
}
// blocking write of n stereo frames; returns frames written
static int ring_write(audio_ring_t *r, const int16_t *src, int n) {
    int done = 0;
    while (done < n) {
        pthread_mutex_lock(&r->mu);
        if (r->closed) { pthread_mutex_unlock(&r->mu); return done; }
        int space = r->cap - ring_used(r) - 1;
        if (space <= 0) {
            pthread_cond_wait(&r->cv_space, &r->mu);
            pthread_mutex_unlock(&r->mu);
            continue;
        }
        int chunk = (n - done) < space ? (n - done) : space;
        for (int i = 0; i < chunk; i++) {
            r->data[r->wr * 2]     = src[(done + i) * 2];
            r->data[r->wr * 2 + 1] = src[(done + i) * 2 + 1];
            r->wr = (r->wr + 1) % r->cap;
        }
        done += chunk;
        pthread_mutex_unlock(&r->mu);
    }
    return done;
}

// ---------------------------------------------------------------- player
struct player {
    ui_t *ui;

    AVFormatContext *fmt;
    int vstream, astream;
    AVCodecContext *vctx, *actx;
    struct SwsContext *sws;
    struct SwrContext *swr;
    pthread_t decode_th, vdec_th;
    bool has_decode, has_vdec;
    pktq_t vpkts;               // video packets for the video thread
    frmq_t vframes;
    audio_ring_t ring;
    SDL_AudioDeviceID adev;
    int dev_freq;          // device sample rate

    // master clock = file-time seconds of audio consumed
    pthread_mutex_t clock_mu;
    double clock;
    volatile bool demux_eof;
    volatile bool v_flushed;   // vdec sent eof marker
    volatile bool a_flushed;
    volatile bool quit;

    double duration;
    double pos;                // smooth display pos
    volatile bool paused;
    volatile bool seek_req_a;   // producer (audio/demux) part
    volatile bool seek_req_v;   // video thread part
    double seek_target;
    volatile double speed;
    volatile bool rebuild_swr;
    int speed_idx;
    int volume;
    char title[256];
    char path[1024];
    player_state_t state;
    SDL_Texture *vtex;
    int tex_w, tex_h;
    bool has_frame;

    subtitle_track_t subs;
};

static double stream_tb(AVFormatContext *fmt, int idx) {
    return idx >= 0 ? av_q2d(fmt->streams[idx]->time_base) : 0;
}

// audio callback — consumer; advances master clock
static void audio_cb(void *userdata, uint8_t *stream, int len) {
    player_t *p = (player_t *)userdata;
    int frames = len / 4;
    int16_t *out = (int16_t *)stream;
    int consumed = 0;
    pthread_mutex_lock(&p->ring.mu);
    float gain = p->volume / 128.0f;
    for (int i = 0; i < frames; i++) {
        if (p->ring.rd == p->ring.wr) {
            out[i * 2] = out[i * 2 + 1] = 0;
            continue;
        }
        out[i * 2]     = (int16_t)(p->ring.data[p->ring.rd * 2] * gain);
        out[i * 2 + 1] = (int16_t)(p->ring.data[p->ring.rd * 2 + 1] * gain);
        p->ring.rd = (p->ring.rd + 1) % p->ring.cap;
        consumed++;
    }
    pthread_cond_signal(&p->ring.cv_space);
    pthread_mutex_unlock(&p->ring.mu);

    pthread_mutex_lock(&p->clock_mu);
    // file-time clock = samples actually consumed (speed is baked into the
    // swr output rate, so consumed samples map 1:1 to file time)
    p->clock += (double)consumed / (double)p->dev_freq;
    if (p->duration > 0 && p->clock > p->duration)
        p->clock = p->duration;
    pthread_mutex_unlock(&p->clock_mu);
}

static double player_clock(player_t *p) {
    pthread_mutex_lock(&p->clock_mu);
    double c = p->clock;
    pthread_mutex_unlock(&p->clock_mu);
    return c;
}

// producer thread: demux; decode audio inline (ring backpressure);
// hand video packets to the video thread
static void *decode_thread(void *arg) {
    player_t *p = arg;
    AVPacket *pkt = av_packet_alloc();
    AVFrame *f = av_frame_alloc();
    int16_t *outbuf = NULL;
    int outbuf_cap = 0;

    while (!p->quit) {
        if (p->seek_req_a) {
            pktq_flush(&p->vpkts);
            ring_clear(&p->ring);
            if (p->actx) avcodec_flush_buffers(p->actx);
            avformat_seek_file(p->fmt, -1, INT64_MIN,
                               (int64_t)(p->seek_target * AV_TIME_BASE),
                               (int64_t)(p->seek_target * AV_TIME_BASE), 0);
            pthread_mutex_lock(&p->clock_mu);
            p->clock = p->seek_target;
            pthread_mutex_unlock(&p->clock_mu);
            p->seek_req_a = false;
            continue;
        }

        if (av_read_frame(p->fmt, pkt) < 0) {
            p->demux_eof = true;
            break;
        }

        if (pkt->stream_index == p->vstream && p->vctx) {
            pktq_push(&p->vpkts, av_packet_clone(pkt));
        } else if (pkt->stream_index == p->astream && p->actx) {
            avcodec_send_packet(p->actx, pkt);
            while (avcodec_receive_frame(p->actx, f) == 0) {
                int dst_frames = (int)av_rescale_rnd(f->nb_samples,
                    (int)(p->dev_freq * p->speed + 0.5),
                    p->actx->sample_rate, AV_ROUND_UP);
                if (dst_frames > outbuf_cap) {
                    outbuf = realloc(outbuf, dst_frames * 2 * sizeof(int16_t));
                    outbuf_cap = dst_frames;
                }
                uint8_t *outp = (uint8_t *)outbuf;
                swr_convert(p->swr, &outp, dst_frames,
                            (const uint8_t **)f->extended_data, f->nb_samples);
                if (dst_frames > 0 && !p->seek_req_a)
                    ring_write(&p->ring, outbuf, dst_frames);
            }
        }
        av_packet_unref(pkt);
    }

    if (p->demux_eof && !p->quit) {
        // flush audio codec; video flush is the video thread's job
        if (p->actx) {
            avcodec_send_packet(p->actx, NULL);
            while (avcodec_receive_frame(p->actx, f) == 0) {
                int dst_frames = (int)av_rescale_rnd(f->nb_samples,
                    (int)(p->dev_freq * p->speed + 0.5),
                    p->actx->sample_rate, AV_ROUND_UP);
                if (dst_frames > outbuf_cap) {
                    outbuf = realloc(outbuf, dst_frames * 2 * sizeof(int16_t));
                    outbuf_cap = dst_frames;
                }
                uint8_t *outp = (uint8_t *)outbuf;
                swr_convert(p->swr, &outp, dst_frames,
                            (const uint8_t **)f->extended_data, f->nb_samples);
                if (dst_frames > 0)
                    ring_write(&p->ring, outbuf, dst_frames);
            }
        }
        p->a_flushed = true;
    }

    av_packet_free(&pkt);
    av_frame_free(&f);
    free(outbuf);
    return NULL;
}

// video thread: decode queued packets into YUV frames
static void *vdec_thread(void *arg) {
    player_t *p = arg;
    AVFrame *f = av_frame_alloc();
    bool flush_sent = false;
    while (!p->quit) {
        if (p->seek_req_v) {
            frmq_clear(&p->vframes);
            if (p->vctx) avcodec_flush_buffers(p->vctx);
            p->seek_req_v = false;
            usleep(2000);
            continue;
        }
        AVPacket *pkt = pktq_pop(&p->vpkts, false);
        if (pkt) {
            avcodec_send_packet(p->vctx, pkt);
            av_packet_free(&pkt);
        } else if (p->demux_eof && !flush_sent) {
            avcodec_send_packet(p->vctx, NULL);
            flush_sent = true;
        } else if (!pkt) {
            usleep(2000);
            continue;
        }
        while (avcodec_receive_frame(p->vctx, f) == 0) {
            AVFrame *yuv = av_frame_alloc();
            yuv->format = AV_PIX_FMT_YUV420P;
            yuv->width  = f->width;
            yuv->height = f->height;
            if (av_frame_get_buffer(yuv, 32) < 0) {
                av_frame_free(&yuv);
                continue;
            }
            sws_scale(p->sws, (const uint8_t *const *)f->data,
                      f->linesize, 0, f->height, yuv->data, yuv->linesize);
            double pts = (f->pts == AV_NOPTS_VALUE)
                ? p->clock
                : f->pts * stream_tb(p->fmt, p->vstream);
            frmq_push(&p->vframes, yuv, pts);
        }
        if (flush_sent) {
            frmq_push(&p->vframes, NULL, -1); // eof marker
            p->v_flushed = true;
            break;
        }
    }
    av_frame_free(&f);
    return NULL;
}

// ---------------------------------------------------------------- open/close
static int open_codec(AVFormatContext *fmt, int idx, AVCodecContext **out) {
    AVCodecParameters *par = fmt->streams[idx]->codecpar;
    const AVCodec *codec = avcodec_find_decoder(par->codec_id);
    if (!codec) return -1;
    AVCodecContext *ctx = avcodec_alloc_context3(codec);
    if (!ctx) return -1;
    if (avcodec_parameters_to_context(ctx, par) < 0 ||
        avcodec_open2(ctx, codec, NULL) < 0) {
        avcodec_free_context(&ctx);
        return -1;
    }
    ctx->thread_count = 1;
    ctx->thread_type = 0;
    *out = ctx;
    return 0;
}

static void player_teardown_threads(player_t *p) {
    p->quit = true;
    pktq_close(&p->vpkts);
    frmq_close(&p->vframes);
    ring_close(&p->ring);
    if (p->has_decode) pthread_join(p->decode_th, NULL);
    if (p->has_vdec)   pthread_join(p->vdec_th, NULL);
    p->has_decode = p->has_vdec = false;
}

void player_free(player_t *p) {
    if (!p) return;
    player_teardown_threads(p);
    if (p->adev) { SDL_CloseAudioDevice(p->adev); p->adev = 0; }
    if (p->sws)  sws_freeContext(p->sws);
    if (p->swr)  swr_free(&p->swr);
    if (p->vctx) avcodec_free_context(&p->vctx);
    if (p->actx) avcodec_free_context(&p->actx);
    if (p->fmt)  avformat_close_input(&p->fmt);
    if (p->vtex) SDL_DestroyTexture(p->vtex);
    ring_destroy(&p->ring);
    subtitle_free(&p->subs);
    pthread_mutex_destroy(&p->clock_mu);
    free(p);
}

static bool build_swr(player_t *p) {
    if (p->swr) { swr_free(&p->swr); p->swr = NULL; }
    AVChannelLayout out_layout;
    av_channel_layout_default(&out_layout, 2);
    int out_rate = (int)(p->dev_freq * p->speed + 0.5);
    int ret = swr_alloc_set_opts2(&p->swr,
        &out_layout, AV_SAMPLE_FMT_S16, out_rate,
        &p->actx->ch_layout, p->actx->sample_fmt, p->actx->sample_rate,
        0, NULL);
    av_channel_layout_uninit(&out_layout);
    if (ret < 0) return false;
    if (swr_init(p->swr) < 0) { swr_free(&p->swr); p->swr = NULL; return false; }
    return true;
}

player_t *player_open(ui_t *ui, const char *path, double start_pos, int speed_idx) {
    player_t *p = calloc(1, sizeof(player_t));
    p->ui = ui;
    p->vstream = p->astream = -1;
    p->speed_idx = speed_idx;
    p->speed = speed_get(speed_idx);
    p->volume = 128;
    p->state = PL_PLAYING;
    strncpy(p->path, path, sizeof(p->path) - 1);
    const char *base = strrchr(path, '/');
    base = base ? base + 1 : path;
    strncpy(p->title, base, sizeof(p->title) - 1);

    if (avformat_open_input(&p->fmt, path, NULL, NULL) < 0 ||
        avformat_find_stream_info(p->fmt, NULL) < 0) {
        p->state = PL_ERROR;
        return p;
    }
    for (unsigned i = 0; i < p->fmt->nb_streams; i++) {
        enum AVMediaType t = p->fmt->streams[i]->codecpar->codec_type;
        if (p->vstream < 0 && t == AVMEDIA_TYPE_VIDEO) p->vstream = i;
        if (p->astream < 0 && t == AVMEDIA_TYPE_AUDIO) p->astream = i;
    }
    if (p->vstream >= 0 && open_codec(p->fmt, p->vstream, &p->vctx) < 0) p->vstream = -1;
    if (p->astream >= 0 && open_codec(p->fmt, p->astream, &p->actx) < 0) p->astream = -1;
    if (p->vstream < 0 && p->astream < 0) { p->state = PL_ERROR; return p; }

    p->duration = p->fmt->duration > 0
        ? (double)p->fmt->duration / AV_TIME_BASE : 0;

    frmq_init(&p->vframes, 8);
    ring_init(&p->ring);
    pthread_mutex_init(&p->clock_mu, NULL);

    // audio device (2ch s16 @48k)
    if (p->astream >= 0) {
        SDL_AudioSpec want = {0}, have = {0};
        want.freq = 48000;
        want.format = AUDIO_S16SYS;
        want.channels = 2;
        want.samples = 2048;
        want.callback = audio_cb;
        want.userdata = p;
        p->adev = SDL_OpenAudioDevice(NULL, 0, &want, &have,
                                      SDL_AUDIO_ALLOW_FREQUENCY_CHANGE);
        if (!p->adev) {
            printf("SDL audio open failed: %s\n", SDL_GetError());
            p->astream = -1;
        } else {
            p->dev_freq = have.freq;
        }
    }

    // sws + texture + threads
    if (p->vstream >= 0) {
        p->tex_w = p->vctx->width;
        p->tex_h = p->vctx->height;
        p->sws = sws_getContext(p->tex_w, p->tex_h, p->vctx->pix_fmt,
                                p->tex_w, p->tex_h, AV_PIX_FMT_YUV420P,
                                SWS_BILINEAR, NULL, NULL, NULL);
        p->vtex = SDL_CreateTexture(ui->ren, SDL_PIXELFORMAT_IYUV,
                                    SDL_TEXTUREACCESS_STREAMING,
                                    p->tex_w, p->tex_h);
    }
    // two threads: producer (demux + audio) and video decoder
    if (p->astream >= 0 && !build_swr(p)) {
        printf("swr build failed\n");
        p->astream = -1;
    }

    // external subtitle: same basename .srt
    char srt[1024];
    strncpy(srt, path, sizeof(srt) - 1);
    char *dot = strrchr(srt, '.');
    if (dot) { strcpy(dot, ".srt"); subtitle_load(&p->subs, srt); }

    if (p->astream >= 0 || p->vstream >= 0) {
        pktq_init(&p->vpkts, 64);
        p->has_decode = true;
        pthread_create(&p->decode_th, NULL, decode_thread, p);
        if (p->adev) SDL_PauseAudioDevice(p->adev, 0); // unpause → clock starts
        if (p->vstream >= 0) {
            p->has_vdec = true;
            pthread_create(&p->vdec_th, NULL, vdec_thread, p);
        }
    }

    if (start_pos > 0 && start_pos < p->duration - 1.0)
        player_seek_to(p, start_pos);
    return p;
}

// ---------------------------------------------------------------- render
// draw current video frame into renderer (letterboxed 1280x720) + subtitles
bool player_render(player_t *p) {
    double clock = player_clock(p);

    // pull frames due for display; keep the latest one <= clock.
    // when the queue backs up (decode ahead of clock), drop early frames
    // instead of blocking — audio stays the clock master.
    frm_node *n;
    while ((n = frmq_pop(&p->vframes)) != NULL) {
        if (!n->frame) { // eof marker
            p->v_flushed = true;
            free(n);
            continue;
        }
        int pending = frmq_count(&p->vframes);
        if (n->pts <= clock + 0.05) {
            SDL_UpdateYUVTexture(p->vtex, NULL,
                n->frame->data[0], n->frame->linesize[0],
                n->frame->data[1], n->frame->linesize[1],
                n->frame->data[2], n->frame->linesize[2]);
            p->has_frame = true;
            av_frame_free(&n->frame);
            free(n);
        } else {
            // ahead of the clock: put it back, wait for audio clock to catch up
            (void)pending;
            frmq_push(&p->vframes, n->frame, n->pts);
            free(n);
            break;
        }
    }

    // detect end: decoder thread finished, queues drained
    if (p->demux_eof && p->v_flushed && p->a_flushed &&
        frmq_count(&p->vframes) == 0) {
        // audio ring drain grace
        pthread_mutex_lock(&p->ring.mu);
        bool drained = ring_used(&p->ring) == 0;
        pthread_mutex_unlock(&p->ring.mu);
        if (drained) return false;
    }

    // paint
    SDL_SetRenderDrawColor(p->ui->ren, COL_BG);
    SDL_RenderClear(p->ui->ren);

    if (p->has_frame && p->vtex) {
        // fit into screen preserving aspect
        float scale = fminf((float)SCREEN_W / p->tex_w, (float)SCREEN_H / p->tex_h);
        int dw = (int)(p->tex_w * scale), dh = (int)(p->tex_h * scale);
        SDL_Rect dst = { (SCREEN_W - dw) / 2, (SCREEN_H - dh) / 2, dw, dh };
        SDL_RenderCopy(p->ui->ren, p->vtex, NULL, &dst);
    }

    // subtitle overlay
    if (p->subs.count > 0 && p->ui->font_sub) {
        char *line[2];
        double t = clock;
        if (subtitle_at(&p->subs, t, line, 2)) {
            SDL_Color white = { 255, 255, 255, 255 };
            SDL_Color scrim = { COL_SCRIM };
            int y = SCREEN_H - 90 - (line[1] ? 34 : 0);
            for (int i = 0; i < 2 && line[i]; i++) {
                int w = ui_text_w(p->ui->font_sub, line[i]);
                int x = (SCREEN_W - w) / 2;
                if (x < 8) x = 8;
                ui_fill(p->ui->ren, x - 10, y - 4, w + 20, 34, scrim);
                ui_text(p->ui, p->ui->font_sub, x, y, line[i], white);
                y += 36;
            }
        }
    }
    p->pos = clock;
    return true;
}

// ---------------------------------------------------------------- controls
void player_toggle_pause(player_t *p) {
    p->paused = !p->paused;
    if (p->adev) {
        SDL_PauseAudioDevice(p->adev, p->paused);
    }
    p->state = p->paused ? PL_PAUSED : PL_PLAYING;
}

void player_seek_to(player_t *p, double pos) {
    if (p->duration > 0 && pos > p->duration - 0.5) pos = p->duration - 0.5;
    if (pos < 0) pos = 0;
    pthread_mutex_lock(&p->clock_mu);
    p->seek_target = pos;
    p->seek_req_a = true;
    p->seek_req_v = true;
    pthread_mutex_unlock(&p->clock_mu);
}

void player_seek(player_t *p, double delta) {
    double base = player_clock(p);
    // when paused, base on last displayed pos
    if (p->paused) base = p->pos;
    player_seek_to(p, base + delta);
}

void player_volume_step(player_t *p, int dir) {
    p->volume += dir * 8;
    if (p->volume < 0) p->volume = 0;
    if (p->volume > 128) p->volume = 128;
}

void player_speed_step(player_t *p, int dir) {
    int idx = speed_step(p->speed_idx, dir);
    if (idx == p->speed_idx) return;
    p->speed_idx = idx;
    p->speed = speed_get(idx);
    // rebuild swr with scaled out_rate; drop queued audio for clean switch
    if (p->actx) {
        p->rebuild_swr = true;
        ring_clear(&p->ring);
        p->rebuild_swr = false;
        build_swr(p);
    }
}

player_state_t player_state(const player_t *p) { return p->state; }
double player_pos(const player_t *p) { return p->pos; }
double player_duration(const player_t *p) { return p->duration; }
int player_volume(const player_t *p) { return p->volume; }
int player_speed_idx(const player_t *p) { return p->speed_idx; }
const char *player_title(const player_t *p) { return p->title; }
bool player_load_subtitle(player_t *p, const char *srt_path) {
    subtitle_free(&p->subs);
    return subtitle_load(&p->subs, srt_path);
}
