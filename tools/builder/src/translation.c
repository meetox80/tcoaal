#include "translation.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "crypto.h"
#include "util.h"

#define MAX_DEPTH 4

typedef enum { SEC_OTHER, SEC_LANGUAGE, SEC_FONT, SEC_CREDITS, SEC_LABELS, SEC_MENUS, SEC_NAMES, SEC_LINES } Section;

static int lower(int c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }

int same_text_ci(const char* a, const char* b) {
    while (*a && *b && lower((unsigned char)*a) == lower((unsigned char)*b)) {
        a++;
        b++;
    }
    return !*a && !*b;
}

static int has_suffix_ci(const char* s, const char* suffix) {
    size_t a = strlen(s), b = strlen(suffix);
    return a >= b && same_text_ci(s + a - b, suffix);
}

int translation_is_cld(const char* path) { return has_suffix_ci(path, ".cld"); }

static int is_space(char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; }

static char* trimmed(const char* s, size_t n) {
    while (n && is_space(*s)) {
        s++;
        n--;
    }
    while (n && is_space(s[n - 1])) n--;
    return xstrndup(s, n);
}

static int blank(const char* s) {
    while (*s && is_space(*s)) s++;
    return !*s;
}

char* path_find_ci(const char* dir, const char* name) {
    char* found = NULL;
    int n;
    char** names = dir_list(dir, &n);
    for (int i = 0; i < n && !found; i++) {
        if (same_text_ci(names[i], name)) found = path_join(dir, names[i]);
    }
    str_list_free(names, n);
    return found;
}

typedef struct {
    TranslationSource* items;
    int count;
    int cap;
} Sources;

static void source_add(Sources* s, const char* id, const char* dir, const char* file) {
    if (s->count == s->cap) {
        s->cap = s->cap ? s->cap * 2 : 8;
        s->items = xrealloc(s->items, sizeof(TranslationSource) * (size_t)s->cap);
    }
    s->items[s->count++] = (TranslationSource){xstrdup(id), xstrdup(dir), xstrdup(file)};
}

static void scan(Sources* out, const char* dir, const char* rel, int depth) {
    char* dialogue = path_find_ci(dir, "dialogue.txt");
    if (!dialogue) dialogue = path_find_ci(dir, "dialogue.csv");
    if (dialogue && file_exists(dialogue)) source_add(out, *rel ? rel : "languages", dir, dialogue);
    int has_dialogue = dialogue != NULL;
    free(dialogue);
    if (has_dialogue && depth > 0) return;
    int n;
    char** names = dir_list(dir, &n);
    for (int i = 0; i < n; i++) {
        if (depth == 0 && same_text_ci(names[i], "tool")) continue;
        char* path = path_join(dir, names[i]);
        char* sub = *rel ? str_fmt("%s/%s", rel, names[i]) : xstrdup(names[i]);
        if (dir_exists(path)) {
            if (depth < MAX_DEPTH) scan(out, path, sub, depth + 1);
        } else if (!has_dialogue && translation_is_cld(names[i])) {
            sub[strlen(sub) - 4] = 0;
            source_add(out, sub, dir, path);
        }
        free(sub);
        free(path);
    }
    str_list_free(names, n);
}

static int cmp_source(const void* a, const void* b) { return strcmp(((const TranslationSource*)a)->id, ((const TranslationSource*)b)->id); }

TranslationSource* translation_find(const char* root, int* count) {
    Sources s = {0};
    char* dir = path_join(root, "languages");
    if (dir_exists(dir)) scan(&s, dir, "", 0);
    free(dir);
    if (s.count) qsort(s.items, (size_t)s.count, sizeof(TranslationSource), cmp_source);
    *count = s.count;
    return s.items;
}

void translation_sources_free(TranslationSource* list, int count) {
    for (int i = 0; i < count; i++) {
        free(list[i].id);
        free(list[i].dir);
        free(list[i].file);
    }
    free(list);
}

