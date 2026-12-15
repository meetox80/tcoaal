#ifndef TB_GUI_LOOK_H
#define TB_GUI_LOOK_H

#include "draw.h"
#include "game.h"
#include "image.h"

typedef enum { PIC_TITLE, PIC_STRIP, PIC_TAPE, PIC_SKIN, PIC_BALLOON, PIC_ASHLEY, PIC_ANDREW, PIC_COUNT } Pic;
typedef enum { ASHLEY, ANDREW } Person;
typedef enum { BALLOON_SURPRISE = 0, BALLOON_ANGRY = 6, BALLOON_ANDREW_HEART = 8, BALLOON_ASHLEY_HEART = 9 } Balloon;
typedef enum { SND_CURSOR, SND_OK, SND_CANCEL, SND_DONE, SND_COUNT } Sound;

typedef struct {
    Game game;
    Image* pics[PIC_COUNT];
    SDL_Texture* tex[PIC_COUNT];
    int walker[2];
    char title_name[64];
    Ink inks[32];
    Node* lines;
    Node* labels;
    Node* language;
    Buf sounds[SND_COUNT];
    Buf music;
} Look;

Look* look_load(const char* dir);
void look_show(Look* l);
void look_free(Look* l);
SDL_Texture* look_face(Look* l, const char* name);
SDL_Texture* look_mod_title(Look* l, const char* mod_dir);
int look_line(const Look* l, const char* key, int tint, char* out, uint8_t* tints, size_t cap);
const char* look_name(const Look* l, Person who, char* out, size_t cap);

#endif
