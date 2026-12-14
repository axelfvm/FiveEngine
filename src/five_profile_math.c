#include "internal/profile.h"

unsigned five_profile_cpu_delta(const FiveCpuReading *a,const FiveCpuReading *b,unsigned bp[4]){
    for(unsigned i=0;i<4;i++)bp[i]=0;
    if(a->result!=0||b->result!=0||b->time_us<=a->time_us)return 0;
    uint64_t dt=b->time_us-a->time_us;unsigned mask=a->active_mask&b->active_mask&15u;
    /* This is an interval estimate from kernel timers. Reject resets, implausible
       deltas and counters that give no evidence that the API reports this core. */
    if(dt>UINT64_MAX/10001u)return 0;
    unsigned advancing=0;
    for(unsigned i=0;i<4;i++)
        if((mask&(1u<<i))&&(b->idle_us[i]>a->idle_us[i]||b->switches[i]!=a->switches[i]))advancing=1;
    if(!advancing)return 0; /* Reject even nonzero but frozen stub readings. */
    for(unsigned i=0;i<4;i++){
        if(!(mask&(1u<<i)))continue;
        if(b->idle_us[i]<a->idle_us[i]||
           (!b->idle_us[i]&&!a->idle_us[i]&&b->switches[i]==a->switches[i])){
            mask&=~(1u<<i);continue;
        }
        uint64_t idle=b->idle_us[i]-a->idle_us[i];
        /* Different read instants can straddle the interval boundaries. */
        if(idle>dt+2000u){mask&=~(1u<<i);continue;}
        if(idle>dt)idle=dt;
        bp[i]=(unsigned)(((dt-idle)*10000u+dt/2u)/dt);
    }
    return mask;
}
unsigned five_profile_percentile(const unsigned *bins,unsigned count,unsigned total,
                                 unsigned percent,unsigned step,unsigned maximum){
    if(!total||!count||!percent||percent>100)return 0;
    uint64_t target=((uint64_t)total*percent+99u)/100u,seen=0;
    for(unsigned i=0;i<count;i++){
        seen+=bins[i];
        if(seen>=target){
            uint64_t bound=(uint64_t)(i+1u)*step;
            return (i==count-1||bound>maximum)?maximum:(unsigned)bound;
        }
    }
    return 0;
}
