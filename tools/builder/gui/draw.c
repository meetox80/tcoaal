#include "draw.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "stb_image.h"
#include "util.h"

#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#endif
#define STBTT_STATIC
#define STB_TRUETYPE_IMPLEMENTATION
#include "stb_truetype.h"
#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic pop
#endif

#define ATLAS 1024
#define MAX_ATLASES 6
#define MAX_GLYPHS 3000
#define MAX_FONTS 8

extern const unsigned char embedded_font[];
extern const size_t embedded_font_size;

typedef struct {
    uint32_t code;
    int size;
    int atlas;
    float u, v, w, h, ox, oy, advance;
} Glyph;

static SDL_Renderer* g_r;
static float g_scale = 1, g_left, g_top, g_alpha = 1, g_dx, g_dy;
static int g_out_w, g_out_h;
static stbtt_fontinfo g_fonts[MAX_FONTS];
static int g_font_count, g_system_fonts;
static SDL_Texture* g_atlas[MAX_ATLASES];
static int g_atlases, g_pen_x, g_pen_y, g_row_h;
static Glyph g_glyphs[MAX_GLYPHS];
static int g_glyph_count;

float clamp01(float t) { return t < 0 ? 0 : t > 1 ? 1 : t; }

float ease_out(float t) {
    t = 1 - clamp01(t);
    return 1 - t * t * t;
}

float ease_back(float t) {
    t = clamp01(t) - 1;
    return 1 + 2.4f * t * t * t + 1.4f * t * t;
}

Ink rgb(uint32_t hex, float alpha) {
    return (Ink){(float)(hex >> 16 & 255) / 255, (float)(hex >> 8 & 255) / 255, (float)(hex & 255) / 255, alpha};
}

Ink ink_fade(Ink c, float alpha) {
    c.a *= alpha;
    return c;
}

Ink ink_mix(Ink a, Ink b, float t) {
    return (Ink){a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t, a.a + (b.a - a.a) * t};
}

int draw_init(SDL_Renderer* r) {
    g_r = r;
    SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);
    g_font_count = stbtt_InitFont(&g_fonts[0], embedded_font, 0) ? 1 : 0;
    return g_font_count;
}

static void drop_glyphs(void) {
    for (int i = 0; i < g_atlases; i++) SDL_DestroyTexture(g_atlas[i]);
    g_atlases = g_glyph_count = 0;
}

void draw_quit(void) { drop_glyphs(); }

void draw_begin(void) {
    SDL_GetRenderOutputSize(g_r, &g_out_w, &g_out_h);
    float scale = SDL_min((float)g_out_w / VIEW_W, (float)g_out_h / VIEW_H);
    if (scale <= 0) scale = 1;
    if (scale != g_scale || g_glyph_count > MAX_GLYPHS - 400) drop_glyphs();
    g_scale = scale;
    g_left = ((float)g_out_w - VIEW_W * scale) / 2;
    g_top = ((float)g_out_h - VIEW_H * scale) / 2;
    draw_group(1, 0, 0);
    SDL_SetRenderDrawColor(g_r, 11, 8, 7, 255);
    SDL_RenderClear(g_r);
}

void draw_end(void) { SDL_RenderPresent(g_r); }

float draw_scale(void) { return g_scale; }

SDL_FPoint draw_to_view(float x, float y) { return (SDL_FPoint){(x - g_left) / g_scale, (y - g_top) / g_scale}; }

void draw_group(float alpha, float dx, float dy) {
    g_alpha = clamp01(alpha);
    g_dx = dx;
    g_dy = dy;
}

static SDL_FRect place(Box b) {
    return (SDL_FRect){(b.x + g_dx) * g_scale + g_left, (b.y + g_dy) * g_scale + g_top, b.w * g_scale, b.h * g_scale};
}

void draw_rect(Box b, Ink c) {
    SDL_FRect r = place(b);
    SDL_SetRenderDrawColorFloat(g_r, c.r, c.g, c.b, c.a * g_alpha);
    SDL_RenderFillRect(g_r, &r);
}

