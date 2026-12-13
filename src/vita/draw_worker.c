#include "internal/visibility.h"
#include "five_jobs.h"
#include <stdlib.h>

/* Three-way visibility preparation on the job system: the calling thread
 * takes slots 0,3,6... while two jobs take 1,4,7... and 2,5,8.... Each part
 * is sorted on its own and the parts are merged linearly. */
enum {PARTS=3};
struct FiveDrawWorker {
    FiveDrawList lists[PARTS];
    FiveJobGroup group;
    int active;
};
static void prepare(void *data,unsigned index){
    FiveDrawWorker *w=data;
    five_draw_partition(&w->lists[index+1],index+1,PARTS);
}
FiveDrawWorker *five_draw_worker_create(void){
    FiveDrawWorker *w=calloc(1,sizeof *w);
    if(!w)return NULL;
    if(!five_jobs_start()){free(w);return NULL;}
    return w;
}
int five_draw_worker_begin(FiveDrawWorker *w,const FiveWorld *world,const FiveMat4 *vp,FiveVec3 eye,
                           const FiveBounds *blocks,unsigned count){
    if(!w||w->active||!world||!vp||(!blocks&&count)||count>FIVE_WORLD_CAPACITY)return 0;
    for(unsigned i=0;i<PARTS;i++){
        FiveDrawList *l=w->lists+i;
        l->world=world;l->vp=*vp;l->eye=eye;l->blockers=blocks;l->blocker_count=count;
    }
    /* A full queue degrades to inline preparation, never to a missing part. */
    if(!five_jobs_submit(&w->group,prepare,w,PARTS-1))for(unsigned i=0;i<PARTS-1;i++)prepare(w,i);
    w->active=1;five_draw_partition(&w->lists[0],0,PARTS);return 1;
}
const FiveDrawList *five_draw_worker_finish(FiveDrawWorker *w){
    if(!w||!w->active)return NULL;
    five_jobs_wait(&w->group);w->active=0;
    for(unsigned i=1;i<PARTS;i++)five_draw_merge(&w->lists[0],&w->lists[i]);
    return &w->lists[0];
}
void five_draw_worker_destroy(FiveDrawWorker *w){
    if(!w)return;
    if(w->active)five_draw_worker_finish(w);
    five_jobs_stop();free(w);
}
