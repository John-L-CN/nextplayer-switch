// browser.h — sdmc directory browser
#pragma once
#include <stdbool.h>

#define BROWSER_MAX_ENTRIES 512

typedef enum { ET_DIR, ET_VIDEO, ET_OTHER } entry_type_t;

typedef struct {
    char         name[256];
    char         path[1024];
    entry_type_t type;
} entry_t;

typedef struct {
    char    cwd[1024];
    entry_t entries[BROWSER_MAX_ENTRIES];
    int     count;
    int     sel;       // selected index
    int     top;       // first visible row
    int     rows;      // visible rows (computed from screen)
} browser_t;

void browser_init(browser_t *br, const char *start_dir);
bool browser_cd(browser_t *br, const char *subdir); // "" or ".." = parent
const char *browser_cwd(browser_t *br);
