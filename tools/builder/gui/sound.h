#ifndef TB_GUI_SOUND_H
#define TB_GUI_SOUND_H

#include "look.h"

void sound_open(const Look* l);
void sound_close(void);
void sound_play(Sound s, float volume);
void sound_effects(int on);
void sound_music(int on);
void sound_tick(void);

#endif
