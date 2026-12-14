#ifndef TB_FONT_H
#define TB_FONT_H

#include <stddef.h>
#include <stdint.h>

#include "util.h"

typedef struct {
    const uint8_t* ttf;
    const uint8_t* fallback;
    double scale;
} FontSource;

int font_usable(const uint8_t* ttf, size_t len);
int font_has_glyph(const uint8_t* ttf, uint32_t codepoint);
int font_build(const FontSource* source, int logical_size, const uint32_t* codepoints, int count, Buf* tex, Buf* fnt);

#endif
