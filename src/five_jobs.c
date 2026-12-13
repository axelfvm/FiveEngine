/* Portable job queue. Platform layers start workers and implement the wake
 * hook; see src/internal/jobs.h. */
#include "five_jobs.h"
#include "internal/jobs.h"
#include <stddef.h>

typedef struct {FiveJobFunction function;void *data;unsigned index;FiveJobGroup *group;} Job;
static Job ring[FIVE_JOB_CAPACITY];
static unsigned head,tail,queued; /* guarded by lock */
static volatile uint32_t lock_word;
static volatile uint32_t submitted,executed,helped,rejected,peak;

static void lock(void){while(__atomic_exchange_n(&lock_word,1u,__ATOMIC_ACQUIRE));}
static void unlock(void){__atomic_store_n(&lock_word,0u,__ATOMIC_RELEASE);}

int five_jobs_submit(FiveJobGroup *group,FiveJobFunction function,void *data,unsigned count){
    if(!group||!function||!count||count>FIVE_JOB_CAPACITY)return 0;
    lock();
    if(count>FIVE_JOB_CAPACITY-queued){unlock();__atomic_add_fetch(&rejected,1u,__ATOMIC_RELAXED);return 0;}
    __atomic_add_fetch(&group->remaining,count,__ATOMIC_RELEASE);
    for(unsigned i=0;i<count;i++){
        ring[tail]=(Job){function,data,i,group};
        tail=(tail+1)%FIVE_JOB_CAPACITY;
    }
    queued+=count;
    if(queued>peak)peak=queued;
    unlock();
    __atomic_add_fetch(&submitted,count,__ATOMIC_RELAXED);
    five_jobs_wake(count);
    return 1;
}
int five_jobs_run_one(int helper){
    lock();
    if(!queued){unlock();return 0;}
    Job job=ring[head];head=(head+1)%FIVE_JOB_CAPACITY;queued--;
    unlock();
    job.function(job.data,job.index);
    __atomic_add_fetch(&executed,1u,__ATOMIC_RELAXED);
    if(helper)__atomic_add_fetch(&helped,1u,__ATOMIC_RELAXED);
    __atomic_sub_fetch(&job.group->remaining,1u,__ATOMIC_RELEASE);
    return 1;
}
void five_jobs_wait(FiveJobGroup *group){
    if(!group)return;
    /* Help with any queued job (not only this group's) until done. */
    while(__atomic_load_n(&group->remaining,__ATOMIC_ACQUIRE))
        if(!five_jobs_run_one(1))five_jobs_pause();
}
FiveJobStats five_jobs_stats(void){
    return (FiveJobStats){five_jobs_workers(),__atomic_load_n(&submitted,__ATOMIC_RELAXED),
        __atomic_load_n(&executed,__ATOMIC_RELAXED),__atomic_load_n(&helped,__ATOMIC_RELAXED),
        __atomic_load_n(&rejected,__ATOMIC_RELAXED),__atomic_load_n(&peak,__ATOMIC_RELAXED)};
}