void draw_line(float x0, float y0, float x1, float y1, float width, Ink c) {
    float dx = x1 - x0, dy = y1 - y0, len = sqrtf(dx * dx + dy * dy);
    if (len < 0.01f) return;
    float nx = -dy / len * width / 2, ny = dx / len * width / 2;
    const float px[4] = {x0 - nx, x0 + nx, x1 - nx, x1 + nx}, py[4] = {y0 - ny, y0 + ny, y1 - ny, y1 + ny};
    SDL_Vertex v[4];
    for (int i = 0; i < 4; i++) {
        SDL_FRect p = place((Box){px[i], py[i], 0, 0});
        v[i] = (SDL_Vertex){{p.x, p.y}, {c.r, c.g, c.b, c.a * g_alpha}, {0, 0}};
    }
    static const int idx[6] = {0, 1, 2, 1, 3, 2};
    SDL_RenderGeometry(g_r, NULL, v, 4, idx, 6);
}

void draw_frame(Box b, float width, Ink c) {
    draw_rect((Box){b.x, b.y, b.w, width}, c);
    draw_rect((Box){b.x, b.y + b.h - width, b.w, width}, c);
    draw_rect((Box){b.x, b.y + width, width, b.h - width * 2}, c);
    draw_rect((Box){b.x + b.w - width, b.y + width, width, b.h - width * 2}, c);
}

static void quad(SDL_FRect r, Ink a, Ink b, Ink c, Ink d) {
    const Ink in[4] = {a, b, c, d};
    SDL_Vertex v[4];
    for (int i = 0; i < 4; i++) {
        v[i].position = (SDL_FPoint){r.x + (i & 1 ? r.w : 0), r.y + (i & 2 ? r.h : 0)};
        v[i].color = (SDL_FColor){in[i].r, in[i].g, in[i].b, in[i].a * g_alpha};
        v[i].tex_coord = (SDL_FPoint){0, 0};
    }
    static const int idx[6] = {0, 1, 2, 1, 3, 2};
    SDL_RenderGeometry(g_r, NULL, v, 4, idx, 6);
}

void draw_shade(Box b, Ink top_left, Ink top_right, Ink bottom_left, Ink bottom_right) { quad(place(b), top_left, top_right, bottom_left, bottom_right); }

void draw_screen(Ink c) { quad((SDL_FRect){0, 0, (float)g_out_w, (float)g_out_h}, c, c, c, c); }

void draw_lamp(float x, float y, float rx, float ry, Ink c) {
    enum { RINGS = 12, SPOKES = 48 };
    static SDL_Vertex v[(RINGS + 1) * SPOKES];
    static int idx[RINGS * SPOKES * 6];
    int n = 0;
    for (int r = 0; r <= RINGS; r++) {
        float t = (float)r / RINGS, fade = (1 - t) * (1 - t) * (1 + 2 * t);
        for (int s = 0; s < SPOKES; s++) {
            float a = (float)s * 6.2831853f / SPOKES;
            SDL_FRect p = place((Box){x + cosf(a) * rx * t, y + sinf(a) * ry * t, 0, 0});
            v[r * SPOKES + s] = (SDL_Vertex){{p.x, p.y}, {c.r, c.g, c.b, c.a * fade * g_alpha}, {0, 0}};
            if (r == RINGS) continue;
            int i = r * SPOKES + s, j = r * SPOKES + (s + 1) % SPOKES;
            const int face[6] = {i, j, i + SPOKES, j, j + SPOKES, i + SPOKES};
            for (int k = 0; k < 6; k++) idx[n++] = face[k];
        }
    }
    SDL_RenderGeometry(g_r, NULL, v, (RINGS + 1) * SPOKES, idx, n);
}

SDL_Texture* draw_texture(const uint8_t* rgba, int w, int h) {
    SDL_Texture* t = SDL_CreateTexture(g_r, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STATIC, w, h);
    if (!t) return NULL;
    SDL_UpdateTexture(t, NULL, rgba, w * 4);
    SDL_SetTextureBlendMode(t, SDL_BLENDMODE_BLEND);
    SDL_SetTextureScaleMode(t, SDL_SCALEMODE_LINEAR);
    return t;
}

SDL_Texture* draw_png(const unsigned char* data, size_t size) {
    int w, h, comp;
    unsigned char* px = stbi_load_from_memory(data, (int)size, &w, &h, &comp, 4);
    if (!px) return NULL;
    SDL_Texture* t = draw_texture(px, w, h);
    stbi_image_free(px);
    return t;
}

void draw_image(SDL_Texture* t, const Box* src, Box dst, float alpha) {
    if (!t) return;
    SDL_FRect d = place(dst), s;
    if (src) s = (SDL_FRect){src->x, src->y, src->w, src->h};
    SDL_SetTextureColorModFloat(t, 1, 1, 1);
    SDL_SetTextureAlphaModFloat(t, alpha * g_alpha);
    SDL_RenderTexture(g_r, t, src ? &s : NULL, &d);
}

