#include "pads.h"

#include <math.h>
#include <stdlib.h>

#include "image.h"

#define PAD(sym)                      \
    extern const unsigned char sym[]; \
    extern const size_t sym##_size;
PAD(embedded_pad_psp)
PAD(embedded_pad_vita)
PAD(embedded_pad_3ds)
PAD(embedded_pad_wii)
PAD(embedded_pad_wiiu)
PAD(embedded_pad_ps2)
PAD(embedded_pad_ps3)
PAD(embedded_pad_xbox360)

typedef struct {
    Image* src;
    SDL_Texture* tex;
    int w;
} Pad;

static Pad g_pads[TARGET_COUNT];

void pads_open(void) {
    const struct {
        TargetId id;
        const unsigned char* data;
        size_t size;
    } art[] = {{TARGET_PSP, embedded_pad_psp, embedded_pad_psp_size},     {TARGET_VITA, embedded_pad_vita, embedded_pad_vita_size},
               {TARGET_3DS, embedded_pad_3ds, embedded_pad_3ds_size},     {TARGET_WII, embedded_pad_wii, embedded_pad_wii_size},
               {TARGET_WIIU, embedded_pad_wiiu, embedded_pad_wiiu_size},  {TARGET_PS2, embedded_pad_ps2, embedded_pad_ps2_size},
               {TARGET_PS3, embedded_pad_ps3, embedded_pad_ps3_size},     {TARGET_XENON, embedded_pad_xbox360, embedded_pad_xbox360_size}};
    for (size_t i = 0; i < sizeof(art) / sizeof(art[0]); i++) g_pads[art[i].id].src = img_load_png(art[i].data, art[i].size);
}

void pads_close(void) {
    for (int i = 0; i < TARGET_COUNT; i++) {
        SDL_DestroyTexture(g_pads[i].tex);
        if (g_pads[i].src) img_free(g_pads[i].src);
        g_pads[i] = (Pad){0};
    }
}

static void straighten(Image* img) {
    size_t n = (size_t)img->w * (size_t)img->h;
    for (size_t i = 0; i < n; i++) {
        uint8_t* p = img->px + i * 4;
        if (!p[3] || p[3] == 255) continue;
        for (int c = 0; c < 3; c++) {
            unsigned v = ((unsigned)p[c] * 255 + p[3] / 2) / p[3];
            p[c] = (uint8_t)(v > 255 ? 255 : v);
        }
    }
}

static SDL_Texture* sized(Image* src, int w, int h) {
    Image* work = img_clone(src);
    img_premultiply(work);
    Image* small = img_resize(work, w, h, FILTER_LANCZOS);
    img_free(work);
    straighten(small);
    SDL_Texture* t = draw_texture(small->px, small->w, small->h);
    img_free(small);
    return t;
}

SDL_Texture* pads_get(TargetId id, float max_w, float max_h) {
    Pad* p = &g_pads[id];
    if (!p->src) return NULL;
    float fit = SDL_min(max_w / (float)p->src->w, max_h / (float)p->src->h) * draw_scale() * 1.08f;
    int w = SDL_clamp((int)ceilf((float)p->src->w * fit), 8, p->src->w);
    if (p->tex && (float)p->w >= (float)w * 0.97f && (float)p->w <= (float)w * 1.5f) return p->tex;
    w = SDL_min(p->src->w, (int)ceilf((float)w * 1.1f));
    int h = SDL_max(1, (int)lroundf((float)w * (float)p->src->h / (float)p->src->w));
    SDL_Texture* t = sized(p->src, w, h);
    if (!t) return p->tex;
    SDL_DestroyTexture(p->tex);
    p->tex = t;
    p->w = w;
    return t;
}
