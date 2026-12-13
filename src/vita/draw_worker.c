#include "internal/visibility.h"
#include "internal/cores.h"
#include <psp2/kernel/threadmgr.h>
#include <psp2/kernel/cpu.h>
#include <stdatomic.h>
#include <stdlib.h>

/* Three-way visibility preparation: the presenting thread takes slots
 * 0,3,6..., and two helpers pinned to user cores 1 and 2 take 1,4,7... and
 * 2,5,8.... Partitions are sorted independently and merged linearly. */
enum {HELPERS=2,PARTS=HELPERS+1};
typedef struct {
    struct FiveDrawWorker *owner;
    FiveDrawList list;
    SceUID thread,wake,done;
    unsigned index;
} Helper;
struct FiveDrawWorker {
    FiveDrawList main;
    Helper helpers[HELPERS];
    atomic_int stop;
    int active;
};
static atomic_uint core_masks[FIVE_CORE_ROLES];
void five_cores_note(unsigned role){
    int cpu=sceKernelGetCpuId();
    if(role<FIVE_CORE_ROLES&&cpu>=0&&cpu<32)atomic_fetch_or(core_masks+role,1u<<cpu);
}
unsigned five_cores_take(unsigned role){return role<FIVE_CORE_ROLES?atomic_exchange(core_masks+role,0):0;}
static int prepare(SceSize size,void *args){
    (void)size;
    Helper *h=*(Helper **)args;
    for(;;){
        if(sceKernelWaitSema(h->wake,1,NULL)<0||atomic_load(&h->owner->stop))break;
        five_cores_note(FIVE_CORE_DRAW);
        five_draw_partition(&h->list,h->index+1,PARTS);
        sceKernelSignalSema(h->done,1);
    }
    return 0;
}
static void helper_close(Helper *h){
    if(h->thread>0){sceKernelWaitThreadEnd(h->thread,NULL,NULL);sceKernelDeleteThread(h->thread);}
    if(h->wake>0)sceKernelDeleteSema(h->wake);
    if(h->done>0)sceKernelDeleteSema(h->done);
    h->thread=h->wake=h->done=0;
}
FiveDrawWorker *five_draw_worker_create(void){
    static const int masks[HELPERS]={SCE_KERNEL_CPU_MASK_USER_1,SCE_KERNEL_CPU_MASK_USER_2};
    FiveDrawWorker *w=calloc(1,sizeof *w);
    if(!w)return NULL;
    atomic_init(&w->stop,0);
    unsigned started=0;
    for(;started<HELPERS;started++){
        Helper *h=w->helpers+started;h->owner=w;h->index=started;
        h->wake=sceKernelCreateSema("FiveDrawWake",0,0,1,NULL);
        h->done=sceKernelCreateSema("FiveDrawDone",0,0,1,NULL);
        if(h->wake<0||h->done<0)break;
        h->thread=sceKernelCreateThread("FiveDraw",prepare,0x10000100,32768,0,masks[started],NULL);
        if(h->thread<0)break;
        if(sceKernelStartThread(h->thread,sizeof h,&h)<0){sceKernelDeleteThread(h->thread);h->thread=0;break;}
    }
    if(started==HELPERS)return w;
    /* Undo every helper, including a partially created one. */
    atomic_store(&w->stop,1);
    for(unsigned i=0;i<=started&&i<HELPERS;i++){
        Helper *h=w->helpers+i;
        if(h->thread>0&&h->wake>0)sceKernelSignalSema(h->wake,1);
        if(h->wake<0)h->wake=0;
        if(h->done<0)h->done=0;
        if(h->thread<0)h->thread=0;
        helper_close(h);
    }
    free(w);return NULL;
}
int five_draw_worker_begin(FiveDrawWorker *w,const FiveWorld *world,const FiveMat4 *vp,FiveVec3 eye,
                           const FiveBounds *blocks,unsigned count){
    if(!w||w->active||!world||!vp||(!blocks&&count)||count>FIVE_WORLD_CAPACITY)return 0;
    FiveDrawList *lists[PARTS]={&w->main,&w->helpers[0].list,&w->helpers[1].list};
    for(unsigned i=0;i<PARTS;i++){
        FiveDrawList *l=lists[i];
        l->world=world;l->vp=*vp;l->eye=eye;l->blockers=blocks;l->blocker_count=count;
    }
    for(unsigned i=0;i<HELPERS;i++)if(sceKernelSignalSema(w->helpers[i].wake,1)<0){
        /* Wait for helpers already woken so their lists are not in use. */
        for(unsigned j=0;j<i;j++)sceKernelWaitSema(w->helpers[j].done,1,NULL);
        return 0;
    }
    w->active=1;five_draw_partition(&w->main,0,PARTS);return 1;
}
const FiveDrawList *five_draw_worker_finish(FiveDrawWorker *w){
    if(!w||!w->active)return NULL;
    int ok=1;
    for(unsigned i=0;i<HELPERS;i++)if(sceKernelWaitSema(w->helpers[i].done,1,NULL)<0)ok=0;
    w->active=0;if(!ok)return NULL;
    for(unsigned i=0;i<HELPERS;i++)five_draw_merge(&w->main,&w->helpers[i].list);
    return &w->main;
}
void five_draw_worker_destroy(FiveDrawWorker *w){
    if(!w)return;
    if(w->active)five_draw_worker_finish(w);
    atomic_store(&w->stop,1);
    for(unsigned i=0;i<HELPERS;i++)sceKernelSignalSema(w->helpers[i].wake,1);
    for(unsigned i=0;i<HELPERS;i++)helper_close(w->helpers+i);
    free(w);
}
