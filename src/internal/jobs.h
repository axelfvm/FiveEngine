#pragma once
/* Platform hooks for src/five_jobs.c. */
/* Wakes up to count workers after jobs were queued. */
void five_jobs_wake(unsigned count);
/* Called while a waiting thread finds no job to help with. */
void five_jobs_pause(void);
/* Number of running workers. */
unsigned five_jobs_workers(void);
/* Pops and runs one queued job; helper=1 when run by a waiting thread.
 * Returns 0 when the queue is empty. */
int five_jobs_run_one(int helper);
