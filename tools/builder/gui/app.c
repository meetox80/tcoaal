#include "app.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "builder.h"
#include "detect.h"
#include "draw.h"
#include "look.h"
#include "pads.h"
#include "sound.h"
#include "talk.h"
#include "ui.h"
#include "util.h"
#include "work.h"

extern const size_t embedded_3ds_cia_size;

typedef enum { SCR_MAIN, SCR_CONSOLES, SCR_MODS, SCR_LANGS, SCR_BUILD, SCR_DONE, SCR_FAIL, SCR_START } Screen;

enum {
    ID_NONE,
    ID_CONSOLE,
    ID_MOD,
    ID_LANG,
    ID_GAME,
    ID_SAVE,
    ID_BUILD,
    ID_BACK,
    ID_SOUND,
    ID_MUSIC,
    ID_ANDREW,
    ID_ASHLEY,
    ID_MOD_OFF,
    ID_MOD_ON,
    ID_MOD_GET,
    ID_MOD_ZIP,
    ID_MOD_DELETE,
    ID_MOD_STOP,
    ID_MOD_PAGE,
    ID_STOP,
    ID_FOLDER,
    ID_CIA,
    ID_AGAIN,
    ID_QUIT,
    ID_LOG,
    ID_STEAM,
    ID_ASK = 30,
    ID_TARGET = 40,
    ID_LANGUAGE = 60,
    ID_COUNT = 100
};

enum { PICK_GAME = 1, PICK_SAVE, PICK_SAVE_BUILD, PICK_ZIP, PICK_FAILED };

typedef void (*Action)(void);

typedef struct {
    Box box;
    int id;
    int quiet;
} Item;

typedef struct {
    int open;
    char text[1400];
    const char* labels[3];
    Action actions[3];
    int count;
    int last_waits;
    double since;
} Ask;

typedef struct {
    int kind;
    double since;
} Pop;

static struct {
    SDL_Window* win;
    SDL_Renderer* ren;
    Uint32 pick_event;
    double now, entered, left_at;
    float dt, step, dim, title_in, mod_mix, mods_extra, mods_act, fade;
    int mods_view, ghost;
    Screen screen, next;
    int leaving, quit, focused, hidden;
    int focus;
    Item items[ID_COUNT];
    int item_count;
    float heat[ID_COUNT];
    char home[1024];
    char mods_dir[1024];

    GameWork find;
    GameInfo game;
    Look* look;
    int trust, first_done, mod_before, dropping;
    GameInfo pending;
    char told[1024];

    const ModInfo* mod;
    ModWork mod_work;
    int mod_ready, mod_on;
    SDL_Texture* mod_title;
    char mod_error[1024];

    BuildWork build;
    int making_cia;
    char target_file[1024];
    char done_text[2200];
    int copied;
    double talk_at;
    Talk talk;

    const Target* target;
    char save_dir[1024];
    char language[96];
    int sound_on, music_on;

    char help[1200];
    char help_wrapped[1300];
    int help_lines;
    double help_since;
    char notice[600];

    Ask ask;
    Pop pops[2];
    float walk_x;
    double walk_moved;
} g;

static Ink text_ink(float a) { return g.look ? ink_fade(g.look->inks[0], a) : rgb(0xefe7e1, a); }
static Ink dark_ink(float a) { return rgb(0x261c17, a); }
static Ink bad_ink(float a) { return rgb(0xf6a18b, a); }

static void copy_text(char* dst, size_t cap, const char* src) { SDL_strlcpy(dst, src ? src : "", cap); }

static void save_settings(void) {
    char* path = str_fmt("%ssettings.txt", g.home);
    char* text = str_fmt("game=%s\nconsole=%s\nsave=%s\nlanguage=%s\nmod=%s\nsound=%d\nmusic=%d\n", g.game.found && !g.game.from_steam ? g.game.dir : "",
                         g.target->name, g.save_dir, g.language, g.mod_on ? g.mod->id : "", g.sound_on, g.music_on);
    SDL_SaveFile(path, text, strlen(text));
    free(text);
    free(path);
}

static char* setting(const char* text, const char* key) {
    size_t n = strlen(key);
    while (text && *text) {
        const char* end = strchr(text, '\n');
        size_t len = end ? (size_t)(end - text) : strlen(text);
        if (len > n && !strncmp(text, key, n) && text[n] == '=') return xstrndup(text + n + 1, len - n - 1);
        text = end ? end + 1 : NULL;
    }
    return xstrdup("");
}

static const Target* usable_target(const char* name) {
    const Target* t = name && *name ? target_find(name) : NULL;
    if (t && has_engine(t->id)) return t;
    for (int i = 0; i < TARGET_COUNT; i++) {
        if (has_engine((TargetId)i)) return target_get((TargetId)i);
    }
    return target_get(TARGET_PSP);
}

static void refresh_mod(void) {
    char* dir = str_fmt("%s%s", g.mods_dir, g.mod->id);
    g.mod_ready = mod_present(dir);
    if (!g.mod_ready) g.mod_on = 0;
    SDL_DestroyTexture(g.mod_title);
    g.mod_title = g.mod_ready && g.look ? look_mod_title(g.look, dir) : NULL;
    free(dir);
}

static void find_game(const char* dir) {
    if (work_state(&g.find.work) == WORK_BUSY) return;
    g.notice[0] = 0;
    game_work_start(&g.find, dir && *dir ? dir : NULL);
}

static char* load_settings(void) {
    char* path = str_fmt("%ssettings.txt", g.home);
    char* text = SDL_LoadFile(path, NULL);
    free(path);
    char* console = setting(text, "console");
    char* save = setting(text, "save");
    char* language = setting(text, "language");
    char* mod = setting(text, "mod");
    char* sound = setting(text, "sound");
    char* music = setting(text, "music");
    char* game = setting(text, "game");
    g.target = usable_target(console);
    target_set(g.target);
    if (dir_exists(save)) copy_text(g.save_dir, sizeof(g.save_dir), save);
    copy_text(g.language, sizeof(g.language), language);
    g.mod_on = !strcmp(mod, g.mod->id);
    g.sound_on = strcmp(sound, "0") != 0;
    g.music_on = !strcmp(music, "1");
    copy_text(g.told, sizeof(g.told), text ? "seen" : "");
    free(console);
    free(save);
    free(language);
    free(mod);
    free(sound);
    free(music);
    SDL_free(text);
    return game;
}

static void go(Screen s) {
    if (g.leaving) return;
    g.next = s;
    g.leaving = 1;
    g.left_at = g.now;
}

static int first_focus(Screen s) {
    switch (s) {
        case SCR_CONSOLES: return ID_TARGET + (int)g.target->id;
        case SCR_MODS: return g.mod_on ? ID_MOD_ON : ID_MOD_OFF;
        case SCR_LANGS: return ID_LANGUAGE;
        case SCR_BUILD: return ID_STOP;
        case SCR_DONE: return ID_FOLDER;
        case SCR_FAIL: return ID_BACK;
        case SCR_START: return ID_GAME;
        default: return ID_BUILD;
    }
}

static void arrive(void) {
    Screen from = g.screen;
    static const int HOME[] = {ID_NONE, ID_CONSOLE, ID_MOD, ID_LANG, ID_NONE, ID_NONE, ID_NONE, ID_NONE};
    g.screen = g.next;
    g.leaving = 0;
    g.entered = g.now;
    g.focus = g.screen == SCR_MAIN && HOME[from] ? HOME[from] : first_focus(g.screen);
}

static float appear(int order) {
    float out = g.leaving ? 1 - clamp01((float)((g.now - g.left_at) / 130)) : 1;
    return out * ease_out((float)((g.now - g.entered - order * 45) / 260));
}

static void close_ask(void) { g.ask.open = 0; }