void draw_fit(SDL_Texture* t, Box area, float alpha) {
    float w, h;
    if (!t || !SDL_GetTextureSize(t, &w, &h)) return;
    float k = SDL_min(area.w / w, area.h / h);
    draw_image(t, NULL, (Box){area.x + (area.w - w * k) / 2, area.y + (area.h - h * k) / 2, w * k, h * k}, alpha);
}

void draw_cover(SDL_Texture* t, float zoom, float alpha) {
    float w, h;
    if (!t || !SDL_GetTextureSize(t, &w, &h)) return;
    float k = g_scale * VIEW_W / w * zoom;
    SDL_FRect d = {((float)g_out_w - w * k) / 2, ((float)g_out_h - h * k) / 2, w * k, h * k};
    SDL_SetTextureColorModFloat(t, 1, 1, 1);
    SDL_SetTextureAlphaModFloat(t, alpha * g_alpha);
    SDL_RenderTexture(g_r, t, NULL, &d);
}

void draw_nine(SDL_Texture* t, Box src, float side, float top, float bottom, float edge, Box dst, float alpha, float light) {
    if (!t) return;
    SDL_FRect d = place(dst);
    float x0 = roundf(d.x), y0 = roundf(d.y), x1 = roundf(d.x + d.w), y1 = roundf(d.y + d.h);
    float cs = SDL_min(roundf(edge * g_scale), floorf((x1 - x0) / 2));
    float ct = roundf(top * g_scale), cb = roundf(bottom * g_scale);
    if (ct + cb > y1 - y0) ct = cb = floorf((y1 - y0) / 2);
    const float dx[4] = {x0, x0 + cs, x1 - cs, x1}, dy[4] = {y0, y0 + ct, y1 - cb, y1};
    const float sx[4] = {src.x, src.x + side, src.x + src.w - side, src.x + src.w}, sy[4] = {src.y, src.y + top, src.y + src.h - bottom, src.y + src.h};
    SDL_SetTextureColorModFloat(t, light, light, light);
    SDL_SetTextureAlphaModFloat(t, alpha * g_alpha);
    for (int r = 0; r < 3; r++) {
        for (int c = 0; c < 3; c++) {
            SDL_FRect from = {sx[c], sy[r], sx[c + 1] - sx[c], sy[r + 1] - sy[r]}, to = {dx[c], dy[r], dx[c + 1] - dx[c], dy[r + 1] - dy[r]};
            if (to.w > 0 && to.h > 0) SDL_RenderTexture(g_r, t, &from, &to);
        }
    }
}

static void add_system_fonts(void) {
    static const char* const PATHS[] = {
#ifdef _WIN32
        "C:/Windows/Fonts/segoeui.ttf", "C:/Windows/Fonts/msyh.ttc", "C:/Windows/Fonts/YuGothM.ttc", "C:/Windows/Fonts/msgothic.ttc", "C:/Windows/Fonts/malgun.ttf",
#elif defined(__APPLE__)
        "/System/Library/Fonts/Supplemental/Arial Unicode.ttf", "/Library/Fonts/Arial Unicode.ttf", "/System/Library/Fonts/Supplemental/AppleGothic.ttf",
#else
        "/usr/share/fonts/TTF/DejaVuSerif.ttf", "/usr/share/fonts/truetype/dejavu/DejaVuSerif.ttf", "/usr/share/fonts/dejavu-serif-fonts/DejaVuSerif.ttf",
        "/usr/share/fonts/noto/NotoSerif-Regular.ttf", "/usr/share/fonts/truetype/noto/NotoSerif-Regular.ttf", "/usr/share/fonts/truetype/noto/NotoSans-Regular.ttf",
        "/usr/share/fonts/noto-cjk/NotoSerifCJK-Regular.ttc", "/usr/share/fonts/noto-cjk/NotoSansCJK-Regular.ttc",
        "/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc", "/usr/share/fonts/google-noto-sans-cjk-fonts/NotoSansCJK-Regular.ttc",
        "/usr/share/fonts/truetype/droid/DroidSansFallbackFull.ttf",
#endif
    };
    g_system_fonts = 1;
    for (size_t i = 0; i < SDL_arraysize(PATHS) && g_font_count < MAX_FONTS; i++) {
        Buf b = {0};
        if (!file_read(PATHS[i], &b)) continue;
        int at = b.len > 12 ? stbtt_GetFontOffsetForIndex(b.data, 0) : -1;
        if (at >= 0 && stbtt_InitFont(&g_fonts[g_font_count], b.data, at)) g_font_count++;
        else buf_free(&b);
    }
}

