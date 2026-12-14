#pragma once
#include "five.h"
/* Raw panel report and active area, platform independent. */
typedef struct {unsigned id;int x,y;unsigned force;} FiveTouchRaw;
typedef struct {int min_x,min_y,max_x,max_y,min_force,max_force;} FiveTouchArea;
/* Builds this frame's panel from raw reports and the previous frame's panel:
 * maps to 960x544, normalizes force, marks BEGAN/HELD, and appends ENDED for
 * fingers that were down last frame and are gone now (while room remains). */
void five_touch_update(FiveTouchPanel *panel,const FiveTouchArea *area,const FiveTouchRaw *raw,unsigned count);