static void ask(const char* text, int count, const char* const* labels, const Action* actions) {
    g.ask = (Ask){1, "", {0}, {0}, count, 0, g.now};
    copy_text(g.ask.text, sizeof(g.ask.text), text);
    for (int i = 0; i < count; i++) {
        g.ask.labels[i] = labels[i];
        g.ask.actions[i] = actions[i];
    }
    g.focus = ID_ASK;
}

static void pop(Person who, Balloon kind) { g.pops[who] = (Pop){(int)kind + 1, g.now}; }

static void item(int id, Box b, int quiet) {
    if (!g.ghost && g.item_count < ID_COUNT) g.items[g.item_count++] = (Item){b, id, quiet};
    float goal = g.focus == id ? 1.0f : 0.0f;
    g.heat[id] += (goal - g.heat[id]) * g.step;
}

static void set_focus(int id) {
    if (id == g.focus) return;
    g.focus = id;
    sound_play(SND_CURSOR, 0.25f);
}

static void panel(Box b, float alpha) {
    if (g.look) {
        draw_nine(g.look->tex[PIC_STRIP], (Box){249, 306, 783, 166}, 22, 18, 18, 22, b, alpha, 1);
        return;
    }
    draw_rect(b, rgb(0x221c1a, alpha));
    draw_frame(b, 1.5f, rgb(0x3a312d, alpha));
}

static void tape(Box b, float heat, float alpha) {
    b.x -= 5 * heat;
    b.w += 10 * heat;
    if (g.look) {
        draw_nine(g.look->tex[PIC_TAPE], (Box){97, 53, 505, 43}, 22, 4, 6, 14, b, alpha * (1 - heat), 1.15f);
        draw_nine(g.look->tex[PIC_TAPE], (Box){97, 4, 505, 43}, 22, 4, 6, 14, b, alpha * heat, 1);
        return;
    }
    draw_rect(b, ink_fade(ink_mix(rgb(0x2d2522, 1), rgb(0xd0b088, 1), heat), alpha));
    draw_frame(b, 1.5f, rgb(0x3a312d, alpha * (1 - heat)));
}

static void row(int id, int order, float y, const char* label, const char* value) {
    Box b = {388, y, 505, 43};
    float a = appear(order), h = g.heat[id];
    char fit[300];
    item(id, b, 0);
    draw_group(a, 0, (1 - a) * 14);
    tape(b, h, 1);
    Ink c = ink_mix(text_ink(1), dark_ink(1), h);
    text_draw(label, b.x + 28, b.y + 29, 23, ink_fade(c, 0.72f), ALIGN_LEFT);
    text_fit(value, 23, b.w - 74 - text_width(label, 23), id == ID_SAVE, fit, sizeof(fit));
    text_draw(fit, b.x + b.w - 28, b.y + 29, 23, c, ALIGN_RIGHT);
    draw_group(1, 0, 0);
}

static void link_icon(float x, float y, float s, Ink c) {
    const float w = 1.7f;
    draw_line(x + 0.55f * s, y + 0.15f * s, x + 0.1f * s, y + 0.15f * s, w, c);
    draw_line(x + 0.1f * s, y + 0.15f * s, x + 0.1f * s, y + 0.9f * s, w, c);
    draw_line(x + 0.1f * s, y + 0.9f * s, x + 0.85f * s, y + 0.9f * s, w, c);
    draw_line(x + 0.85f * s, y + 0.9f * s, x + 0.85f * s, y + 0.5f * s, w, c);
    draw_line(x + 0.45f * s, y + 0.55f * s, x + 0.95f * s, y + 0.05f * s, w, c);
    draw_line(x + 0.62f * s, y + 0.05f * s, x + 0.95f * s, y + 0.05f * s, w, c);
    draw_line(x + 0.95f * s, y + 0.05f * s, x + 0.95f * s, y + 0.38f * s, w, c);
}

static void button_draw(int id, int order, Box b, const char* label, int icon) {
    float a = appear(order) * g.fade, h = g.heat[id], size = SDL_min(25, b.h * 0.54f);
    char fit[200];
    Ink c = ink_mix(text_ink(1), dark_ink(1), h);
    item(id, b, 0);
    draw_group(a, 0, (1 - a) * 14);
    tape(b, h, 1);
    text_fit(label, size, b.w - 40 - (icon ? size : 0), 0, fit, sizeof(fit));
    if (icon) {
        float tw = text_width(fit, size), left = b.x + (b.w - tw - size - 8) / 2;
        link_icon(left, b.y + b.h / 2 - size * 0.45f, size * 0.9f, c);
        text_draw(fit, left + size + 8, b.y + b.h / 2 + size * 0.28f, size, c, ALIGN_LEFT);
    } else {
        text_draw(fit, b.x + b.w / 2, b.y + b.h / 2 + size * 0.28f, size, c, ALIGN_CENTER);
    }
    draw_group(1, 0, 0);
}

static void button(int id, int order, Box b, const char* label) { button_draw(id, order, b, label, 0); }

static void link(int id, int order, float x, float y, const char* label, Align align) {
    float w = text_width(label, 21), a = appear(order), h = g.heat[id];
    float left = align == ALIGN_CENTER ? x - w / 2 : align == ALIGN_RIGHT ? x - w : x;
    item(id, (Box){left - 12, y - 24, w + 24, 34}, 0);
    draw_group(a, 0, 0);
    text_glow(label, left, y, 21, text_ink(0.7f + 0.3f * h), ALIGN_LEFT);
    draw_rect((Box){left + w * (1 - h) / 2, y + 5, w * h, 1.5f}, text_ink(h));
    draw_group(1, 0, 0);
}

static void say(const char* text) {
    if (!strcmp(text, g.help)) return;
    copy_text(g.help, sizeof(g.help), text);
    g.help_lines = text_wrap(text, 25, 690, g.help_wrapped, sizeof(g.help_wrapped));
    g.help_since = g.now;
}

static void help_strip(Box b) {
    float a = appear(6);
    draw_group(a, 0, (1 - a) * 20);
    panel(b, 1);
    Ink c = text_ink(1);
    float y = b.y + b.h / 2 - (float)(g.help_lines - 1) * 15 + 8;
    text_block(g.help_wrapped, NULL, &c, VIEW_W / 2, y, 25, 30, ALIGN_CENTER, (int)((g.now - g.help_since) / 9));
    draw_group(1, 0, 0);
}

static int busy_finding(void) { return work_state(&g.find.work) == WORK_BUSY; }

static const char* missing_piece(void) {
    if (busy_finding()) return "Looking for the game.";
    if (!g.game.found) return "Choose your game folder first.";
    if (!g.game.supported) return "This copy of the game is a version the port can't use.";
    if (g.mod_on && work_state(&g.mod_work.work) == WORK_BUSY) return "The mod is still downloading.";
    return NULL;
}

static void help_text(char* out, size_t cap) {
    const char* missing = missing_piece();
    switch (g.focus) {
        case ID_CONSOLE:
            SDL_snprintf(out, cap, "The console you want to play on.");
            break;
        case ID_MOD:
            SDL_snprintf(out, cap, "Play a mod in place of the original story.");
            break;
        case ID_LANG:
            SDL_snprintf(out, cap, g.mod_on ? "Mods are in English." : "The language the game will be in.");
            break;
        case ID_SAVE:
            SDL_snprintf(out, cap, "%s.", out_prompt());
            break;
        case ID_BUILD:
            if (missing) SDL_snprintf(out, cap, "%s", missing);
            else SDL_snprintf(out, cap, "Build %s for %s.", g.mod_on ? g.mod->title : "The Coffin of Andy and Leyley", g.target->console);
            break;
        default:
            break;
    }
}

static const char* language_name(void) {
    if (g.mod_on) return "English";
    for (int i = 0; i < g.game.lang_count; i++) {
        if (!strcmp(g.game.langs[i].id, g.language)) return g.game.langs[i].name;
    }
    return "English";
}

