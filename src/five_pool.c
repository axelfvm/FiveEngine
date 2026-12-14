#include "internal/pool.h"
#include <string.h>

int five_pool_init(FivePool *p,unsigned size,unsigned granule){
    if(!p||!granule||!size||size%granule)return 0;
    memset(p,0,sizeof *p);
    p->size=size;p->granule=granule;p->count=1;p->blocks[0]=(FivePoolBlock){0,size,0};
    return 1;
}
/* Plain loops: on the Vita memmove resolves to a system import. */
static void remove_at(FivePool *p,unsigned i){
    for(unsigned k=i;k+1<p->count;k++)p->blocks[k]=p->blocks[k+1];
    p->count--;
}
int five_pool_alloc(FivePool *p,unsigned size,unsigned *offset){
    if(!p||!offset||!size||!p->granule)return 0;
    size=(size+p->granule-1)/p->granule*p->granule;
    for(unsigned i=0;i<p->count;i++){
        FivePoolBlock *b=p->blocks+i;
        if(b->used||b->size<size)continue;
        if(b->size>size){
            /* Split: the remainder stays free right after this block. */
            if(p->count==FIVE_POOL_BLOCKS)break;
            for(unsigned k=p->count;k>i+1;k--)p->blocks[k]=p->blocks[k-1];
            p->count++;
            p->blocks[i+1]=(FivePoolBlock){b->offset+size,b->size-size,0};b->size=size;
        }
        b->used=1;*offset=b->offset;
        p->used+=size;if(p->used>p->peak)p->peak=p->used;
        return 1;
    }
    p->failures++;return 0;
}
int five_pool_free(FivePool *p,unsigned offset){
    if(!p)return 0;
    for(unsigned i=0;i<p->count;i++){
        FivePoolBlock *b=p->blocks+i;
        if(b->offset!=offset)continue;
        if(!b->used)return 0;
        b->used=0;p->used-=b->size;
        if(i+1<p->count&&!p->blocks[i+1].used){b->size+=p->blocks[i+1].size;remove_at(p,i+1);}
        if(i&&!p->blocks[i-1].used){p->blocks[i-1].size+=b->size;remove_at(p,i);}
        return 1;
    }
    return 0;
}
