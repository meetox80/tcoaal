#include "font.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "image.h"
#include "node.h"
#include "target.h"

#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#endif
#define STBTT_STATIC
#define STB_TRUETYPE_IMPLEMENTATION
#include "../third_party/stb_truetype.h"
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

#define SUPER 4
#define MAX_PHASES 3
#define LARGE_ALPHABET 1000

static const double OUTLINE_LOGICAL = 4.0;
static const int OUTLINE_ALPHA = 128;
static const int EMBOLDEN = 1;

typedef struct {
    uint32_t cp;
    int phase;
    int w;
    int h;
    int ox;
    int oy;
    uint8_t* px;
    int order;
    int ax;
    int ay;
} Cell;

static int floor_div(int a, int b) {
    int q = a / b;
    if ((a % b != 0) && ((a < 0) != (b < 0))) q--;
    return q;
}

static int py_round(double v) { return (int)nearbyint(v); }

static int cmp_u32(const void* a, const void* b) {
    uint32_t x = *(const uint32_t*)a, y = *(const uint32_t*)b;
    return x < y ? -1 : x > y;
}

static int cmp_cell(const void* a, const void* b) {
    const Cell* x = *(const Cell* const*)a;
    const Cell* y = *(const Cell* const*)b;
    if (x->h != y->h) return y->h - x->h;
    return x->order - y->order;
}

static void dilate(const uint8_t* src, uint8_t* dst, int w, int h, int r) {
    int n = 0;
    int offs[512][3];
    for (int dy = -r - 1; dy <= r + 1; dy++) {
        for (int dx = -r - 1; dx <= r + 1; dx++) {
            double wgt = r + 1.0 - sqrt((double)(dx * dx + dy * dy));
            if (wgt <= 0 || n >= 512) continue;
            offs[n][0] = dx;
            offs[n][1] = dy;
            offs[n][2] = wgt >= 1 ? 256 : (int)(wgt * 256 + 0.5);
            n++;
        }
    }
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) {
            int m = 0;
            for (int k = 0; k < n; k++) {
                int sx = x + offs[k][0], sy = y + offs[k][1];
                if (sx < 0 || sy < 0 || sx >= w || sy >= h) continue;
                int v = (src[sy * w + sx] * offs[k][2] + 128) >> 8;
                if (v > m) m = v;
            }
            dst[y * w + x] = (uint8_t)m;
        }
    }
}

static void box_down(const uint8_t* src, int w, int h, uint8_t* dst) {
    int sw = w / SUPER, sh = h / SUPER;
    uint8_t* tmp = xmalloc((size_t)sw * (size_t)h);
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < sw; x++) {
            int s = 0;
            for (int k = 0; k < SUPER; k++) s += src[y * w + x * SUPER + k];
            tmp[y * sw + x] = (uint8_t)((s + SUPER / 2) / SUPER);
        }
    }
    for (int y = 0; y < sh; y++) {
        for (int x = 0; x < sw; x++) {
            int s = 0;
            for (int k = 0; k < SUPER; k++) s += tmp[(y * SUPER + k) * sw + x];
            dst[y * sw + x] = (uint8_t)((s + SUPER / 2) / SUPER);
        }
    }
    free(tmp);
}

static void draw_glyph(const stbtt_fontinfo* info, float sc, int glyph, double ox, double baseline, uint8_t* buf, int w, int h) {
    double fx = floor(ox);
    float shift = (float)(ox - fx);
    int ix0, iy0, ix1, iy1;
    stbtt_GetGlyphBitmapBoxSubpixel(info, glyph, sc, sc, shift, 0, &ix0, &iy0, &ix1, &iy1);
    int gw = ix1 - ix0, gh = iy1 - iy0;
    if (gw <= 0 || gh <= 0) return;
    uint8_t* g = xcalloc((size_t)gw * (size_t)gh, 1);
    stbtt_MakeGlyphBitmapSubpixel(info, g, gw, gh, gw, sc, sc, shift, 0, glyph);
    int bx = (int)fx + ix0;
    int by = (int)floor(baseline) + iy0;
    for (int y = 0; y < gh; y++) {
        int ty = by + y;
        if (ty < 0 || ty >= h) continue;
        for (int x = 0; x < gw; x++) {
            int tx = bx + x;
            if (tx < 0 || tx >= w) continue;
            uint8_t v = g[y * gw + x];
            if (v > buf[ty * w + tx]) buf[ty * w + tx] = v;
        }
    }
    free(g);
}