static void draw_toggles(void) {
    if (!g.look) return;
    link(ID_MUSIC, 8, VIEW_W - 24, 34, g.music_on ? "music on" : "music off", ALIGN_RIGHT);
    link(ID_SOUND, 8, VIEW_W - 130, 34, g.sound_on ? "sound on" : "sound off", ALIGN_RIGHT);
}

static void draw_main(void) {
    char value[200], help[1200];
    int languages = g.game.lang_count > 0, rows = languages ? 5 : 4, n = 0;
    float y = languages ? 232 : 252;
    item(ID_ANDREW, (Box){0, 40, 370, 500}, 1);
    item(ID_ASHLEY, (Box){910, 150, 370, 390}, 1);
    row(ID_CONSOLE, n, y + (float)n * 50, "Console", g.target->console), n++;
    if (work_state(&g.mod_work.work) == WORK_BUSY) {
        int mb = SDL_GetAtomicInt(&g.mod_work.work.megabytes);
        if (SDL_GetAtomicInt(&g.mod_work.work.stage) == STAGE_UNPACK) SDL_snprintf(value, sizeof(value), "unpacking");
        else if (mb) SDL_snprintf(value, sizeof(value), "downloading, %d MB", mb);
        else SDL_snprintf(value, sizeof(value), "downloading");
    } else {
        copy_text(value, sizeof(value), g.mod_on ? g.mod->title : "none");
    }
    row(ID_MOD, n, y + (float)n * 50, "Mod", value), n++;
    if (languages) row(ID_LANG, n, y + (float)n * 50, "Language", language_name()), n++;
    row(ID_SAVE, n, y + (float)n * 50, "Save to", g.save_dir[0] ? g.save_dir : "choose a folder"), n++;
    button(ID_BUILD, n, (Box){388, y + (float)(rows - 1) * 50 + 12, 505, 50}, "Build");
    draw_toggles();
    help[0] = 0;
    if (g.notice[0]) copy_text(help, sizeof(help), g.notice);
    else help_text(help, sizeof(help));
    if (help[0]) say(help);
    help_strip((Box){248, 572, 783, 130});
}

static void draw_start(void) {
    Ink accent = rgb(0xd0b088, 1), light = rgb(0xefe7e1, 1), dim = rgb(0xa59a91, 1);
    Box button_box = {VIEW_W / 2 - 160, 452, 320, 56};
    float a = appear(0), hot = g.heat[ID_GAME];
    char wrapped[800];
    draw_group(a, 0, (1 - a) * 14);
    text_draw("The Coffin of Andy and Leyley", VIEW_W / 2, 206, 48, rgb(0xe0453a, 1), ALIGN_CENTER);
    text_draw("for consoles", VIEW_W / 2, 244, 24, dim, ALIGN_CENTER);
    text_draw(busy_finding() ? "Looking for your copy of the game..." : "Choose your copy of the game", VIEW_W / 2, 336, 30, light, ALIGN_CENTER);
    text_draw("The folder that has Game.exe and www in it.", VIEW_W / 2, 378, 21, dim, ALIGN_CENTER);
    text_draw("On Steam: right-click the game, Manage, Browse local files.", VIEW_W / 2, 406, 21, dim, ALIGN_CENTER);
    item(ID_GAME, button_box, 0);
    draw_rect(button_box, ink_mix(rgb(0xc9a97c, 1), rgb(0xe9d2ad, 1), SDL_max(hot, g.focus == ID_GAME ? 0.55f : 0)));
    text_draw("Choose game folder", VIEW_W / 2, button_box.y + 36, 24, rgb(0x1d1714, 1), ALIGN_CENTER);
    text_draw("or drop the folder anywhere on this window", VIEW_W / 2, 546, 20, ink_fade(dim, 0.8f), ALIGN_CENTER);
    if (g.notice[0]) {
        Ink bad = rgb(0xf6a18b, 1);
        text_wrap(g.notice, 21, 760, wrapped, sizeof(wrapped));
        text_block(wrapped, NULL, &bad, VIEW_W / 2, 596, 21, 28, ALIGN_CENTER, 1 << 20);
    }
    if (g.dropping) {
        draw_rect((Box){0, 0, VIEW_W, VIEW_H}, ink_fade(accent, 0.1f));
        draw_frame((Box){18, 18, VIEW_W - 36, VIEW_H - 36}, 3, accent);
    }
    draw_group(1, 0, 0);
    link(ID_STEAM, 3, VIEW_W / 2, 676, "Don't have the game? Get it on Steam", ALIGN_CENTER);
}

static void heading(const char* text, float y) {
    float a = appear(0);
    draw_group(a, 0, 0);
    text_draw(text, VIEW_W / 2, y, 34, text_ink(1), ALIGN_CENTER);
    draw_group(1, 0, 0);
}

static void back_button(float y) { button(ID_BACK, 5, (Box){530, y, 220, 43}, "Back"); }

static void draw_consoles(void) {
    enum { COLUMNS = 4, PITCH = 222, CELL = 206 };
    int count = 0;
    for (int i = 0; i < TARGET_COUNT; i++) count += has_engine((TargetId)i);
    int rows = (count + COLUMNS - 1) / COLUMNS;
    float grid = (float)(rows - 1) * PITCH + CELL, height = 90 + grid + 24 + 43 + 36, top = floorf((VIEW_H - height) / 2);
    float a = appear(0);
    draw_group(a, 0, (1 - a) * 18);
    panel((Box){130, top, 1020, height}, 1);
    draw_group(1, 0, 0);
    heading("Which console do you want to play on?", top + 62);
    int n = 0;
    for (int i = 0; i < TARGET_COUNT; i++) {
        if (!has_engine((TargetId)i)) continue;
        int id = ID_TARGET + i, order = 1 + n / COLUMNS + n % COLUMNS;
        Box cell = {180 + (float)(n % COLUMNS) * 234, top + 90 + (float)(n / COLUMNS) * PITCH, 218, CELL};
        float in = appear(order), h = g.heat[id], grow = 8 * h;
        item(id, cell, 0);
        draw_group(in, 0, (1 - in) * 16 - 4 * h);
        draw_fit(pads_get((TargetId)i, cell.w - 20, 136), (Box){cell.x + 10 - grow, cell.y + 6 - grow, cell.w - 20 + grow * 2, 136 + grow * 2}, 0.72f + 0.28f * h);
        Box label = {cell.x + 12, cell.y + 158, cell.w - 24, 38};
        tape(label, h, 1);
        text_draw(target_get((TargetId)i)->console, cell.x + cell.w / 2, label.y + 26, 23, ink_mix(text_ink(1), dark_ink(1), h), ALIGN_CENTER);
        draw_group(1, 0, 0);
        n++;
    }
    back_button(top + 90 + grid + 24);
}

static void draw_walkers(float x, float y, int walking, int pattern, int left) {
    static const int COLUMN[4] = {0, 1, 2, 1};
    if (!g.look) return;
    for (int i = 0; i < 2; i++) {
        int who = i ? ASHLEY : ANDREW, index = g.look->walker[who];
        int col = index % 4 * 3 + (walking ? COLUMN[pattern % 4] : 1), line = index / 4 * 4 + (left ? 1 : 2);
        draw_image(g.look->tex[PIC_ASHLEY + who], &(Box){(float)col * 48, (float)line * 96, 48, 96}, (Box){x + (float)i * 48, y, 48, 96}, 1);
    }
}

static void draw_bar(Box b, float part) {
    draw_rect(b, rgb(0, 0.45f));
    Box fill = {b.x, b.y, b.w * clamp01(part), b.h};
    draw_shade(fill, rgb(0x7a1d17, 1), rgb(0xd8352a, 1), rgb(0x7a1d17, 1), rgb(0xd8352a, 1));
    draw_frame(b, 1.2f, text_ink(0.28f));
}

