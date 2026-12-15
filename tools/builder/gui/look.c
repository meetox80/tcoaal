#include "look.h"

#include <ctype.h>
#include <stdlib.h>
#include <string.h>

#include "crypto.h"

static const int ACTOR[2] = {1, 2};
static const char* const NAME_KEY[2] = {"x86GCl9v", "kR5Fy4cp"};

static Node* read_json(Game* g, const char* path) {
    Buf b = {0};
    char err[128];
    if (!game_read(g, path, &b)) return NULL;
    Node* n = json_parse((const char*)b.data, b.len, err, sizeof(err));
    buf_free(&b);
    return n;
}

static Image* read_image(Game* g, const char* path) {
    Buf b = {0};
    Image* img = game_read(g, path, &b) ? img_load_png(b.data, b.len) : NULL;
    buf_free(&b);
    return img;
}

static void read_language(Look* l) {
    Buf b = {0};
    char err[128];
    if (game_read_stored(&l->game, "data/9c7050ae76645487", &b) && b.len > 8 && !memcmp(b.data, "LANGDATA", 8))
        l->language = json_parse((const char*)b.data + 8, b.len - 8, err, sizeof(err));
    buf_free(&b);
    if (!l->language) return;
    l->lines = node_get(l->language, "linesLUT");
    l->labels = node_get(l->language, "labelLUT");
}

static void read_sounds(Look* l, const Node* system) {
    static const int SLOT[SND_COUNT] = {0, 1, 2, 5};
    const Node* sounds = node_get(system, "sounds");
    for (int i = 0; i < SND_COUNT; i++) {
        const char* name = sounds ? node_strv(node_get(node_at(sounds, (size_t)SLOT[i]), "name")) : NULL;
        if (!name || !*name) continue;
        char* path = str_fmt("audio/se/%s.ogg", name);
        game_read(&l->game, path, &l->sounds[i]);
        free(path);
    }
    const char* bgm = node_strv(node_get(node_get(system, "titleBgm"), "name"));
    if (!bgm || !*bgm) return;
    char* path = str_fmt("audio/bgm/%s.ogg", bgm);
    game_read(&l->game, path, &l->music);
    free(path);
}

static void read_inks(Look* l) {
    const Image* skin = l->pics[PIC_SKIN];
    if (skin->w < 192 || skin->h < 192) return;
    for (int n = 0; n < 32; n++) {
        const uint8_t* p = skin->px + ((144 + n / 8 * 12 + 6) * skin->w + 96 + n % 8 * 12 + 6) * 4;
        l->inks[n] = (Ink){(float)p[0] / 255, (float)p[1] / 255, (float)p[2] / 255, 1};
    }
}

Look* look_load(const char* dir) {
    static const char* const FIXED[] = {NULL, "img/system/msgimg_0.png", "img/system/VNButtons.png", "img/system/Window.png", "img/system/Balloon.png"};
    Look* l = xcalloc(1, sizeof(Look));
    if (!game_open(&l->game, dir)) {
        free(l);
        return NULL;
    }
    for (int i = 0; i < 32; i++) l->inks[i] = rgb(0xefe7e1, 1);
    Node* system = read_json(&l->game, "data/System.json");
    Node* actors = read_json(&l->game, "data/Actors.json");
    const char* title = system ? node_strv(node_get(system, "title1Name")) : NULL;
    int ok = title && actors;
    if (ok) {
        SDL_strlcpy(l->title_name, title, sizeof(l->title_name));
        char* path = str_fmt("img/titles1/%s.png", title);
        l->pics[PIC_TITLE] = read_image(&l->game, path);
        free(path);
        for (int i = PIC_STRIP; i <= PIC_BALLOON; i++) l->pics[i] = read_image(&l->game, FIXED[i]);
        for (int i = 0; i < 2; i++) {
            const Node* actor = node_at(actors, (size_t)ACTOR[i]);
            const char* sheet = actor ? node_strv(node_get(actor, "characterName")) : NULL;
            if (!sheet) continue;
            path = str_fmt("img/characters/%s.png", sheet);
            l->pics[PIC_ASHLEY + i] = read_image(&l->game, path);
            l->walker[i] = (int)node_numv(node_get(actor, "characterIndex"), 0);
            free(path);
        }
    }
    for (int i = 0; i < PIC_COUNT; i++) ok = ok && l->pics[i];
    if (ok) {
        read_inks(l);
        read_language(l);
        read_sounds(l, system);
    }
    node_free(system);
    node_free(actors);
    if (ok) return l;
    look_free(l);
    return NULL;
}

