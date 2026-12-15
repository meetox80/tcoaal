#ifndef TB_MODS_H
#define TB_MODS_H

#include <stddef.h>
#include <stdint.h>

#include "node.h"

typedef struct {
    const char* id;
    const char* title;
    const char* author;
    const char* download;
    const char* page;
    const char* disclaimer;
} ModInfo;

typedef struct {
    char* stored;
    char* file;
    char* url;
} ModFile;

typedef struct {
    const ModInfo* info;
    char* root;
    ModFile* files;
    int count;
    int cap;
    int from_game;
} Mod;

const ModInfo* mods_list(int* count);
typedef int (*ModTick)(void* ctx, uint64_t done, uint64_t total);
int mod_unpack(const char* zip, const char* dest, ModTick tick, void* ctx, char* err, size_t err_len);
int mod_present(const char* dir);
Mod* mod_load(const char* dir, const char* game_root, char* err, size_t err_len);
void mod_free(Mod* m);
const ModFile* mod_file(const Mod* m, const char* stored);
Node* mod_language(const Mod* m);
void mod_fix_layers(Node* map, int id);

#endif
