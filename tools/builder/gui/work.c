#include "work.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <windows.h>
#elif defined(__APPLE__)
#include <mach-o/dyld.h>
#else
#include <unistd.h>
#endif

#include "builder.h"
#include "detect.h"
#include "game.h"
#include "translation.h"
#include "util.h"

static Uint32 g_wake;

void work_init(void) { g_wake = SDL_RegisterEvents(1); }

WorkState work_state(Work* w) { return (WorkState)SDL_GetAtomicInt(&w->state); }

void work_stop(Work* w) { SDL_SetAtomicInt(&w->stop, 1); }

int work_collect(Work* w) {
    if (!w->thread || work_state(w) == WORK_BUSY) return 0;
    SDL_WaitThread(w->thread, NULL);
    w->thread = NULL;
    return 1;
}

static int work_begin(Work* w, SDL_ThreadFunction fn, const char* name, void* data) {
    SDL_SetAtomicInt(&w->stop, 0);
    SDL_SetAtomicInt(&w->stage, STAGE_START);
    SDL_SetAtomicInt(&w->part, 0);
    SDL_SetAtomicInt(&w->megabytes, 0);
    w->error[0] = 0;
    SDL_SetAtomicInt(&w->state, WORK_BUSY);
    w->thread = SDL_CreateThread(fn, name, data);
    if (w->thread) return 1;
    SDL_strlcpy(w->error, SDL_GetError(), sizeof(w->error));
    SDL_SetAtomicInt(&w->state, WORK_FAILED);
    return 0;
}

static int stopped(Work* w) { return SDL_GetAtomicInt(&w->stop); }

static int finish(Work* w, WorkState s) {
    SDL_SetAtomicInt(&w->state, s);
    SDL_Event e = {0};
    e.type = g_wake;
    SDL_PushEvent(&e);
    return 0;
}

static int fail(Work* w, const char* text) {
    SDL_strlcpy(w->error, text, sizeof(w->error));
    return finish(w, stopped(w) ? WORK_STOPPED : WORK_FAILED);
}

static void read_languages(Game* g, GameInfo* info) {
    int n = 0;
    TranslationSource* list = translation_find(g->root, &n);
    for (int i = 0; i < n && info->lang_count < MAX_LANGS; i++) {
        char err[200] = {0};
        Translation* t = translation_load(&list[i], err, sizeof(err));
        if (t) {
            Lang* l = &info->langs[info->lang_count++];
            SDL_strlcpy(l->id, list[i].id, sizeof(l->id));
            SDL_strlcpy(l->name, t->name ? t->name : list[i].id, sizeof(l->name));
        }
        translation_free(t);
    }
    translation_sources_free(list, n);
}

static int look_for_game(void* data) {
    GameWork* w = data;
    GameInfo* info = &w->info;
    memset(info, 0, sizeof(*info));
    w->look = NULL;
    char* dir = w->asked[0] ? xstrdup(w->asked) : steam_find_game();
    Game g;
    if (dir && game_open(&g, dir)) {
        info->found = 1;
        info->from_steam = !w->asked[0];
        SDL_strlcpy(info->dir, dir, sizeof(info->dir));
        SDL_strlcpy(info->version, g.version, sizeof(info->version));
        info->supported = is_supported(g.version);
        char* inst = install_dir_of(g.root);
        info->cracked = crack_scan(inst, info->reason, sizeof(info->reason));
        free(inst);
        if (info->supported) {
            read_languages(&g, info);
            w->look = look_load(dir);
        }
        free(g.root);
        free(g.version);
    }
    free(dir);
    return finish(&w->work, WORK_DONE);
}

int game_work_start(GameWork* w, const char* dir) {
    SDL_strlcpy(w->asked, dir ? dir : "", sizeof(w->asked));
    return work_begin(&w->work, look_for_game, "game", w);
}

static SDL_EnumerationResult SDLCALL remove_one(void* data, const char* dir, const char* name) {
    (void)data;
    char* path = str_fmt("%s%s", dir, name);
    SDL_PathInfo info;
    if (SDL_GetPathInfo(path, &info) && info.type == SDL_PATHTYPE_DIRECTORY) SDL_EnumerateDirectory(path, remove_one, NULL);
    SDL_RemovePath(path);
    free(path);
    return SDL_ENUM_CONTINUE;
}

