
#include "hdr_backend.h"


#include "frame_buffers.h"
#include "shaders.h"
#include <psp2/kernel/processmgr.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
extern const SceGxmProgram color_v_gxp_start,texture_v_gxp_start;
extern SceGxmFragmentProgram *_vita2d_colorFragmentProgram,*_vita2d_textureFragmentProgram,*_vita2d_textureTintFragmentProgram;
extern const SceGxmProgramParameter *_vita2d_textureTintColorParam;
static SceGxmVertexProgram *full_vertex,*clear_vertex;
static SceGxmFragmentProgram *generic[3],*luma_program,*exposure_program,*tone_program,*clear_program;
static SceGxmFragmentProgram *saved[3];
static const SceGxmProgramParameter *saved_tint,*hdr_tint,*full_wvp,*reduction_param,*tone_params[5],*exposure_params[3];
static vita2d_texture *meter[5],*exposure_targets[2],*display_scene;
static FiveHdrConfig configuration;
static float environment_bias;
static const SceGxmProgramParameter *clear_background;
void hdr_environment_bias(float bias){environment_bias=bias;}
static unsigned requested;
static vita2d_texture *scene_target;
static SceGxmShaderPatcherId registered[16];static unsigned registered_count;
static unsigned attempted,opened,active,errors,frames,diagnostic,cut_required=1;
static FiveHdrVisual visual;
static FiveHdrAdapt adaptation;
static uint64_t last_time;
static unsigned meter_valid;
static unsigned exposure_current;
static uint64_t meter_started;
static unsigned meter_updates,meter_reuses,meter_uncapped;
static uint64_t profile_total[6];static unsigned profile_frames,profile_last[6];
unsigned hdr_profile_read(unsigned mean[6]){
 unsigned count=profile_frames;
 for(unsigned i=0;i<6;i++){mean[i]=profile_last[i]=count?(unsigned)(profile_total[i]/count):0;profile_total[i]=0;}
 profile_frames=0;return count;
}
vita2d_texture *hdr_target(unsigned w,unsigned h){
 unsigned stride=(w+7)&~7u;

 vita2d_texture *t=vita2d_create_empty_texture_rendertarget(stride*2,h,SCE_GXM_TEXTURE_FORMAT_A8B8G8R8);
 if(!t)return NULL;
 void *pixels=vita2d_texture_get_datap(t);
 sceGxmDestroyRenderTarget(t->gxm_rtgt);t->gxm_rtgt=NULL;
 SceGxmRenderTargetParams p={.width=w,.height=h,.scenesPerFrame=1,.multisampleMode=SCE_GXM_MULTISAMPLE_NONE,.driverMemBlock=-1};
 if(sceGxmCreateRenderTarget(&p,&t->gxm_rtgt)<0||
    sceGxmTextureInitLinear(&t->gxm_tex,pixels,SCE_GXM_TEXTURE_FORMAT_F16F16F16F16_ABGR,w,h,0)<0||
    sceGxmColorSurfaceInit(&t->gxm_sfc,SCE_GXM_COLOR_FORMAT_F16F16F16F16_ABGR,SCE_GXM_COLOR_SURFACE_LINEAR,SCE_GXM_COLOR_SURFACE_SCALE_NONE,SCE_GXM_OUTPUT_REGISTER_SIZE_64BIT,w,h,stride,pixels)<0){
  vita2d_free_texture(t);return NULL;
 }
 sceGxmTextureSetMinFilter(&t->gxm_tex,SCE_GXM_TEXTURE_FILTER_POINT);sceGxmTextureSetMagFilter(&t->gxm_tex,SCE_GXM_TEXTURE_FILTER_POINT);
 sceGxmTextureSetUAddrMode(&t->gxm_tex,SCE_GXM_TEXTURE_ADDR_CLAMP);sceGxmTextureSetVAddrMode(&t->gxm_tex,SCE_GXM_TEXTURE_ADDR_CLAMP);
 return t;
}
static int register_program(SceGxmShaderPatcher *p,const SceGxmProgram *v,SceGxmShaderPatcherId *id){
 if(registered_count>=16||sceGxmShaderPatcherRegisterProgram(p,v,id)<0)return 0;
 registered[registered_count++]=*id;return 1;
}
static int register_fragment(const unsigned char *bytes,const SceGxmProgram *vp,SceGxmOutputRegisterFormat format,const SceGxmBlendInfo *blend,SceGxmFragmentProgram **out){
 SceGxmShaderPatcher *p=vita2d_get_shader_patcher();SceGxmShaderPatcherId id;
 return register_program(p,(const void*)bytes,&id)&&sceGxmShaderPatcherCreateFragmentProgram(p,id,format,SCE_GXM_MULTISAMPLE_NONE,blend,vp,out)>=0;
}
static int hdr_open(void){
 if(attempted)return opened;
 attempted=1;
 visual=(FiveHdrVisual){{configuration.curve[0],configuration.curve[1],configuration.curve[2]},.0001f,16.f,configuration.adaptation_speed,0,8};
 SceGxmShaderPatcher *p=vita2d_get_shader_patcher();const SceGxmProgram *v=(const void*)five_fullscreen_v;SceGxmShaderPatcherId id;
 if(!register_program(p,v,&id))goto fail;
 const SceGxmProgramParameter *position=sceGxmProgramFindParameterByName(v,"aPosition"),*uv=sceGxmProgramFindParameterByName(v,"aTexcoord");
 full_wvp=sceGxmProgramFindParameterByName(v,"wvp");if(!position||!uv||!full_wvp)goto fail;
 SceGxmVertexAttribute a[2]={{0,0,SCE_GXM_ATTRIBUTE_FORMAT_F32,3,sceGxmProgramParameterGetResourceIndex(position)},{0,12,SCE_GXM_ATTRIBUTE_FORMAT_F32,2,sceGxmProgramParameterGetResourceIndex(uv)}};
 SceGxmVertexStream stream={20,SCE_GXM_INDEX_SOURCE_INDEX_16BIT};
 if(sceGxmShaderPatcherCreateVertexProgram(p,id,a,2,&stream,1,&full_vertex)<0)goto fail;
 v=(const void*)hdr_clear_v;if(!register_program(p,v,&id))goto fail;
 position=sceGxmProgramFindParameterByName(v,"aPosition");if(!position)goto fail;
 SceGxmVertexAttribute ca={0,0,SCE_GXM_ATTRIBUTE_FORMAT_F32,2,sceGxmProgramParameterGetResourceIndex(position)};SceGxmVertexStream cs={8,SCE_GXM_INDEX_SOURCE_INDEX_16BIT};
 if(sceGxmShaderPatcherCreateVertexProgram(p,id,&ca,1,&cs,1,&clear_vertex)<0||!register_fragment(hdr_clear_f,v,SCE_GXM_OUTPUT_REGISTER_FORMAT_HALF4,NULL,&clear_program))goto fail;
 clear_background=sceGxmProgramFindParameterByName((const void*)hdr_clear_f,"background");if(!clear_background)goto fail;
 SceGxmBlendInfo blend={.colorMask=SCE_GXM_COLOR_MASK_ALL,.colorFunc=SCE_GXM_BLEND_FUNC_ADD,.alphaFunc=SCE_GXM_BLEND_FUNC_ADD,.colorSrc=SCE_GXM_BLEND_FACTOR_SRC_ALPHA,.colorDst=SCE_GXM_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA,.alphaSrc=SCE_GXM_BLEND_FACTOR_ONE,.alphaDst=SCE_GXM_BLEND_FACTOR_ZERO};
 if(!register_fragment(hdr_color_f,&color_v_gxp_start,SCE_GXM_OUTPUT_REGISTER_FORMAT_HALF4,&blend,generic))goto fail;
 if(!register_fragment(hdr_texture_f,&texture_v_gxp_start,SCE_GXM_OUTPUT_REGISTER_FORMAT_HALF4,&blend,generic+2))goto fail;
 hdr_tint=sceGxmProgramFindParameterByName((const void*)hdr_texture_f,"uTintColor");
 blend.colorSrc=SCE_GXM_BLEND_FACTOR_ONE;blend.colorDst=SCE_GXM_BLEND_FACTOR_ZERO;
 if(!register_fragment(hdr_copy_f,&texture_v_gxp_start,SCE_GXM_OUTPUT_REGISTER_FORMAT_HALF4,&blend,generic+1))goto fail;
 if(!register_fragment(hdr_luma_f,(const void*)five_fullscreen_v,SCE_GXM_OUTPUT_REGISTER_FORMAT_HALF4,&blend,&luma_program))goto fail;
 if(!register_fragment(hdr_exposure_f,(const void*)five_fullscreen_v,SCE_GXM_OUTPUT_REGISTER_FORMAT_HALF4,&blend,&exposure_program))goto fail;
 if(!register_fragment(hdr_tonemap_f,(const void*)five_fullscreen_v,SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4,&blend,&tone_program))goto fail;
 reduction_param=sceGxmProgramFindParameterByName((const void*)hdr_luma_f,"reduction");
 const char *names[]={"dark0","dark1","bright0","bright1","exposureControl"};for(unsigned i=0;i<5;i++){tone_params[i]=sceGxmProgramFindParameterByName((const void*)hdr_tonemap_f,names[i]);if(!tone_params[i])goto fail;}
 const char *en[]={"exposureLimits","exposureCurve","adaptationControl"};for(unsigned i=0;i<3;i++){exposure_params[i]=sceGxmProgramFindParameterByName((const void*)hdr_exposure_f,en[i]);if(!exposure_params[i])goto fail;}
 if(!hdr_tint||!reduction_param)goto fail;
 for(unsigned i=0,n=256;i<4;i++,n/=4){meter[i]=hdr_target(n,n);if(!meter[i])goto fail;}
 for(unsigned i=0;i<2;i++){exposure_targets[i]=hdr_target(4,4);if(!exposure_targets[i])goto fail;}
 display_scene=vita2d_create_empty_texture_rendertarget(configuration.width,configuration.height,SCE_GXM_TEXTURE_FORMAT_A8B8G8R8);if(!display_scene)goto fail;
 opened=1;return 1;
fail:errors++;return 0;
}
void hdr_scene_mode(int enabled){
 if(enabled&&!active&&hdr_open()){
  saved[0]=_vita2d_colorFragmentProgram;saved[1]=_vita2d_textureFragmentProgram;saved[2]=_vita2d_textureTintFragmentProgram;saved_tint=_vita2d_textureTintColorParam;
  _vita2d_colorFragmentProgram=generic[0];_vita2d_textureFragmentProgram=generic[1];_vita2d_textureTintFragmentProgram=generic[2];_vita2d_textureTintColorParam=hdr_tint;active=1;
 }else if(!enabled&&active){
  _vita2d_colorFragmentProgram=saved[0];_vita2d_textureFragmentProgram=saved[1];_vita2d_textureTintFragmentProgram=saved[2];_vita2d_textureTintColorParam=saved_tint;active=0;
 }
}
int hdr_scene_active(void){return active;}
void hdr_camera_cut(void){cut_required=1;last_time=0;}
void hdr_diagnostic(unsigned flags){diagnostic=flags&8388608?3:flags&256?2:flags&4096?1:0;}
void hdr_clear(uint32_t color){
 if(!hdr_open())return;
 SceGxmContext *c=vita2d_get_context();
 sceGxmSetCullMode(c,SCE_GXM_CULL_NONE);
 sceGxmSetFrontDepthFunc(c,SCE_GXM_DEPTH_FUNC_ALWAYS);sceGxmSetBackDepthFunc(c,SCE_GXM_DEPTH_FUNC_ALWAYS);
 sceGxmSetFrontDepthWriteEnable(c,SCE_GXM_DEPTH_WRITE_ENABLED);sceGxmSetBackDepthWriteEnable(c,SCE_GXM_DEPTH_WRITE_ENABLED);
 float *v=vita2d_pool_memalign(6*sizeof(float),16);uint16_t *ix=vita2d_pool_memalign(6,4);if(!v||!ix){errors++;return;}
 float positions[]={-1,-1,3,-1,-1,3};memcpy(v,positions,sizeof positions);ix[0]=0;ix[1]=1;ix[2]=2;
 sceGxmSetVertexProgram(c,clear_vertex);sceGxmSetFragmentProgram(c,clear_program);
 void *fu=frame_uniforms_allocate(sceGxmProgramGetDefaultUniformBufferSize((const void*)hdr_clear_f));
 float background[]={powf((color&255)/255.f,2.2f),powf(((color>>8)&255)/255.f,2.2f),powf(((color>>16)&255)/255.f,2.2f),1};
 if(!fu||sceGxmSetFragmentDefaultUniformBuffer(c,fu)<0||sceGxmSetUniformDataF(fu,clear_background,0,4,background)<0){errors++;return;}
 if(sceGxmSetVertexStream(c,0,v)<0||sceGxmDraw(c,SCE_GXM_PRIMITIVE_TRIANGLES,SCE_GXM_INDEX_FORMAT_U16,ix,3)<0)errors++;
 sceGxmSetFrontDepthFunc(c,SCE_GXM_DEPTH_FUNC_LESS_EQUAL);sceGxmSetBackDepthFunc(c,SCE_GXM_DEPTH_FUNC_LESS_EQUAL);
}
static int hdr_quad(vita2d_texture *source,SceGxmFragmentProgram *fragment,const SceGxmProgram *fp,const SceGxmProgramParameter **params,float (*values)[4],unsigned count,unsigned w,unsigned h){
 SceGxmContext *c=vita2d_get_context();void *vu=frame_uniforms_allocate(sceGxmProgramGetDefaultUniformBufferSize((const void*)five_fullscreen_v));void *fu=frame_uniforms_allocate(sceGxmProgramGetDefaultUniformBufferSize(fp));
 vita2d_texture_vertex *v=vita2d_pool_memalign(4*sizeof *v,16);uint16_t *ix=vita2d_pool_memalign(12,4);if(!vu||!fu||!v||!ix)return 0;
 const vita2d_texture_vertex quad[]={{-1,1,.5,0,0},{1,1,.5,1,0},{-1,-1,.5,0,1},{1,-1,.5,1,1}};const uint16_t indices[]={0,1,2,2,1,3};memcpy(v,quad,sizeof quad);memcpy(ix,indices,sizeof indices);
 const float identity[]={1,0,0,0,0,1,0,0,0,0,1,0,0,0,0,1};
 sceGxmSetDefaultRegionClipAndViewport(c,w-1,h-1);sceGxmSetCullMode(c,SCE_GXM_CULL_NONE);
 sceGxmSetFrontDepthFunc(c,SCE_GXM_DEPTH_FUNC_ALWAYS);sceGxmSetBackDepthFunc(c,SCE_GXM_DEPTH_FUNC_ALWAYS);
 sceGxmSetFrontDepthWriteEnable(c,SCE_GXM_DEPTH_WRITE_DISABLED);sceGxmSetBackDepthWriteEnable(c,SCE_GXM_DEPTH_WRITE_DISABLED);
 sceGxmSetFrontStencilFunc(c,SCE_GXM_STENCIL_FUNC_ALWAYS,SCE_GXM_STENCIL_OP_KEEP,SCE_GXM_STENCIL_OP_KEEP,SCE_GXM_STENCIL_OP_KEEP,255,0);
 sceGxmSetBackStencilFunc(c,SCE_GXM_STENCIL_FUNC_ALWAYS,SCE_GXM_STENCIL_OP_KEEP,SCE_GXM_STENCIL_OP_KEEP,SCE_GXM_STENCIL_OP_KEEP,255,0);
 sceGxmSetVertexProgram(c,full_vertex);sceGxmSetFragmentProgram(c,fragment);
 if(sceGxmSetVertexDefaultUniformBuffer(c,vu)<0||sceGxmSetFragmentDefaultUniformBuffer(c,fu)<0||sceGxmSetUniformDataF(vu,full_wvp,0,16,identity)<0)return 0;
 for(unsigned i=0;i<count;i++)if(sceGxmSetUniformDataF(fu,params[i],0,4,values[i])<0)return 0;
 SceGxmTexture texture=source->gxm_tex;sceGxmTextureSetMinFilter(&texture,SCE_GXM_TEXTURE_FILTER_POINT);sceGxmTextureSetMagFilter(&texture,SCE_GXM_TEXTURE_FILTER_POINT);
 return sceGxmSetFragmentTexture(c,0,&texture)>=0&&sceGxmSetVertexStream(c,0,v)>=0&&sceGxmDraw(c,SCE_GXM_PRIMITIVE_TRIANGLES,SCE_GXM_INDEX_FORMAT_U16,ix,6)>=0;
}
vita2d_texture *hdr_resolve(vita2d_texture *scene){
 hdr_scene_mode(0);if(!hdr_open())return NULL;
 FiveHdrSettings settings={.minimum=configuration.minimum_ev,.maximum=configuration.maximum_ev,.tweak=configuration.exposure_bias+environment_bias,.dark_at=configuration.dark_at,.bright_at=configuration.bright_at};
 memcpy(settings.dark,configuration.dark,sizeof settings.dark);memcpy(settings.bright,configuration.bright,sizeof settings.bright);
 uint64_t part_start=sceKernelGetProcessTimeWide(),wait_start;
 meter_uncapped=0;
 if(!meter_valid||cut_required||part_start<meter_started||part_start-meter_started>=1000000u/configuration.meter_hz){
 meter_started=part_start;meter_updates++;
 vita2d_texture *source=scene;unsigned wait_us=0;
 for(unsigned i=0,n=256;i<4;i++,n/=4){
  float values[1][4]={{vita2d_texture_get_width(source),vita2d_texture_get_height(source),n,i==0}};
  vita2d_start_drawing_advanced(meter[i],0);if(!hdr_quad(source,luma_program,(const void*)hdr_luma_f,&reduction_param,values,1,n,n))errors++;
  vita2d_end_drawing();wait_start=sceKernelGetProcessTimeWide();vita2d_wait_rendering_done();wait_us+=(unsigned)(sceKernelGetProcessTimeWide()-wait_start);source=meter[i];
 }
 profile_total[0]+=sceKernelGetProcessTimeWide()-part_start;profile_total[1]+=wait_us;part_start=sceKernelGetProcessTimeWide();
 uint64_t now=sceKernelGetProcessTimeWide();float dt=last_time?(now-last_time)*.000001f:1.f/30;last_time=now;
 unsigned reset=cut_required||!meter_valid;
 if(reset)adaptation.count=adaptation.cursor=0;
 else if(dt>0){unsigned capacity=(unsigned)visual.history;adaptation.steps[adaptation.cursor]=dt;adaptation.cursor=(adaptation.cursor+1)%capacity;if(adaptation.count<capacity)adaptation.count++;}
 float average=dt;if(adaptation.count){average=0;for(unsigned i=0;i<adaptation.count;i++)average+=adaptation.steps[i];average/=adaptation.count;}
 float ev[3][4]={{settings.minimum,settings.maximum,settings.tweak,settings.push},{visual.curve[0],visual.curve[1],visual.curve[2],reset},{visual.min_step,visual.max_step,visual.step_mult,average}};
 unsigned next=exposure_current^1;
 vita2d_start_drawing_advanced(exposure_targets[next],0);
 sceGxmSetFragmentTexture(vita2d_get_context(),1,&exposure_targets[exposure_current]->gxm_tex);
 if(!hdr_quad(meter[3],exposure_program,(const void*)hdr_exposure_f,exposure_params,ev,3,4,4))errors++;
 vita2d_end_drawing();wait_start=sceKernelGetProcessTimeWide();vita2d_wait_rendering_done();profile_total[3]+=sceKernelGetProcessTimeWide()-wait_start;exposure_current=next;meter_valid=1;cut_required=0;
 profile_total[2]+=sceKernelGetProcessTimeWide()-part_start;
 }else meter_reuses++;
 part_start=sceKernelGetProcessTimeWide();
 float values[5][4]={{0},{0},{0},{0},{settings.dark_at,settings.bright_at,diagnostic,0}};
 memcpy(values[0],settings.dark,16);memcpy(values[1],settings.dark+4,12);memcpy(values[2],settings.bright,16);memcpy(values[3],settings.bright+4,12);
 vita2d_start_drawing_advanced(display_scene,0);sceGxmSetFragmentTexture(vita2d_get_context(),1,&exposure_targets[exposure_current]->gxm_tex);
 if(!hdr_quad(scene,tone_program,(const void*)hdr_tonemap_f,tone_params,values,5,configuration.width,configuration.height))errors++;
 vita2d_end_drawing();wait_start=sceKernelGetProcessTimeWide();vita2d_wait_rendering_done();profile_total[5]+=sceKernelGetProcessTimeWide()-wait_start;
 profile_total[4]+=sceKernelGetProcessTimeWide()-part_start;profile_frames++;frames++;sceGxmSetDefaultRegionClipAndViewport(vita2d_get_context(),configuration.width-1,configuration.height-1);
 sceGxmSetBackDepthFunc(vita2d_get_context(),SCE_GXM_DEPTH_FUNC_ALWAYS);sceGxmSetBackDepthWriteEnable(vita2d_get_context(),SCE_GXM_DEPTH_WRITE_DISABLED);
 return display_scene;
}
void hdr_info(FILE *f){
 fprintf(f," hdr_ready=%u hdr_frames=%u hdr_errors=%u hdr_meter_gpu=1 hdr_history=%u",meter_valid,frames,errors,adaptation.count);
 fprintf(f," hdr_meter_updates=%u hdr_meter_reuses=%u hdr_meter_uncapped=%u",meter_updates,meter_reuses,meter_uncapped);
 fprintf(f," hdr_luma_us=%u hdr_luma_wait_us=%u hdr_exposure_us=%u hdr_exposure_wait_us=%u hdr_tonemap_us=%u hdr_tonemap_wait_us=%u",profile_last[0],profile_last[1],profile_last[2],profile_last[3],profile_last[4],profile_last[5]);
}