static void table_add(TranslationTable* t, const char* key, Node* value) {
    if (t->count == t->cap) {
        t->cap = t->cap ? t->cap * 2 : 64;
        t->items = xrealloc(t->items, sizeof(TranslationEntry) * (size_t)t->cap);
    }
    t->items[t->count] = (TranslationEntry){xstrdup(key), value, t->count};
    t->count++;
}

static void table_add_text(TranslationTable* t, const char* key, const char* value) {
    if (*key && !blank(value)) table_add(t, key, node_str(value));
}

static int cmp_entry(const void* a, const void* b) {
    const TranslationEntry* x = a;
    const TranslationEntry* y = b;
    int c = strcmp(x->key, y->key);
    return c ? c : x->order - y->order;
}

static void table_seal(TranslationTable* t) {
    if (!t->count) return;
    qsort(t->items, (size_t)t->count, sizeof(TranslationEntry), cmp_entry);
    int n = 0;
    for (int i = 0; i < t->count; i++) {
        if (i + 1 < t->count && !strcmp(t->items[i].key, t->items[i + 1].key)) {
            free(t->items[i].key);
            node_free(t->items[i].value);
            continue;
        }
        t->items[n++] = t->items[i];
    }
    t->count = n;
}

static int cmp_key(const void* key, const void* entry) { return strcmp(key, ((const TranslationEntry*)entry)->key); }

static Node* table_get(const TranslationTable* t, const char* key) {
    if (!t->count) return NULL;
    const TranslationEntry* e = bsearch(key, t->items, (size_t)t->count, sizeof(TranslationEntry), cmp_key);
    return e ? e->value : NULL;
}

static void table_free(TranslationTable* t) {
    for (int i = 0; i < t->count; i++) {
        free(t->items[i].key);
        node_free(t->items[i].value);
    }
    free(t->items);
}

static void set_string(char** slot, const char* value) {
    if (blank(value)) return;
    free(*slot);
    *slot = trimmed(value, strlen(value));
}

static void set_credit(Translation* t, int i, const char* value) {
    if (i < 0 || i > 2) return;
    char* v = trimmed(value, strlen(value));
    if (!same_text_ci(v, "(Name or Leave Blank)") && !same_text_ci(v, "(Your Name Here)")) set_string(&t->credits[i], v);
    free(v);
}

static int split_pair(const char* line, char** key, const char** value) {
    const char* colon = strchr(line, ':');
    if (!colon) return 0;
    *key = trimmed(line, (size_t)(colon - line));
    const char* v = colon + 1;
    if (*v == ' ' || *v == '\t') v++;
    *value = v;
    return 1;
}

static int has_text(const Node* lines) {
    for (size_t i = 0; lines && i < lines->count; i++) {
        const char* s = node_strv(lines->items[i]);
        if (s && !blank(s)) return 1;
    }
    return 0;
}

static void finish_block(Translation* t, char** id, Node** block) {
    if (*id && has_text(*block)) table_add(&t->lines, *id, *block);
    else node_free(*block);
    free(*id);
    *id = NULL;
    *block = NULL;
}

static Section txt_section(const char* name) {
    if (same_text_ci(name, "LANGUAGE")) return SEC_LANGUAGE;
    if (same_text_ci(name, "FONT")) return SEC_FONT;
    if (same_text_ci(name, "CREDITS")) return SEC_CREDITS;
    if (same_text_ci(name, "LABELS")) return SEC_LABELS;
    if (same_text_ci(name, "MENUS")) return SEC_MENUS;
    return SEC_OTHER;
}

static void txt_entry(Translation* t, const char* p, char** id, Node** block) {
    const char* q = p;
    while (*q && !is_space(*q) && *q != ':' && *q != '(') q++;
    char* key = xstrndup(p, (size_t)(q - p));
    while (*q == ' ' || *q == '\t') q++;
    if (*q == '(') {
        int depth = 0;
        do {
            if (*q == '(') depth++;
            else if (*q == ')') depth--;
            q++;
        } while (*q && depth > 0);
        while (*q == ' ' || *q == '\t') q++;
    }
    if (*q == ':') {
        q++;
        if (*q == ' ' || *q == '\t') q++;
        table_add_text(&t->labels, key, q);
        free(key);
        return;
    }
    *id = key;
    *block = node_arr();
}