static void walk_bar(Box b, float part, float dt) {
    float goal = SDL_clamp(part * b.w - 72, 0, b.w - 96);
    if (goal < g.walk_x - 1) g.walk_x = goal;
    int dash = goal - g.walk_x > 96;
    if (goal > g.walk_x) {
        g.walk_x = SDL_min(goal, g.walk_x + (dash ? 360.0f : 180.0f) * dt);
        g.walk_moved = g.now;
    }
    int pace = dash ? 200 : 250;
    draw_bar(b, part);
    draw_walkers(b.x + g.walk_x, b.y - 98, g.now - g.walk_moved < pace, (int)(g.now / pace), 0);
}

static void wander_bar(Box b) {
    float span = b.w - 96, travel = fmodf((float)(g.now * 0.18), span * 2);
    int back = travel > span;
    draw_rect((Box){b.x, b.y + b.h - 2, b.w, 1.5f}, text_ink(0.25f));
    draw_walkers(b.x + (back ? span * 2 - travel : travel), b.y - 98, 1, (int)(g.now / 250), back);
}

static void mod_card(int id, int order, float y, const char* title, const char* status, int chosen) {
    Box b = {240, y, 800, 62};
    float a = appear(order), h = g.heat[id];
    Ink c = ink_mix(text_ink(1), dark_ink(1), h);
    item(id, b, 0);
    draw_group(a, 0, (1 - a) * 14);
    tape(b, h, 1);
    if (chosen) {
        draw_rect((Box){b.x + 30, b.y + 25, 12, 12}, rgb(0xd8352a, 1));
        draw_frame((Box){b.x + 27, b.y + 22, 18, 18}, 1.5f, c);
    } else {
        draw_frame((Box){b.x + 27, b.y + 22, 18, 18}, 1.5f, ink_fade(c, 0.6f));
    }
    text_draw(title, b.x + 64, b.y + 39, 26, c, ALIGN_LEFT);
    text_draw(status, b.x + b.w - 30, b.y + 39, 21, ink_fade(c, 0.75f), ALIGN_RIGHT);
    draw_group(1, 0, 0);
}

static int paragraph(const char* text, float y, float size, float width, Ink c, int order) {
    char wrapped[2300];
    float a = appear(order);
    draw_group(a, 0, 0);
    int lines = text_wrap(text, size, width, wrapped, sizeof(wrapped));
    text_block(wrapped, NULL, &c, VIEW_W / 2, y, size, size * 1.32f, ALIGN_CENTER, 1 << 20);
    draw_group(1, 0, 0);
    return lines;
}

static void draw_mods(void) {
    enum { TOP = 122, LEFT = 240, WIDTH = 800, GAP = 12, BACK_IDLE = 246, TEXT_W = 560 };
    Work* w = &g.mod_work.work;
    int busy = work_state(w) == WORK_BUSY, stage = SDL_GetAtomicInt(&w->stage), ready = g.mod_ready;
    char line[300], wrapped[1200], failed[1200];
    if (g.focus == ID_MOD_OFF) g.mods_view = 0;
    else if (g.focus == ID_MOD_ON || g.focus == ID_MOD_PAGE || g.focus == ID_MOD_GET || g.focus == ID_MOD_ZIP || g.focus == ID_MOD_DELETE || g.focus == ID_MOD_STOP)
        g.mods_view = 1;
    int shown = busy || g.mods_view, lines = text_wrap(g.mod->disclaimer, 19, TEXT_W, wrapped, sizeof(wrapped));
    int error_lines = g.mod_error[0] ? text_wrap(g.mod_error, 20, WIDTH - 56, failed, sizeof(failed)) : 0;
    float drawer = 22 + 26 + (float)lines * 24 + 20 + (error_lines ? 10 + (float)error_lines * 26 : 0);
    if (drawer < 120) drawer = 120;
    float goal = busy ? 224 : g.mods_view ? 55 + drawer : 0;
    g.mods_extra += (goal - g.mods_extra) * g.step * 0.5f;
    if (fabsf(goal - g.mods_extra) < 0.5f) g.mods_extra = goal;
    g.mods_act += ((shown ? 1.0f : 0.0f) - g.mods_act) * g.step * 0.5f;
    float act = g.mods_act, a = appear(0), y = TOP + 226 + drawer + 14;
    draw_group(a, 0, (1 - a) * 18);
    panel((Box){190, TOP, 900, BACK_IDLE + 43 + 36 + g.mods_extra}, 1);
    draw_group(1, 0, 0);
    heading("Mods", TOP + 62);
    mod_card(ID_MOD_OFF, 1, TOP + 90, "The original game", "", !g.mod_on);
    mod_card(ID_MOD_ON, 2, TOP + 160, g.mod->title, busy ? "getting it" : ready ? "ready" : "about 300 MB, downloads when chosen", g.mod_on);
    if (busy) {
        if (stage == STAGE_UNPACK) {
            SDL_snprintf(line, sizeof(line), "Unpacking it");
            walk_bar((Box){LEFT + 20, TOP + 342, WIDTH - 40, 12}, (float)SDL_GetAtomicInt(&w->part) / 1000, g.dt);
        } else {
            int mb = SDL_GetAtomicInt(&w->megabytes);
            if (mb) SDL_snprintf(line, sizeof(line), "Downloading the newest version from GitHub, %d MB so far", mb);
            else SDL_snprintf(line, sizeof(line), "Downloading the newest version from GitHub");
            wander_bar((Box){LEFT + 20, TOP + 342, WIDTH - 40, 12});
        }
        paragraph(line, TOP + 392, 22, WIDTH - 20, text_ink(1), 0);
        button(ID_MOD_STOP, 4, (Box){530, TOP + 408, 220, 43}, "Stop");
    } else if (act > 0.03f) {
        Box d = {LEFT + 8, TOP + 226, WIDTH - 16, drawer};
        Ink dim = text_ink(0.62f), body = text_ink(0.9f), bad = bad_ink(1);
        g.fade = act;
        g.ghost = !g.mods_view;
        draw_group(act, 0, 0);
        draw_rect(d, rgb(0, 0.3f));
        draw_frame(d, 1, text_ink(0.16f));
        SDL_snprintf(line, sizeof(line), "A fan mod by %s. Their disclaimer:", g.mod->author);
        text_draw(line, d.x + 20, d.y + 32, 19, dim, ALIGN_LEFT);
        text_block(wrapped, NULL, &body, d.x + 20, d.y + 58, 19, 24, ALIGN_LEFT, 1 << 20);
        if (error_lines) text_block(failed, NULL, &bad, d.x + 20, d.y + 58 + (float)lines * 24 + 10, 20, 26, ALIGN_LEFT, 1 << 20);
        draw_group(1, 0, 0);
        button_draw(ID_MOD_PAGE, 3, (Box){d.x + d.w - 20 - 190, d.y + 20, 190, 40}, "Project page", 1);
        if (ready) {
            float each = (WIDTH - GAP * 2) / 3.0f;
            button(ID_MOD_GET, 4, (Box){LEFT, y, each, 43}, "Get the newest version");
            button(ID_MOD_ZIP, 4, (Box){LEFT + each + GAP, y, each, 43}, "Use a zip I have");
            button(ID_MOD_DELETE, 4, (Box){LEFT + 2 * (each + GAP), y, each, 43}, "Delete the mod");
        } else {
            button(ID_MOD_ZIP, 4, (Box){VIEW_W / 2 - 150, y, 300, 43}, "I already have the zip");
        }
        g.fade = 1;
        g.ghost = 0;
    }
    back_button(TOP + BACK_IDLE + g.mods_extra);
}

