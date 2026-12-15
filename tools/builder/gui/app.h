#ifndef TB_GUI_APP_H
#define TB_GUI_APP_H

#include <SDL3/SDL.h>

int app_open(SDL_Window* win, SDL_Renderer* ren);
void app_event(const SDL_Event* e);
int app_prepare(double now);
void app_shown(double now);
int app_frame(double now);
void app_close(void);

#endif