static uint8_t muldiv255(int a, int b) {
    int t = a * b + 128;
    return (uint8_t)(((t >> 8) + t) >> 8);
}

static void ps1_atlas(const Image* atlas, Buf* out);

typedef struct {
    stbtt_fontinfo info;
    float sc;
    int upem;
} Face;

static int face_init(Face* face, const uint8_t* ttf) {
    int offset = stbtt_GetFontOffsetForIndex(ttf, 0);
    if (offset < 0 || !stbtt_InitFont(&face->info, ttf, offset)) return 0;
    face->upem = (int)ttUSHORT(face->info.data + face->info.head + 18);
    return face->upem > 0;
}

int font_usable(const uint8_t* ttf, size_t len) {
    if (len < 12) return 0;
    if (memcmp(ttf, "\0\1\0\0", 4) && memcmp(ttf, "OTTO", 4) && memcmp(ttf, "true", 4) && memcmp(ttf, "ttcf", 4)) return 0;
    Face face;
    return face_init(&face, ttf);
}

int font_has_glyph(const uint8_t* ttf, uint32_t codepoint) {
    Face face;
    return face_init(&face, ttf) && stbtt_FindGlyphIndex(&face.info, (int)codepoint) != 0;
}

int font_build(const FontSource* source, int logical_size, const uint32_t* codepoints, int count, Buf* tex, Buf* fnt) {
    const int phases = g_target->font_phases;
    const int page_h = g_target->font_page ? g_target->font_page : g_target->max_tex;
    Face primary, fallback;
    if (!face_init(&primary, source->ttf)) return 0;
    int has_fallback = source->fallback && face_init(&fallback, source->fallback);
    double px_size = logical_size * g_target->tex_scale * source->scale;
    int big = py_round(px_size * SUPER);
    if (big < 1) big = 1;
    primary.sc = stbtt_ScaleForMappingEmToPixels(&primary.info, (float)big);
    if (has_fallback) fallback.sc = stbtt_ScaleForMappingEmToPixels(&fallback.info, (float)big);
    int stroke = py_round(OUTLINE_LOGICAL * g_target->tex_scale * SUPER / 2);
    if (stroke < 1) stroke = 1;
    int asc_u, desc_u, gap_u;
    stbtt_GetFontVMetrics(&primary.info, &asc_u, &desc_u, &gap_u);
    int ascent = (int)ceil((double)asc_u * big / primary.upem);
    int descent = (int)ceil((double)-desc_u * big / primary.upem);
    int pad = stroke + EMBOLDEN + 2;
    int sw_total = stroke + EMBOLDEN;

    uint32_t* cps = xmalloc(sizeof(uint32_t) * (size_t)(count ? count : 1));
    memcpy(cps, codepoints, sizeof(uint32_t) * (size_t)count);
    qsort(cps, (size_t)count, sizeof(uint32_t), cmp_u32);
    int n = 0;
    for (int i = 0; i < count; i++) {
        if (n == 0 || cps[n - 1] != cps[i]) cps[n++] = cps[i];
    }

    int drawn = n > LARGE_ALPHABET ? 1 : phases;
    double* advs = xmalloc(sizeof(double) * (size_t)(n ? n : 1));
    Cell* cells = xcalloc((size_t)(n ? n : 1) * MAX_PHASES, sizeof(Cell));
    int ncell = 0;
    for (int i = 0; i < n; i++) {
        const Face* face = &primary;
        int glyph = stbtt_FindGlyphIndex(&primary.info, (int)cps[i]);
        if (!glyph && has_fallback && stbtt_FindGlyphIndex(&fallback.info, (int)cps[i])) {
            face = &fallback;
            glyph = stbtt_FindGlyphIndex(&fallback.info, (int)cps[i]);
        }
        const stbtt_fontinfo* info = &face->info;
        float sc = face->sc;
        int aw, lsb;
        stbtt_GetGlyphHMetrics(info, glyph, &aw, &lsb);
        double adv = nearbyint((double)aw * big * 64.0 / face->upem) / 64.0;
        advs[i] = adv / SUPER / g_target->tex_scale;
        int ix0, iy0, ix1, iy1;
        int x0 = 0, x1 = py_round(adv), y0 = ascent, y1 = ascent;
        if (!stbtt_IsGlyphEmpty(info, glyph)) {
            stbtt_GetGlyphBitmapBox(info, glyph, sc, sc, &ix0, &iy0, &ix1, &iy1);
            if (ix1 > ix0 && iy1 > iy0) {
                if (ix0 < x0) x0 = ix0;
                if (ix1 > x1) x1 = ix1;
                if (ascent + iy0 < y0) y0 = ascent + iy0;
                if (ascent + iy1 > y1) y1 = ascent + iy1;
            }
        }
        x0 -= sw_total;
        y0 -= sw_total;
        x1 += sw_total;
        y1 += sw_total;
        if (x1 <= x0 || y1 <= y0) continue;
        int xs = floor_div(x0 - pad, SUPER) * SUPER;
        int ys = floor_div(y0 - pad, SUPER) * SUPER;
        for (int phase = 0; phase < drawn; phase++) {
            double shift = phase * (double)SUPER / drawn;
            int w = x1 + pad + SUPER - xs, h = y1 + pad - ys;
            w = (w + SUPER - 1) / SUPER * SUPER;
            h = (h + SUPER - 1) / SUPER * SUPER;
            uint8_t* cov = xcalloc((size_t)w * (size_t)h, 1);
            draw_glyph(info, sc, glyph, -xs + shift, -ys + ascent, cov, w, h);
            uint8_t* fill = xmalloc((size_t)w * (size_t)h);
            uint8_t* outl = xmalloc((size_t)w * (size_t)h);
            dilate(cov, fill, w, h, EMBOLDEN);
            dilate(cov, outl, w, h, stroke + EMBOLDEN);
            int sw = w / SUPER, sh = h / SUPER;
            uint8_t* fs = xmalloc((size_t)sw * (size_t)sh);
            uint8_t* os = xmalloc((size_t)sw * (size_t)sh);
            box_down(fill, w, h, fs);
            box_down(outl, w, h, os);
            Cell* c = &cells[ncell];
            c->cp = cps[i];
            c->phase = phase;
            c->w = sw;
            c->h = sh;
            c->ox = xs / SUPER;
            c->oy = ys / SUPER;
            c->order = ncell;
            c->px = xmalloc((size_t)sw * (size_t)sh * 4);
            for (int k = 0; k < sw * sh; k++) {
                int f = fs[k];
                int o = os[k] * OUTLINE_ALPHA / 255;
                int a = f + o * (255 - f) / 255;
                uint8_t pm = muldiv255(f, a);
                c->px[k * 4 + 0] = pm;
                c->px[k * 4 + 1] = pm;
                c->px[k * 4 + 2] = pm;
                c->px[k * 4 + 3] = (uint8_t)a;
            }
            ncell++;
            free(cov);
            free(fill);
            free(outl);
            free(fs);
            free(os);
        }
    }

    Cell** order = xmalloc(sizeof(Cell*) * (size_t)(ncell ? ncell : 1));
    for (int i = 0; i < ncell; i++) order[i] = &cells[i];
    qsort(order, (size_t)ncell, sizeof(Cell*), cmp_cell);
    int x = 0, y = 0, row_h = 0;
    for (int i = 0; i < ncell; i++) {
        Cell* c = order[i];
        if (x + c->w > g_target->font_atlas_w) {
            x = 0;
            y += row_h + 1;
            row_h = 0;
        }
        if (page_h && y % page_h + c->h > page_h) {
            x = 0;
            y = (y / page_h + 1) * page_h;
            row_h = 0;
        }
        c->ax = x;
        c->ay = y;
        x += c->w + 1;
        if (c->h > row_h) row_h = c->h;
    }
    int atlas_h = y + row_h + 1;
    Image* atlas = img_new(g_target->font_atlas_w, atlas_h);
    memset(atlas->px, 0, (size_t)g_target->font_atlas_w * (size_t)atlas_h * 4);
    for (int i = 0; i < ncell; i++) {
        Cell* c = &cells[i];
        for (int yy = 0; yy < c->h; yy++) {
            memcpy(atlas->px + ((size_t)(c->ay + yy) * g_target->font_atlas_w + (size_t)c->ax) * 4, c->px + (size_t)yy * (size_t)c->w * 4, (size_t)c->w * 4);
        }
    }

    Node* meta = node_obj();
    node_set(meta, "size", node_num(logical_size));
    node_set(meta, "px", node_num(px_size));
    node_set(meta, "phases", node_num(phases));
    node_set(meta, "ascent", node_num((double)ascent / SUPER / g_target->tex_scale));
    node_set(meta, "descent", node_num((double)descent / SUPER / g_target->tex_scale));
    Node* glyphs = node_obj();
    int ci = 0;
    for (int i = 0; i < n; i++) {
        Node* g = node_arr();
        node_push(g, node_num(advs[i]));
        const Cell* c = NULL;
        for (int ph = 0; ph < phases; ph++) {
            Node* q = node_arr();
            if (ph < drawn) c = (ci < ncell && cells[ci].cp == cps[i] && cells[ci].phase == ph) ? &cells[ci++] : NULL;
            if (c) {
                node_push(q, node_num(c->ax));
                node_push(q, node_num(c->ay));
                node_push(q, node_num(c->w));
                node_push(q, node_num(c->h));
                node_push(q, node_num(c->ox));
                node_push(q, node_num(c->oy));
            } else {
                for (int k = 0; k < 6; k++) node_push(q, node_num(0));
            }
            node_push(g, q);
        }
        char key[16];
        snprintf(key, sizeof(key), "%u", (unsigned)cps[i]);
        node_set(glyphs, key, g);
    }
    node_set(meta, "glyphs", glyphs);
    vbin_dump(meta, fnt);
    node_free(meta);

    int ok = 1;
    if (g_target->layout == TEX_PSX) ps1_atlas(atlas, tex);
    else ok = tex_encode(atlas, g_target->font_atlas_w, atlas_h, tex);
    img_free(atlas);
    for (int i = 0; i < ncell; i++) free(cells[i].px);
    free(cells);
    free(order);
    free(advs);
    free(cps);
    return ok;
}

