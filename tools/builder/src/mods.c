#include "mods.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "crypto.h"
#include "miniz.h"
#include "util.h"

static const ModInfo MODS[] = {
    {"tcoaar", "The Coffin of Andrew and Renee", "Graveyard Shift",
     "https://github.com/graveyardshiftpd/tcoaar-project/archive/refs/heads/main.zip",
     "https://github.com/graveyardshiftpd/tcoaar-project",
     "\"The Coffin of Andrew and Renee\" is a non-profit fan project by passionate \"The Coffin of Andy and Leyley\" enjoyers. "
     "We are in no way affiliated with KIT9 or their works. This was made with respect to the source material. "
     "We do hope you have fun with our mod!"},
};

static const char* const FOLDERS[] = {"img/characters", "img/faces", "img/parallaxes", "img/pictures", "img/system", "img/titles1",
                                      "audio/bgm", "audio/bgs", "audio/me", "audio/se", NULL};

typedef struct {
    uint32_t key;
    char* path;
} CopyRow;

typedef struct {
    CopyRow* rows;
    int count;
} CopyList;

typedef struct {
    char* name;
    const char* folder;
    int file;
} NameRef;

typedef struct {
    NameRef* items;
    int count;
} NameIndex;

const ModInfo* mods_list(int* count) {
    *count = (int)(sizeof(MODS) / sizeof(MODS[0]));
    return MODS;
}

static int has_file(const char* dir, const char* rel) {
    char* p = path_join(dir, rel);
    int ok = file_exists(p);
    free(p);
    return ok;
}

static int is_tcoaar(const char* dir) { return has_file(dir, "www/data/Copylist.txt") && has_file(dir, "www/languages/english/dialogue.loc"); }

static int starts_with_ci(const char* s, const char* prefix) {
    for (; *prefix; s++, prefix++) {
        if (tolower((unsigned char)*s) != tolower((unsigned char)*prefix)) return 0;
    }
    return 1;
}

static char* find_mod(const char* dir, int depth, int* launcher) {
    if (is_tcoaar(dir)) return xstrdup(dir);
    int n;
    char** names = dir_list(dir, &n);
    char* found = NULL;
    for (int i = 0; i < n && !found; i++) {
        char* c = path_join(dir, names[i]);
        if (!dir_exists(c)) {
            if (starts_with_ci(names[i], "TCOAAR_Mod_Launcher")) *launcher = 1;
        } else if (depth > 0) {
            found = find_mod(c, depth - 1, launcher);
        }
        free(c);
    }
    str_list_free(names, n);
    return found;
}

static uint32_t wrap_abs(uint32_t v) { return v & 0x80000000u ? 0u - v : v; }

static uint32_t copy_key(const char* path) {
    uint32_t h = 0;
    for (const char* c = path; *c; c++) {
        unsigned char ch = (unsigned char)*c;
        if (ch >= 'a' && ch <= 'z') ch = (unsigned char)(ch - 32);
        h = ((h << 5) - h + ch) ^ 1337u;
    }
    return wrap_abs(h);
}

static char* next_line(char** cur) {
    char* s = *cur;
    if (!s || !*s) return NULL;
    char* e = s + strcspn(s, "\r\n");
    char* next = e + strspn(e, "\r\n");
    *e = 0;
    *cur = next;
    return s;
}

static char* read_text(const char* dir, const char* rel) {
    char* p = path_join(dir, rel);
    Buf b = {0};
    int ok = file_read(p, &b);
    free(p);
    if (!ok) return NULL;
    buf_u8(&b, 0);
    return (char*)b.data;
}

static CopyList read_copylist(char* text) {
    CopyList l = {0};
    int cap = 0;
    char* line;
    while ((line = next_line(&text))) {
        char* comma = strrchr(line, ',');
        if (!comma) continue;
        *comma = 0;
        for (char* c = line; *c; c++) {
            if (*c == '\\') *c = '/';
        }
        if (l.count == cap) {
            cap = cap ? cap * 2 : 256;
            l.rows = xrealloc(l.rows, sizeof(CopyRow) * (size_t)cap);
        }
        l.rows[l.count].key = (uint32_t)strtoul(comma + 1, NULL, 16);
        l.rows[l.count].path = xstrdup(line);
        l.count++;
    }
    return l;
}

static void free_copylist(CopyList* l) {
    for (int i = 0; i < l->count; i++) free(l->rows[i].path);
    free(l->rows);
}

