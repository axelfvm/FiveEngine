#include "internal/cores.h"
#include "internal/profile.h"
#include <psp2/kernel/cpu.h>
#include "five_systems.h"
#include "internal/platform.h"
#include "internal/environment.h"
#include "hdr_backend.h"
#include "frame_buffers.h"
#include "gpu_pool.h"
#include "internal/touch.h"
#include <psp2/touch.h>
#include "internal/mipmap.h"
#include <vita2d.h>
#include <psp2/ctrl.h>
#include <psp2/display.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>
#include <psp2/kernel/sysmem.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
/* GPU resources never move while submitted. The low 8 bits encode slot+1. */
enum {RESOURCE_CAPACITY=255};
_Static_assert(RESOURCE_CAPACITY<=255,"resource index must fit nonzero handle byte");
typedef struct {vita2d_color_vertex *vertices;uint16_t *indices;SceUID memory;unsigned count,bytes,generation,kind,bones,instances,vertex_count;FiveMesh twin;FiveWaterConfig water;} Mesh;
typedef struct {vita2d_texture *texture;unsigned generation,references;} Texture;
static Mesh meshes[RESOURCE_CAPACITY];
static Texture textures[RESOURCE_CAPACITY];
static FiveConfig config;
static FiveStats stats;
static int running,initialized,drawing;
/* Reuse the color shader linked by vita2d, supplying our own U16 stream. */
extern SceGxmVertexProgram *_vita2d_colorVertexProgram;
extern SceGxmFragmentProgram *_vita2d_colorFragmentProgram;
extern const SceGxmProgramParameter *_vita2d_colorWvpParam;
static unsigned generation(unsigned g){return g>=0xffffffu?1:g+1;}
static unsigned slot(uint32_t handle){unsigned i=(handle&255u)-1u;return i<RESOURCE_CAPACITY?i:RESOURCE_CAPACITY;}
void five_quit(void){running=0;}
const FiveStats *five_stats(void){return &stats;}
void five_debug_publish(const FiveStats *frame);
static void error(void){stats.resource_errors++;}
int five_runtime_ready(void){return initialized;}
int five_runtime_drawing(void){return drawing;}
const char *five_runtime_root(void){return config.data_root;}
void five_runtime_error(void){error();}
FiveMesh five_mesh_create(const FiveVertex *v,unsigned count,const uint16_t *indices,unsigned n){
    if(!initialized||drawing||!v||!count||count>65535||!indices||!n||n%3||n>65535){error();return 0;}
    for(unsigned i=0;i<count;i++)if(!isfinite(v[i].x)||!isfinite(v[i].y)||!isfinite(v[i].z)){error();return 0;}
    for(unsigned i=0;i<n;i++)if(indices[i]>=count){error();return 0;}
    unsigned s=0;while(s<RESOURCE_CAPACITY&&meshes[s].vertices)s++;if(s==RESOURCE_CAPACITY){error();return 0;}
    unsigned bytes=count*sizeof(vita2d_color_vertex)+n*sizeof(uint16_t),aligned=(bytes+4095u)&~4095u;
    SceUID memory=sceKernelAllocMemBlock("FiveMesh",SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE,aligned,NULL);void *base=NULL;
    if(memory<0){error();return 0;}
    if(sceKernelGetMemBlockBase(memory,&base)<0||sceGxmMapMemory(base,aligned,SCE_GXM_MEMORY_ATTRIB_READ)<0){sceKernelFreeMemBlock(memory);error();return 0;}
    vita2d_color_vertex *vertices=base;
    for(unsigned i=0;i<count;i++){FiveVertex p=v[i];vertices[i]=(vita2d_color_vertex){p.x,p.y,p.z,p.color};}
    Mesh *m=meshes+s;m->vertices=vertices;
    m->indices=(uint16_t*)(vertices+count);
    memcpy(m->indices,indices,n*sizeof *indices);
    m->memory=memory;m->count=n;m->bytes=aligned;m->kind=0;m->instances=0;m->generation=generation(m->generation);
    stats.mesh_bytes+=aligned;return (m->generation<<8)|(s+1);
}
static void release_mesh(void *ptr,int id){
    if(!id){gpu_pool_free(ptr);return;}
    sceGxmUnmapMemory(ptr);
    sceKernelFreeMemBlock(id);
}
static void release_texture(void *ptr,int id){
    (void)id;
    vita2d_free_texture(ptr);
}
void five_mesh_destroy(FiveMesh handle){
    unsigned i=slot(handle);if(i==RESOURCE_CAPACITY||!meshes[i].vertices||meshes[i].generation!=(handle>>8)){error();return;}
    if(drawing){error();return;}
    Mesh *m=meshes+i;FiveMesh twin=m->twin;m->twin=0;
    frame_retire(m->vertices,m->memory,release_mesh);m->indices=NULL;
    stats.mesh_bytes-=m->bytes;m->vertices=NULL;m->count=m->bytes=0;
    /* An automatic instanced twin is owned by its source mesh. */
    if(twin)five_mesh_destroy(twin);
}
void five_mesh_draw(FiveMesh handle,const FiveMat4 *mvp){
    unsigned i=slot(handle);if(!drawing||!mvp||i==RESOURCE_CAPACITY||!meshes[i].vertices||meshes[i].kind||meshes[i].generation!=(handle>>8)){error();return;}
    for(unsigned j=0;j<16;j++)if(!isfinite(mvp->m[j])){error();return;}
    void *params=frame_uniforms_allocate(sizeof *mvp);
    if(!params){error();return;}
    SceGxmContext *ctx=vita2d_get_context();sceGxmSetFrontDepthFunc(ctx,SCE_GXM_DEPTH_FUNC_LESS_EQUAL);sceGxmSetFrontDepthWriteEnable(ctx,SCE_GXM_DEPTH_WRITE_ENABLED);
    sceGxmSetVertexProgram(ctx,_vita2d_colorVertexProgram);
    sceGxmSetFragmentProgram(ctx,_vita2d_colorFragmentProgram);
    sceGxmSetBackPolygonMode(ctx,SCE_GXM_POLYGON_MODE_TRIANGLE_FILL);
    int failed=sceGxmSetVertexDefaultUniformBuffer(ctx,params)<0||
        sceGxmSetUniformDataF(params,_vita2d_colorWvpParam,0,16,mvp->m)<0||
        sceGxmSetVertexStream(ctx,0,meshes[i].vertices)<0||
        sceGxmDraw(ctx,SCE_GXM_PRIMITIVE_TRIANGLES,SCE_GXM_INDEX_FORMAT_U16,meshes[i].indices,meshes[i].count)<0;
    sceGxmSetFrontDepthWriteEnable(ctx,SCE_GXM_DEPTH_WRITE_DISABLED);sceGxmSetFrontDepthFunc(ctx,SCE_GXM_DEPTH_FUNC_ALWAYS);
    if(failed){error();return;}
    stats.draw_calls++;stats.triangles+=meshes[i].count/3;
}
/* Mipmapped linear RGBA8 texture, or NULL when the size has no chain, the
 * setting is off, or allocation fails (callers then keep a single level). */
