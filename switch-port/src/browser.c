// browser.c — list sdmc directories, filter video files, sort dirs-first
#include "browser.h"
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <stdlib.h>
#include <dirent.h>
#include <sys/stat.h>

static const char *s_video_ext[] = {
    ".mp4", ".mkv", ".avi", ".mov", ".webm", ".flv", ".wmv", ".mpg", ".mpeg",
    ".ts", ".m2ts", ".3gp", ".ogv", ".m4v", ".vob", ".rmvb", ".rm", ".asf", NULL
};

static bool is_video(const char *name) {
    const char *dot = strrchr(name, '.');
    if (!dot) return false;
    for (int i = 0; s_video_ext[i]; i++)
        if (strcasecmp(dot, s_video_ext[i]) == 0) return true;
    return false;
}

static int cmp_entry(const void *a, const void *b) {
    const entry_t *ea = a, *eb = b;
    if (ea->type != eb->type)
        return ea->type == ET_DIR ? -1 : 1;
    return strcasecmp(ea->name, eb->name);
}

static bool path_parent(const char *path, char *out, int out_sz) {
    const char *slash = strrchr(path, '/');
    if (!slash || slash == path) { snprintf(out, out_sz, "sdmc:/"); return true; }
    int len = slash - path;
    if (len >= out_sz) len = out_sz - 1;
    memcpy(out, path, len);
    out[len] = 0;
    return true;
}

static void load_dir(browser_t *br) {
    br->count = 0;
    br->sel = 0;
    br->top = 0;
    DIR *d = opendir(br->cwd);
    if (!d) {
        snprintf(br->cwd, sizeof(br->cwd), "sdmc:/");
        d = opendir(br->cwd);
        if (!d) return;
    }
    struct dirent *de;
    while (br->count < BROWSER_MAX_ENTRIES && (de = readdir(d))) {
        if (de->d_name[0] == 0) continue;
        entry_t *e = &br->entries[br->count];
        strncpy(e->name, de->d_name, sizeof(e->name) - 1);
        snprintf(e->path, sizeof(e->path), "%s/%s", br->cwd, de->d_name);
        struct stat st;
        bool is_dir = false;
        if (stat(e->path, &st) == 0) is_dir = S_ISDIR(st.st_mode);
        else if (de->d_type == DT_DIR) is_dir = true;
        if (is_dir) e->type = ET_DIR;
        else if (is_video(de->d_name)) e->type = ET_VIDEO;
        else continue; // hide non-video files
        br->count++;
    }
    closedir(d);
    qsort(br->entries, br->count, sizeof(entry_t), cmp_entry);
}

void browser_init(browser_t *br, const char *start_dir) {
    strncpy(br->cwd, start_dir, sizeof(br->cwd) - 1);
    load_dir(br);
}

bool browser_cd(browser_t *br, const char *subdir) {
    char newpath[1024];
    if (!subdir || !*subdir || !strcmp(subdir, "..")) {
        path_parent(br->cwd, newpath, sizeof(newpath));
    } else {
        snprintf(newpath, sizeof(newpath), "%s/%s", br->cwd, subdir);
    }
    DIR *d = opendir(newpath);
    if (!d) return false;
    closedir(d);
    strncpy(br->cwd, newpath, sizeof(br->cwd) - 1);
    load_dir(br);
    return true;
}