int remove_tree(const char* path) {
    if (!SDL_GetPathInfo(path, NULL)) return 1;
    SDL_EnumerateDirectory(path, remove_one, NULL);
    return SDL_RemovePath(path);
}

static SDL_Process* start_download(const char* url, const char* file) {
#ifdef _WIN32
    const char* root = SDL_getenv("SystemRoot");
    char* curl = str_fmt("%s\\System32\\curl.exe", root ? root : "C:\\Windows");
#elif defined(__APPLE__)
    char* curl = xstrdup("/usr/bin/curl");
#else
    char* curl = xstrdup("curl");
#endif
    const char* with_curl[] = {curl, "-fsSL", "--retry", "3", "--connect-timeout", "20", "-o", file, url, NULL};
    SDL_PropertiesID p = SDL_CreateProperties();
    SDL_SetPointerProperty(p, SDL_PROP_PROCESS_CREATE_ARGS_POINTER, (void*)with_curl);
    SDL_SetBooleanProperty(p, SDL_PROP_PROCESS_CREATE_BACKGROUND_BOOLEAN, true);
    SDL_Process* proc = SDL_CreateProcessWithProperties(p);
#if !defined(_WIN32) && !defined(__APPLE__)
    if (!proc) {
        const char* with_wget[] = {"wget", "-q", "-O", file, url, NULL};
        SDL_SetPointerProperty(p, SDL_PROP_PROCESS_CREATE_ARGS_POINTER, (void*)with_wget);
        proc = SDL_CreateProcessWithProperties(p);
    }
#endif
    SDL_DestroyProperties(p);
    free(curl);
    return proc;
}

static const char* download_error(int code) {
    switch (code) {
        case 5:
        case 6:
        case 7:
        case 28:
            return "GitHub could not be reached. Check your internet connection and try again.";
        case 22:
            return "GitHub did not give out the mod. It may have been moved or taken down.";
        case 23:
            return "The mod could not be saved. The disk may be full.";
        default:
            return "The download broke off. Try again.";
    }
}

static int download(ModWork* w, const char* file) {
    SDL_SetAtomicInt(&w->work.stage, STAGE_DOWNLOAD);
    SDL_Process* proc = start_download(w->mod->download, file);
    if (!proc) {
        SDL_strlcpy(w->work.error, "This computer has no curl to download with. Get the zip in your browser and drop it on this window.", sizeof(w->work.error));
        return 0;
    }
    int code = -1;
    while (!SDL_WaitProcess(proc, false, &code)) {
        SDL_PathInfo info;
        if (SDL_GetPathInfo(file, &info)) SDL_SetAtomicInt(&w->work.megabytes, (int)(info.size / 1000000));
        if (stopped(&w->work)) {
            SDL_KillProcess(proc, true);
            SDL_WaitProcess(proc, true, &code);
            SDL_DestroyProcess(proc);
            return 0;
        }
        SDL_Delay(100);
    }
    SDL_DestroyProcess(proc);
    if (code == 0) return 1;
    SDL_strlcpy(w->work.error, download_error(code), sizeof(w->work.error));
    return 0;
}

static int unpack_tick(void* ctx, uint64_t done, uint64_t total) {
    Work* w = ctx;
    SDL_SetAtomicInt(&w->part, total ? (int)(done * 1000 / total) : 0);
    return !stopped(w);
}