static vita2d_texture *mip_texture(const uint32_t *pixels,unsigned w,unsigned h){
    unsigned levels=five_texture_mipmaps_enabled()?five_mip_levels(w,h):1;
    if(levels<2)return NULL;
    size_t bytes=five_mip_chain_bytes(w,h,levels);unsigned row=((w+7u)&~7u)*4u;
    unsigned rows=(unsigned)((bytes+row-1)/row);
    if(rows>4096)return NULL;
    vita2d_texture *t=vita2d_create_empty_texture(w,rows);if(!t)return NULL;
    void *data=vita2d_texture_get_datap(t);five_mip_build(pixels,w,h,levels,data);
    if(sceGxmTextureInitLinear(&t->gxm_tex,data,SCE_GXM_TEXTURE_FORMAT_A8B8G8R8,w,h,levels)<0){vita2d_free_texture(t);return NULL;}
    sceGxmTextureSetMinFilter(&t->gxm_tex,SCE_GXM_TEXTURE_FILTER_LINEAR);
    sceGxmTextureSetMagFilter(&t->gxm_tex,SCE_GXM_TEXTURE_FILTER_LINEAR);
    sceGxmTextureSetMipFilter(&t->gxm_tex,SCE_GXM_TEXTURE_MIP_FILTER_ENABLED);
    return t;
}
/* Replaces a decoded single-level RGBA8 texture by its mipmapped copy. */
static vita2d_texture *mipmap_loaded(vita2d_texture *t){
    unsigned w=vita2d_texture_get_width(t),h=vita2d_texture_get_height(t);
    if(vita2d_texture_get_format(t)!=SCE_GXM_TEXTURE_FORMAT_A8B8G8R8||five_mip_levels(w,h)<2||!five_texture_mipmaps_enabled())return t;
    uint32_t *pixels=malloc((size_t)w*h*4);if(!pixels)return t;
    const unsigned char *src=vita2d_texture_get_datap(t);unsigned stride=vita2d_texture_get_stride(t);
    for(unsigned y=0;y<h;y++)memcpy(pixels+(size_t)y*w,src+(size_t)y*stride,w*4);
    vita2d_texture *m=mip_texture(pixels,w,h);free(pixels);
    if(!m)return t;
    vita2d_free_texture(t);return m;
}
FiveTexture five_texture_load(const char *name){
    char path[512];if(!initialized||drawing||!five_data_path(path,sizeof path,config.data_root,name)){error();return 0;}
    unsigned i=0;while(i<RESOURCE_CAPACITY&&textures[i].texture)i++;if(i==RESOURCE_CAPACITY){error();return 0;}
    vita2d_texture *texture=vita2d_load_PNG_file(path);if(!texture){error();return 0;}
    texture=mipmap_loaded(texture);
    textures[i].texture=texture;textures[i].references=0;textures[i].generation=generation(textures[i].generation);return (textures[i].generation<<8)|(i+1);
}
void five_texture_destroy(FiveTexture handle){
    unsigned i=slot(handle);if(drawing||i==RESOURCE_CAPACITY||textures[i].references||!textures[i].texture||textures[i].generation!=(handle>>8)){error();return;}
    frame_retire(textures[i].texture,0,release_texture);textures[i].texture=NULL;
}
void five_sprite_draw(FiveTexture handle,float x,float y,float sx,float sy){
    unsigned i=slot(handle);if(!drawing||i==RESOURCE_CAPACITY||!textures[i].texture||textures[i].generation!=(handle>>8)){error();return;}
    vita2d_draw_texture_scale(textures[i].texture,x,y,sx,sy);stats.draw_calls++;stats.triangles+=2;
}
void five_rectangle(float x,float y,float w,float h,uint32_t color){
    if(!drawing)return;
    vita2d_draw_rectangle(x,y,w,h,color);stats.draw_calls++;stats.triangles+=2;
}
#include "surface.inc"
#include "five_post.inc"
static uint32_t buttons(unsigned raw){
    const unsigned native[]={SCE_CTRL_UP,SCE_CTRL_DOWN,SCE_CTRL_LEFT,SCE_CTRL_RIGHT,SCE_CTRL_CROSS,SCE_CTRL_CIRCLE,SCE_CTRL_SQUARE,SCE_CTRL_TRIANGLE,SCE_CTRL_LTRIGGER,SCE_CTRL_RTRIGGER,SCE_CTRL_START,SCE_CTRL_SELECT};
    uint32_t mapped=0;for(unsigned i=0;i<12;i++)if(raw&native[i])mapped|=1u<<i;return mapped;
}
/* Declared by the system stubs but missing from the SDK headers. */
int sceKernelChangeThreadCpuAffinityMask(SceUID thid,int mask);
/* The presenting thread is pinned to user core 0 so it does not share cores
 * 1 and 2 with the job workers; measured on hardware it otherwise floated
 * on cores 1 and 2. 1 when pinned, 0 when the system refused. */
