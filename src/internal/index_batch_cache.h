#pragma once
#include <stdint.h>
#include <string.h>
enum {FIVE_INDEX_BYTES=128*1024,FIVE_INDEX_ENTRIES=64,FIVE_INDEX_KEYS=512};
typedef struct {const uint16_t *indices;unsigned count;} FiveIndexKey;
typedef struct {unsigned owner,generation,count,total,key,offset;} FiveIndexEntry;
typedef struct {FiveIndexKey keys[FIVE_INDEX_KEYS];FiveIndexEntry entries[FIVE_INDEX_ENTRIES];unsigned count,key_count,used,generation,valid,first,pressure;} FiveIndexCache;
/* The caller has waited for this slot's fragment completion. Never call
 * begin/reset while any draw can still read this slot's cached GPU indices. */
static inline void five_index_cache_begin(FiveIndexCache *c){
 if(c->pressure){c->count=c->key_count=c->used=c->valid=c->pressure=0;}
 c->first=1;
}
static inline const uint16_t *five_index_cache_get(FiveIndexCache *c,unsigned char *gpu,unsigned owner,unsigned generation,
 const uint16_t *const *indices,const unsigned *counts,unsigned count,unsigned total,unsigned *hit){
 *hit=0;if(!gpu||!count||count>64||!total||total>65535)return NULL;
 uint64_t sum=0;for(unsigned i=0;i<count;i++){if(!indices[i]||!counts[i])return NULL;sum+=counts[i];}if(sum!=total)return NULL;
 if(!c->valid||c->generation!=generation){
  if(!c->first)return NULL; /* Never overwrite earlier draws in this frame. */
  c->count=c->key_count=c->used=0;c->generation=generation;c->valid=1;
 }
 c->first=0;
 for(unsigned i=0;i<c->count;i++){
  const FiveIndexEntry *e=c->entries+i;if(e->owner!=owner||e->generation!=generation||e->count!=count||e->total!=total)continue;
  unsigned j=0;for(;j<count;j++){const FiveIndexKey *k=c->keys+e->key+j;if(k->indices!=indices[j]||k->count!=counts[j])break;}
  if(j==count){*hit=1;return (const void*)(gpu+e->offset);}
 }
 unsigned at=(c->used+15u)&~15u;
 if(c->count==FIVE_INDEX_ENTRIES||count>FIVE_INDEX_KEYS-c->key_count||at>FIVE_INDEX_BYTES-total*2){c->pressure=1;return NULL;}
 uint16_t *dest=(void*)(gpu+at);unsigned offset=0;
 for(unsigned i=0;i<count;i++){memcpy(dest+offset,indices[i],counts[i]*2);offset+=counts[i];c->keys[c->key_count+i]=(FiveIndexKey){indices[i],counts[i]};}
 c->entries[c->count++]=(FiveIndexEntry){owner,generation,count,total,c->key_count,at};c->key_count+=count;c->used=at+total*2;
 return dest;
}