static int get_mod(void* data) {
    ModWork* w = data;
    char* file = w->zip[0] ? xstrdup(w->zip) : str_fmt("%s.zip", w->folder);
    char* fresh = str_fmt("%s.new", w->folder);
    char err[400] = {0};
    int ok = w->zip[0] || download(w, file);
    if (ok) {
        SDL_SetAtomicInt(&w->work.stage, STAGE_UNPACK);
        remove_tree(fresh);
        ok = mod_unpack(file, fresh, unpack_tick, &w->work, err, sizeof(err));
        if (ok) ok = remove_tree(w->folder) && SDL_RenamePath(fresh, w->folder);
        if (!ok) {
            if (err[0]) SDL_snprintf(w->work.error, sizeof(w->work.error), "The mod was not added: %s.", err);
            else SDL_strlcpy(w->work.error, "The mod was unpacked but could not be put in place. Close anything that is using its folder and try again.", sizeof(w->work.error));
            remove_tree(fresh);
        }
    }
    if (!w->zip[0]) SDL_RemovePath(file);
    free(file);
    free(fresh);
    if (ok) return finish(&w->work, WORK_DONE);
    return finish(&w->work, stopped(&w->work) ? WORK_STOPPED : WORK_FAILED);
}

int mod_work_start(ModWork* w, const ModInfo* mod, const char* mods_dir, const char* zip) {
    w->mod = mod;
    SDL_strlcpy(w->zip, zip ? zip : "", sizeof(w->zip));
    SDL_snprintf(w->folder, sizeof(w->folder), "%s%s", mods_dir, mod->id);
    SDL_CreateDirectory(mods_dir);
    return work_begin(&w->work, get_mod, "mod", w);
}

static char* own_path(void) {
#ifdef _WIN32
    wchar_t buf[2048];
    DWORD n = GetModuleFileNameW(NULL, buf, 2048);
    return n && n < 2048 ? wide_to_utf8(buf) : NULL;
#elif defined(__APPLE__)
    char buf[4096];
    uint32_t size = sizeof(buf);
    return _NSGetExecutablePath(buf, &size) == 0 ? xstrdup(buf) : NULL;
#else
    char buf[4096];
    ssize_t n = readlink("/proc/self/exe", buf, sizeof(buf) - 1);
    return n > 0 ? xstrndup(buf, (size_t)n) : NULL;
#endif
}

static void read_line(BuildWork* w, const char* line) {
    static const struct {
        const char* word;
        Stage stage;
    } STEPS[] = {{"database", STAGE_DATA}, {"maps", STAGE_MAPS}, {"images", STAGE_IMAGES}, {"audio", STAGE_AUDIO}, {"fonts", STAGE_FONTS},
                 {"eboot", STAGE_PACKAGE}, {"vpk", STAGE_PACKAGE}, {"3dsx", STAGE_PACKAGE}, {"homebrew channel app", STAGE_PACKAGE}, {"wuhb", STAGE_PACKAGE},
                 {"xell files", STAGE_PACKAGE}, {"iso", STAGE_PACKAGE}, {"package", STAGE_PACKAGE}, {"disc", STAGE_PACKAGE}, {"cia", STAGE_PACKAGE}};
    for (size_t i = 0; i < SDL_arraysize(STEPS); i++) {
        if (strcmp(line, STEPS[i].word)) continue;
        SDL_SetAtomicInt(&w->work.part, 0);
        SDL_SetAtomicInt(&w->work.stage, STEPS[i].stage);
        return;
    }
    int done, total;
    if (sscanf(line, "  progress %d/%d", &done, &total) == 2 && total > 0) {
        int part = (int)((int64_t)done * 1000 / total);
        if (part > SDL_GetAtomicInt(&w->work.part)) SDL_SetAtomicInt(&w->work.part, part);
        return;
    }
    if (!strncmp(line, "  problem:", 10)) w->problems++;
    if (!strncmp(line, "error: ", 7)) SDL_strlcpy(w->work.error, line + 7, sizeof(w->work.error));
    const char* arrow = strstr(line, ") -> ");
    if (!strncmp(line, "done (", 6) && arrow) SDL_strlcpy(w->target, arrow + 5, sizeof(w->target));
}

