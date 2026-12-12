#include <stddef.h>
#include <stdint.h>
#include <string.h>
static unsigned char arena[4*1024*1024] __attribute__((aligned(16)));static unsigned used,live;
void *malloc(size_t n){if(!n||n>sizeof arena)return NULL;unsigned bytes=(n+31)&~15u;if(bytes>sizeof arena-used)return NULL;uint32_t *h=(void*)(arena+used);h[0]=n;used+=bytes;live++;return h+4;}
void free(void *p){if(p){uint32_t *h=(uint32_t*)p-4;if(h[0]){h[0]=0;live--;}}}
void *calloc(size_t n,size_t bytes){if(bytes&&n>SIZE_MAX/bytes)return NULL;void *p=malloc(n*bytes);if(p)memset(p,0,n*bytes);return p;}
unsigned test_heap_live(void){return live;}