static void draw_languages(void) {
    int n = g.game.lang_count + 1, columns = n <= 8 ? 1 : n <= 16 ? 2 : 3, rows = (n + columns - 1) / columns;
    float w = columns == 1 ? 505 : columns == 2 ? 400 : 290, gap = 14, h = rows > 10 ? 30 : rows > 8 ? 36 : 43;
    float list = (float)rows * (h + 6) - 6, height = 96 + list + 28 + 43 + 36, top = floorf((VIEW_H - height) / 2);
    float span = w * (float)columns + gap * (float)(columns - 1), left = (VIEW_W - span) / 2, a = appear(0);
    float margin = SDL_min(left - 60, 260);
    draw_group(a, 0, (1 - a) * 18);
    panel((Box){margin, top, VIEW_W - 2 * margin, height}, 1);
    draw_group(1, 0, 0);
    heading("Which language do you want the game in?", top + 62);
    for (int i = 0; i < n; i++) {
        Box b = {left + (float)(i / rows) * (w + gap), top + 96 + (float)(i % rows) * (h + 6), w, h};
        button(ID_LANGUAGE + i, 1 + i % rows / 2, b, i ? g.game.langs[i - 1].name : "English");
    }
    back_button(top + 96 + list + 28);
}

static float build_part(int stage, float part) {
    static const float START[] = {0, 0.01f, 0.05f, 0.08f, 0.72f, 0.78f, 0.84f, 1};
    if (g.making_cia) return stage == STAGE_PACKAGE ? 0.1f + 0.9f * part : 0;
    stage = SDL_clamp(stage, STAGE_START, STAGE_PACKAGE);
    return START[stage] + (START[stage + 1] - START[stage]) * clamp01(part);
}

static float message_card(const char* title, const char* text, float size, float width, Ink c, float panel_width) {
    char wrapped[2300];
    int lines = text_wrap(text, size, width, wrapped, sizeof(wrapped));
    float height = 62 + 52 + (float)(lines - 1) * size * 1.32f + 8 + 34 + 43 + 36, top = floorf((VIEW_H - height) / 2) - 40, a = appear(0);
    draw_group(a, 0, (1 - a) * 18);
    panel((Box){(VIEW_W - panel_width) / 2, top, panel_width, height}, 1);
    draw_group(1, 0, 0);
    heading(title, top + 62);
    paragraph(text, top + 114, size, width, c, 1);
    return top + height - 36 - 43;
}

static void draw_build(void) {
    static const char* const STEPS[] = {"Starting", "Reading the game", "Converting the maps", "Converting the pictures", "Converting the music and sounds",
                                        "Making the fonts"};
    enum { HEIGHT = 341 };
    Work* w = &g.build.work;
    int stage = SDL_GetAtomicInt(&w->stage);
    char line[200];
    float top = floorf((VIEW_H - HEIGHT) / 2), a = appear(0), part = build_part(stage, (float)SDL_GetAtomicInt(&w->part) / 1000);
    if (work_state(w) == WORK_DONE) part = 1;
    draw_group(a, 0, (1 - a) * 18);
    panel((Box){230, top, 820, HEIGHT}, 1);
    draw_group(1, 0, 0);
    if (g.making_cia) SDL_snprintf(line, sizeof(line), "Making tcoaal.cia");
    else if (stage < STAGE_PACKAGE) SDL_snprintf(line, sizeof(line), "%s", STEPS[stage]);
    else SDL_snprintf(line, sizeof(line), "Packing it for %s", g.target->console);
    heading(line, top + 62);
    draw_group(a, 0, 0);
    walk_bar((Box){290, top + 190, 700, 14}, part, g.dt);
    SDL_snprintf(line, sizeof(line), "%d%%", (int)(part * 100));
    text_draw(line, 290, top + 242, 24, text_ink(0.8f), ALIGN_LEFT);
    draw_group(1, 0, 0);
    button(ID_STOP, 2, (Box){530, top + 262, 220, 43}, "Stop");
}

static void draw_done(void) {
    int cia = g.target->id == TARGET_3DS && embedded_3ds_cia_size && !g.making_cia;
    float y = message_card("It's done", g.done_text, 22, 800, text_ink(1), 900), w = cia ? 194 : 250, gap = 12;
    int n = cia ? 4 : 3, i = 0;
    float x = (VIEW_W - (w * (float)n + gap * (float)(n - 1))) / 2;
    button(ID_FOLDER, 2, (Box){x + (float)i * (w + gap), y, w, 43}, "Open the folder"), i++;
    if (cia) button(ID_CIA, 2, (Box){x + (float)i * (w + gap), y, w, 43}, "Make tcoaal.cia"), i++;
    button(ID_AGAIN, 2, (Box){x + (float)i * (w + gap), y, w, 43}, "Build another"), i++;
    button(ID_QUIT, 2, (Box){x + (float)i * (w + gap), y, w, 43}, "Quit");
}

static void draw_fail(void) {
    float y = message_card("The build failed", g.build.work.error, 23, 720, bad_ink(1), 820);
    button(ID_BACK, 2, (Box){384, y, 250, 43}, "Back");
    button(ID_LOG, 2, (Box){646, y, 250, 43}, g.copied ? "Copied" : "Copy the log");
}

static int ask_locked(int i) { return g.ask.last_waits && i == g.ask.count - 1 && g.now - g.ask.since < 5000; }

static void draw_ask(void) {
    if (!g.ask.open) return;
    char wrapped[1500], label[200];
    float a = ease_out((float)((g.now - g.ask.since) / 220));
    int lines = text_wrap(g.ask.text, 24, 640, wrapped, sizeof(wrapped));
    float h = 94 + (float)lines * 32 + (float)g.ask.count * 51, y = floorf((VIEW_H - h) / 2);
    g.item_count = 0;
    draw_group(a, 0, 0);
    draw_screen(rgb(0, 0.6f));
    draw_group(a, 0, (1 - a) * 20);
    panel((Box){250, y, 780, h}, 1);
    Ink c = text_ink(1);
    text_block(wrapped, NULL, &c, VIEW_W / 2, y + 56, 24, 32, ALIGN_CENTER, 1 << 20);
    for (int i = 0; i < g.ask.count; i++) {
        Box b = {345, y + 60 + (float)lines * 32 + (float)i * 51, 590, 43};
        int id = ID_ASK + i, locked = ask_locked(i);
        item(id, b, 0);
        tape(b, locked ? 0 : g.heat[id], locked ? 0.45f : 1);
        if (locked) SDL_snprintf(label, sizeof(label), "%d", 5 - (int)((g.now - g.ask.since) / 1000));
        else copy_text(label, sizeof(label), g.ask.labels[i]);
        text_draw(label, VIEW_W / 2, b.y + 29, 23, ink_mix(text_ink(locked ? 0.5f : 1), dark_ink(1), locked ? 0 : g.heat[id]), ALIGN_CENTER);
    }
    draw_group(1, 0, 0);
}

static void draw_pops(void) {
    static const float AT[2][2] = {{960, 58}, {384, 14}};
    for (int i = 0; i < 2; i++) {
        Pop* p = &g.pops[i];
        if (!p->kind || !g.look) continue;
        float t = (float)(g.now - p->since);
        if (t > 1500) {
            p->kind = 0;
            continue;
        }
        int frame = SDL_min(7, (int)(t / 90));
        draw_image(g.look->tex[PIC_BALLOON], &(Box){(float)frame * 48, (float)(p->kind - 1) * 48, 48, 48}, (Box){AT[i][0] - 48, AT[i][1], 96, 96}, 1);
    }
}