static void parse_txt(Translation* t, char* text) {
    Section section = SEC_OTHER;
    char* id = NULL;
    Node* block = NULL;
    char* next = NULL;
    for (char* line = text; line; line = next) {
        next = strchr(line, '\n');
        if (next) *next++ = 0;
        size_t n = strlen(line);
        while (n && line[n - 1] == '\r') line[--n] = 0;
        const char* p = line;
        while (*p == ' ' || *p == '\t') p++;
        size_t end = strlen(p);
        while (end && is_space(p[end - 1])) end--;
        if (*p == '[' && end > 1 && p[end - 1] == ']') {
            finish_block(t, &id, &block);
            char* name = trimmed(p + 1, end - 2);
            section = txt_section(name);
            free(name);
            continue;
        }
        char* key = NULL;
        const char* value = NULL;
        switch (section) {
        case SEC_LANGUAGE:
            if (!t->name) set_string(&t->name, p);
            break;
        case SEC_FONT:
            if (!split_pair(p, &key, &value)) break;
            if (same_text_ci(key, "File")) set_string(&t->font_name, value);
            else if (same_text_ci(key, "Size")) t->font_size = atof(value);
            break;
        case SEC_CREDITS:
            if (split_pair(p, &key, &value)) set_credit(t, atoi(key) - 1, value);
            break;
        case SEC_LABELS:
        case SEC_MENUS:
            if (split_pair(p, &key, &value)) table_add_text(section == SEC_LABELS ? &t->sys : &t->menus, key, value);
            break;
        default:
            if (*p == '#') {
                finish_block(t, &id, &block);
                txt_entry(t, p + 1, &id, &block);
            } else if (*p == ':' && id) {
                node_push(block, node_str(p[1] == ' ' ? p + 2 : p + 1));
            } else if (!*p && block && block->count) {
                finish_block(t, &id, &block);
            }
            break;
        }
        free(key);
    }
    finish_block(t, &id, &block);
}

static char csv_delimiter(const char* s) {
    int comma = 0, semicolon = 0, tab = 0, quoted = 0;
    for (; *s && (quoted || *s != '\n'); s++) {
        if (*s == '"') quoted = !quoted;
        else if (!quoted && *s == ',') comma++;
        else if (!quoted && *s == ';') semicolon++;
        else if (!quoted && *s == '\t') tab++;
    }
    if (semicolon > comma && semicolon >= tab) return ';';
    if (tab > comma && tab > semicolon) return '\t';
    return ',';
}

static Node* csv_row(const char** cursor, char delimiter) {
    const char* s = *cursor;
    if (!*s) return NULL;
    Node* row = node_arr();
    Buf cell = {0};
    for (;;) {
        cell.len = 0;
        if (*s == '"') {
            s++;
            while (*s) {
                if (*s == '"') {
                    if (s[1] != '"') {
                        s++;
                        break;
                    }
                    s++;
                }
                if (*s != '\r') buf_u8(&cell, (uint8_t)*s);
                s++;
            }
        }
        while (*s && *s != delimiter && *s != '\n') {
            if (*s != '\r') buf_u8(&cell, (uint8_t)*s);
            s++;
        }
        node_push(row, node_strn(cell.len ? (const char*)cell.data : "", cell.len));
        if (*s != delimiter) break;
        s++;
    }
    if (*s == '\n') s++;
    buf_free(&cell);
    *cursor = s;
    return row;
}

static const char* cell_at(const Node* row, int i) {
    return row && i >= 0 && (size_t)i < row->count ? row->items[i]->str : "";
}

static int cell_is(const Node* row, int i, const char* want) {
    const char* s = cell_at(row, i);
    char* v = trimmed(s, strlen(s));
    int ok = same_text_ci(v, want);
    free(v);
    return ok;
}