static const stbtt_fontinfo* font_for(uint32_t code, int* index) {
    for (int i = 0;; i++) {
        if (i == g_font_count) {
            if (g_system_fonts || code < 0x80) break;
            add_system_fonts();
            if (i == g_font_count) break;
        }
        *index = stbtt_FindGlyphIndex(&g_fonts[i], (int)code);
        if (*index) return &g_fonts[i];
    }
    *index = 0;
    return &g_fonts[0];
}

static int new_atlas(void) {
    if (g_atlases == MAX_ATLASES) drop_glyphs();
    SDL_Texture* t = SDL_CreateTexture(g_r, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STATIC, ATLAS, ATLAS);
    if (!t) return 0;
    SDL_SetTextureBlendMode(t, SDL_BLENDMODE_BLEND);
    SDL_SetTextureScaleMode(t, SDL_SCALEMODE_LINEAR);
    g_atlas[g_atlases++] = t;
    g_pen_x = g_pen_y = 1;
    g_row_h = 0;
    return 1;
}

static int bake(const stbtt_fontinfo* f, int index, float s, int w, int h) {
    if (!g_atlases && !new_atlas()) return 0;
    if (g_pen_x + w + 1 > ATLAS) {
        g_pen_x = 1;
        g_pen_y += g_row_h + 1;
        g_row_h = 0;
    }
    if (g_pen_y + h + 1 > ATLAS && !new_atlas()) return 0;
    uint8_t* a = xmalloc((size_t)w * (size_t)h);
    uint8_t* px = xmalloc((size_t)w * (size_t)h * 4);
    stbtt_MakeGlyphBitmap(f, a, w, h, w, s, s, index);
    for (int i = 0; i < w * h; i++) {
        px[i * 4] = px[i * 4 + 1] = px[i * 4 + 2] = 255;
        px[i * 4 + 3] = a[i];
    }
    SDL_Rect dst = {g_pen_x, g_pen_y, w, h};
    SDL_UpdateTexture(g_atlas[g_atlases - 1], &dst, px, w * 4);
    free(a);
    free(px);
    return 1;
}

static const Glyph* glyph(uint32_t code, float size) {
    int px = (int)lroundf(size * g_scale);
    for (int i = 0; i < g_glyph_count; i++) {
        if (g_glyphs[i].code == code && g_glyphs[i].size == px) return &g_glyphs[i];
    }
    if (g_glyph_count == MAX_GLYPHS) drop_glyphs();
    int index, adv, lsb, x0, y0, x1, y1;
    const stbtt_fontinfo* f = font_for(code, &index);
    float s = stbtt_ScaleForMappingEmToPixels(f, (float)px);
    stbtt_GetGlyphHMetrics(f, index, &adv, &lsb);
    stbtt_GetGlyphBitmapBox(f, index, s, s, &x0, &y0, &x1, &y1);
    int w = x1 - x0, h = y1 - y0;
    if (w <= 0 || h <= 0 || w > ATLAS - 2 || h > ATLAS - 2 || !bake(f, index, s, w, h)) w = h = 0;
    Glyph* g = &g_glyphs[g_glyph_count++];
    *g = (Glyph){code, px, g_atlases - 1, (float)g_pen_x, (float)g_pen_y, (float)w, (float)h, (float)x0, (float)y0, (float)adv * s};
    g_pen_x += w + 1;
    g_row_h = SDL_max(g_row_h, h);
    return g;
}

static uint32_t next_code(const char** s) { return **s ? SDL_StepUTF8(s, NULL) : 0; }

float text_width(const char* s, float size) {
    float w = 0;
    uint32_t c;
    while ((c = next_code(&s))) w += glyph(c, size)->advance;
    return w / g_scale;
}

