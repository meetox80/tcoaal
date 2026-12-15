#include "gui.h"

#include <SDL3/SDL.h>
#include <stdio.h>

#include "app.h"

#ifdef _WIN32
#include <windows.h>
#endif

#define WINDOW_W 1120
#define WINDOW_H 630

static void leave_console(void) {
#ifdef _WIN32
    DWORD ids[2];
    if (GetConsoleProcessList(ids, 2) == 1) FreeConsole();
#endif
}

int gui_run(void) {
    SDL_SetAppMetadata("The Coffin of Andy and Leyley builder", NULL, "cc.ox80.tcoaal");
    SDL_SetHint(SDL_HINT_QUIT_ON_LAST_WINDOW_CLOSE, "0");
    if (!SDL_Init(SDL_INIT_VIDEO)) {
        fprintf(stderr, "no window: %s\n", SDL_GetError());
        return -1;
    }
    SDL_Window* win = SDL_CreateWindow("The Coffin of Andy and Leyley for consoles", WINDOW_W, WINDOW_H,
                                       SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY | SDL_WINDOW_HIDDEN);
    SDL_Renderer* ren = win ? SDL_CreateRenderer(win, NULL) : NULL;
    if (!ren || !app_open(win, ren)) {
        fprintf(stderr, "no window: %s\n", ren ? "the window could not be set up" : SDL_GetError());
        SDL_DestroyRenderer(ren);
        SDL_DestroyWindow(win);
        SDL_Quit();
        return -1;
    }
    leave_console();
    SDL_SetRenderVSync(ren, 1);
    SDL_SetWindowMinimumSize(win, 800, 450);
    Uint64 deadline = SDL_GetTicks() + 4000;
    while (!app_prepare((double)SDL_GetTicksNS() / 1e6) && SDL_GetTicks() < deadline) SDL_Delay(4);
    SDL_ShowWindow(win);
    app_shown((double)SDL_GetTicksNS() / 1e6);
    int wait;
    while ((wait = app_frame((double)SDL_GetTicksNS() / 1e6)) >= 0) {
        SDL_Event e;
        if (!SDL_WaitEventTimeout(&e, SDL_max(wait, 1))) continue;
        do app_event(&e);
        while (SDL_PollEvent(&e));
    }
    app_close();
    SDL_DestroyRenderer(ren);
    SDL_DestroyWindow(win);
    SDL_Quit();
    return 0;
}
