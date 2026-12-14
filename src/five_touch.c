#include "internal/touch.h"

static float scale(int v,int lo,int hi,float size){
    if(hi<=lo)return 0;
    float t=(float)(v-lo)/(float)(hi-lo);
    return (t<0?0:t>1?1:t)*size;
}
void five_touch_update(FiveTouchPanel *panel,const FiveTouchArea *area,const FiveTouchRaw *raw,unsigned count){
    if(!panel||!area)return;
    FiveTouch previous[FIVE_TOUCH_POINTS];unsigned before=0;
    for(unsigned i=0;i<panel->count&&i<FIVE_TOUCH_POINTS;i++)
        if(panel->points[i].phase!=FIVE_TOUCH_ENDED)previous[before++]=panel->points[i];
    unsigned n=0;
    for(unsigned i=0;raw&&i<count&&n<FIVE_TOUCH_POINTS;i++){
        FiveTouch *t=panel->points+n++;
        t->x=scale(raw[i].x,area->min_x,area->max_x,960);
        t->y=scale(raw[i].y,area->min_y,area->max_y,544);
        t->force=area->max_force>area->min_force?scale((int)raw[i].force,area->min_force,area->max_force,1):0;
        t->id=raw[i].id;t->phase=FIVE_TOUCH_BEGAN;
        for(unsigned k=0;k<before;k++)if(previous[k].id==raw[i].id){t->phase=FIVE_TOUCH_HELD;break;}
    }
    for(unsigned k=0;k<before&&n<FIVE_TOUCH_POINTS;k++){
        unsigned still=0;
        for(unsigned i=0;raw&&i<count;i++)if(raw[i].id==previous[k].id){still=1;break;}
        if(!still){panel->points[n]=previous[k];panel->points[n].phase=FIVE_TOUCH_ENDED;n++;}
    }
    panel->count=n;
}