static void run(const char* s, const char* end, const uint8_t* tint, const Ink* inks, float x, float y, float size, int* glyphs) {
    SDL_FRect at = place((Box){x, y, 0, 0});
    float px = roundf(at.x), py = roundf(at.y);
    const char* start = s;
    while (s < end) {
        if (glyphs && (*glyphs)-- <= 0) return;
        Ink c = inks[tint ? tint[s - start] : 0];
        const Glyph* g = glyph(next_code(&s), size);
        if (g->w > 0) {
            SDL_FRect src = {g->u, g->v, g->w, g->h}, dst = {px + g->ox, py + g->oy, g->w, g->h};
            dst.x = roundf(dst.x);
            SDL_Texture* t = g_atlas[g->atlas];
            SDL_SetTextureColorModFloat(t, c.r, c.g, c.b);
            SDL_SetTextureAlphaModFloat(t, c.a * g_alpha);
            SDL_RenderTexture(g_r, t, &src, &dst);
        }
        px += g->advance;
    }
}

static float aligned(const char* s, float x, float size, Align align) {
    return align == ALIGN_LEFT ? x : x - text_width(s, size) * (align == ALIGN_CENTER ? 0.5f : 1.0f);
}

void text_draw(const char* s, float x, float y, float size, Ink c, Align align) { run(s, s + strlen(s), NULL, &c, aligned(s, x, size, align), y, size, NULL); }

void text_glow(const char* s, float x, float y, float size, Ink c, Align align) {
    static const float OFF[8][2] = {{-2, 0}, {2, 0}, {0, -2}, {0, 2}, {-1.4f, -1.4f}, {1.4f, -1.4f}, {-1.4f, 1.4f}, {1.4f, 1.4f}};
    Ink shadow = rgb(0, c.a * 0.45f);
    x = aligned(s, x, size, align);
    for (int i = 0; i < 8; i++) run(s, s + strlen(s), NULL, &shadow, x + OFF[i][0], y + OFF[i][1], size, NULL);
    run(s, s + strlen(s), NULL, &c, x, y, size, NULL);
}

int text_length(const char* s) {
    int n = 0;
    while (next_code(&s)) n++;
    return n;
}

int text_wrap(const char* s, float size, float width, char* out, size_t out_len) {
    size_t n = 0, brk = 0;
    int lines = 1, replace = 0;
    float x = 0, after = 0;
    while (*s && n + 6 < out_len) {
        const char* from = s;
        uint32_t c = next_code(&s);
        size_t len = (size_t)(s - from);
        if (c == '\n') {
            out[n++] = '\n';
            lines++;
            x = 0;
            brk = 0;
            continue;
        }
        float w = glyph(c, size)->advance / g_scale;
        memcpy(out + n, from, len);
        n += len;
        x += w;
        if (c == ' ' || c == '/' || c == '\\') {
            brk = n;
            replace = c == ' ';
            after = x;
        } else if (x > width) {
            if (brk) {
                if (replace) {
                    out[brk - 1] = '\n';
                } else {
                    memmove(out + brk + 1, out + brk, n - brk);
                    out[brk] = '\n';
                    n++;
                }
                x -= after;
            } else {
                memmove(out + n - len + 1, out + n - len, len);
                out[n - len] = '\n';
                n++;
                x = w;
            }
            brk = 0;
            lines++;
        }
    }
    out[n] = 0;
    return lines;
}

void text_block(const char* s, const uint8_t* tint, const Ink* inks, float x, float y, float size, float line, Align align, int glyphs) {
    const char* start = s;
    while (*s && glyphs > 0) {
        const char* end = strchr(s, '\n');
        if (!end) end = s + strlen(s);
        char row[512];
        size_t len = SDL_min((size_t)(end - s), sizeof(row) - 1);
        memcpy(row, s, len);
        row[len] = 0;
        run(row, row + len, tint ? tint + (s - start) : NULL, inks, aligned(row, x, size, align), y, size, &glyphs);
        y += line;
        s = *end ? end + 1 : end;
    }
}

void text_fit(const char* s, float size, float width, int keep_end, char* out, size_t out_len) {
    SDL_strlcpy(out, s, out_len);
    if (text_width(out, size) <= width) return;
    float room = width - text_width("...", size);
    if (keep_end) {
        const char* tail = s;
        while (*tail && text_width(tail, size) > room) next_code(&tail);
        SDL_snprintf(out, out_len, "...%s", tail);
        return;
    }
    const char* end = s;
    float w = 0;
    while (*end) {
        const char* at = end;
        w += glyph(next_code(&end), size)->advance / g_scale;
        if (w <= room) continue;
        end = at;
        break;
    }
    SDL_snprintf(out, out_len, "%.*s...", (int)(end - s), s);
}