static void add_file(Mod* m, char* stored, char* file, char* url) {
    if (m->count == m->cap) {
        m->cap = m->cap ? m->cap * 2 : 1024;
        m->files = xrealloc(m->files, sizeof(ModFile) * (size_t)m->cap);
    }
    m->files[m->count++] = (ModFile){stored, file, url};
}

static int cmp_file(const void* a, const void* b) { return strcmp(((const ModFile*)a)->stored, ((const ModFile*)b)->stored); }

const ModFile* mod_file(const Mod* m, const char* stored) {
    ModFile key = {(char*)stored, NULL, NULL};
    return m->count ? bsearch(&key, m->files, (size_t)m->count, sizeof(ModFile), cmp_file) : NULL;
}

static int ends_with(const char* s, const char* suffix) {
    size_t a = strlen(s), b = strlen(suffix);
    return a >= b && !strcmp(s + a - b, suffix);
}

static const char* ext_of(const char* folder) { return folder[0] == 'i' ? ".png" : ".ogg"; }

static void add_own_files(Mod* m) {
    for (int f = 0; FOLDERS[f]; f++) {
        char* dir = path_join(m->root, FOLDERS[f]);
        int n;
        char** names = dir_list(dir, &n);
        for (int i = 0; i < n; i++) {
            if (!ends_with(names[i], ext_of(FOLDERS[f]))) continue;
            char* rel = str_fmt("%s/%s", FOLDERS[f], names[i]);
            add_file(m, hash_path(rel), path_join(dir, names[i]), rel);
        }
        str_list_free(names, n);
        free(dir);
    }
}

static int add_game_files(Mod* m, const char* dir, const char* game_root, char* err, size_t err_len) {
    char* copy_text = read_text(m->root, "data/Copylist.txt");
    char* names = read_text(dir, ".gitignore");
    if (!copy_text || !names) {
        snprintf(err, err_len, "its list of game files is missing, so download the mod's zip again");
        free(copy_text);
        free(names);
        return 0;
    }
    CopyList list = read_copylist(copy_text);
    int named = 0, missing = 0;
    char* cur = names;
    char* line;
    while ((line = next_line(&cur))) {
        if (strncmp(line, "www/", 4)) continue;
        const char* rel = line + 4;
        uint32_t key = copy_key(rel);
        for (int i = 0; i < list.count; i++) {
            if (list.rows[i].key != key) continue;
            char* file = path_join(game_root, list.rows[i].path);
            named++;
            if (file_exists(file)) {
                add_file(m, hash_path(rel), file, xstrdup(list.rows[i].path));
            } else {
                missing++;
                free(file);
            }
            break;
        }
    }
    int total = list.count;
    free_copylist(&list);
    free(copy_text);
    free(names);
    m->from_game = named;
    if (missing) {
        snprintf(err, err_len, "%d files it needs are not in this copy of the game", missing);
        return 0;
    }
    if (named < total) {
        snprintf(err, err_len, "%d of the %d game files it lists have no name, so this version of the mod is not supported", total - named, total);
        return 0;
    }
    return 1;
}

static char* lower_stem(const char* path) {
    const char* slash = strrchr(path, '/');
    const char* base = slash ? slash + 1 : path;
    const char* dot = strrchr(base, '.');
    char* s = dot ? xstrndup(base, (size_t)(dot - base)) : xstrdup(base);
    for (char* c = s; *c; c++) *c = (char)tolower((unsigned char)*c);
    return s;
}

static int cmp_name(const void* a, const void* b) { return strcmp(((const NameRef*)a)->name, ((const NameRef*)b)->name); }

static void add_case_alias(Mod* m, const NameIndex* index, const char* text) {
    size_t len = strlen(text);
    if (!len || len > 120) return;
    char lower[128];
    for (size_t i = 0; i <= len; i++) lower[i] = (char)tolower((unsigned char)text[i]);
    NameRef key = {lower, NULL, 0};
    const NameRef* hit = bsearch(&key, index->items, (size_t)index->count, sizeof(NameRef), cmp_name);
    if (!hit) return;
    while (hit > index->items && !strcmp(hit[-1].name, lower)) hit--;
    for (; hit < index->items + index->count && !strcmp(hit->name, lower); hit++) {
        const ModFile own = m->files[hit->file];
        char* rel = str_fmt("%s/%s%s", hit->folder, text, ext_of(hit->folder));
        char* stored = hash_path(rel);
        free(rel);
        int known = 0;
        for (int i = 0; i < m->count && !known; i++) known = !strcmp(m->files[i].stored, stored);
        if (known) free(stored);
        else add_file(m, stored, xstrdup(own.file), xstrdup(own.url));
    }
}

