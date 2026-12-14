#ifndef FIVE_INTERNAL_PROFILE_H
#define FIVE_INTERNAL_PROFILE_H
#include "five.h"
#include "five_profile.h"

typedef struct {
    uint64_t time_us, idle_us[4];
    unsigned active_mask, switches[4];
    int result;
} FiveCpuReading;
unsigned five_profile_cpu_delta(const FiveCpuReading *a,const FiveCpuReading *b,unsigned bp[4]);
unsigned five_profile_percentile(const unsigned *bins,unsigned count,unsigned total,
                                 unsigned percent,unsigned step,unsigned maximum);
void five_profile_frame(uint64_t start,uint64_t before,uint64_t ready,uint64_t submitted,uint64_t end,
                        unsigned post_wait_us,const FiveStats *stats);
#ifdef FIVE_HARDWARE_DEBUG
const char *five_hardware_status(void);
#endif
void five_profile_reset(void);
void five_profile_flag(const char *root);
int five_profile_json(char *out,unsigned size);
#endif