static Section csv_header(const Node* row, int* column) {
    static const struct {
        const char* first;
        Section section;
    } HEADERS[] = {{"Labels", SEC_LABELS}, {"Menus", SEC_MENUS}, {"Speakers", SEC_NAMES}, {"Items", SEC_NAMES}, {"Descriptions", SEC_LINES}, {"ID", SEC_LINES}};
    int found = -1;
    for (int i = 1; (size_t)i < row->count; i++) {
        if (cell_is(row, i, "Translation")) found = i;
    }
    if (found < 0) return SEC_OTHER;
    for (size_t i = 0; i < sizeof(HEADERS) / sizeof(HEADERS[0]); i++) {
        if (!cell_is(row, 0, HEADERS[i].first)) continue;
        *column = found;
        return HEADERS[i].section;
    }
    return SEC_OTHER;
}

static void finish_group(Translation* t, char** id, Node** group, size_t keep) {
    if (*id && has_text(*group)) {
        while ((*group)->count > keep) node_free((*group)->items[--(*group)->count]);
        table_add(&t->lines, *id, *group);
    } else {
        node_free(*group);
    }
    free(*id);
    *id = NULL;
    *group = NULL;
}

static void parse_csv(Translation* t, const char* text) {
    char delimiter = csv_delimiter(text);
    Section section = SEC_OTHER;
    int column = -1;
    char* id = NULL;
    Node* group = NULL;
    size_t keep = 0;
    Node* row;
    while ((row = csv_row(&text, delimiter))) {
        Section header = csv_header(row, &column);
        if (cell_is(row, 0, "Language") && cell_is(row, 1, "Font File")) {
            Node* info = csv_row(&text, delimiter);
            set_string(&t->name, cell_at(info, 0));
            set_string(&t->font_name, cell_at(info, 1));
            t->font_size = atof(cell_at(info, 2));
            node_free(info);
        } else if (cell_is(row, 0, "Credit 1")) {
            Node* info = csv_row(&text, delimiter);
            for (int i = 0; i < 3; i++) set_credit(t, i, cell_at(info, i));
            node_free(info);
        } else if (header != SEC_OTHER) {
            finish_group(t, &id, &group, keep);
            section = header;
        } else if (cell_is(row, 0, "Section")) {
            finish_group(t, &id, &group, keep);
            section = SEC_OTHER;
        } else {
            char* key = trimmed(cell_at(row, 0), strlen(cell_at(row, 0)));
            const char* bare = *key == '#' ? key + 1 : key;
            if (section == SEC_LABELS) {
                table_add_text(&t->sys, key, cell_at(row, column));
            } else if (section == SEC_MENUS) {
                table_add_text(&t->menus, key, blank(cell_at(row, 2)) ? cell_at(row, 1) : cell_at(row, 2));
            } else if (section == SEC_NAMES) {
                table_add_text(&t->labels, bare, cell_at(row, column));
            } else if (section == SEC_LINES) {
                if (!id || strcmp(id, bare)) {
                    finish_group(t, &id, &group, keep);
                    keep = 0;
                    if (*bare) {
                        id = xstrdup(bare);
                        group = node_arr();
                    }
                }
                if (id) {
                    node_push(group, node_str(cell_at(row, column)));
                    if (!blank(cell_at(row, column)) || blank(cell_at(row, column - 1))) keep = group->count;
                }
            }
            free(key);
        }
        node_free(row);
    }
    finish_group(t, &id, &group, keep);
}

static void take_strings(TranslationTable* t, const Node* obj) {
    for (size_t i = 0; obj && obj->type == N_OBJ && i < obj->count; i++) {
        const char* s = node_strv(obj->items[i]);
        if (s) table_add_text(t, obj->keys[i], s);
    }
}