static void visit_names(Mod* m, const NameIndex* index, const Node* n) {
    if (!n) return;
    if (n->type == N_STR) add_case_alias(m, index, n->str);
    else if (n->type == N_ARR || n->type == N_OBJ) {
        for (size_t i = 0; i < n->count; i++) visit_names(m, index, n->items[i]);
    }
}

static void add_case_aliases(Mod* m) {
    NameIndex index = {xmalloc(sizeof(NameRef) * (size_t)(m->count + 1)), 0};
    for (int i = 0; i < m->count; i++) {
        const char* rel = m->files[i].url;
        for (int f = 0; FOLDERS[f]; f++) {
            size_t n = strlen(FOLDERS[f]);
            if (strncmp(rel, FOLDERS[f], n) || rel[n] != '/' || !ends_with(rel, ext_of(FOLDERS[f]))) continue;
            index.items[index.count++] = (NameRef){lower_stem(rel), FOLDERS[f], i};
        }
    }
    qsort(index.items, (size_t)index.count, sizeof(NameRef), cmp_name);
    char* dir = path_join(m->root, "data");
    int n;
    char** names = dir_list(dir, &n);
    for (int i = 0; i < n; i++) {
        if (strncmp(names[i], "Map", 3) && strcmp(names[i], "CommonEvents.json")) continue;
        char* text = read_text(dir, names[i]);
        char err[128];
        Node* doc = text ? json_parse(text, strlen(text), err, sizeof(err)) : NULL;
        visit_names(m, &index, doc);
        node_free(doc);
        free(text);
    }
    str_list_free(names, n);
    free(dir);
    for (int i = 0; i < index.count; i++) free(index.items[i].name);
    free(index.items);
}

int mod_present(const char* dir) { return is_tcoaar(dir); }

static size_t zip_read(void* ctx, mz_uint64 at, void* out, size_t n) {
    FILE* f = ctx;
    return fseek(f, (long)at, SEEK_SET) == 0 ? fread(out, 1, n, f) : 0;
}

static int safe_entry(const char* name) {
    if (!*name || *name == '/' || strchr(name, '\\') || strchr(name, ':')) return 0;
    for (const char* p = name; p; p = strchr(p, '/')) {
        if (*p == '/') p++;
        if (!strncmp(p, "..", 2) && (p[2] == '/' || !p[2])) return 0;
    }
    return 1;
}

static int unpack_entry(mz_zip_archive* zip, mz_uint i, const char* dest, const char* rel) {
    size_t len = 0;
    void* data = mz_zip_reader_extract_to_heap(zip, i, &len, 0);
    if (!data) return 0;
    char* path = path_join(dest, rel);
    char* slash = strrchr(path, '/');
    *slash = 0;
    int ok = make_dirs(path);
    *slash = '/';
    ok = ok && file_write(path, data, len);
    free(path);
    mz_free(data);
    return ok;
}

static char* zip_mod_prefix(mz_zip_archive* zip, uint64_t* total, char* err, size_t err_len) {
    static const char MARK[] = "www/data/Copylist.txt";
    char* prefix = NULL;
    int launcher = 0;
    mz_zip_archive_file_stat st;
    for (mz_uint i = 0; i < mz_zip_reader_get_num_files(zip); i++) {
        if (!mz_zip_reader_file_stat(zip, i, &st)) continue;
        *total += st.m_uncomp_size;
        size_t n = strlen(st.m_filename), m = sizeof(MARK) - 1;
        if (n >= m && !strcmp(st.m_filename + n - m, MARK) && (n == m || st.m_filename[n - m - 1] == '/')) {
            free(prefix);
            prefix = xstrndup(st.m_filename, n - m);
        }
        if (strstr(st.m_filename, "TCOAAR_Mod_Launcher")) launcher = 1;
    }
    if (!prefix) snprintf(err, err_len, "%s", launcher ? "this zip only has the mod's launcher in it, not the mod" : "this zip is not a supported mod");
    return prefix;
}

