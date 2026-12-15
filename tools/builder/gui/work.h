#ifndef TB_GUI_WORK_H
#define TB_GUI_WORK_H

#include <SDL3/SDL.h>

#include "look.h"
#include "mods.h"

#define MAX_LANGS 32

typedef enum { WORK_IDLE, WORK_BUSY, WORK_DONE, WORK_FAILED, WORK_STOPPED } WorkState;

typedef enum { STAGE_START, STAGE_DATA, STAGE_MAPS, STAGE_IMAGES, STAGE_AUDIO, STAGE_FONTS, STAGE_PACKAGE, STAGE_DOWNLOAD, STAGE_UNPACK } Stage;

typedef struct {
    char id[96];
    char name[96];
} Lang;

typedef struct {
    char dir[1024];
    char version[32];
    char reason[256];
    int found;
    int from_steam;
    int supported;
    int cracked;
    Lang langs[MAX_LANGS];
    int lang_count;
} GameInfo;

typedef struct {
    SDL_Thread* thread;
    SDL_AtomicInt state;
    SDL_AtomicInt stop;
    SDL_AtomicInt stage;
    SDL_AtomicInt part;
    SDL_AtomicInt megabytes;
    char error[1024];
} Work;

typedef struct {
    Work work;
    char asked[1024];
    GameInfo info;
    Look* look;
} GameWork;

typedef struct {
    Work work;
    const ModInfo* mod;
    char zip[1024];
    char folder[1024];
} ModWork;

typedef struct {
    Work work;
    const char* args[16];
    char text[8][1024];
    int trust;
    int problems;
    char target[1024];
    char* log;
    size_t log_len;
} BuildWork;

void work_init(void);
WorkState work_state(Work* w);
void work_stop(Work* w);
int work_collect(Work* w);

int game_work_start(GameWork* w, const char* dir);
int mod_work_start(ModWork* w, const ModInfo* mod, const char* mods_dir, const char* zip);
int build_work_start(BuildWork* w, const char* game, const char* target, const char* out, const char* language, const char* mod, int trust);
int cia_work_start(BuildWork* w, const char* app, const char* cia);
int remove_tree(const char* path);

#endif
