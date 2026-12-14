#include "gpu_pool.h"
#include "internal/pool.h"
#include <psp2/kernel/sysmem.h>
#include <psp2/gxm.h>
#include <stdint.h>

_Static_assert(FIVE_CDRAM_POOL_BYTES%(256u*1024)==0,"CDRAM blocks use 256 KiB granularity");
static FivePool pool;
static SceUID block=-1;
static unsigned char *base;
static int state; /* 0 untried, 1 ready, -1 unavailable */
static unsigned allocations,fallbacks;

static int open_pool(void){
    if(state)return state>0;
    state=-1;
    SceUID id=sceKernelAllocMemBlock("FiveMeshPool",SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_RW,FIVE_CDRAM_POOL_BYTES,NULL);
    if(id<0)return 0;
    void *p=NULL;
    if(sceKernelGetMemBlockBase(id,&p)<0||sceGxmMapMemory(p,FIVE_CDRAM_POOL_BYTES,SCE_GXM_MEMORY_ATTRIB_READ)<0){
        sceKernelFreeMemBlock(id);return 0;
    }
    if(!five_pool_init(&pool,FIVE_CDRAM_POOL_BYTES,4096)){sceGxmUnmapMemory(p);sceKernelFreeMemBlock(id);return 0;}
    block=id;base=p;state=1;return 1;
}
void *gpu_pool_alloc(unsigned bytes){
    unsigned offset;
    if(!open_pool()||!five_pool_alloc(&pool,bytes,&offset)){fallbacks++;return NULL;}
    allocations++;
    return base+offset;
}
int gpu_pool_free(void *ptr){
    if(state<=0||(unsigned char*)ptr<base||(unsigned char*)ptr>=base+FIVE_CDRAM_POOL_BYTES)return 0;
    return five_pool_free(&pool,(unsigned)((unsigned char*)ptr-base));
}
void gpu_pool_shutdown(void){
    if(state>0){sceGxmUnmapMemory(base);sceKernelFreeMemBlock(block);}
    block=-1;base=NULL;state=0;allocations=fallbacks=0;
}
GpuPoolStats gpu_pool_stats(void){
    return (GpuPoolStats){state>0?pool.size:0,state>0?pool.used:0,state>0?pool.peak:0,allocations,fallbacks,state>0};
}