static void read_output(BuildWork* w, SDL_Process* proc) {
    SDL_IOStream* io = SDL_GetProcessOutput(proc);
    Buf line = {0}, log = {0};
    for (;;) {
        char chunk[4096];
        size_t n = io ? SDL_ReadIO(io, chunk, sizeof(chunk)) : 0;
        if (n == 0) {
            if (!io || SDL_GetIOStatus(io) != SDL_IO_STATUS_NOT_READY) break;
            if (stopped(&w->work)) break;
            SDL_Delay(15);
            continue;
        }
        buf_put(&log, chunk, n);
        for (size_t i = 0; i < n; i++) {
            if (chunk[i] == '\r') continue;
            if (chunk[i] != '\n') {
                buf_u8(&line, (uint8_t)chunk[i]);
                continue;
            }
            buf_u8(&line, 0);
            read_line(w, (const char*)line.data);
            line.len = 0;
        }
        if (stopped(&w->work)) break;
    }
    buf_u8(&log, 0);
    w->log = (char*)log.data;
    w->log_len = log.len;
    buf_free(&line);
}

static int run_builder(void* data) {
    BuildWork* w = data;
    char* self = own_path();
    if (!self) return fail(&w->work, "The builder could not find its own file.");
    w->args[0] = self;
    SDL_Environment* env = SDL_CreateEnvironment(true);
    if (w->trust) SDL_SetEnvironmentVariable(env, "TCOAAL_CRACK_OK", "1", true);
    SDL_PropertiesID p = SDL_CreateProperties();
    SDL_SetPointerProperty(p, SDL_PROP_PROCESS_CREATE_ARGS_POINTER, (void*)w->args);
    SDL_SetPointerProperty(p, SDL_PROP_PROCESS_CREATE_ENVIRONMENT_POINTER, env);
    SDL_SetNumberProperty(p, SDL_PROP_PROCESS_CREATE_STDOUT_NUMBER, SDL_PROCESS_STDIO_APP);
    SDL_SetBooleanProperty(p, SDL_PROP_PROCESS_CREATE_STDERR_TO_STDOUT_BOOLEAN, true);
    SDL_SetBooleanProperty(p, SDL_PROP_PROCESS_CREATE_BACKGROUND_BOOLEAN, true);
    SDL_Process* proc = SDL_CreateProcessWithProperties(p);
    SDL_DestroyProperties(p);
    SDL_DestroyEnvironment(env);
    free(self);
    if (!proc) return fail(&w->work, SDL_GetError());
    read_output(w, proc);
    if (stopped(&w->work)) SDL_KillProcess(proc, true);
    int code = -1;
    SDL_WaitProcess(proc, true, &code);
    SDL_DestroyProcess(proc);
    if (stopped(&w->work)) return finish(&w->work, WORK_STOPPED);
    if ((code == 0 || code == 1) && w->target[0]) return finish(&w->work, WORK_DONE);
    return fail(&w->work, w->work.error[0] ? w->work.error : "The build stopped without saying why.");
}

static int begin_build(BuildWork* w) {
    free(w->log);
    w->log = NULL;
    w->log_len = 0;
    w->problems = 0;
    w->target[0] = 0;
    return work_begin(&w->work, run_builder, "build", w);
}

static void put_arg(BuildWork* w, int* n, const char* s, int slot) {
    if (slot >= 0) {
        SDL_strlcpy(w->text[slot], s, sizeof(w->text[slot]));
        s = w->text[slot];
    }
    w->args[(*n)++] = s;
    w->args[*n] = NULL;
}

int build_work_start(BuildWork* w, const char* game, const char* target, const char* out, const char* language, const char* mod, int trust) {
    int n = 1;
    put_arg(w, &n, game, 0);
    put_arg(w, &n, "--target", -1);
    put_arg(w, &n, target, 1);
    put_arg(w, &n, "--out", -1);
    put_arg(w, &n, out, 2);
    put_arg(w, &n, "--language", -1);
    put_arg(w, &n, language && !mod ? language : "none", 3);
    if (mod) {
        put_arg(w, &n, "--mod", -1);
        put_arg(w, &n, mod, 4);
    }
    w->trust = trust;
    return begin_build(w);
}

int cia_work_start(BuildWork* w, const char* app, const char* cia) {
    int n = 1;
    put_arg(w, &n, "--make-cia", -1);
    put_arg(w, &n, app, 0);
    put_arg(w, &n, "--out", -1);
    put_arg(w, &n, cia, 1);
    w->trust = 0;
    return begin_build(w);
}