static void draw_backdrop(void) {
    static const float DIM[] = {0, 0.62f, 0.62f, 0.62f, 0.45f, 0.4f, 0.55f, 0};
    Screen s = g.leaving ? g.next : g.screen;
    g.dim += (DIM[s] - g.dim) * g.step * 0.55f;
    if (!g.look) {
        draw_shade((Box){-2400, -400, VIEW_W + 4800, VIEW_H + 800}, rgb(0x221210, 1), rgb(0x221210, 1), rgb(0x070504, 1), rgb(0x070504, 1));
        return;
    }
    g.title_in = SDL_min(1, g.title_in + g.step * 0.12f);
    float want = g.mod_on && g.mod_title ? 1 : 0;
    g.mod_mix += (want - g.mod_mix) * g.step * 0.4f;
    float in = ease_out(g.title_in), zoom = 1.012f + 0.008f * sinf((float)(g.now / 2600)) + (1 - in) * 0.05f + g.dim * 0.04f;
    draw_cover(g.look->tex[PIC_TITLE], zoom, in);
    if (g.mod_mix > 0.01f) draw_cover(g.mod_title, zoom, in * g.mod_mix);
    float lamp = sinf((float)(g.now / 90)) * sinf((float)(g.now / 1370)) * sinf((float)(g.now / 530));
    draw_screen(rgb(0x0b0807, clamp01(g.dim + (lamp > 0.72f ? 0.07f : 0))));
}

static void start_build(void) {
    char* mod = g.mod_on ? str_fmt("%s%s", g.mods_dir, g.mod->id) : NULL;
    g.making_cia = 0;
    g.walk_x = 0;
    g.copied = 0;
    build_work_start(&g.build, g.game.dir, g.target->name, g.save_dir, g.language[0] ? g.language : "none", mod, g.trust);
    free(mod);
    go(SCR_BUILD);
}

static void SDLCALL picked(void* data, const char* const* list, int filter) {
    (void)filter;
    SDL_Event e = {0};
    e.type = g.pick_event;
    if (!list) e.user.code = PICK_FAILED;
    else if (!list[0]) return;
    else {
        e.user.code = (Sint32)(intptr_t)data;
        e.user.data1 = SDL_strdup(list[0]);
    }
    SDL_PushEvent(&e);
}

static void pick_folder(int what) {
    const char* from = what == PICK_GAME ? (g.game.found ? g.game.dir : NULL) : (g.save_dir[0] ? g.save_dir : NULL);
    SDL_ShowOpenFolderDialog(picked, (void*)(intptr_t)what, g.win, from, false);
}

static void pick_zip(void) {
    static const SDL_DialogFileFilter ZIP[] = {{"Zip files", "zip"}};
    SDL_ShowOpenFileDialog(picked, (void*)(intptr_t)PICK_ZIP, g.win, ZIP, 1, SDL_GetUserFolder(SDL_FOLDER_DOWNLOADS), false);
}

static void get_mod(const char* zip) {
    if (work_state(&g.mod_work.work) == WORK_BUSY) return;
    g.mod_error[0] = 0;
    g.walk_x = 0;
    g.mod_before = g.mod_on && g.mod_ready;
    g.mod_on = 1;
    mod_work_start(&g.mod_work, g.mod, g.mods_dir, zip);
    if (g.screen != SCR_MODS) go(SCR_MODS);
}

static void delete_mod(void) {
    close_ask();
    char* dir = str_fmt("%s%s", g.mods_dir, g.mod->id);
    if (!remove_tree(dir)) copy_text(g.mod_error, sizeof(g.mod_error), "The mod could not be deleted. Close anything that is using its folder and try again.");
    free(dir);
    refresh_mod();
    save_settings();
}

static void stop_build(void) {
    close_ask();
    work_stop(&g.build.work);
}

static void quit_now(void) { g.quit = 1; }

static void drop_pending(void) {
    look_free(g.find.look);
    g.find.look = NULL;
}

static void buy_game(void) {
    close_ask();
    SDL_OpenURL(STEAM_STORE_URL);
    drop_pending();
}

static void show_game(void) {
    Look* fresh = g.find.look;
    g.find.look = NULL;
    if (!fresh) return;
    talk_stop();
    sound_close();
    look_free(g.look);
    g.look = fresh;
    look_show(g.look);
    sound_open(g.look);
    sound_effects(g.sound_on);
    sound_music(g.music_on);
    g.title_in = 0;
    g.entered = g.now;
    refresh_mod();
    g.talk = g.told[0] ? TALK_WELCOME : TALK_IMPORTED;
    g.talk_at = g.now + 900;
    copy_text(g.told, sizeof(g.told), "seen");
    if (g.screen != SCR_START) return;
    if (g.first_done) {
        go(SCR_MAIN);
        return;
    }
    g.screen = SCR_MAIN;
    g.entered = g.now;
    g.focus = first_focus(SCR_MAIN);
}

static void accept_game(int trusted) {
    g.game = g.pending;
    g.trust = trusted;
    g.notice[0] = 0;
    save_settings();
    show_game();
}

static void trust_game(void) {
    close_ask();
    accept_game(1);
    g.focus = first_focus(g.screen);
}

static void game_found(void) {
    GameInfo fresh = g.find.info;
    if (!fresh.found) {
        if (g.find.asked[0]) copy_text(g.notice, sizeof(g.notice), "That folder doesn't have The Coffin of Andy and Leyley in it. Choose the one with Game.exe and the www folder.");
        return;
    }
    if (!fresh.supported) {
        if (!strcmp(fresh.version, "unknown")) copy_text(g.notice, sizeof(g.notice), "That folder doesn't have The Coffin of Andy and Leyley in it. Choose the one with Game.exe and the www folder.");
        else SDL_snprintf(g.notice, sizeof(g.notice), "That copy of the game is version %s. The port needs version 3.0.12.", fresh.version);
        return;
    }
    if (!g.find.look) {
        copy_text(g.notice, sizeof(g.notice), "The game's files in that folder could not be read. Choose the folder again.");
        return;
    }
    g.pending = fresh;
    if (!fresh.cracked) {
        accept_game(0);
        return;
    }
    char* text = crack_message(fresh.reason);
    const char* labels[] = {"Buy on Steam", "Quit", CRACK_OK_LABEL};
    const Action actions[] = {buy_game, quit_now, trust_game};
    ask(text, 3, labels, actions);
    g.ask.last_waits = 1;
    free(text);
}

static void mod_finished(void) {
    WorkState s = work_state(&g.mod_work.work);
    if (s == WORK_FAILED) {
        copy_text(g.mod_error, sizeof(g.mod_error), g.mod_work.work.error);
        sound_play(SND_CANCEL, 0.5f);
        refresh_mod();
        g.mod_on = g.mod_before && g.mod_ready;
        save_settings();
        return;
    }
    refresh_mod();
    if (s != WORK_DONE) {
        g.mod_on = g.mod_before && g.mod_ready;
        save_settings();
        return;
    }
    g.mod_on = 1;
    sound_play(SND_DONE, 0.5f);
    save_settings();
    if (g.screen == SCR_MODS) {
        g.focus = ID_MOD_ON;
        return;
    }
    copy_text(g.notice, sizeof(g.notice), "The mod is ready, and it's selected.");
}

static void build_finished(void) {
    WorkState s = work_state(&g.build.work);
    if (g.ask.open) close_ask();
    if (s == WORK_STOPPED) {
        go(g.making_cia ? SCR_DONE : SCR_MAIN);
        g.making_cia = 0;
        return;
    }
    if (s == WORK_FAILED) {
        go(SCR_FAIL);
        pop(ASHLEY, BALLOON_ANGRY);
        sound_play(SND_CANCEL, 0.5f);
        g.talk = TALK_FAILED;
        g.talk_at = g.now + 700;
        return;
    }
    char* text;
    if (g.making_cia) {
        text = cia_message(g.build.target);
    } else {
        copy_text(g.target_file, sizeof(g.target_file), g.build.target);
        char* full = done_message(g.build.target, g.save_dir);
        const char* body = strstr(full, "\n\n");
        text = g.build.problems ? str_fmt("%s\n\n%d files had problems and may be missing from the game.", body ? body + 2 : full, g.build.problems)
                                : xstrdup(body ? body + 2 : full);
        free(full);
    }
    copy_text(g.done_text, sizeof(g.done_text), text);
    free(text);
    go(SCR_DONE);
    pop(ASHLEY, BALLOON_ASHLEY_HEART);
    pop(ANDREW, BALLOON_ANDREW_HEART);
    sound_play(SND_DONE, 0.5f);
    g.talk = TALK_DONE;
    g.talk_at = g.making_cia ? 0 : g.now + 1100;
}