FiveHdrConfig five_hdr_defaults(void){
 FiveHdrConfig c={.width=480,.height=272,.meter_hz=15,.minimum_ev=-4,.maximum_ev=4,.adaptation_speed=3,.curve={.18f,-.5f,0},.dark_at=-2,.bright_at=2};
 const float curve[]={.15f,.5f,.1f,.2f,.02f,.3f,11.2f};memcpy(c.dark,curve,sizeof curve);memcpy(c.bright,curve,sizeof curve);return c;
}
int five_hdr_configure(const FiveHdrConfig *c){
 if(!five_runtime_ready()||five_runtime_drawing())return 0;
 if(!c){hdr_shutdown();return 1;}
 if(!c->width||!c->height||c->width>960||c->height>544||!c->meter_hz||c->meter_hz>60)return 0;
 const float *fields[]={&c->minimum_ev,&c->maximum_ev,&c->exposure_bias,&c->adaptation_speed,c->curve,c->dark,c->bright,&c->dark_at,&c->bright_at};
 const unsigned sizes[]={1,1,1,1,3,7,7,1,1};
 for(unsigned i=0;i<9;i++)for(unsigned j=0;j<sizes[i];j++)if(!isfinite(fields[i][j]))return 0;
 if(c->minimum_ev>=c->maximum_ev||c->adaptation_speed<=0||c->dark_at==c->bright_at||c->dark[5]<=0||c->bright[5]<=0||c->dark[6]<=0||c->bright[6]<=0)return 0;
 hdr_shutdown();configuration=*c;requested=1;
 if(!hdr_open()){hdr_shutdown();return 0;}
 scene_target=hdr_target(configuration.width,configuration.height);if(!scene_target){hdr_shutdown();return 0;}
 return 1;
}
void five_hdr_camera_cut(void){hdr_camera_cut();}
FiveHdrStats five_hdr_stats(void){return (FiveHdrStats){requested,opened,frames,errors,meter_updates};}
vita2d_texture *hdr_begin_target(void){return requested?scene_target:NULL;}
void hdr_shutdown(void){
 hdr_scene_mode(0);frame_buffers_wait_idle();if(scene_target){vita2d_free_texture(scene_target);scene_target=NULL;}SceGxmShaderPatcher *p=vita2d_get_shader_patcher();
 for(unsigned i=0;i<5;i++)if(meter[i]){vita2d_free_texture(meter[i]);meter[i]=NULL;}
 for(unsigned i=0;i<2;i++)if(exposure_targets[i]){vita2d_free_texture(exposure_targets[i]);exposure_targets[i]=NULL;}
 if(display_scene){vita2d_free_texture(display_scene);display_scene=NULL;}
 SceGxmFragmentProgram **fp[]={&generic[0],&generic[1],&generic[2],&luma_program,&exposure_program,&tone_program,&clear_program};
 for(unsigned i=0;i<7;i++)if(*fp[i]){sceGxmShaderPatcherReleaseFragmentProgram(p,*fp[i]);*fp[i]=NULL;}
 if(full_vertex){sceGxmShaderPatcherReleaseVertexProgram(p,full_vertex);full_vertex=NULL;}
 if(clear_vertex){sceGxmShaderPatcherReleaseVertexProgram(p,clear_vertex);clear_vertex=NULL;}
 while(registered_count)sceGxmShaderPatcherUnregisterProgram(p,registered[--registered_count]);
 requested=attempted=opened=active=meter_valid=0;cut_required=1;last_time=0;frames=meter_updates=meter_reuses=0;
}
