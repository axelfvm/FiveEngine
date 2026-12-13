/* Execute the production arena code with a deliberately delayed GPU fence. */
#include <stdint.h>
#include <stddef.h>
#include <string.h>
typedef int SceUID;
typedef struct {unsigned unused;} SceGxmContext;
typedef struct {volatile unsigned *address;unsigned value;} SceGxmNotification;
#define SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE 0
#define SCE_GXM_MEMORY_ATTRIB_READ 1
static unsigned char arena[4*1024*1024];
static volatile unsigned notifications[2];
static unsigned waits,freed,legacy_resets;
void vita2d_wait_rendering_done(void){notifications[0]=notifications[1]=0xffffffffu;}
volatile unsigned *sceGxmGetNotificationRegion(void){return notifications;}
SceUID sceKernelAllocMemBlock(const char *name,int type,unsigned size,void *options){(void)name;(void)type;(void)options;return size<=sizeof arena?1:-1;}
int sceKernelGetMemBlockBase(SceUID id,void **base){(void)id;*base=arena;return 0;}
int sceGxmMapMemory(void *p,unsigned n,unsigned flags){(void)p;(void)n;(void)flags;return 0;}
int sceGxmUnmapMemory(void *p){(void)p;return 0;}
int sceKernelFreeMemBlock(SceUID id){(void)id;freed++;return 0;}
int sceGxmNotificationWait(const SceGxmNotification *n){waits++;*n->address=n->value;return 0;}
void *__real_vita2d_pool_malloc(unsigned size){(void)size;return NULL;}
void *__real_vita2d_pool_memalign(unsigned size,unsigned alignment){(void)size;(void)alignment;return NULL;}
void __real_vita2d_pool_reset(void){legacy_resets++;}
unsigned __real_vita2d_pool_free_space(void){return 0;}
void vita2d_start_drawing_advanced(void *target,unsigned flags){(void)target;(void)flags;}
int __real_sceGxmEndScene(SceGxmContext *c,const SceGxmNotification *v,const SceGxmNotification *f){(void)c;(void)v;return f?0:-1;}
#include "../src/vita/frame_buffers.c"
static unsigned released;
static void release_test(void *ptr,int id){if(ptr==arena&&id==7)released++;}
int test_frames(void){
    frame_buffers_begin(1);unsigned *a=__wrap_vita2d_pool_malloc(32);if(!a)return 1;*a=123;
    frame_buffers_arm_end();if(__wrap_sceGxmEndScene(NULL,NULL,NULL))return 2;frame_buffers_finish();
    frame_retire(arena,7,release_test);
    frame_buffers_begin(1);if(released)return 9;unsigned *b=__wrap_vita2d_pool_malloc(32);if(!b||b==a||waits)return 3;*b=456;
    __wrap_vita2d_pool_reset();if(*a!=123||*b!=456||legacy_resets)return 4;
    frame_buffers_arm_end();if(__wrap_sceGxmEndScene(NULL,NULL,NULL))return 5;frame_buffers_finish();
    frame_buffers_begin(1);if(waits!=1||__wrap_vita2d_pool_malloc(32)!=a)return 6;
    if(__wrap_vita2d_pool_malloc(POOL_BYTES))return 7;
    if(released!=1||!frame_uniforms_begin(1)||!frame_uniforms_allocate(FIVE_UNIFORM_BYTES/4*3))return 10;
    if(frame_uniforms_allocate(FIVE_UNIFORM_BYTES/2)||!stats.uniform_overflows)return 11;
    frame_buffers_shutdown();if(freed!=2)return 8;
    frame_buffers_begin(1);if(!__wrap_vita2d_pool_malloc(32))return 9;
    frame_buffers_shutdown();return 0;
}
