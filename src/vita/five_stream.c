#include "internal/cores.h"
#include <psp2/kernel/cpu.h>
#include "five_systems.h"
#include "internal/platform.h"
#include "internal/content.h"
#include <psp2/kernel/threadmgr.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <limits.h>
enum {BLOB_CAPACITY=32,READ_CHUNK=65536};
typedef struct {atomic_uint state;unsigned generation,references,bytes,offset,stamp,checked,crc;char path[512];void *data;} Blob;
static Blob blobs[BLOB_CAPACITY];
static SceUID worker=-1,wake=-1;
static atomic_uint quit,reads,errors;
static unsigned budget,used,evictions,clock_id;
static unsigned index_of(FiveBlob h){unsigned i=(h&63u)-1u;return i<BLOB_CAPACITY&&blobs[i].generation==(h>>6)?i:BLOB_CAPACITY;}
static int reader(SceSize length,void *arg){
    (void)length;(void)arg;
    for(;;){
        sceKernelWaitSema(wake,1,NULL);if(atomic_load_explicit(&quit,memory_order_acquire))break;
        five_cores_note(FIVE_CORE_STREAM);
        for(unsigned i=0;i<BLOB_CAPACITY;i++){
            Blob *b=blobs+i;unsigned expected=FIVE_STREAM_QUEUED;
            if(!atomic_compare_exchange_strong_explicit(&b->state,&expected,FIVE_STREAM_READING,memory_order_acquire,memory_order_relaxed))continue;
            FILE *f=fopen(b->path,"rb");int ok=f&&fseek(f,(long)b->offset,SEEK_SET)==0;unsigned at=0;uint32_t crc=0xffffffffu;
            while(ok&&at<b->bytes&&!atomic_load_explicit(&quit,memory_order_relaxed)){
                unsigned n=b->bytes-at;if(n>READ_CHUNK)n=READ_CHUNK;
                if(fread((unsigned char*)b->data+at,1,n,f)!=n)ok=0;else{if(b->checked)crc=five_crc32_step(crc,(unsigned char*)b->data+at,n);at+=n;}
                atomic_fetch_add_explicit(&reads,1,memory_order_relaxed);
            }
            if(f)fclose(f);
            if(at!=b->bytes||(b->checked&&(crc^0xffffffffu)!=b->crc))ok=0;
            if(!ok)atomic_fetch_add(&errors,1);
            atomic_store_explicit(&b->state,ok?FIVE_STREAM_READY:FIVE_STREAM_FAILED,memory_order_release);
        }
    }return 0;
}
int five_stream_start(unsigned bytes){
    if(worker>=0||!five_runtime_ready()||five_runtime_drawing()||bytes<READ_CHUNK||bytes>128u*1024*1024)return 0;
    for(unsigned i=0;i<BLOB_CAPACITY;i++){blobs[i].data=NULL;blobs[i].references=0;atomic_store(&blobs[i].state,FIVE_STREAM_INVALID);}
    budget=bytes;used=evictions=clock_id=0;atomic_store(&quit,0);atomic_store(&reads,0);atomic_store(&errors,0);
    wake=sceKernelCreateSema("FiveStreamWake",0,0,64,NULL);if(wake<0)return 0;
    worker=sceKernelCreateThread("FiveStream",reader,0x10000101,32768,0,five_cores_support_mask(),NULL);
    if(worker<0||sceKernelStartThread(worker,0,NULL)<0){if(worker>=0)sceKernelDeleteThread(worker);sceKernelDeleteSema(wake);worker=wake=-1;return 0;}
    return 1;
}
static void evict(unsigned i){Blob *b=blobs+i;free(b->data);b->data=NULL;used-=b->bytes;b->references=0;atomic_store(&b->state,FIVE_STREAM_INVALID);evictions++;}
static FiveBlob request(const char *name,uint32_t offset,unsigned bytes,unsigned checked,uint32_t crc){
    char path[512];if(worker<0||five_runtime_drawing()||!bytes||bytes>budget||offset>LONG_MAX||bytes>(unsigned)LONG_MAX-offset||!five_data_path(path,sizeof path,five_runtime_root(),name))return 0;
    for(unsigned i=0;i<BLOB_CAPACITY;i++)if(atomic_load_explicit(&blobs[i].state,memory_order_acquire)!=FIVE_STREAM_INVALID&&blobs[i].bytes==bytes&&blobs[i].offset==offset&&blobs[i].checked==checked&&blobs[i].crc==crc&&!strcmp(blobs[i].path,path)){
        if(!blobs[i].references&&atomic_load(&blobs[i].state)==FIVE_STREAM_FAILED){evict(i);continue;}
        if(blobs[i].references==UINT_MAX)return 0;
        blobs[i].references++;blobs[i].stamp=++clock_id;return (blobs[i].generation<<6)|(i+1);
    }
    unsigned slot=BLOB_CAPACITY;
    for(;;){
        for(unsigned i=0;i<BLOB_CAPACITY;i++)if(atomic_load(&blobs[i].state)==FIVE_STREAM_INVALID){slot=i;break;}
        if(slot<BLOB_CAPACITY&&bytes<=budget-used)break;
        unsigned oldest=BLOB_CAPACITY;
        for(unsigned i=0;i<BLOB_CAPACITY;i++){unsigned state=atomic_load_explicit(&blobs[i].state,memory_order_acquire);
            if((state==FIVE_STREAM_READY||state==FIVE_STREAM_FAILED)&&!blobs[i].references&&(oldest==BLOB_CAPACITY||blobs[i].stamp<blobs[oldest].stamp))oldest=i;
        }
        if(oldest==BLOB_CAPACITY)return 0;
        evict(oldest);slot=BLOB_CAPACITY;
    }
    void *data=malloc(bytes);if(!data)return 0;
    Blob *b=blobs+slot;b->generation=b->generation%0x3fffffeu+1;b->references=1;b->bytes=bytes;b->offset=offset;b->stamp=++clock_id;b->checked=checked;b->crc=crc;b->data=data;strcpy(b->path,path);used+=bytes;
    atomic_store_explicit(&b->state,FIVE_STREAM_QUEUED,memory_order_release);sceKernelSignalSema(wake,1);return (b->generation<<6)|(slot+1);
}
FiveBlob five_stream_request(const char *name,uint32_t offset,unsigned bytes){return request(name,offset,bytes,0,0);}
FiveBlob five_stream_request_checked(const char *name,uint32_t offset,unsigned bytes,uint32_t crc){return request(name,offset,bytes,1,crc);}
int five_stream_running(void){return worker>=0;}
FiveStreamState five_stream_state(FiveBlob h){unsigned i=index_of(h);return i<BLOB_CAPACITY?(FiveStreamState)atomic_load_explicit(&blobs[i].state,memory_order_acquire):FIVE_STREAM_INVALID;}
const void *five_stream_data(FiveBlob h,unsigned *bytes){unsigned i=index_of(h);if(i==BLOB_CAPACITY||!blobs[i].references||five_stream_state(h)!=FIVE_STREAM_READY)return NULL;if(bytes)*bytes=blobs[i].bytes;return blobs[i].data;}
void five_stream_release(FiveBlob h){unsigned i=index_of(h);if(i<BLOB_CAPACITY&&blobs[i].references){blobs[i].references--;blobs[i].stamp=++clock_id;}}
void five_stream_discard(FiveBlob h){
    unsigned i=index_of(h);
    if(i==BLOB_CAPACITY||!blobs[i].references)return;
    five_stream_release(h);
    if(blobs[i].references)return;
    /* Only the worker can claim QUEUED. Never free its active buffer. */
    unsigned state=FIVE_STREAM_QUEUED;
    if(atomic_compare_exchange_strong(&blobs[i].state,&state,FIVE_STREAM_INVALID)||
       state==FIVE_STREAM_READY||state==FIVE_STREAM_FAILED)evict(i);
}
FiveStreamStats five_stream_stats(void){FiveStreamStats s={budget,used,atomic_load(&reads),atomic_load(&errors),evictions,0};for(unsigned i=0;i<BLOB_CAPACITY;i++){unsigned state=atomic_load(&blobs[i].state);if(state==FIVE_STREAM_QUEUED||state==FIVE_STREAM_READING)s.pending++;}return s;}
void five_stream_shutdown(void){
    if(worker<0)return;
    atomic_store_explicit(&quit,1,memory_order_release);sceKernelSignalSema(wake,1);sceKernelWaitThreadEnd(worker,NULL,NULL);sceKernelDeleteThread(worker);sceKernelDeleteSema(wake);worker=wake=-1;
    for(unsigned i=0;i<BLOB_CAPACITY;i++)if(blobs[i].data)evict(i);
    used=budget=0;
}
