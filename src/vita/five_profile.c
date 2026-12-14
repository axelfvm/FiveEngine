#include "internal/profile.h"
#include "internal/platform.h"
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/sysmem.h>
#include <psp2/kernel/threadmgr.h>
#include <limits.h>
#include <stdio.h>
#include <string.h>

enum { BINS=256, BIN_US=1000 };
typedef struct {
    uint64_t frames, frame, update, fence, submit, post, present, gap;
    unsigned max,draws,triangles,mesh,bins[BINS];
} ProfileWindow;
static struct {
    unsigned pending, live, ever;
    uint64_t until_us, last_end;
    FiveCpuReading initial;
    FiveProfileSample latest;
    ProfileWindow window;
    char log[512];
} profile;
static unsigned u32(uint64_t v){return v>UINT_MAX?UINT_MAX:(unsigned)v;}
static FiveCpuReading read_cpu(void){
    FiveCpuReading out={0};
    SceKernelSystemInfo info={.size=sizeof info};
    uint64_t t0=sceKernelGetSystemTimeWide();
    out.result=sceKernelGetSystemInfo(&info);
    uint64_t t1=sceKernelGetSystemTimeWide();
    out.time_us=t1>=t0?t0+(t1-t0)/2u:t1;
    if(out.result==0){
        out.active_mask=info.activeCpuMask&15u;
        for(unsigned i=0;i<4;i++){
            out.idle_us[i]=info.cpuInfo[i].idleClock;
            out.switches[i]=info.cpuInfo[i].threadSwitchCount;
        }
    }
    return out;
}
int five_profile_start(unsigned ms){
    if(!five_runtime_ready()||five_runtime_drawing()||ms<1000||ms>120000||profile.pending||profile.live)return 0;
    memset(&profile,0,sizeof profile);
    profile.pending=ms;
    const char *root=five_runtime_root();
    if(root&&!five_data_path(profile.log,sizeof profile.log,root,"profile.jsonl"))profile.log[0]=0;
    return 1;
}
void five_profile_stop(void){
    if(!five_runtime_drawing()){profile.pending=profile.live=0;}
}
void five_profile_reset(void){memset(&profile,0,sizeof profile);}
int five_profile_active(void){return profile.pending||profile.live;}
int five_profile_latest(FiveProfileSample *out){
    if(!out||!profile.ever)return 0;
    *out=profile.latest;return 1;
}
static void pct(char text[12],unsigned valid,unsigned bp){
    if(valid)snprintf(text,12,"%u.%02u",bp/100u,bp%100u);
    else memcpy(text,"null",5);
}
int five_profile_json(char *out,unsigned size){
    if(!out||!size||!profile.ever)return 0;
    const FiveProfileSample *s=&profile.latest;
    char value[4][12],mem[96];
    for(unsigned i=0;i<4;i++)pct(value[i],s->cpu_valid_mask&(1u<<i),s->cpu_busy_bp[i]);
    if(s->memory_valid)snprintf(mem,sizeof mem,"{\"user\":%u,\"cdram\":%u,\"phycont\":%u}",s->free_user,s->free_cdram,s->free_phycont);
    else memcpy(mem,"null",5);
    int n=snprintf(out,size,
        "{\"schema\":1,\"active\":%u,\"pid\":%d,\"session_us\":%llu,\"window\":%u,"
        "\"begin_us\":%llu,\"end_us\":%llu,\"frames\":%llu,\"cpu_source\":\"system_idle_clocks\","
        "\"cpu_os_result\":%d,\"cpu_active_mask\":%u,\"cpu_valid_mask\":%u,\"cpu_busy_pct\":[%s,%s,%s,%s],"
        "\"gpu_busy_pct\":null,\"gpu_source\":null,\"frame_mean_us\":%u,\"frame_p95_upper_us\":%u,"
        "\"frame_max_us\":%u,\"update_mean_us\":%u,\"fence_mean_us\":%u,\"submit_mean_us\":%u,"
        "\"post_wait_mean_us\":%u,\"present_mean_us\":%u,\"gap_mean_us\":%u,"
        "\"peak_draws\":%u,\"peak_triangles\":%u,\"peak_mesh_bytes\":%u,\"resource_errors\":%u,\"memory_free_bytes\":%s}",
        (unsigned)five_profile_active(),s->pid,(unsigned long long)s->session_us,s->window,
        (unsigned long long)s->begin_us,(unsigned long long)s->end_us,(unsigned long long)s->frames,
        s->os_cpu_result,s->cpu_active_mask,s->cpu_valid_mask,value[0],value[1],value[2],value[3],
        s->frame_mean_us,s->frame_p95_upper_us,s->frame_max_us,s->update_mean_us,s->fence_mean_us,
        s->submit_mean_us,s->post_wait_mean_us,s->present_mean_us,s->gap_mean_us,
        s->peak_draws,s->peak_triangles,s->peak_mesh_bytes,s->resource_errors,mem);
    return n>0&&(unsigned)n<size?n:0;
}
void five_profile_flag(const char *root){
    if(five_profile_active())return;
    char path[512];
    if(!five_data_path(path,sizeof path,root,"five-profile.flag"))return;
    FILE *f=fopen(path,"rb");if(!f)return;
    fclose(f);(void)five_profile_start(30000);
}
void five_profile_frame(uint64_t start,uint64_t before,uint64_t ready,uint64_t submitted,uint64_t end,
                        unsigned post_wait_us,const FiveStats *stats){
    if(profile.pending){
        profile.initial=read_cpu();profile.live=1;
        profile.until_us=profile.initial.time_us+1000ull*profile.pending;
        profile.pending=0;profile.latest.session_us=profile.initial.time_us;
        profile.latest.pid=sceKernelGetCurrentProcess();profile.last_end=end;
        return;
    }
    if(!profile.live)return;
    if(start>before||before>ready||ready>submitted||submitted>end)return;
    ProfileWindow *w=&profile.window;FiveProfileSample *s=&profile.latest;
    uint64_t gap=start>=profile.last_end?start-profile.last_end:0;
    uint64_t frame=end-start+gap;
    profile.last_end=end;
    unsigned bin=u32(frame/BIN_US);if(bin>=BINS)bin=BINS-1u;
    w->bins[bin]++;w->frames++;w->frame+=frame;w->gap+=gap;
    w->update+=before-start;w->fence+=ready-before;w->submit+=submitted-ready;
    w->post+=post_wait_us;w->present+=end-submitted;
    if(frame>w->max)w->max=u32(frame);
    if(stats->draw_calls>w->draws)w->draws=stats->draw_calls;
    if(stats->triangles>w->triangles)w->triangles=stats->triangles;
    if(stats->mesh_bytes>w->mesh)w->mesh=stats->mesh_bytes;
    uint64_t now=sceKernelGetSystemTimeWide();
    if(now<profile.initial.time_us){five_profile_stop();return;}
    if(now-profile.initial.time_us<1000000u&&now<profile.until_us)return;
    FiveCpuReading last=read_cpu();
    if(last.time_us<=profile.initial.time_us){five_profile_stop();return;}
    s->window++;s->begin_us=profile.initial.time_us;s->end_us=last.time_us;s->frames=w->frames;
    s->os_cpu_result=last.result?last.result:profile.initial.result;
    s->cpu_active_mask=last.active_mask;
    s->cpu_valid_mask=five_profile_cpu_delta(&profile.initial,&last,s->cpu_busy_bp);
    s->frame_mean_us=u32(w->frame/w->frames);s->frame_max_us=w->max;
    s->frame_p95_upper_us=five_profile_percentile(w->bins,BINS,u32(w->frames),95,BIN_US,w->max);
    s->update_mean_us=u32(w->update/w->frames);s->fence_mean_us=u32(w->fence/w->frames);
    s->submit_mean_us=u32(w->submit/w->frames);s->post_wait_mean_us=u32(w->post/w->frames);
    s->present_mean_us=u32(w->present/w->frames);s->gap_mean_us=u32(w->gap/w->frames);
    s->peak_draws=w->draws;s->peak_triangles=w->triangles;s->peak_mesh_bytes=w->mesh;
    s->resource_errors=stats->resource_errors;
    SceKernelFreeMemorySizeInfo mem={.size=sizeof mem};
    s->memory_valid=sceKernelGetFreeMemorySize(&mem)==0&&mem.size_user>=0&&mem.size_cdram>=0&&mem.size_phycont>=0;
    s->free_user=s->memory_valid?(unsigned)mem.size_user:0;
    s->free_cdram=s->memory_valid?(unsigned)mem.size_cdram:0;
    s->free_phycont=s->memory_valid?(unsigned)mem.size_phycont:0;
    profile.initial=last;profile.ever=1;profile.live=last.time_us<profile.until_us;
    memset(w,0,sizeof *w);
    if(profile.log[0]){
        char text[1024];int bytes=five_profile_json(text,sizeof text);
        FILE *f=bytes?fopen(profile.log,"ab"):NULL;
        if(f){fprintf(f,"%s\n",text);fclose(f);}
    }
}
