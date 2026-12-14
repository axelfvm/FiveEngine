/* Only linked by the standalone hardware diagnostic. */
#include <psp2/power.h>
#include <psp2/razor_hud.h>
#include <psp2/sysmodule.h>
#include <psp2/kernel/cpu.h>

typedef struct {
    int mhz,razor_result;
    unsigned gpu_bp,frames,stream_mask,writer_mask,core3,errors;
} HardwareReading;
static atomic_uint writer_cpus;
static unsigned char buffers[2][65536] __attribute__((aligned(4096)));
static struct {
    int module,running,result;
    unsigned index,frames,bad;
    uint64_t busy,total;
} razor;
static char status_line[200];

static void hardware_stop(void){
    if(razor.running)sceRazorGpuLiveStop();
    if(razor.module)sceSysmoduleUnloadModule(SCE_SYSMODULE_RAZOR_HUD);
    razor.running=razor.module=0;
}
static void hardware_start(void){
    memset(&razor,0,sizeof razor);
    status_line[0]=0;
    atomic_store(&writer_cpus,0);
    five_cores_take(FIVE_CORE_STREAM);
    razor.result=sceSysmoduleLoadModule(SCE_SYSMODULE_RAZOR_HUD);
    if(razor.result<0)return;
    razor.module=1;
    razor.result=sceRazorGpuLiveSetMetricsGroup(SCE_RAZOR_GPU_LIVE_METRICS_GROUP_OVERVIEW_1);
    SceRazorGpuLiveResultInfo previous={0};
    if(!razor.result)razor.result=sceRazorGpuLiveSetBuffer(buffers[0],sizeof buffers[0],&previous);
    if(!razor.result)razor.result=sceRazorGpuLiveStart();
    razor.running=razor.result==0;
    if(!razor.running)hardware_stop();
}
/* Read only a returned buffer. Never treat missing or truncated data as idle. */
static void gpu_frame(void){
    if(!razor.running)return;
    SceRazorGpuLiveResultInfo info={0};
    unsigned old=razor.index;
    razor.index^=1;
    razor.result=sceRazorGpuLiveSetBuffer(buffers[razor.index],sizeof buffers[0],&info);
    if(razor.result){razor.bad=1;hardware_stop();return;}
    if(info.overflow_count){razor.bad=1;return;}
    if(!info.entry_count)return;
    if(info.result_data!=buffers[old]||info.buffer_size>sizeof buffers[0]){razor.bad=1;return;}
    unsigned offset=0;
    for(unsigned i=0;i<info.entry_count;i++){
        SceRazorGpuLiveEntryHeader h;
        unsigned left=info.buffer_size-offset;
        if(left<sizeof h){razor.bad=1;return;}
        memcpy(&h,buffers[old]+offset,sizeof h);
        if(h.entry_size<sizeof h||h.entry_size>left){razor.bad=1;return;}
        if(h.entry_type==SCE_RAZOR_LIVE_TRACE_METRIC_ENTRY_TYPE_FRAME){
            SceRazorGpuLiveEntryFrame f;
            if(h.entry_size<sizeof f){razor.bad=1;return;}
            memcpy(&f,buffers[old]+offset,sizeof f);
            if(!f.duration||f.gpu_activity_duration_time>f.duration){razor.bad=1;return;}
            razor.busy+=f.gpu_activity_duration_time;
            razor.total+=f.duration;
            razor.frames++;
        }
        offset+=h.entry_size;
    }
}
static HardwareReading hardware_window(const FiveProfileSample *s){
    HardwareReading h={.mhz=scePowerGetGpuClockFrequency(),.razor_result=razor.result,
        .stream_mask=five_cores_take(FIVE_CORE_STREAM),.writer_mask=atomic_exchange(&writer_cpus,0),
        .core3=five_cores_core3(),.errors=five_profile_log_errors()};
    if(!razor.bad&&razor.total){
        h.gpu_bp=(unsigned)(razor.busy*10000ull/razor.total);
        h.frames=razor.frames;
    }
    razor.busy=razor.total=razor.frames=razor.bad=0;
    char cpu[4][8],gpu[8]="--",clock[16]="--",mem[36]="--";
    for(unsigned i=0;i<4;i++){
        if(s->cpu_valid_mask&(1u<<i))snprintf(cpu[i],8,"%u%%",s->cpu_busy_bp[i]/100);
        else strcpy(cpu[i],"--");
    }
    if(h.frames)snprintf(gpu,sizeof gpu,"%u%%",h.gpu_bp/100);
    if(h.mhz>0)snprintf(clock,sizeof clock,"%d",h.mhz);
    if(s->memory_valid)snprintf(mem,sizeof mem,"%u/%u",s->free_user>>20,s->free_cdram>>20);
    snprintf(status_line,sizeof status_line,
        "CPU 0-3 %s %s %s %s | C3 %s | GPU %s %s MHz | Free RAM/CDRAM %s MiB | %s %u | Err %u",
        cpu[0],cpu[1],cpu[2],cpu[3],(h.stream_mask|h.writer_mask)&8?"used":"--",gpu,clock,mem,
        five_profile_active()?"REC":"END SELECT",s->window,h.errors);
    return h;
}
const char *five_hardware_status(void){
    return status_line[0]?status_line:"FiveEngine | Starting telemetry | START exit";
}
