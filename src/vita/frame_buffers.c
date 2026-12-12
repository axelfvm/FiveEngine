// Two transient arenas. Reuse requires the matching fragment completion.
#include "frame_buffers.h"
#include <vita2d.h>
#include <psp2/kernel/sysmem.h>
#include <psp2/gxm.h>
#include <stdint.h>
#include "../internal/frame_alignment.h"
#include "../internal/index_batch_cache.h"
#define POOL_BYTES (2u*1024*1024)
static struct {unsigned char *base;unsigned used,token,pending;SceGxmNotification done;} slots[2];
static FrameBufferStats stats;
static unsigned current,next_slot,serial,armed,failed;
static int allocated;
static SceUID arena_id=-1,uniform_id=-1;
#ifndef FIVE_UNIFORM_BYTES
#define FIVE_UNIFORM_BYTES (256u*1024)
#endif
#define UNIFORM_BYTES FIVE_UNIFORM_BYTES
_Static_assert(UNIFORM_BYTES > FIVE_INDEX_BYTES && UNIFORM_BYTES % 4096 == 0,"uniform budget");
static unsigned char *uniform_base;
static unsigned uniform_slot,uniform_used,uniform_enabled;
static FiveIndexCache index_caches[2];
extern void *__real_vita2d_pool_malloc(unsigned int size);
extern void *__real_vita2d_pool_memalign(unsigned int size,unsigned int alignment);
extern void __real_vita2d_pool_reset(void);
extern unsigned int __real_vita2d_pool_free_space(void);
extern int __real_sceGxmEndScene(SceGxmContext *,const SceGxmNotification *,const SceGxmNotification *);
static void drain(void){
 vita2d_wait_rendering_done();stats.drains++;
 slots[0].pending=slots[1].pending=0;
 memset(index_caches,0,sizeof index_caches);
}
void frame_buffers_wait_idle(void){drain();}
static int initialize(void){
 if(allocated)return 1;
 volatile unsigned int *region=sceGxmGetNotificationRegion();
 if(!region)return 0;
 SceUID id=sceKernelAllocMemBlock("frame_arenas",SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE,2*POOL_BYTES,NULL);
 if(id<0)return 0;
 void *base=NULL;
 if(sceKernelGetMemBlockBase(id,&base)<0||sceGxmMapMemory(base,2*POOL_BYTES,SCE_GXM_MEMORY_ATTRIB_READ)<0){sceKernelFreeMemBlock(id);return 0;}
 for(unsigned i=0;i<2;i++){slots[i].base=(unsigned char *)base+i*POOL_BYTES;slots[i].done.address=region+i;region[i]=0;}
 arena_id=id;allocated=1;return 1;
}
void frame_buffers_begin(int enabled){
 armed=0;
 if(!enabled||failed){drain();stats.active=0;return;}
 if(!stats.active){drain();if(!initialize()){failed=1;stats.errors++;stats.active=0;return;}}
 current=next_slot;next_slot^=1;
 if(slots[current].pending){
  stats.waits++;
  if(sceGxmNotificationWait(&slots[current].done)<0){drain();failed=1;stats.errors++;stats.active=0;return;}
  slots[current].pending=0;
 }
 slots[current].used=0;stats.active=1;
}
void frame_buffers_arm_end(void){armed=stats.active;}
void frame_buffers_finish(void){
 if(armed){drain();armed=0;failed=1;stats.errors++;stats.active=0;}
}
FrameBufferStats frame_buffers_stats(void){return stats;}
int frame_uniforms_begin(int enabled){
 uniform_enabled=0;
 if(!enabled)return 1;
 if(!uniform_base){
  SceUID id=sceKernelAllocMemBlock("frame_uniforms",SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE,2*UNIFORM_BYTES,NULL);
  if(id<0){stats.errors++;return 0;}
  void *base=NULL;
  if(sceKernelGetMemBlockBase(id,&base)<0||sceGxmMapMemory(base,2*UNIFORM_BYTES,SCE_GXM_MEMORY_ATTRIB_READ)<0){sceKernelFreeMemBlock(id);stats.errors++;return 0;}
  uniform_id=id;uniform_base=base;stats.uniform_reserved=2*UNIFORM_BYTES;
 }
 /* Active slots have just waited for their own completion. The serial path
  * has drained all scenes, so slot zero is also safe at lower resolutions. */
 uniform_slot=stats.active?current:0;uniform_used=0;uniform_enabled=1;
 five_index_cache_begin(index_caches+uniform_slot);return 1;
}
void *frame_uniforms_allocate(unsigned size){
 if(!uniform_enabled||!size)return NULL;
 unsigned at;
 if(!five_frame_aligned_offset((uintptr_t)(uniform_base+uniform_slot*UNIFORM_BYTES),uniform_used,size,16,UNIFORM_BYTES-FIVE_INDEX_BYTES,&at)){stats.uniform_overflows++;return NULL;}
 uniform_used=at+size;if(uniform_used>stats.uniform_peak)stats.uniform_peak=uniform_used;
 return uniform_base+uniform_slot*UNIFORM_BYTES+at;
}
const uint16_t *frame_indices_cached(unsigned owner,unsigned generation,const uint16_t *const *indices,const unsigned *counts,unsigned segments,unsigned total,unsigned *hit){
 *hit=0;if(!uniform_enabled)return NULL;
 return five_index_cache_get(index_caches+uniform_slot,uniform_base+(uniform_slot+1)*UNIFORM_BYTES-FIVE_INDEX_BYTES,owner,generation,indices,counts,segments,total,hit);
}
int __wrap_sceGxmEndScene(SceGxmContext *ctx,const SceGxmNotification *vertex,const SceGxmNotification *fragment){
 if(!armed)return __real_sceGxmEndScene(ctx,vertex,fragment);
 armed=0;
 if(fragment){drain();failed=1;stats.active=0;stats.errors++;return __real_sceGxmEndScene(ctx,vertex,fragment);}
 if(!++serial)++serial;
 slots[current].done.value=slots[current].token=serial;
 int rc=__real_sceGxmEndScene(ctx,vertex,&slots[current].done);
 if(rc<0){drain();failed=1;stats.active=0;stats.errors++;}
 else{slots[current].pending=1;stats.commits++;}
 return rc;
}
static void *allocate(unsigned size,unsigned alignment){
 unsigned used=slots[current].used;
 unsigned start;
 if(!five_frame_aligned_offset((uintptr_t)slots[current].base,used,size,alignment,POOL_BYTES,&start)){stats.overflows++;return NULL;}
 slots[current].used=start+size;
 if(slots[current].used>stats.peak)stats.peak=slots[current].used;
 return slots[current].base+start;
}
void *__wrap_vita2d_pool_malloc(unsigned size){return stats.active?allocate(size,1):__real_vita2d_pool_malloc(size);}
void *__wrap_vita2d_pool_memalign(unsigned size,unsigned alignment){return stats.active?allocate(size,alignment):__real_vita2d_pool_memalign(size,alignment);}
void __wrap_vita2d_pool_reset(void){if(!stats.active)__real_vita2d_pool_reset();}
unsigned __wrap_vita2d_pool_free_space(void){return stats.active?POOL_BYTES-slots[current].used:__real_vita2d_pool_free_space();}
void __wrap_vita2d_start_drawing(void){__wrap_vita2d_pool_reset();vita2d_start_drawing_advanced(NULL,0);}

void frame_buffers_shutdown(void){
 drain();
 if(uniform_base){sceGxmUnmapMemory(uniform_base);sceKernelFreeMemBlock(uniform_id);}
 if(allocated){sceGxmUnmapMemory(slots[0].base);sceKernelFreeMemBlock(arena_id);}
 memset(slots,0,sizeof slots);memset(index_caches,0,sizeof index_caches);
 uniform_base=NULL;arena_id=uniform_id=-1;allocated=0;stats=(FrameBufferStats){0};
 current=next_slot=serial=armed=failed=uniform_slot=uniform_used=uniform_enabled=0;
}
