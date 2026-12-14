#include "internal/cores.h"
#include "internal/profile.h"
#include <psp2/kernel/cpu.h>
#include "five_systems.h"
#include "five_project.h"
#include "five_terrain.h"
#include "five_city.h"
#include "frame_buffers.h"
#include "gpu_pool.h"
#include "internal/platform.h"
#include <psp2/kernel/threadmgr.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/sysmem.h>
#include <psp2/io/stat.h>
#include <psp2/net/net.h>
#include <psp2/sysmodule.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
static atomic_flag lock=ATOMIC_FLAG_INIT;
static atomic_uint stop;
enum { DEBUG_JSON_CAPACITY=4096 };
static char latest[DEBUG_JSON_CAPACITY],log_path[512];static unsigned sample_id;
static SceUID thread=-1;static int server=-1;static void *pool;
static int owns_net,owns_module;
void five_debug_publish(const FiveStats *frame){
    if(thread<0)return;
    FiveStreamStats s=five_stream_stats();FiveAudioStats a=five_audio_stats();FiveHdrStats h=five_hdr_stats();
    char json[DEBUG_JSON_CAPACITY];int n=snprintf(json,sizeof json,"{\"sample\":%u,\"time_us\":%llu,\"fps\":%.2f,\"update_ms\":%.3f,\"render_ms\":%.3f,\"draw_calls\":%u,\"triangles\":%u,\"mesh_bytes\":%u,\"resource_errors\":%u,\"stream_budget\":%u,\"stream_used\":%u,\"stream_pending\":%u,\"stream_errors\":%u,\"voices\":%u,\"audio_dropped\":%u,\"audio_underruns\":%u,\"audio_frames\":%llu,\"hdr_ready\":%u,\"hdr_errors\":%u,\"hdr_meter_updates\":%u}",
        ++sample_id,(unsigned long long)sceKernelGetProcessTimeWide(),frame->fps,frame->update_ms,frame->render_ms,frame->draw_calls,frame->triangles,frame->mesh_bytes,frame->resource_errors,s.budget_bytes,s.used_bytes,s.pending,s.errors,a.active_voices,a.dropped_commands,a.underruns,(unsigned long long)a.mixed_frames,h.ready,h.errors,h.meter_updates);
    if(n<0||n>=(int)sizeof json)return;
    FiveRenderFeaturesStats r=five_render_features_stats();
    int extra=snprintf(json+n-1,sizeof(json)-n+1,",\"shadow_updates\":%u,\"shadow_draws\":%u,\"skin_draws\":%u,\"water_draws\":%u,\"local_lights\":%u,\"shadow_bytes\":%u,\"feature_errors\":%u,\"solid_draws\":%u,\"prepared_draws\":%u,\"basic_draws\":%u}",r.shadow_updates,r.shadow_draws,r.skin_draws,r.water_draws,r.local_lights,r.shadow_bytes,r.errors,r.solid_draws,r.prepared_draws,r.basic_draws);
    if(extra<0||extra>=(int)(sizeof(json)-n+1))return;
    n+=extra-1;
    FiveContentStats c=five_content_stats();
    extra=snprintf(json+n-1,sizeof(json)-n+1,",\"logic_actors\":%u,\"logic_behaviors\":%u,\"logic_timers\":%u,\"logic_events_queued\":%u,\"logic_events_delivered\":%u,\"logic_events_dropped\":%u,\"logic_callbacks\":%u,\"logic_init_failures\":%u,\"scene_colliders\":%u}",c.actors,c.behaviors,c.timers,c.event_queue,c.events_delivered,c.event_drops,c.behavior_calls,c.behavior_failures,c.colliders);
    if(extra<0||extra>=(int)(sizeof(json)-n+1))return;
    n+=extra-1;
    extra=snprintf(json+n-1,sizeof(json)-n+1,",\"projects\":%u,\"scenes\":%u,\"scenes_loading\":%u,\"scenes_ready\":%u,\"content_errors\":%u,\"content_mesh_bytes\":%u,\"content_texture_bytes\":%u,\"content_audio_bytes\":%u,\"content_last_error\":%u}",c.projects,c.scenes,c.loading,c.ready,c.errors,c.mesh_bytes,c.texture_bytes,c.audio_bytes,c.last_error);
    if(extra<0||extra>=(int)(sizeof(json)-n+1))return;
    n+=extra-1;
    FrameBufferStats b=frame_buffers_stats();
    extra=snprintf(json+n-1,sizeof(json)-n+1,",\"fence_ms\":%.3f,\"submit_ms\":%.3f,\"swap_ms\":%.3f,\"worst_ms\":%.3f,\"material_hits\":%u,\"matrix_hits\":%u,\"uniform_peak\":%u,\"uniform_overflows\":%u,\"waits\":%u,\"drains\":%u,\"retired\":%u,\"reclaimed\":%u,\"forced\":%u,\"frame_errors\":%u}",
        frame->fence_ms,frame->submit_ms,frame->swap_ms,frame->worst_ms,frame->material_hits,frame->matrix_hits,b.uniform_peak,b.uniform_overflows,b.waits,b.drains,b.retired,b.reclaimed,b.forced,b.errors);
    if(extra<0||extra>=(int)(sizeof(json)-n+1))return;
    n+=extra-1;
    /* Free memory per type: shows whether the expanded budget is active. */
    SceKernelFreeMemorySizeInfo mem={.size=sizeof mem};
    if(sceKernelGetFreeMemorySize(&mem)<0)mem=(SceKernelFreeMemorySizeInfo){0};
    extra=snprintf(json+n-1,sizeof(json)-n+1,",\"free_user\":%d,\"free_cdram\":%d,\"free_phycont\":%d,\"cores_main\":%u,\"cores_jobs\":%u,\"cores_stream\":%u,\"cores_audio\":%u,\"main_pinned\":%d,\"core3\":%d,\"release\":%d,\"build\":\"%s\",\"mesh_pool_bytes\":%u,\"mesh_pool_used\":%u,\"mesh_pool_peak\":%u,\"mesh_pool_fallbacks\":%u}",
        mem.size_user,mem.size_cdram,mem.size_phycont,five_cores_take(FIVE_CORE_MAIN),five_cores_take(FIVE_CORE_JOBS),five_cores_take(FIVE_CORE_STREAM),five_cores_take(FIVE_CORE_AUDIO),five_runtime_main_pinned(),five_runtime_info().core3,five_runtime_info().release,five_runtime_info().version,gpu_pool_stats().bytes,gpu_pool_stats().used,gpu_pool_stats().peak,gpu_pool_stats().fallbacks);
    if(extra<0||extra>=(int)(sizeof(json)-n+1))return;
    n+=extra-1;
    FiveTerrainStats terrain=five_terrain_stats();
    if(terrain.queries||terrain.coarse||terrain.errors||terrain.gaps){
        extra=snprintf(json+n-1,sizeof(json)-n+1,",\"terrain\":{\"hd\":%u,\"lod\":%u,\"slod\":%u,\"pending\":%u,\"mesh\":%u,\"texture\":%u,\"changes\":%u,\"loads\":%u,\"evictions\":%u,\"blocked\":%u,\"errors\":%u,\"gaps\":%u,\"queries\":%u,\"misses\":%u}}",
            terrain.hd,terrain.lod,terrain.coarse,terrain.pending,terrain.mesh_bytes,terrain.texture_bytes,
            terrain.changes,terrain.loads,terrain.evictions,terrain.blocked,terrain.errors,terrain.gaps,terrain.queries,terrain.misses);
        if(extra<0||extra>=(int)(sizeof(json)-n+1))return;
        n+=extra-1;
    }
    FiveCityStats city=five_city_stats();
    if(city.reads||city.errors){
        extra=snprintf(json+n-1,sizeof(json)-n+1,",\"city\":{\"pages\":%u,\"hd\":%u,\"lod\":%u,\"slod\":%u,\"atlases\":%u,\"mesh\":%u,\"texture\":%u,\"peak_mesh\":%u,\"peak_texture\":%u,\"pending\":%u,\"reads\":%u,\"swaps\":%u,\"evictions\":%u,\"atlas_loads\":%u,\"hits\":%u,\"errors\":%u,\"blocked\":%u,\"buildings\":%u,\"props\":%u,\"trees\":%u,\"steps\":%u,\"contacts\":%u,\"ceilings\":%u,\"walls\":%u,\"missing\":%u}}",
            city.pages,city.hd,city.lod,city.slod,city.atlases,city.mesh_bytes,city.texture_bytes,city.peak_mesh,city.peak_texture,
            city.pending,city.reads,city.swaps,city.evictions,city.atlas_loads,city.atlas_hits,city.errors,city.blocked,
            city.buildings,city.props,city.trees,city.steps,city.contacts,city.ceilings,city.walls,city.missing);
        if(extra<0||extra>=(int)(sizeof(json)-n+1))return;
        n+=extra-1;
    }
    char profile[1024];
    if(five_profile_json(profile,sizeof profile)){
        extra=snprintf(json+n-1,sizeof(json)-n+1,",\"profile\":%s}",profile);
        if(extra<0||extra>=(int)(sizeof(json)-n+1))return;
        n+=extra-1;
    }
    if(atomic_flag_test_and_set_explicit(&lock,memory_order_acquire))return;
    memcpy(latest,json,n+1);atomic_flag_clear_explicit(&lock,memory_order_release);
}
static int send_text(int client,const char *data,unsigned bytes){
    unsigned at=0;for(unsigned attempts=0;at<bytes&&attempts<100;attempts++){
        int n=sceNetSend(client,data+at,bytes-at,SCE_NET_MSG_DONTWAIT);if(n>0)at+=n;else sceKernelDelayThread(1000);
    }return at==bytes;
}
static void response(int client,const char *snapshot){
    char request[512]={0};unsigned used=0;
    for(unsigned tries=0;tries<100;tries++){
        int n=sceNetRecv(client,request+used,sizeof(request)-1-used,SCE_NET_MSG_DONTWAIT);
        if(n>0){used+=n;request[used]=0;if(strstr(request,"\r\n"))break;if(used==sizeof(request)-1)return;}
        else if(n==0)return;else sceKernelDelayThread(1000);
    }
    int valid=!strncmp(request,"GET /status ",12)||!strncmp(request,"GET / ",6);
    const char *body=valid?snapshot:"{\"error\":\"not found\"}";char header[256];unsigned bytes=strlen(body);
    int n=snprintf(header,sizeof header,"HTTP/1.1 %s\r\nContent-Type: application/json\r\nContent-Length: %u\r\nCache-Control: no-store\r\nConnection: close\r\n\r\n",valid?"200 OK":"404 Not Found",bytes);
    if(n>0&&n<(int)sizeof header&&send_text(client,header,n))send_text(client,body,bytes);
}
static int debug_worker(SceSize size,void *arg){
    (void)size;(void)arg;char snapshot[DEBUG_JSON_CAPACITY]="{}",logged[DEBUG_JSON_CAPACITY]="";
    while(!atomic_load_explicit(&stop,memory_order_acquire)){
        if(!atomic_flag_test_and_set_explicit(&lock,memory_order_acquire)){strcpy(snapshot,latest);atomic_flag_clear_explicit(&lock,memory_order_release);}
        if(log_path[0]&&strcmp(snapshot,logged)){
            FILE *f=fopen(log_path,"ab");if(f){fprintf(f,"%s\n",snapshot);fclose(f);strcpy(logged,snapshot);}
        }
        SceNetSockaddrIn peer={0};unsigned peer_size=sizeof peer;
        int client=sceNetAccept(server,(SceNetSockaddr*)&peer,&peer_size);if(client>=0){response(client,snapshot);sceNetSocketClose(client);}else sceKernelDelayThread(10000);
    }return 0;
}
int five_debug_start(unsigned port,const char *directory){
    if(thread>=0||!five_runtime_ready()||five_runtime_drawing()||port<1024||port>65535)return 0;
    owns_module=sceSysmoduleLoadModule(SCE_SYSMODULE_NET)>=0;if(!owns_module)return 0;
    pool=malloc(512*1024);if(!pool){five_debug_shutdown();return 0;}
    SceNetInitParam init={pool,512*1024,0};owns_net=sceNetInit(&init)>=0;if(!owns_net){five_debug_shutdown();return 0;}
    server=sceNetSocket("FiveDebug",SCE_NET_AF_INET,SCE_NET_SOCK_STREAM,0);if(server<0){five_debug_shutdown();return 0;}
    int one=1;sceNetSetsockopt(server,SCE_NET_SOL_SOCKET,SCE_NET_SO_REUSEADDR,&one,sizeof one);
    SceNetSockaddrIn addr={0};addr.sin_len=sizeof addr;addr.sin_family=SCE_NET_AF_INET;addr.sin_port=sceNetHtons(port);
    if(sceNetBind(server,(const void*)&addr,sizeof addr)<0||sceNetListen(server,8)<0){five_debug_shutdown();return 0;}
    if(sceNetSetsockopt(server,SCE_NET_SOL_SOCKET,SCE_NET_SO_NBIO,&one,sizeof one)<0){five_debug_shutdown();return 0;}
    log_path[0]=0;if(directory&&directory[0]){sceIoMkdir(directory,0777);if(!five_data_path(log_path,sizeof log_path,directory,"telemetry.jsonl")){five_debug_shutdown();return 0;}}
    atomic_store(&stop,0);strcpy(latest,"{}");sample_id=0;
    thread=sceKernelCreateThread("FiveDebug",debug_worker,0x10000101,32768,0,five_cores_support_mask(),NULL);
    if(thread<0||sceKernelStartThread(thread,0,NULL)<0){if(thread>=0){sceKernelDeleteThread(thread);thread=-1;}five_debug_shutdown();return 0;}
    return 1;
}
void five_debug_shutdown(void){
    if(thread>=0){atomic_store_explicit(&stop,1,memory_order_release);sceKernelWaitThreadEnd(thread,NULL,NULL);sceKernelDeleteThread(thread);thread=-1;}
    if(server>=0){sceNetSocketClose(server);server=-1;}if(owns_net){sceNetTerm();owns_net=0;}free(pool);pool=NULL;
    if(owns_module){sceSysmoduleUnloadModule(SCE_SYSMODULE_NET);owns_module=0;}
}