static int main_pinned;
int five_runtime_main_pinned(void){return main_pinned;}
#ifndef FIVE_BUILD_VERSION
#define FIVE_BUILD_VERSION "dev"
#endif
#ifndef FIVE_BUILD_RELEASE
#define FIVE_BUILD_RELEASE 0
#endif
/* Debug stamp. Builds from tools/build.py embed it pre-rasterized on the PC
 * (one texture draw per frame); other builds fall back to the system font. */
#ifdef FIVE_OVERLAY_IMAGE
#include "overlay_text.h"
#endif
static int overlay_enabled=!FIVE_BUILD_RELEASE;
static vita2d_pgf *overlay_font;
static vita2d_texture *overlay_texture;
static char overlay_text[128];
FiveRuntimeInfo five_runtime_info(void){
    return (FiveRuntimeInfo){FIVE_BUILD_VERSION,FIVE_BUILD_RELEASE,five_cores_core3(),main_pinned,overlay_enabled};
}
void five_debug_overlay(int enabled){overlay_enabled=enabled!=0;}
static void overlay_draw(void){
    if(!overlay_enabled)return;
#ifdef FIVE_OVERLAY_IMAGE
    if(!overlay_texture){
        if(!(overlay_texture=vita2d_create_empty_texture(FIVE_OVERLAY_W,FIVE_OVERLAY_H))){overlay_enabled=0;return;}
        unsigned char *dst=vita2d_texture_get_datap(overlay_texture);unsigned stride=vita2d_texture_get_stride(overlay_texture);
        const unsigned char *src=five_overlay_rgba[five_cores_core3()?1:0];
        for(unsigned y=0;y<FIVE_OVERLAY_H;y++)memcpy(dst+y*stride,src+y*FIVE_OVERLAY_W*4,FIVE_OVERLAY_W*4);
    }
    vita2d_draw_texture(overlay_texture,960-4-FIVE_OVERLAY_W,544-4-FIVE_OVERLAY_H);
#else
    if(!overlay_font&&!(overlay_font=vita2d_load_default_pgf())){overlay_enabled=0;return;}
    if(!overlay_text[0])snprintf(overlay_text,sizeof overlay_text,"FiveEngine %s %s | core3 %s",
        FIVE_BUILD_VERSION,FIVE_BUILD_RELEASE?"release":"debug",five_cores_core3()?"on":"off");
    const float scale=.6f;
    int x=960-6-vita2d_pgf_text_width(overlay_font,scale,overlay_text),y=544-7;
    vita2d_pgf_draw_text(overlay_font,x+1,y+1,RGBA8(0,0,0,200),scale,overlay_text);
    vita2d_pgf_draw_text(overlay_font,x,y,RGBA8(255,255,255,230),scale,overlay_text);
#endif
}
/* Front and back touch panels: sampling started once, mapped per panel. */
static FiveTouchPanel touch_state[2];
static FiveTouchArea touch_area[2];
static void touch_start(void){
    int tv=sceKernelIsPSVitaTV()>0;
    for(unsigned port=0;port<2;port++){
        SceTouchPanelInfo info;memset(&touch_state[port],0,sizeof touch_state[port]);
        if(tv||sceTouchSetSamplingState(port,SCE_TOUCH_SAMPLING_STATE_START)<0||sceTouchGetPanelInfo(port,&info)<0)continue;
        sceTouchEnableTouchForce(port);
        touch_area[port]=(FiveTouchArea){info.minAaX,info.minAaY,info.maxAaX,info.maxAaY,info.minForce,info.maxForce};
        touch_state[port].available=1;
    }
}
static void touch_read(FiveInput *input){
    for(unsigned port=0;port<2;port++){
        FiveTouchPanel *panel=touch_state+port;
        if(panel->available){
            SceTouchData data;FiveTouchRaw raw[SCE_TOUCH_MAX_REPORT];unsigned n=0;
            if(sceTouchPeek(port,&data,1)>=0)
                for(unsigned i=0;i<data.reportNum&&i<SCE_TOUCH_MAX_REPORT;i++)
                    raw[n++]=(FiveTouchRaw){data.report[i].id,data.report[i].x,data.report[i].y,data.report[i].force};
            five_touch_update(panel,touch_area+port,raw,n);
        }
        input->touch[port]=*panel;
    }
}
int five_run(const FiveConfig *settings,const FiveApplication *app){
    if(initialized||!settings||!app||!app->draw||!settings->data_root||(settings->fps&&settings->fps!=30&&settings->fps!=60)||!isfinite(settings->deadzone)||settings->deadzone<0||settings->deadzone>=1)return 1;
    main_pinned=sceKernelChangeThreadCpuAffinityMask(sceKernelGetThreadId(),SCE_KERNEL_CPU_MASK_USER_0)>=0;
    five_cores_detect3();
    touch_start();
    config=*settings;stats=(FiveStats){0};if(vita2d_init_advanced(2*1024*1024)<0)return 2;
    initialized=running=1;vita2d_set_vblank_wait(config.fps!=0);vita2d_set_clear_color(config.clear_color);sceCtrlSetSamplingMode(SCE_CTRL_MODE_ANALOG);
    five_profile_reset();
    int loaded=!app->load||app->load(app->user),result=loaded?0:3;
    if(loaded&&!FIVE_BUILD_RELEASE)five_profile_flag(config.data_root);
    uint64_t previous=sceKernelGetProcessTimeWide(),window=previous,awake=0,update_us=0,render_us=0;uint64_t fences=0,submissions=0,swaps=0,worst=0;
    unsigned frames=0,previous_buttons=0;
    printf("FiveEngine start fps=%u\n",config.fps);
    while(loaded&&running){
        uint64_t start=sceKernelGetProcessTimeWide();float dt=(start-previous)/1000000.f;previous=start;if(dt>.08f)dt=.08f;
        if(start>=awake){sceKernelPowerTick(SCE_KERNEL_POWER_TICK_DEFAULT);awake=start+10000000;}
        SceCtrlData pad={0};sceCtrlPeekBufferPositive(0,&pad,1);unsigned held=buttons(pad.buttons);
        FiveInput input;memset(&input,0,sizeof input);
        input.held=held;input.pressed=held&~previous_buttons;input.released=previous_buttons&~held;
        input.move_x=five_axis(pad.lx,config.deadzone);input.move_y=five_axis(pad.ly,config.deadzone);
        input.look_x=five_axis(pad.rx,config.deadzone);input.look_y=five_axis(pad.ry,config.deadzone);previous_buttons=held;
        touch_read(&input);
        five_cores_note(FIVE_CORE_MAIN);
        if(app->update)app->update(app->user,&input,dt);
        if(!running)break;
        uint64_t before=sceKernelGetProcessTimeWide();update_us+=before-start;
        frame_buffers_begin(1);frame_uniforms_begin(1);
        uint64_t ready=sceKernelGetProcessTimeWide();fences+=ready-before;
        stats.material_hits=stats.matrix_hits=0;
        begin_surface_pass();shadow_render();
#ifdef FIVE_DISTRICT_EFFECTS
        stats.material_hits=stats.matrix_hits=0;
#endif
        begin_surface_pass();
        vita2d_texture *target=hdr_begin_target();
        int using_hdr=target!=NULL;
        if(!target)target=post_target();
        hdr_scene_mode(using_hdr);vita2d_start_drawing_advanced(target,0);
        if(using_hdr){sceGxmSetDefaultRegionClipAndViewport(vita2d_get_context(),vita2d_texture_get_width(target)-1,vita2d_texture_get_height(target)-1);hdr_clear(config.clear_color);}
        else{sceGxmSetDefaultRegionClipAndViewport(vita2d_get_context(),959,543);vita2d_clear_screen();}
        drawing=1;stats.draw_calls=stats.triangles=0;
        app->draw(app->user);drawing=0;
        post_counters.scene_wait_us=post_counters.present_submit_us=0;
        if(target){
            vita2d_end_drawing();uint64_t wait=sceKernelGetProcessTimeWide();vita2d_wait_rendering_done();
            post_counters.scene_wait_us=(unsigned)(sceKernelGetProcessTimeWide()-wait);
            vita2d_texture *resolved=using_hdr?hdr_resolve(target):target;
            vita2d_start_drawing();post_screen_state();post_present(resolved);
        }
        if(post_overlay){post_screen_state();drawing=1;post_overlay(post_overlay_user);drawing=0;}
        if(overlay_enabled){post_screen_state();overlay_draw();}
        frame_buffers_arm_end();vita2d_end_drawing();frame_buffers_finish();uint64_t submitted=sceKernelGetProcessTimeWide();
        render_us+=submitted-before;submissions+=submitted-ready;
        vita2d_swap_buffers();if(config.fps==30)sceDisplayWaitVblankStart();frames++;stats.frames++;
        uint64_t now=sceKernelGetProcessTimeWide();swaps+=now-submitted;if(now-start>worst)worst=now-start;
        if(five_profile_active())five_profile_frame(start,before,ready,submitted,now,post_counters.scene_wait_us,&stats);
        if(now-window>=1000000){
            stats.fence_ms=fences/(1000.f*frames);stats.submit_ms=submissions/(1000.f*frames);
            stats.swap_ms=swaps/(1000.f*frames);stats.worst_ms=worst/1000.f;
            fences=submissions=swaps=worst=0;
            stats.fps=frames*1000000.f/(now-window);stats.update_ms=update_us/(1000.f*frames);stats.render_ms=render_us/(1000.f*frames);
            printf("FiveEngine fps=%.2f update_ms=%.3f render_ms=%.3f meshes=%u errors=%u\n",stats.fps,stats.update_ms,stats.render_ms,stats.mesh_bytes,stats.resource_errors);
            five_debug_publish(&stats);frames=0;update_us=render_us=0;window=now;
        }
    }
    frame_buffers_wait_idle();if(app->unload)app->unload(app->user);
    five_profile_reset();five_debug_shutdown();five_stream_shutdown();five_audio_shutdown();five_shadow_configure(NULL);hdr_shutdown();post_shutdown();
    for(unsigned i=0;i<RESOURCE_CAPACITY;i++)if(materials[i].live)five_material_destroy((materials[i].generation<<8)|(i+1));
    surface_shutdown();
    for(unsigned i=0;i<RESOURCE_CAPACITY;i++){
        if(meshes[i].vertices)five_mesh_destroy((meshes[i].generation<<8)|(i+1));
        if(textures[i].texture)five_texture_destroy((textures[i].generation<<8)|(i+1));
    }
    if(overlay_font||overlay_texture)vita2d_wait_rendering_done();
    if(overlay_font){vita2d_free_pgf(overlay_font);overlay_font=NULL;overlay_text[0]=0;}
    if(overlay_texture){vita2d_free_texture(overlay_texture);overlay_texture=NULL;}
    frame_buffers_shutdown();gpu_pool_shutdown();vita2d_fini();initialized=running=0;return result;
}