static int parse_cld(Translation* t, const char* path, const uint8_t* data, size_t len, char* err, size_t errlen) {
    Buf b = {0};
    buf_put(&b, data, len);
    asset_decrypt(b.data, &b.len, path);
    Node* root = NULL;
    char why[128] = {0};
    if (b.len > 8 && !memcmp(b.data, "LANGDATA", 8)) root = json_parse((const char*)b.data + 8, b.len - 8, why, sizeof(why));
    buf_free(&b);
    if (!root || root->type != N_OBJ) {
        snprintf(err, errlen, "this is not a .cld file the builder can read; use the translation's folder with dialogue.txt or dialogue.csv instead");
        node_free(root);
        return 0;
    }
    const Node* lines = node_get(root, "linesLUT");
    for (size_t i = 0; lines && lines->type == N_OBJ && i < lines->count; i++) {
        if (lines->items[i]->type == N_ARR && has_text(lines->items[i])) table_add(&t->lines, lines->keys[i], node_clone(lines->items[i]));
    }
    take_strings(&t->labels, node_get(root, "labelLUT"));
    take_strings(&t->menus, node_get(root, "sysMenus"));
    take_strings(&t->sys, node_get(root, "sysLabel"));
    const char* name = node_strv(node_get(root, "langName"));
    if (name) set_string(&t->name, name);
    const char* face = node_strv(node_get(root, "fontFace"));
    if (face) set_string(&t->font_name, face);
    t->font_size = node_numv(node_get(root, "fontSize"), 0);
    const Node* info = node_get(root, "langInfo");
    for (int i = 0; i < 3; i++) {
        const char* s = node_strv(node_at(info, (size_t)i));
        if (s) set_credit(t, i, s);
    }
    const Node* images = node_get(root, "imgFiles");
    const Node* font = node_get(root, "fontFile");
    t->embedded_assets = (images && images->count) || (font && font->type != N_NULL);
    node_free(root);
    return 1;
}

static int valid_utf8(const uint8_t* s, size_t len) {
    size_t i = 0;
    while (i < len) {
        uint8_t c = s[i];
        int n = c < 0x80 ? 1 : (c >> 5) == 6 ? 2 : (c >> 4) == 14 ? 3 : (c >> 3) == 30 ? 4 : 0;
        if (!n || i + (size_t)n > len) return 0;
        for (int k = 1; k < n; k++) {
            if ((s[i + (size_t)k] & 0xC0) != 0x80) return 0;
        }
        i += (size_t)n;
    }
    return 1;
}

Translation* translation_parse(const char* path, const uint8_t* data, size_t len, char* err, size_t errlen) {
    Translation* t = xcalloc(1, sizeof(Translation));
    if (translation_is_cld(path)) {
        if (!parse_cld(t, path, data, len, err, errlen)) {
            translation_free(t);
            return NULL;
        }
    } else {
        if (len >= 3 && !memcmp(data, "\xEF\xBB\xBF", 3)) {
            data += 3;
            len -= 3;
        }
        if (!valid_utf8(data, len) || memchr(data, 0, len)) {
            snprintf(err, errlen, "the text is not UTF-8; save the file again with UTF-8 encoding");
            translation_free(t);
            return NULL;
        }
        char* text = xstrndup((const char*)data, len);
        if (has_suffix_ci(path, ".csv")) parse_csv(t, text);
        else parse_txt(t, text);
        free(text);
    }
    table_seal(&t->lines);
    table_seal(&t->labels);
    table_seal(&t->menus);
    table_seal(&t->sys);
    if (!t->lines.count && !t->labels.count && !t->menus.count && !t->sys.count) {
        snprintf(err, errlen, "no translated text found in it");
        translation_free(t);
        return NULL;
    }
    return t;
}

static int is_game_face(const char* name) {
    static const char* const FACES[] = {"GameFont", "Dotum", "SimHei", "Heiti TC", "sans-serif", "AppleGothic", NULL};
    for (int i = 0; FACES[i]; i++) {
        if (same_text_ci(name, FACES[i])) return 1;
    }
    return 0;
}

