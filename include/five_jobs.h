#ifndef FIVE_JOBS_H
#define FIVE_JOBS_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
/* Fixed-capacity job system. On the Vita two workers run on user cores 1 and
 * 2; a thread that waits on a group also runs queued jobs, so work never
 * stalls behind an idle caller. Without started workers every job runs inside
 * five_jobs_wait on the calling thread. Jobs must not call GXM, create or
 * destroy GPU resources, or call presenting-thread APIs. No allocation. */
enum {FIVE_JOB_CAPACITY=256};
typedef void (*FiveJobFunction)(void *data,unsigned index);
/* Zero-initialize before the first submit; reuse after five_jobs_wait. */
typedef struct {volatile uint32_t remaining;} FiveJobGroup;
typedef struct {unsigned workers,submitted,executed,helped,rejected,peak;} FiveJobStats;
/* Reference counted. Returns 1 when workers are running. */
int five_jobs_start(void);
void five_jobs_stop(void);
/* Queues function(data,0..count-1) under group. All or nothing: returns 0 and
 * queues nothing when the queue lacks room; the caller may then run inline. */
int five_jobs_submit(FiveJobGroup *group,FiveJobFunction function,void *data,unsigned count);
/* Returns once every job of the group has finished. */
void five_jobs_wait(FiveJobGroup *group);
/* helped: jobs run by waiting threads; peak: highest queued count. */
FiveJobStats five_jobs_stats(void);
#ifdef __cplusplus
}
#endif
#endif