void look_show(Look* l) {
    for (int i = 0; i < PIC_COUNT; i++) {
        l->tex[i] = draw_texture(l->pics[i]->px, l->pics[i]->w, l->pics[i]->h);
        img_free(l->pics[i]);
        l->pics[i] = NULL;
    }
}

void look_free(Look* l) {
    if (!l) return;
    for (int i = 0; i < PIC_COUNT; i++) {
        if (l->pics[i]) img_free(l->pics[i]);
        SDL_DestroyTexture(l->tex[i]);
    }
    for (int i = 0; i < SND_COUNT; i++) buf_free(&l->sounds[i]);
    buf_free(&l->music);
    node_free(l->language);
    free(l->game.root);
    free(l->game.version);
    free(l);
}

static SDL_Texture* upload(Image* img) {
    if (!img) return NULL;
    SDL_Texture* t = draw_texture(img->px, img->w, img->h);
    img_free(img);
    return t;
}

SDL_Texture* look_face(Look* l, const char* name) {
    char* path = str_fmt("img/faces/%s[BUST]", name);
    SDL_Texture* t = upload(read_image(&l->game, path));
    free(path);
    return t;
}

SDL_Texture* look_mod_title(Look* l, const char* mod_dir) {
    char* system_path = path_join(mod_dir, "www/data/System.json");
    Buf b = {0};
    char err[128];
    Node* system = file_read(system_path, &b) ? json_parse((const char*)b.data, b.len, err, sizeof(err)) : NULL;
    free(system_path);
    buf_free(&b);
    const char* name = system ? node_strv(node_get(system, "title1Name")) : NULL;
    SDL_Texture* t = NULL;
    if (name) {
        char* rel = str_fmt("img/titles1/%s.png", name);
        char* path = str_fmt("%s/www/%s", mod_dir, rel);
        if (file_read(path, &b)) {
            asset_decrypt(b.data, &b.len, rel);
            t = upload(img_load_png(b.data, b.len));
        } else {
            t = upload(read_image(&l->game, rel));
        }
        free(path);
        free(rel);
        buf_free(&b);
    }
    node_free(system);
    return t;
}

static const char* skip_code(const char* s, int base, int* tint) {
    const char* p = s + 1;
    if (*p && strchr("{}<>^$.|!\\", *p)) return p + 1;
    const char* word = p;
    while (isalpha((unsigned char)*p)) p++;
    if (p == word) return s + 1;
    int named = p - word == 1 && tolower((unsigned char)*word) == 'n' && *p == '<';
    int coloured = p - word == 1 && tolower((unsigned char)*word) == 'c' && *p == '[';
    if (p - word == 2 && tolower((unsigned char)word[0]) == 'f' && tolower((unsigned char)word[1]) == 'r') *tint = base;
    if (coloured) *tint = atoi(p + 1) & 31;
    if (named || *p == '[') {
        const char* end = strchr(p, named ? '>' : ']');
        if (end) return end + 1;
    }
    return p;
}

static void add_text(const char* s, int base, char* out, uint8_t* tints, size_t* n, size_t cap) {
    int tint = base;
    while (*s && *n + 1 < cap) {
        if (*s == '\\') {
            s = skip_code(s, base, &tint);
            continue;
        }
        tints[*n] = (uint8_t)tint;
        out[(*n)++] = *s++;
    }
}

int look_line(const Look* l, const char* key, int tint, char* out, uint8_t* tints, size_t cap) {
    const Node* v = l->lines ? node_get(l->lines, key) : NULL;
    size_t n = 0;
    if (!v) return 0;
    if (v->type == N_STR) add_text(v->str, tint, out, tints, &n, cap);
    for (size_t i = 0; v->type == N_ARR && i < v->count; i++) {
        const char* s = node_strv(v->items[i]);
        if (i && n + 1 < cap) {
            tints[n] = (uint8_t)tint;
            out[n++] = '\n';
        }
        if (s) add_text(s, tint, out, tints, &n, cap);
    }
    while (n && isspace((unsigned char)out[n - 1])) n--;
    size_t lead = 0;
    while (lead < n && isspace((unsigned char)out[lead])) lead++;
    memmove(out, out + lead, n - lead);
    memmove(tints, tints + lead, n - lead);
    out[n - lead] = 0;
    return n > lead;
}

const char* look_name(const Look* l, Person who, char* out, size_t cap) {
    const char* s = l->labels ? node_strv(node_get(l->labels, NAME_KEY[who])) : NULL;
    uint8_t tints[128];
    size_t n = 0;
    out[0] = 0;
    if (!s) return out;
    add_text(s, 0, out, tints, &n, SDL_min(cap, sizeof(tints)));
    out[n] = 0;
    return out;
}
