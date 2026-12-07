// subtitle.c — SRT parser + lookup (UTF-8; also tolerates UTF-8 BOM)
#define _GNU_SOURCE
#include "subtitle.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <ctype.h>

static char *s_strdup(const char *s, int len) {
    char *d = malloc(len + 1);
    memcpy(d, s, len);
    d[len] = 0;
    return d;
}

static char *s_memmem(const char *h, int hl, const char *n, int nl) {
    if (nl <= 0 || hl < nl) return NULL;
    for (int i = 0; i <= hl - nl; i++)
        if (h[i] == n[0] && memcmp(h + i, n, nl) == 0) return (char *)(h + i);
    return NULL;
}

static double parse_ts(const char *s) {
    // h:mm:ss,ms (SRT, comma) or mm:ss.ms — normalize comma to dot first
    char buf[32];
    int i = 0;
    for (; s[i] && i < 31; i++) buf[i] = (s[i] == ',') ? '.' : s[i];
    buf[i] = 0;
    double h = 0, m = 0, sec = 0;
    const char *p = buf;
    h = strtod(p, (char **)&p);
    if (*p == ':') { p++; m = strtod(p, (char **)&p); }
    else { sec = h; h = 0; }
    if (*p == ':') { p++; sec = strtod(p, (char **)&p); }
    else if (m != 0 || sec == 0) { /* already mm:ss handled above */ }
    return h * 3600 + m * 60 + sec;
}

static void push_cue(subtitle_track_t *t, double s, double e, const char *body, int blen) {
    if (t->count == t->cap) {
        t->cap = t->cap ? t->cap * 2 : 64;
        t->cues = realloc(t->cues, t->cap * sizeof(subtitle_cue_t));
    }
    subtitle_cue_t *c = &t->cues[t->count++];
    c->start = s;
    c->end = e;
    c->text = s_strdup(body, blen);
}

bool subtitle_load(subtitle_track_t *t, const char *path) {
    memset(t, 0, sizeof(*t));
    FILE *f = fopen(path, "rb");
    if (!f) return false;
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (sz <= 0 || sz > 8 * 1024 * 1024) { fclose(f); return false; }
    char *buf = malloc(sz + 1);
    size_t rd = fread(buf, 1, sz, f);
    buf[rd] = 0;
    fclose(f);

    char *p = buf;
    // strip BOM
    if ((unsigned char)p[0] == 0xEF && (unsigned char)p[1] == 0xBB &&
        (unsigned char)p[2] == 0xBF)
        p += 3;

    // parse blocks separated by blank line
    char *block = p;
    while (*p) {
        // find end of this block (blank line)
        char *e = strstr(p, "\n\n");
        int elen = 2;
        if (!e) { e = strstr(p, "\r\n\r\n"); elen = 4; }
        int blen = e ? (int)(e - p) : (int)strlen(p);

        // within block: find timestamp line " --> "
        char *ts = s_memmem(block, blen, "-->", 3);
        if (ts) {
            // start = last timestamp-like token before "-->"
            const char *q = block;
            double start = 0, end = 0;
            // scan for ts patterns
            char line[128];
            // extract start: take chars up to "-->", last line containing digits/:
            char *line_end = ts;
            while (line_end > block && (line_end[-1] == ' ')) line_end--;
            // find beginning of that line
            char *ls = line_end;
            while (ls > block && ls[-1] != '\n') ls--;
            int ll = (int)(line_end - ls);
            if (ll > 0 && ll < (int)sizeof(line) - 1) {
                memcpy(line, ls, ll);
                line[ll] = 0;
                // strip trailing comma/ms
                start = parse_ts(line);
            }
            // end: after "-->"
            char *rs = ts + 3;
            while (*rs == ' ') rs++;
            char *re = rs;
            while (*re && *re != '\n' && *re != '\r') re++;
            int rl = (int)(re - rs);
            if (rl > 0 && rl < (int)sizeof(line) - 1) {
                memcpy(line, rs, rl);
                line[rl] = 0;
                end = parse_ts(line);
            }
            // body: after the ts line
            char *body = re;
            while (*body == '\r' || *body == '\n') body++;
            int bodylen = (int)(block + blen - body);
            if (bodylen > 0 && bodylen < 4096) {
                // normalize \r\n → \n
                char tmp[4096];
                int j = 0;
                for (int i = 0; i < bodylen && j < (int)sizeof(tmp) - 1; i++) {
                    if (body[i] == '\r' && i + 1 < bodylen && body[i + 1] == '\n') continue;
                    if (body[i] == '<') { // strip basic html tags
                        while (i < bodylen && body[i] != '>') i++;
                        continue;
                    }
                    tmp[j++] = body[i];
                }
                tmp[j] = 0;
                if (j > 0) push_cue(t, start, end, tmp, j);
            }
        }
        if (!e) break;
        p = e + elen;
        block = p;
    }
    free(buf);
    return t->count > 0;
}

void subtitle_free(subtitle_track_t *t) {
    for (int i = 0; i < t->count; i++) free(t->cues[i].text);
    free(t->cues);
    memset(t, 0, sizeof(*t));
}

// static working copy — UI-thread only, but cue text stays intact
static char s_work[2][512];

bool subtitle_at(subtitle_track_t *t, double tsec, char **lines, int max_lines) {
    for (int i = 0; i < t->count; i++) {
        subtitle_cue_t *c = &t->cues[i];
        if (tsec >= c->start && tsec <= c->end) {
            int n = 0;
            const char *s = c->text;
            while (n < max_lines && s && *s && n < 2) {
                const char *nl = strchr(s, '\n');
                int len = nl ? (int)(nl - s) : (int)strlen(s);
                if (len > 511) len = 511;
                memcpy(s_work[n], s, len);
                s_work[n][len] = 0;
                lines[n] = s_work[n];
                n++;
                if (!nl) break;
                s = nl + 1;
            }
            for (int k = n; k < max_lines; k++) lines[k] = NULL;
            return true;
        }
    }
    return false;
}
