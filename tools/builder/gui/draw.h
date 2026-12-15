#ifndef TB_GUI_DRAW_H
#define TB_GUI_DRAW_H

#include <SDL3/SDL.h>

#define VIEW_W 1280
#define VIEW_H 720

typedef struct {
    float r, g, b, a;
} Ink;

typedef struct {
    float x, y, w, h;
} Box;

typedef enum { ALIGN_LEFT, ALIGN_CENTER, ALIGN_RIGHT } Align;

int draw_init(SDL_Renderer* r);
void draw_quit(void);
void draw_begin(void);
void draw_end(void);
SDL_FPoint draw_to_view(float x, float y);
float draw_scale(void);
void draw_group(float alpha, float dx, float dy);

Ink rgb(uint32_t hex, float alpha);
Ink ink_fade(Ink c, float alpha);
Ink ink_mix(Ink a, Ink b, float t);

void draw_rect(Box b, Ink c);
void draw_line(float x0, float y0, float x1, float y1, float width, Ink c);
void draw_frame(Box b, float width, Ink c);
void draw_shade(Box b, Ink top_left, Ink top_right, Ink bottom_left, Ink bottom_right);
void draw_screen(Ink c);
void draw_lamp(float x, float y, float rx, float ry, Ink c);

SDL_Texture* draw_texture(const uint8_t* rgba, int w, int h);
SDL_Texture* draw_png(const unsigned char* data, size_t size);
void draw_image(SDL_Texture* t, const Box* src, Box dst, float alpha);
void draw_fit(SDL_Texture* t, Box area, float alpha);
void draw_cover(SDL_Texture* t, float zoom, float alpha);
void draw_nine(SDL_Texture* t, Box src, float side, float top, float bottom, float edge, Box dst, float alpha, float light);

float text_width(const char* s, float size);
void text_draw(const char* s, float x, float y, float size, Ink c, Align align);
void text_glow(const char* s, float x, float y, float size, Ink c, Align align);
int text_wrap(const char* s, float size, float width, char* out, size_t out_len);
void text_block(const char* s, const uint8_t* tint, const Ink* inks, float x, float y, float size, float line, Align align, int glyphs);
int text_length(const char* s);
void text_fit(const char* s, float size, float width, int keep_end, char* out, size_t out_len);

float clamp01(float t);
float ease_out(float t);
float ease_back(float t);

#endif
