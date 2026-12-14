#ifndef FIVE_PROFILE_H
#define FIVE_PROFILE_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

/* Per-window observation. Time values are microseconds. Valid CPU values
 * describe whole-system activity per logical core, not only this process.
 * busy_bp is percent * 100; consult cpu_valid_mask before using a value. */
typedef struct {
    uint64_t session_us, begin_us, end_us, frames;
    unsigned window, cpu_active_mask, cpu_valid_mask, cpu_busy_bp[4];
    int pid, os_cpu_result;
    unsigned frame_mean_us, frame_p95_upper_us, frame_max_us;
    unsigned update_mean_us, fence_mean_us, submit_mean_us, post_wait_mean_us;
    unsigned present_mean_us, gap_mean_us;
    unsigned peak_draws, peak_triangles, peak_mesh_bytes, resource_errors;
    unsigned memory_valid, free_user, free_cdram, free_phycont;
} FiveProfileSample;

/* Application thread only (load/update, not draw). 1000..120000 ms.
 * Capture starts at the next complete frame; writes <data_root>/profile.jsonl
 * when available. An invalid or absent native counter is never reported as 0%.
 * GPU utilization is intentionally absent here: pair with a hardware trace. */
int five_profile_start(unsigned duration_ms);
void five_profile_stop(void);
int five_profile_active(void);
/* Windows dropped or failed during asynchronous logging since runtime startup. */
unsigned five_profile_log_errors(void);
int five_profile_latest(FiveProfileSample *out);

#ifdef __cplusplus
}
#endif
#endif