static void open_folder(const char* dir) {
    Buf url = {0};
    const char* head = dir[0] == '/' ? "file://" : "file:///";
    buf_put(&url, head, strlen(head));
    for (const char* c = dir; *c; c++) {
        unsigned char ch = *c == '\\' ? '/' : (unsigned char)*c;
        if (SDL_isalnum(ch) || strchr("/-_.~:", ch)) {
            buf_u8(&url, ch);
            continue;
        }
        char hex[4];
        SDL_snprintf(hex, sizeof(hex), "%%%02X", ch);
        buf_put(&url, hex, 3);
    }
    buf_u8(&url, 0);
    SDL_OpenURL((const char*)url.data);
    buf_free(&url);
}

static void make_cia_file(void) {
    char* cia = path_join(g.save_dir, "tcoaal.cia");
    g.making_cia = 1;
    g.walk_x = 0;
    cia_work_start(&g.build, g.target_file, cia);
    free(cia);
    go(SCR_BUILD);
}

static void press_build(void) {
    if (missing_piece()) {
        sound_play(SND_CANCEL, 0.4f);
        if (!g.game.found && !busy_finding()) pick_folder(PICK_GAME);
        return;
    }
    if (!g.save_dir[0] || !dir_exists(g.save_dir)) pick_folder(PICK_SAVE_BUILD);
    else start_build();
}

static void press_mod(void) {
    if (g.mod_ready) {
        g.mod_on = 1;
        save_settings();
        return;
    }
    get_mod(NULL);
}

static void press_stop(void) {
    if (work_state(&g.build.work) != WORK_BUSY) return;
    const char* labels[] = {"Keep going", "Stop the build"};
    const Action actions[] = {close_ask, stop_build};
    ask("Stop the build?", 2, labels, actions);
}

static void press_delete(void) {
    const char* labels[] = {"Keep it", "Delete the mod"};
    const Action actions[] = {close_ask, delete_mod};
    ask("Delete the mod from this computer? You can download it again later.", 2, labels, actions);
}

static void leave_screen(void) {
    if (g.screen == SCR_BUILD) {
        press_stop();
        return;
    }
    if (g.screen == SCR_MAIN || g.screen == SCR_START) return;
    sound_play(SND_CANCEL, 0.35f);
    go(SCR_MAIN);
}

static void press(int id) {
    if (g.leaving || !id) return;
    if (g.ask.open) {
        int i = id - ID_ASK;
        if (i < 0 || i >= g.ask.count || ask_locked(i)) return;
        Action act = g.ask.actions[i];
        sound_play(SND_OK, 0.35f);
        g.focus = first_focus(g.screen);
        act();
        return;
    }
    if (id == ID_BACK) {
        leave_screen();
        return;
    }
    if (id != ID_BUILD || !missing_piece()) sound_play(SND_OK, 0.35f);
    if (id >= ID_LANGUAGE) {
        int i = id - ID_LANGUAGE - 1;
        copy_text(g.language, sizeof(g.language), i >= 0 && i < g.game.lang_count ? g.game.langs[i].id : "");
        save_settings();
        go(SCR_MAIN);
        return;
    }
    if (id >= ID_TARGET) {
        g.target = target_get((TargetId)(id - ID_TARGET));
        target_set(g.target);
        save_settings();
        go(SCR_MAIN);
        return;
    }
    g.notice[0] = 0;
    switch (id) {
        case ID_CONSOLE: go(SCR_CONSOLES); break;
        case ID_MOD: go(SCR_MODS); break;
        case ID_LANG:
            if (!g.mod_on) go(SCR_LANGS);
            break;
        case ID_GAME:
            if (!busy_finding()) pick_folder(PICK_GAME);
            break;
        case ID_SAVE: pick_folder(PICK_SAVE); break;
        case ID_BUILD: press_build(); break;
        case ID_SOUND:
            g.sound_on = !g.sound_on;
            sound_effects(g.sound_on);
            save_settings();
            break;
        case ID_MUSIC:
            g.music_on = !g.music_on;
            sound_music(g.music_on);
            save_settings();
            break;
        case ID_ANDREW:
            pop(ANDREW, BALLOON_SURPRISE);
            talk_start(g.look, TALK_ANDREW, g.now);
            break;
        case ID_ASHLEY:
            pop(ASHLEY, BALLOON_SURPRISE);
            talk_start(g.look, TALK_ASHLEY, g.now);
            break;
        case ID_MOD_OFF:
            g.mod_on = 0;
            save_settings();
            break;
        case ID_MOD_ON: press_mod(); break;
        case ID_MOD_GET: get_mod(NULL); break;
        case ID_MOD_PAGE: SDL_OpenURL(g.mod->page); break;
        case ID_MOD_ZIP: pick_zip(); break;
        case ID_MOD_DELETE: press_delete(); break;
        case ID_MOD_STOP: work_stop(&g.mod_work.work); break;
        case ID_STOP: press_stop(); break;
        case ID_FOLDER: open_folder(g.save_dir); break;
        case ID_CIA: make_cia_file(); break;
        case ID_AGAIN: go(SCR_MAIN); break;
        case ID_QUIT: quit_now(); break;
        case ID_STEAM: SDL_OpenURL(STEAM_STORE_URL); break;
        case ID_LOG: g.copied = g.build.log && SDL_SetClipboardText(g.build.log); break;
        default: break;
    }
}

static int hit(float x, float y) {
    for (int i = g.item_count - 1; i >= 0; i--) {
        Box b = g.items[i].box;
        if (x >= b.x && x < b.x + b.w && y >= b.y && y < b.y + b.h) return g.items[i].id;
    }
    return ID_NONE;
}

static void move_focus(int dx, int dy) {
    const Item* from = NULL;
    const Item* best = NULL;
    for (int i = 0; i < g.item_count; i++) {
        if (g.items[i].id == g.focus) from = &g.items[i];
    }
    if (!from) {
        for (int i = 0; i < g.item_count && !best; i++) best = g.items[i].quiet ? NULL : &g.items[i];
        if (best) set_focus(best->id);
        return;
    }
    float fx = from->box.x + from->box.w / 2, fy = from->box.y + from->box.h / 2, near = 1e9f;
    for (int i = 0; i < g.item_count; i++) {
        const Item* t = &g.items[i];
        if (t == from || t->quiet) continue;
        float x = t->box.x + t->box.w / 2 - fx, y = t->box.y + t->box.h / 2 - fy;
        float ahead = dx ? x * (float)dx : y * (float)dy;
        if (ahead >= 4 && (dx ? fabsf(y) < 24 : 1) && ahead < near) near = ahead;
    }
    float side = 1e9f;
    for (int i = 0; i < g.item_count; i++) {
        const Item* t = &g.items[i];
        if (t == from || t->quiet) continue;
        float x = t->box.x + t->box.w / 2 - fx, y = t->box.y + t->box.h / 2 - fy;
        float ahead = dx ? x * (float)dx : y * (float)dy, aside = fabsf(dx ? y : x);
        if (ahead < 4 || ahead > near + (dx ? 0 : 24) || (dx && aside >= 24)) continue;
        if (aside < side) {
            side = aside;
            best = t;
        }
    }
    if (best) set_focus(best->id);
}