static char* find_font(const char* dir, const char* name) {
    static const char* const folders[] = {"font", "fonts", ""};
    static const char* const exts[] = {"", ".ttf", ".otf", ".woff", ".woff2", NULL};
    char* found = NULL;
    for (int f = 0; f < 3 && !found; f++) {
        char* folder = *folders[f] ? path_find_ci(dir, folders[f]) : xstrdup(dir);
        for (int e = 0; folder && exts[e] && !found; e++) {
            char* file = str_fmt("%s%s", name, exts[e]);
            found = path_find_ci(folder, file);
            if (found && !file_exists(found)) {
                free(found);
                found = NULL;
            }
            free(file);
        }
        free(folder);
    }
    return found;
}

Translation* translation_load(const TranslationSource* src, char* err, size_t errlen) {
    Buf b = {0};
    if (!file_read(src->file, &b)) {
        snprintf(err, errlen, "cannot read it");
        return NULL;
    }
    Translation* t = translation_parse(src->file, b.data, b.len, err, errlen);
    buf_free(&b);
    if (t && t->font_name && !translation_is_cld(src->file)) {
        t->font_path = find_font(src->dir, t->font_name);
        if (!t->font_path && !is_game_face(t->font_name))
            log_msg("  warning: the translation asks for the font %s, which is not in its font folder", t->font_name);
    }
    return t;
}

static char* joined(const Node* lines) {
    Buf b = {0};
    for (size_t i = 0; i < lines->count; i++) {
        const char* s = node_strv(lines->items[i]);
        if (i) buf_u8(&b, '\n');
        if (s) buf_put(&b, s, strlen(s));
    }
    buf_u8(&b, 0);
    return (char*)b.data;
}

static void replace_item(Node* obj, size_t i, Node* value) {
    node_free(obj->items[i]);
    obj->items[i] = value;
}

static void apply_strings(const TranslationTable* t, Node* lang, const char* group) {
    Node* obj = node_get(lang, group);
    if (!obj) return;
    for (int i = 0; i < t->count; i++) node_set(obj, t->items[i].key, node_clone(t->items[i].value));
}

void translation_apply(const Translation* t, Node* lang, TranslationCoverage* cov) {
    TranslationCoverage c = {0};
    Node* lines = node_get(lang, "linesLUT");
    Node* labels = node_get(lang, "labelLUT");
    for (size_t i = 0; lines && i < lines->count; i++) {
        const char* key = lines->keys[i];
        c.lines_total++;
        const Node* v = table_get(&t->lines, key);
        if (v) {
            replace_item(lines, i, node_clone(v));
            c.lines++;
            continue;
        }
        v = table_get(&t->labels, key);
        if (v && !node_get(labels, key)) {
            Node* one = node_arr();
            node_push(one, node_clone(v));
            replace_item(lines, i, one);
            c.lines++;
        }
    }
    for (size_t i = 0; labels && i < labels->count; i++) {
        const char* key = labels->keys[i];
        c.labels_total++;
        const Node* v = table_get(&t->labels, key);
        if (v) {
            replace_item(labels, i, node_clone(v));
            c.labels++;
            continue;
        }
        v = table_get(&t->lines, key);
        if (v && !node_get(lines, key)) {
            char* text = joined(v);
            replace_item(labels, i, node_str(text));
            free(text);
            c.labels++;
        }
    }
    apply_strings(&t->menus, lang, "sysMenus");
    apply_strings(&t->sys, lang, "sysLabel");
    if (t->name) node_set(lang, "langName", node_str(t->name));
    if (t->font_size > 0) node_set(lang, "fontSize", node_num(t->font_size));
    Node* info = node_arr();
    for (int i = 0; i < 3; i++) node_push(info, node_str(t->credits[i] ? t->credits[i] : ""));
    node_set(lang, "langInfo", info);
    if (cov) *cov = c;
}

void translation_free(Translation* t) {
    if (!t) return;
    table_free(&t->lines);
    table_free(&t->labels);
    table_free(&t->menus);
    table_free(&t->sys);
    free(t->name);
    free(t->font_name);
    free(t->font_path);
    for (int i = 0; i < 3; i++) free(t->credits[i]);
    free(t);
}
