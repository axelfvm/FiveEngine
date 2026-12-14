#include "internal/profile.h"
#include "internal/cores.h"
#include <stdatomic.h>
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
/* One producer and one consumer. A full 120-second capture fits even if
 * storage stalls. Sessions share the writer until the runtime shuts down. */
enum { LOG_CAPACITY=128 };
#ifdef FIVE_HARDWARE_DEBUG
#include "hardware_debug.inc"
#endif
typedef struct {
    FiveProfileSample sample;
    unsigned active;
#ifdef FIVE_HARDWARE_DEBUG
    HardwareReading hw;
#endif
} LogEntry;
static struct {
    LogEntry entries[LOG_CAPACITY];
    atomic_uint head,tail,errors;
    char path[512];
} writer;
static SceUID log_thread=-1,log_wake=-1;
static int format_sample(char *out,unsigned size,const FiveProfileSample *s,unsigned active);

static int append_sample(const LogEntry *entry){
    char text[1536];
    int bytes=format_sample(text,sizeof text,&entry->sample,entry->active);
    if(!bytes)return 0;
#ifdef FIVE_HARDWARE_DEBUG
    int cpu=sceKernelGetCpuId();
    if(cpu>=0&&cpu<4)atomic_fetch_or(&writer_cpus,1u<<cpu);
    const HardwareReading *h=&entry->hw;
    const FiveProfileSample *s=&entry->sample;
    char gpu[16]="null",clock[16]="null";
    if(h->frames)snprintf(gpu,sizeof gpu,"%u.%02u",h->gpu_bp/100,h->gpu_bp%100);
    if(h->mhz>0)snprintf(clock,sizeof clock,"%d",h->mhz);
    int n=snprintf(text+bytes-1,sizeof text-bytes+1,
        ",\"fps\":%.2f,\"gpu_mhz\":%s,\"razor_frame_busy_pct\":%s,\"razor_frames\":%u,\"razor_result\":%d,"
        "\"core3\":%u,\"cores_stream\":%u,\"cores_writer\":%u,\"core3_used\":%u,\"log_errors\":%u,\"build\":\"%s\"}",
        s->frames*1000000.0/(s->end_us-s->begin_us),clock,gpu,h->frames,h->razor_result,
        h->core3,h->stream_mask,h->writer_mask,((h->stream_mask|h->writer_mask)>>3)&1u,h->errors,FIVE_BUILD_VERSION);
    if(n<=0||(unsigned)n>=sizeof text-bytes+1)return 0;
    bytes+=n-1;
#endif
    FILE *file=fopen(writer.path,"ab");
    if(!file)return 0;
    int written=fprintf(file,"%s\n",text);
    return fclose(file)==0&&written==bytes+1;
}
static int log_worker(SceSize size,void *args){
    (void)size;(void)args;
    unsigned tail=0;
    while(sceKernelWaitSema(log_wake,1,NULL)>=0){
        /* One token per entry plus a final token for shutdown. */
        if(tail==atomic_load_explicit(&writer.head,memory_order_acquire))break;
        if(!append_sample(&writer.entries[tail%LOG_CAPACITY]))
            atomic_fetch_add(&writer.errors,1);
        atomic_store_explicit(&writer.tail,++tail,memory_order_release);
    }
    return 0;
}
static void start_writer(void){
    if(log_thread>=0)return;
#ifdef FIVE_HARDWARE_DEBUG
    const char *root="ux0:data/fiveengine";
#else
    const char *root=five_runtime_root();
#endif
    if(!root||!five_data_path(writer.path,sizeof writer.path,root,"profile.jsonl"))return;
    log_wake=sceKernelCreateSema("FiveProfileWake",0,0,LOG_CAPACITY+1,NULL);
    if(log_wake<0)return;
    log_thread=sceKernelCreateThread("FiveProfile",log_worker,0x10000101,32768,0,five_cores_support_mask(),NULL);
    if(log_thread>=0&&sceKernelStartThread(log_thread,0,NULL)>=0)return;
    if(log_thread>=0)sceKernelDeleteThread(log_thread);
    sceKernelDeleteSema(log_wake);
    log_thread=log_wake=-1;
}
static void enqueue_sample(const FiveProfileSample *s,unsigned active){
    LogEntry entry={.sample=*s,.active=active};
#ifdef FIVE_HARDWARE_DEBUG
    entry.hw=hardware_window(s);
    if(!active)hardware_stop();
#endif
    unsigned head=atomic_load_explicit(&writer.head,memory_order_relaxed);
    if(log_thread<0||head-atomic_load_explicit(&writer.tail,memory_order_acquire)>=LOG_CAPACITY){
        atomic_fetch_add(&writer.errors,1);
        return;
    }
    writer.entries[head%LOG_CAPACITY]=entry;
    atomic_store_explicit(&writer.head,head+1,memory_order_release);
    sceKernelSignalSema(log_wake,1);
}
unsigned five_profile_log_errors(void){return atomic_load(&writer.errors);}
void five_profile_reset(void){
#ifdef FIVE_HARDWARE_DEBUG
    hardware_stop();
#endif
    if(log_thread>=0){
        sceKernelSignalSema(log_wake,1);
        sceKernelWaitThreadEnd(log_thread,NULL,NULL);
        sceKernelDeleteThread(log_thread);
        sceKernelDeleteSema(log_wake);
        log_thread=log_wake=-1;
    }
    atomic_store(&writer.head,0);
    atomic_store(&writer.tail,0);
    atomic_store(&writer.errors,0);
    memset(&profile,0,sizeof profile);
}
int five_profile_start(unsigned ms){
    if(!five_runtime_ready()||five_runtime_drawing()||ms<1000||ms>120000||profile.pending||profile.live)return 0;
    memset(&profile,0,sizeof profile);
    profile.pending=ms;
    start_writer();
#ifdef FIVE_HARDWARE_DEBUG
    hardware_start();
#endif
    return 1;
}
void five_profile_stop(void){
    if(!five_runtime_drawing()){profile.pending=profile.live=0;}
}

int five_profile_active(void){return profile.pending||profile.live;}
int five_profile_latest(FiveProfileSample *out){
    if(!out||!profile.ever)return 0;
    *out=profile.latest;return 1;
}
static void pct(char text[12],unsigned valid,unsigned bp){
    if(valid)snprintf(text,12,"%u.%02u",bp/100u,bp%100u);
    else memcpy(text,"null",5);
}
static int format_sample(char *out,unsigned size,const FiveProfileSample *s,unsigned active){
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
        active,s->pid,(unsigned long long)s->session_us,s->window,
        (unsigned long long)s->begin_us,(unsigned long long)s->end_us,(unsigned long long)s->frames,
        s->os_cpu_result,s->cpu_active_mask,s->cpu_valid_mask,value[0],value[1],value[2],value[3],
        s->frame_mean_us,s->frame_p95_upper_us,s->frame_max_us,s->update_mean_us,s->fence_mean_us,
        s->submit_mean_us,s->post_wait_mean_us,s->present_mean_us,s->gap_mean_us,
        s->peak_draws,s->peak_triangles,s->peak_mesh_bytes,s->resource_errors,mem);
    return n>0&&(unsigned)n<size?n:0;
}
int five_profile_json(char *out,unsigned size){
    if(!out||!size||!profile.ever)return 0;
    return format_sample(out,size,&profile.latest,five_profile_active());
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
#ifdef FIVE_HARDWARE_DEBUG
    gpu_frame();
#endif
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
    enqueue_sample(s,profile.live);
}
