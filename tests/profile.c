#include "internal/profile.h"
#define VERIFY(x) do{if(!(x))return __LINE__;}while(0)
int test_profile(void){
    unsigned bp[4];
    FiveCpuReading a={.time_us=1000000,.idle_us={100,600,0,100},.active_mask=15,.switches={10,10,10,10}};
    FiveCpuReading b={.time_us=2000000,.idle_us={250100,1000600,0,50},.active_mask=15,.switches={10,10,11,10}};
    VERIFY(five_profile_cpu_delta(&a,&b,bp)==7);
    VERIFY(bp[0]==7500&&bp[1]==0&&bp[2]==10000);
    b.switches[2]=10;VERIFY(five_profile_cpu_delta(&a,&b,bp)==3); /* blank/stub counters */
    b.active_mask=2;VERIFY(five_profile_cpu_delta(&a,&b,bp)==2);
    b.active_mask=15;b.idle_us[1]+=2501u;VERIFY(five_profile_cpu_delta(&a,&b,bp)==1);
    FiveCpuReading frozen=a;frozen.time_us+=1000000;VERIFY(five_profile_cpu_delta(&a,&frozen,bp)==0);
    b.result=-7;VERIFY(five_profile_cpu_delta(&a,&b,bp)==0&&bp[0]==0);
    b.result=0;b.time_us=a.time_us;VERIFY(five_profile_cpu_delta(&a,&b,bp)==0);
    const unsigned bins[]={12,5,2,1};
    VERIFY(five_profile_percentile(bins,4,20,95,1000,9200)==3000);
    VERIFY(five_profile_percentile(bins,4,20,99,1000,9200)==9200);
    VERIFY(five_profile_percentile(bins,4,0,95,1000,9200)==0);
    return 0;
}
