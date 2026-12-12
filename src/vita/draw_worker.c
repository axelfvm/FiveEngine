#include "internal/visibility.h"
#include <psp2/kernel/threadmgr.h>
#include <psp2/kernel/cpu.h>
#include <stdatomic.h>
#include <stdlib.h>

struct FiveDrawWorker {
    FiveDrawList main,other;
    SceUID thread,wake,done;
    atomic_int stop;
    int active;
};
static int prepare(SceSize size,void *args){
    FiveDrawWorker *w=*(FiveDrawWorker **)args;
    for(;;){
        if(sceKernelWaitSema(w->wake,1,NULL)<0||atomic_load(&w->stop))break;
        five_draw_partition(&w->other,1,2);
        sceKernelSignalSema(w->done,1);
    }
    return 0;
}
FiveDrawWorker *five_draw_worker_create(void){
    FiveDrawWorker *w=calloc(1,sizeof *w);
    if(!w)return NULL;
    atomic_init(&w->stop,0);
    w->wake=sceKernelCreateSema("FiveDrawWake",0,0,1,NULL);
    w->done=sceKernelCreateSema("FiveDrawDone",0,0,1,NULL);
    if(w->wake<0||w->done<0)goto fail;
    w->thread=sceKernelCreateThread("FiveDraw",prepare,0x10000100,32768,0,SCE_KERNEL_CPU_MASK_USER_2,NULL);
    if(w->thread<0)goto fail;
    if(sceKernelStartThread(w->thread,sizeof w,&w)<0){sceKernelDeleteThread(w->thread);goto fail;}
    return w;
fail:
    if(w->wake>=0)sceKernelDeleteSema(w->wake);
    if(w->done>=0)sceKernelDeleteSema(w->done);
    free(w);return NULL;
}
int five_draw_worker_begin(FiveDrawWorker *w,const FiveWorld *world,const FiveMat4 *vp,FiveVec3 eye,
                           const FiveBounds *blocks,unsigned count){
    if(!w||w->active||!world||!vp||(!blocks&&count)||count>FIVE_WORLD_CAPACITY)return 0;
    FiveDrawList *a=&w->main,*b=&w->other;
    a->world=b->world=world;a->vp=b->vp=*vp;a->eye=b->eye=eye;
    a->blockers=b->blockers=blocks;a->blocker_count=b->blocker_count=count;
    if(sceKernelSignalSema(w->wake,1)<0)return 0;
    w->active=1;five_draw_partition(a,0,2);return 1;
}
const FiveDrawList *five_draw_worker_finish(FiveDrawWorker *w){
    if(!w||!w->active||sceKernelWaitSema(w->done,1,NULL)<0)return NULL;
    w->active=0;five_draw_merge(&w->main,&w->other);return &w->main;
}
void five_draw_worker_destroy(FiveDrawWorker *w){
    if(!w)return;
    if(w->active)five_draw_worker_finish(w);
    atomic_store(&w->stop,1);sceKernelSignalSema(w->wake,1);
    sceKernelWaitThreadEnd(w->thread,NULL,NULL);sceKernelDeleteThread(w->thread);
    sceKernelDeleteSema(w->wake);sceKernelDeleteSema(w->done);free(w);
}
