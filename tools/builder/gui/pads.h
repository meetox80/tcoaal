#ifndef TB_GUI_PADS_H
#define TB_GUI_PADS_H

#include "draw.h"
#include "target.h"

void pads_open(void);
void pads_close(void);
SDL_Texture* pads_get(TargetId id, float max_w, float max_h);

#endif
