#ifndef TB_GUI_TALK_H
#define TB_GUI_TALK_H

#include "look.h"

typedef enum { TALK_WELCOME, TALK_IMPORTED, TALK_DONE, TALK_FAILED, TALK_ASHLEY, TALK_ANDREW } Talk;

void talk_start(Look* l, Talk which, double now);
int talk_open(void);
int talk_draw(double now);
void talk_next(double now);
void talk_stop(void);

#endif
