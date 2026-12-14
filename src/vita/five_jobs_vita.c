/* Vita job workers: one per user core 1 and 2, woken by a counting semaphore. */
#include "five_jobs.h"
#include "internal/jobs.h"
#include "internal/cores.h"
#include <psp2/kernel/threadmgr.h>
#include <psp2/kernel/cpu.h>
#include <stdatomic.h>

static atomic_uint core_masks[FIVE_CORE_ROLES];
void five_cores_note(unsigned role){
    int cpu=sceKernelGetCpuId();
    if(role<FIVE_CORE_ROLES&&cpu>=0&&cpu<32)atomic_fetch_or(core_masks+role,1u<<cpu);
}
unsigned five_cores_take(unsigned role){return role<FIVE_CORE_ROLES?atomic_exchange(core_masks+role,0):0;}
static int core3=-1;
static volatile int probe_cpu=-1;
static int probe(SceSize size,void *args){(void)size;(void)args;probe_cpu=sceKernelGetCpuId();return 0;}
int five_cores_detect3(void){
    if(core3>=0)return core3;
    core3=0;
    SceUID t=sceKernelCreateThread("FiveCore3",probe,0x10000100,4096,0,SCE_KERNEL_CPU_MASK_SYSTEM,NULL);
    if(t<0)return core3;
    if(sceKernelStartThread(t,0,NULL)>=0){
        SceUInt timeout=200000;
        /* Active only when the probe really ran on CPU3. */
        if(sceKernelWaitThreadEnd(t,NULL,&timeout)>=0)core3=probe_cpu==3;
    }
    sceKernelDeleteThread(t);
    return core3;
}
int five_cores_core3(void){return core3==1;}
int five_cores_support_mask(void){
    return core3==1?SCE_KERNEL_CPU_MASK_SYSTEM:(SCE_KERNEL_CPU_MASK_USER_1|SCE_KERNEL_CPU_MASK_USER_2);
}

enum {WORKERS=2};
static SceUID threads[WORKERS],wake=-1;
static volatile uint32_t stopping,running,references;

void five_jobs_wake(unsigned count){
    if(wake<0)return;
    unsigned n=count<WORKERS?count:WORKERS;
    if(n)sceKernelSignalSema(wake,(int)n);
}
void five_jobs_pause(void){__asm__ volatile("yield":::"memory");}
unsigned five_jobs_workers(void){return __atomic_load_n(&running,__ATOMIC_RELAXED);}

static int worker(SceSize size,void *args){
    (void)size;(void)args;
    while(sceKernelWaitSema(wake,1,NULL)>=0&&!__atomic_load_n(&stopping,__ATOMIC_ACQUIRE)){
        five_cores_note(FIVE_CORE_JOBS);
        while(five_jobs_run_one(0)){}
    }
    return 0;
}
static void close_all(void){
    __atomic_store_n(&stopping,1u,__ATOMIC_RELEASE);
    if(wake>=0)sceKernelSignalSema(wake,WORKERS);
    for(unsigned i=0;i<WORKERS;i++)if(threads[i]>0){
        sceKernelWaitThreadEnd(threads[i],NULL,NULL);sceKernelDeleteThread(threads[i]);threads[i]=0;}
    if(wake>=0){sceKernelDeleteSema(wake);wake=-1;}
    __atomic_store_n(&running,0u,__ATOMIC_RELAXED);__atomic_store_n(&stopping,0u,__ATOMIC_RELEASE);
}
int five_jobs_start(void){
    if(references){references++;return 1;}
    static const int masks[WORKERS]={SCE_KERNEL_CPU_MASK_USER_1,SCE_KERNEL_CPU_MASK_USER_2};
    /* Signals may outnumber waits when a waiting thread helped; keep headroom. */
    wake=sceKernelCreateSema("FiveJobsWake",0,0,0x7fffff,NULL);
    if(wake<0){wake=-1;return 0;}
    for(unsigned i=0;i<WORKERS;i++){
        SceUID t=sceKernelCreateThread("FiveJob",worker,0x10000100,32768,0,masks[i],NULL);
        if(t<0||sceKernelStartThread(t,0,NULL)<0){if(t>=0)sceKernelDeleteThread(t);close_all();return 0;}
        threads[i]=t;__atomic_add_fetch(&running,1u,__ATOMIC_RELAXED);
    }
    references=1;return 1;
}
void five_jobs_stop(void){
    if(!references||--references)return;
    /* Drain so no queued job outlives its data. */
    while(five_jobs_run_one(1)){}
    close_all();
}