int mod_unpack(const char* path, const char* dest, ModTick tick, void* ctx, char* err, size_t err_len) {
    FILE* f = file_open(path, "rb");
    if (!f) {
        snprintf(err, err_len, "the zip could not be opened");
        return 0;
    }
    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    mz_zip_archive zip;
    memset(&zip, 0, sizeof(zip));
    zip.m_pRead = zip_read;
    zip.m_pIO_opaque = f;
    if (size <= 0 || !mz_zip_reader_init(&zip, (mz_uint64)size, 0)) {
        snprintf(err, err_len, "the file is not a zip, or it is damaged");
        fclose(f);
        return 0;
    }
    uint64_t total = 0, done = 0;
    char* prefix = zip_mod_prefix(&zip, &total, err, err_len);
    int ok = prefix != NULL;
    size_t skip = ok ? strlen(prefix) : 0;
    mz_zip_archive_file_stat st;
    for (mz_uint i = 0; ok && i < mz_zip_reader_get_num_files(&zip); i++) {
        if (!mz_zip_reader_file_stat(&zip, i, &st)) {
            snprintf(err, err_len, "the zip is damaged");
            ok = 0;
            break;
        }
        done += st.m_uncomp_size;
        const char* rel = st.m_filename + skip;
        int wanted = !strncmp(st.m_filename, prefix, skip) && safe_entry(rel) && (!strncmp(rel, "www/", 4) || !strcmp(rel, ".gitignore"));
        if (wanted && rel[strlen(rel) - 1] != '/' && !unpack_entry(&zip, i, dest, rel)) {
            snprintf(err, err_len, "%s could not be unpacked. The zip may be damaged or the disk full", rel);
            ok = 0;
        } else if (tick && !tick(ctx, done, total)) {
            snprintf(err, err_len, "stopped");
            ok = 0;
        }
    }
    free(prefix);
    mz_zip_reader_end(&zip);
    fclose(f);
    if (ok && !is_tcoaar(dest)) {
        snprintf(err, err_len, "files are missing from the zip");
        ok = 0;
    }
    return ok;
}

Mod* mod_load(const char* dir, const char* game_root, char* err, size_t err_len) {
    int launcher = 0;
    char* top = dir_exists(dir) ? find_mod(dir, 4, &launcher) : NULL;
    if (!top) {
        if (launcher) snprintf(err, err_len, "this is only the mod's launcher, which has no mod files in it. Download the mod itself from %s", MODS[0].download);
        else snprintf(err, err_len, "no supported mod was found in it");
        return NULL;
    }
    Mod* m = xcalloc(1, sizeof(Mod));
    m->info = &MODS[0];
    m->root = path_join(top, "www");
    int ok = add_game_files(m, top, game_root, err, err_len);
    free(top);
    if (!ok) {
        mod_free(m);
        return NULL;
    }
    add_own_files(m);
    add_case_aliases(m);
    qsort(m->files, (size_t)m->count, sizeof(ModFile), cmp_file);
    return m;
}

void mod_free(Mod* m) {
    if (!m) return;
    for (int i = 0; i < m->count; i++) {
        free(m->files[i].stored);
        free(m->files[i].file);
        free(m->files[i].url);
    }
    free(m->files);
    free(m->root);
    free(m);
}

Node* mod_language(const Mod* m) {
    char* text = read_text(m->root, "languages/english/dialogue.loc");
    const char* start = text ? strchr(text, '{') : NULL;
    if (!start) fatal("the mod's dialogue is missing");
    char err[128] = {0};
    Node* lang = json_parse(start, strlen(start), err, sizeof(err));
    free(text);
    if (!lang) fatal("bad mod dialogue: %s", err);
    return lang;
}

static int layer_tag(const char* s, const char* layer, char* value, size_t value_len) {
    size_t n = strlen(layer);
    if (*s != '<' || strncmp(s + 1, layer, n)) return 0;
    const char* p = s + 1 + n;
    const char* end = strchr(p, '>');
    if (!end || (*p != ':' && *p != '>')) return 0;
    size_t len = *p == ':' ? (size_t)(end - p - 1) : 0;
    if (len >= value_len) return 0;
    memcpy(value, p + (*p == ':'), len);
    value[len] = 0;
    return (int)(end - s) + 1;
}

void mod_fix_layers(Node* map, int id) {
    static const char* const LAYERS[] = {"ground", "par", "shadow", "light"};
    const char* note = node_strv(node_get(map, "note"));
    if (!note) return;
    Buf out = {0};
    while (*note) {
        int used = 0;
        for (int k = 0; k < 4 && !used; k++) {
            char value[32];
            used = layer_tag(note, LAYERS[k], value, sizeof(value));
            if (!used) continue;
            int suffix = k < 2 && *value ? atoi(value) : id;
            char* tag = str_fmt("<%s:%s%d>", LAYERS[k], LAYERS[k], suffix);
            buf_put(&out, tag, strlen(tag));
            free(tag);
        }
        if (!used) {
            buf_u8(&out, (uint8_t)*note);
            used = 1;
        }
        note += used;
    }
    buf_u8(&out, 0);
    node_set(map, "note", node_str((const char*)out.data));
    buf_free(&out);
}