static void take_path(const char* path) {
    size_t n = strlen(path);
    if (g.screen == SCR_BUILD || g.ask.open) return;
    if (n > 4 && !SDL_strcasecmp(path + n - 4, ".zip")) {
        get_mod(path);
        return;
    }
    if (dir_exists(path)) {
        find_game(path);
        return;
    }
    char* dir = xstrdup(path);
    for (size_t i = n; i > 0; i--) {
        if (dir[i - 1] != '/' && dir[i - 1] != '\\') continue;
        dir[i - 1] = 0;
        break;
    }
    find_game(dir);
    free(dir);
}

static void take_pick(const SDL_UserEvent* e) {
    char* path = e->data1;
    switch (e->code) {
        case PICK_FAILED:
            if (g.screen == SCR_MODS) copy_text(g.mod_error, sizeof(g.mod_error), "The file window could not be opened. Drop the zip on this window instead.");
            else copy_text(g.notice, sizeof(g.notice), "The folder window could not be opened. Drop your game folder on this window, or run the builder from a terminal.");
            break;
        case PICK_GAME: find_game(path); break;
        case PICK_ZIP: get_mod(path); break;
        default:
            copy_text(g.save_dir, sizeof(g.save_dir), path);
            save_settings();
            if (e->code == PICK_SAVE_BUILD && !missing_piece()) start_build();
            break;
    }
    SDL_free(path);
}

static void want_quit(void) {
    if (work_state(&g.build.work) != WORK_BUSY) {
        g.quit = 1;
        return;
    }
    const char* labels[] = {"Keep going", "Stop and quit"};
    const Action actions[] = {close_ask, quit_now};
    ask("The build isn't finished. Stop it and quit?", 2, labels, actions);
}

static void take_key(SDL_Keycode key, int repeat) {
    int accept = key == SDLK_RETURN || key == SDLK_KP_ENTER || key == SDLK_SPACE || key == SDLK_Z;
    int cancel = key == SDLK_ESCAPE || key == SDLK_X || key == SDLK_BACKSPACE;
    if (talk_open()) {
        if (repeat) return;
        if (accept) talk_next(g.now);
        if (cancel) talk_stop();
        return;
    }
    if (g.leaving) return;
    if (key == SDLK_UP) move_focus(0, -1);
    else if (key == SDLK_DOWN) move_focus(0, 1);
    else if (key == SDLK_LEFT) move_focus(-1, 0);
    else if (key == SDLK_RIGHT) move_focus(1, 0);
    else if (repeat) return;
    else if (accept) press(g.focus);
    else if (cancel && !g.ask.open) leave_screen();
    else if (cancel && !g.ask.last_waits) {
        int last = g.ask.actions[0] == close_ask ? 0 : g.ask.count - 1;
        press(ID_ASK + last);
    }
}

void app_event(const SDL_Event* e) {
    SDL_FPoint p;
    float density = SDL_GetWindowPixelDensity(g.win);
    if (e->type == g.pick_event) {
        take_pick(&e->user);
        return;
    }
    switch (e->type) {
        case SDL_EVENT_QUIT:
        case SDL_EVENT_WINDOW_CLOSE_REQUESTED: want_quit(); break;
        case SDL_EVENT_WINDOW_FOCUS_GAINED: g.focused = 1; break;
        case SDL_EVENT_WINDOW_FOCUS_LOST: g.focused = 0; break;
        case SDL_EVENT_WINDOW_MINIMIZED:
        case SDL_EVENT_WINDOW_HIDDEN: g.hidden = 1; break;
        case SDL_EVENT_WINDOW_RESTORED:
        case SDL_EVENT_WINDOW_SHOWN:
        case SDL_EVENT_WINDOW_MAXIMIZED: g.hidden = 0; break;
        case SDL_EVENT_MOUSE_MOTION:
            if (talk_open() || g.leaving) break;
            p = draw_to_view(e->motion.x * density, e->motion.y * density);
            int over = hit(p.x, p.y);
            if (over && over != ID_ANDREW && over != ID_ASHLEY) set_focus(over);
            break;
        case SDL_EVENT_MOUSE_BUTTON_DOWN:
            if (e->button.button != SDL_BUTTON_LEFT) break;
            if (talk_open()) {
                talk_next(g.now);
                break;
            }
            p = draw_to_view(e->button.x * density, e->button.y * density);
            int id = hit(p.x, p.y);
            if (id && id != ID_ANDREW && id != ID_ASHLEY) g.focus = id;
            press(id);
            break;
        case SDL_EVENT_KEY_DOWN: take_key(e->key.key, e->key.repeat); break;
        case SDL_EVENT_DROP_BEGIN: g.dropping = 1; break;
        case SDL_EVENT_DROP_COMPLETE: g.dropping = 0; break;
        case SDL_EVENT_DROP_FILE:
            g.dropping = 0;
            if (e->drop.data) take_path(e->drop.data);
            break;
        default: break;
    }
}

static void collect_work(void) {
    if (work_collect(&g.find.work)) {
        game_found();
        g.first_done = 1;
    }
    if (work_collect(&g.mod_work.work)) mod_finished();
    if (g.build.work.thread && !g.leaving && work_collect(&g.build.work)) build_finished();
}

static void start_talk(void) {
    if (!g.talk_at || g.now < g.talk_at || g.ask.open || g.leaving) return;
    g.talk_at = 0;
    if (g.screen == SCR_BUILD) return;
    talk_start(g.look, g.talk, g.now);
}

int app_prepare(double now) {
    g.now = now;
    collect_work();
    return g.first_done;
}

void app_shown(double now) {
    g.now = g.entered = now;
    g.title_in = 0;
    if (g.talk_at) g.talk_at = now + 900;
}

int app_frame(double now) {
    g.dt = SDL_min((float)(now - g.now) / 1000, 0.1f);
    g.now = now;
    g.step = clamp01(g.dt * 14);
    g.fade = 1;
    g.ghost = 0;
    collect_work();
    if (g.leaving && g.now - g.left_at > 150) arrive();
    start_talk();
    sound_tick();
    if (g.quit) return -1;
    if (g.hidden) return 250;
    g.item_count = 0;
    draw_begin();
    draw_backdrop();
    draw_pops();
    switch (g.screen) {
        case SCR_CONSOLES: draw_consoles(); break;
        case SCR_MODS: draw_mods(); break;
        case SCR_LANGS: draw_languages(); break;
        case SCR_BUILD: draw_build(); break;
        case SCR_DONE: draw_done(); break;
        case SCR_FAIL: draw_fail(); break;
        case SCR_START: draw_start(); break;
        default: draw_main(); break;
    }
    draw_ask();
    talk_draw(g.now);
    draw_end();
    return g.focused ? 12 : 33;
}

int app_open(SDL_Window* win, SDL_Renderer* ren) {
    memset(&g, 0, sizeof(g));
    if (!draw_init(ren)) return 0;
    int count;
    g.win = win;
    g.ren = ren;
    g.focused = 1;
    work_init();
    g.pick_event = SDL_RegisterEvents(1);
    g.mod = mods_list(&count);
    char* home = SDL_GetPrefPath(NULL, "tcoaal-builder");
    if (!home) return 0;
    copy_text(g.home, sizeof(g.home), home);
    SDL_free(home);
    SDL_snprintf(g.mods_dir, sizeof(g.mods_dir), "%smods/", g.home);
    pads_open();
    char* game = load_settings();
    g.now = g.entered = (double)SDL_GetTicksNS() / 1e6;
    refresh_mod();
    find_game(game);
    g.screen = SCR_START;
    g.focus = ID_GAME;
    free(game);
    return 1;
}

static void finish_work(Work* w) {
    work_stop(w);
    if (w->thread) SDL_WaitThread(w->thread, NULL);
    w->thread = NULL;
}

void app_close(void) {
    finish_work(&g.find.work);
    finish_work(&g.mod_work.work);
    finish_work(&g.build.work);
    look_free(g.find.look);
    talk_stop();
    sound_close();
    look_free(g.look);
    SDL_DestroyTexture(g.mod_title);
    pads_close();
    draw_quit();
    free(g.build.log);
}