static int font_level(const uint8_t* px) {
    int a = px[3], pm = px[0];
    if (a < 64) return 0;
    if (a < 192) {
        int g = pm * 2 > 255 ? 255 : pm * 2;
        return 1 + (g * 6 + 127) / 255;
    }
    int g = pm * 255 / a;
    return 8 + (g * 7 + 127) / 255;
}

static uint16_t gray15(int level, int levels, int stp) {
    int v = (level * 31 + levels / 2) / levels;
    if (!stp && !v) v = 1;
    return (uint16_t)((stp ? 0x8000 : 0) | v | v << 5 | v << 10);
}

static void ps1_atlas(const Image* atlas, Buf* out) {
    int w = atlas->w, h = atlas->h, page = g_target->font_page;
    int pages = (h + page - 1) / page, words = (w + 3) / 4;
    buf_put(out, "PTEX", 4);
    buf_u8(out, 0);
    buf_u8(out, 3);
    buf_u16(out, (uint16_t)pages);
    buf_u16(out, (uint16_t)w);
    buf_u16(out, (uint16_t)h);
    buf_u16(out, 0);
    buf_u16(out, 0);
    buf_u16(out, (uint16_t)w);
    buf_u16(out, (uint16_t)h);
    buf_u16(out, (uint16_t)w);
    buf_u16(out, (uint16_t)h);
    buf_u16(out, 0);
    for (int k = 1; k < 8; k++) buf_u16(out, gray15(k - 1, 6, 1));
    for (int k = 8; k < 16; k++) buf_u16(out, gray15(k - 8, 7, 0));
    for (int p = 0; p < pages; p++) {
        int rows = h - p * page < page ? h - p * page : page;
        buf_u16(out, 0);
        buf_u16(out, (uint16_t)(p * page));
        buf_u16(out, (uint16_t)w);
        buf_u16(out, (uint16_t)rows);
    }
    for (int p = 0; p < pages; p++) {
        int rows = h - p * page < page ? h - p * page : page;
        for (int y = p * page; y < p * page + rows; y++) {
            for (int i = 0; i < words; i++) {
                uint16_t v = 0;
                for (int t = 0; t < 4 && i * 4 + t < w; t++) v |= (uint16_t)(font_level(atlas->px + ((size_t)y * w + (size_t)(i * 4 + t)) * 4) << (t * 4));
                buf_u16(out, v);
            }
        }
        if ((words * rows) & 1) buf_u16(out, 0);
    }
}
