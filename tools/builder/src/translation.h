#ifndef TB_TRANSLATION_H
#define TB_TRANSLATION_H

#include <stddef.h>
#include <stdint.h>

#include "node.h"

typedef struct {
    char* id;
    char* dir;
    char* file;
} TranslationSource;

typedef struct {
    char* key;
    Node* value;
    int order;
} TranslationEntry;

typedef struct {
    TranslationEntry* items;
    int count;
    int cap;
} TranslationTable;

typedef struct {
    TranslationTable lines;
    TranslationTable labels;
    TranslationTable menus;
    TranslationTable sys;
    char* name;
    char* font_name;
    char* font_path;
    double font_size;
    char* credits[3];
    int embedded_assets;
} Translation;

typedef struct {
    int lines;
    int lines_total;
    int labels;
    int labels_total;
} TranslationCoverage;

TranslationSource* translation_find(const char* root, int* count);
void translation_sources_free(TranslationSource* list, int count);
int translation_is_cld(const char* path);
Translation* translation_parse(const char* path, const uint8_t* data, size_t len, char* err, size_t errlen);
Translation* translation_load(const TranslationSource* src, char* err, size_t errlen);
void translation_apply(const Translation* t, Node* lang, TranslationCoverage* cov);
void translation_free(Translation* t);
char* path_find_ci(const char* dir, const char* name);
int same_text_ci(const char* a, const char* b);

#endif
