/* Forward materials and optional bounded rendering systems; presenting thread only. */
#include "shaders.h"
#include "five_jobs.h"
#include "internal/visibility.h"
#ifdef FIVE_DISTRICT_EFFECTS
#include "district_f.h"
#define surface_f district_f
extern unsigned district_effect;
extern FiveTexture district_detail;
#endif
#include "hdr_backend.h"
_Static_assert(sizeof(FiveGpuSkinVertex)==52&&offsetof(FiveGpuSkinVertex,joint)==48&&sizeof(FiveBone)==48,"skin palette ABI");
typedef struct {FiveMaterialDesc value;unsigned generation,live;} Material;
typedef struct {
 SceGxmVertexProgram *vertex;SceGxmFragmentProgram *fragments[4],*shadow,*solid[2],*basic[2];
 SceGxmShaderPatcherId ids[5];unsigned registered;
 const SceGxmProgramParameter *matrices[4],*params[11],*basic_params[11],*alpha,*bones,*wave_a,*wave_b,*water;
} SurfaceProgram;
static Material materials[RESOURCE_CAPACITY];static SurfaceProgram programs[2];
static SceGxmVertexProgram *compact_program;
static vita2d_texture *surface_white,*shadow_target;
/* All pointers below are borrowed from the current frame arena only. */
/* Per material, skin, and program family: 0 surface, 1 water, 2 basic. */
static void *fragment_cache[RESOURCE_CAPACITY][2][3];
static struct {FiveMat4 model,vp;void *buffer;} last_transform;
/* Vertex state and draw built ahead of time by jobs (prepared.inc). */
typedef struct {SceGxmPrecomputedVertexState state;SceGxmPrecomputedDraw draw;unsigned char ready;} Prepared;
static const Prepared *active_prepared;
static const FiveDrawList *prepared_list;static int prepared_jobs;
/* Within one draw list, GXM state that did not change since the previous
 * draw is not sent again, and defaults are restored once at the end. */
static struct {int on,cull,write,depth,precomputed;const void *vertex,*fragment,*uniforms,*tex[3];} batch;
static void batch_begin(void){memset(&batch,0,sizeof batch);batch.on=1;batch.cull=batch.write=-1;}
static void batch_restore(SceGxmContext *ctx){
 if(batch.precomputed)sceGxmSetPrecomputedVertexState(ctx,NULL);
 sceGxmSetCullMode(ctx,SCE_GXM_CULL_NONE);sceGxmSetFrontDepthWriteEnable(ctx,SCE_GXM_DEPTH_WRITE_DISABLED);sceGxmSetBackDepthWriteEnable(ctx,SCE_GXM_DEPTH_WRITE_DISABLED);
 sceGxmSetFrontDepthFunc(ctx,SCE_GXM_DEPTH_FUNC_ALWAYS);sceGxmSetBackDepthFunc(ctx,SCE_GXM_DEPTH_FUNC_ALWAYS);
}
static void batch_end(void){if(batch.on){batch_restore(vita2d_get_context());memset(&batch,0,sizeof batch);}}
static int set_fragment_texture(SceGxmContext *ctx,unsigned unit,const SceGxmTexture *texture){
 if(batch.on&&batch.tex[unit]==texture)return 0;
 if(batch.on)batch.tex[unit]=texture;
 return sceGxmSetFragmentTexture(ctx,unit,texture);
}
static void begin_surface_pass(void){
 memset(fragment_cache,0,sizeof fragment_cache);
 last_transform.buffer=NULL;prepared_list=NULL;
}
static FiveLighting lighting={{0,.7071f,.7071f},{.2f,.2f,.2f},{.8f,.8f,.8f}};
static FiveLocalLight local_lights[4];static unsigned local_count;
static float fog_value[4];static FiveVec3 camera_eye;
static FiveRenderFeaturesStats feature_stats;
static FiveShadowConfig shadow_config;static const FiveWorld *shadow_world;
static FiveMat4 shadow_matrix;static uint64_t shadow_time;static unsigned shadow_valid;
void five_render_detach_world(const FiveWorld *world){if(shadow_world==world){shadow_world=NULL;shadow_valid=0;}}
static void feature_error(void){error();feature_stats.errors++;}
FiveRenderFeaturesStats five_render_features_stats(void){return feature_stats;}
static void program_close(SurfaceProgram *s){
 SceGxmShaderPatcher *p=vita2d_get_shader_patcher();
 for(unsigned i=0;i<4;i++)if(s->fragments[i])sceGxmShaderPatcherReleaseFragmentProgram(p,s->fragments[i]);
 if(s->shadow)sceGxmShaderPatcherReleaseFragmentProgram(p,s->shadow);
 for(unsigned i=0;i<2;i++){if(s->solid[i])sceGxmShaderPatcherReleaseFragmentProgram(p,s->solid[i]);if(s->basic[i])sceGxmShaderPatcherReleaseFragmentProgram(p,s->basic[i]);}
 if(s->vertex)sceGxmShaderPatcherReleaseVertexProgram(p,s->vertex);
 while(s->registered)sceGxmShaderPatcherUnregisterProgram(p,s->ids[--s->registered]);
 memset(s,0,sizeof *s);
}
static SceGxmFragmentProgram *opaque_programs[2];
static SceGxmShaderPatcherId opaque_ids[2];
static unsigned opaque_registered;
static void opaque_close(void){
 SceGxmShaderPatcher *p=vita2d_get_shader_patcher();
 while(opaque_registered){
  unsigned i=--opaque_registered;
  if(opaque_programs[i])sceGxmShaderPatcherReleaseFragmentProgram(p,opaque_programs[i]);
  opaque_programs[i]=NULL;
  sceGxmShaderPatcherUnregisterProgram(p,opaque_ids[i]);
 }
}
static void surface_shutdown(void){
 frame_buffers_wait_idle();
 prepared_list=NULL;if(prepared_jobs){five_jobs_stop();prepared_jobs=0;}
 if(compact_program)sceGxmShaderPatcherReleaseVertexProgram(vita2d_get_shader_patcher(),compact_program);
 opaque_close();compact_program=NULL;program_close(programs);program_close(programs+1);
 if(surface_white){vita2d_free_texture(surface_white);surface_white=NULL;}
 local_count=0;memset(fog_value,0,sizeof fog_value);feature_stats=(FiveRenderFeaturesStats){0};
}
static int surface_open(unsigned skin){
 SurfaceProgram *s=programs+skin;if(s->vertex)return 1;
 SceGxmShaderPatcher *p=vita2d_get_shader_patcher();const SceGxmProgram *vp=(const void*)(skin?skin_v:surface_v),*fp=(const void*)surface_f;
 if(sceGxmShaderPatcherRegisterProgram(p,vp,s->ids)<0)return 0;
 s->registered=1;
 const char *names[]={"position","normal","texcoord","weights","joints"};const unsigned offsets[]={0,12,24,32,48},sizes[]={3,3,2,4,4};SceGxmVertexAttribute a[5];
 for(unsigned i=0;i<(skin?5:3);i++){const SceGxmProgramParameter *v=sceGxmProgramFindParameterByName(vp,names[i]);if(!v)goto fail;
  a[i]=(SceGxmVertexAttribute){0,offsets[i],i==4?SCE_GXM_ATTRIBUTE_FORMAT_U8:SCE_GXM_ATTRIBUTE_FORMAT_F32,sizes[i],sceGxmProgramParameterGetResourceIndex(v)};
 }
 SceGxmVertexStream stream={skin?sizeof(FiveGpuSkinVertex):sizeof(FiveSurfaceVertex),SCE_GXM_INDEX_SOURCE_INDEX_16BIT};
 const char *mn[]={"wvp","model","world","lightWvp"};for(unsigned i=0;i<4;i++){s->matrices[i]=sceGxmProgramFindParameterByName(vp,mn[i]);if(!s->matrices[i])goto fail;}
 if(skin){s->bones=sceGxmProgramFindParameterByName(vp,"bones");if(!s->bones)goto fail;}
 else {s->wave_a=sceGxmProgramFindParameterByName(vp,"waveA");s->wave_b=sceGxmProgramFindParameterByName(vp,"waveB");s->water=sceGxmProgramFindParameterByName(vp,"water");if(!s->wave_a||!s->wave_b||!s->water)goto fail;}
 if(sceGxmShaderPatcherCreateVertexProgram(p,s->ids[0],a,skin?5:3,&stream,1,&s->vertex)<0)goto fail;
 if(sceGxmShaderPatcherRegisterProgram(p,fp,s->ids+1)<0)goto fail;
 s->registered=2;
 const char *pn[]={"tint","ambient","directColor","lightDirection","controls","lightPos","lightRGB","lightCone","shadowControl","fog","eye"};
 for(unsigned i=0;i<11;i++){s->params[i]=sceGxmProgramFindParameterByName(fp,pn[i]);if(!s->params[i])goto fail;}
 for(unsigned i=0;i<4;i++){
  SceGxmBlendInfo blend={.colorMask=SCE_GXM_COLOR_MASK_ALL,.colorFunc=SCE_GXM_BLEND_FUNC_ADD,.alphaFunc=SCE_GXM_BLEND_FUNC_ADD,
   .colorSrc=i&1?SCE_GXM_BLEND_FACTOR_SRC_ALPHA:SCE_GXM_BLEND_FACTOR_ONE,.colorDst=i&1?SCE_GXM_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA:SCE_GXM_BLEND_FACTOR_ZERO,.alphaSrc=SCE_GXM_BLEND_FACTOR_ONE,.alphaDst=SCE_GXM_BLEND_FACTOR_ZERO};
  if(sceGxmShaderPatcherCreateFragmentProgram(p,s->ids[1],i&2?SCE_GXM_OUTPUT_REGISTER_FORMAT_HALF4:SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4,SCE_GXM_MULTISAMPLE_NONE,&blend,vp,s->fragments+i)<0)goto fail;
 }
 if(sceGxmShaderPatcherRegisterProgram(p,(const void*)shadow_f,s->ids+2)<0)goto fail;
 s->registered=3;
 s->alpha=sceGxmProgramFindParameterByName((const void*)shadow_f,"shadowAlpha");if(!s->alpha)goto fail;
 if(sceGxmShaderPatcherCreateFragmentProgram(p,s->ids[2],SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4,SCE_GXM_MULTISAMPLE_NONE,NULL,vp,&s->shadow)<0)goto fail;
#ifndef FIVE_DISTRICT_EFFECTS
 /* Optional discard-free variant for opaque materials without alpha test.
  * It shares the fragment uniform buffer, so its layout must match exactly;
  * otherwise the alpha-tested program stays in use. */
 {
  const SceGxmProgram *solid=(const void*)surface_solid_f;int same=sceGxmProgramGetDefaultUniformBufferSize(solid)==sceGxmProgramGetDefaultUniformBufferSize(fp);
  for(unsigned i=0;i<11&&same;i++){const SceGxmProgramParameter *q=sceGxmProgramFindParameterByName(solid,pn[i]);
   same=q&&sceGxmProgramParameterGetResourceIndex(q)==sceGxmProgramParameterGetResourceIndex(s->params[i])&&
        sceGxmProgramParameterGetContainerIndex(q)==sceGxmProgramParameterGetContainerIndex(s->params[i]);}
  if(same&&sceGxmShaderPatcherRegisterProgram(p,solid,s->ids+3)>=0){
   s->registered=4;
   SceGxmBlendInfo none={.colorMask=SCE_GXM_COLOR_MASK_ALL,.colorFunc=SCE_GXM_BLEND_FUNC_ADD,.alphaFunc=SCE_GXM_BLEND_FUNC_ADD,
    .colorSrc=SCE_GXM_BLEND_FACTOR_ONE,.colorDst=SCE_GXM_BLEND_FACTOR_ZERO,.alphaSrc=SCE_GXM_BLEND_FACTOR_ONE,.alphaDst=SCE_GXM_BLEND_FACTOR_ZERO};
   for(unsigned i=0;i<2;i++)if(sceGxmShaderPatcherCreateFragmentProgram(p,s->ids[3],i?SCE_GXM_OUTPUT_REGISTER_FORMAT_HALF4:SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4,
      SCE_GXM_MULTISAMPLE_NONE,&none,vp,s->solid+i)<0)s->solid[i]=NULL;
  }
 }
 /* Basic variant: own uniform layout and cache; absent parameters stay NULL. */
 {
  const SceGxmProgram *basic=(const void*)surface_basic_f;unsigned slot_id=s->registered;
  if(slot_id<5&&sceGxmShaderPatcherRegisterProgram(p,basic,s->ids+slot_id)>=0){
   s->registered=slot_id+1;
   for(unsigned i=0;i<11;i++)s->basic_params[i]=sceGxmProgramFindParameterByName(basic,pn[i]);
   SceGxmBlendInfo none={.colorMask=SCE_GXM_COLOR_MASK_ALL,.colorFunc=SCE_GXM_BLEND_FUNC_ADD,.alphaFunc=SCE_GXM_BLEND_FUNC_ADD,
    .colorSrc=SCE_GXM_BLEND_FACTOR_ONE,.colorDst=SCE_GXM_BLEND_FACTOR_ZERO,.alphaSrc=SCE_GXM_BLEND_FACTOR_ONE,.alphaDst=SCE_GXM_BLEND_FACTOR_ZERO};
   for(unsigned i=0;i<2;i++)if(sceGxmShaderPatcherCreateFragmentProgram(p,s->ids[slot_id],i?SCE_GXM_OUTPUT_REGISTER_FORMAT_HALF4:SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4,
      SCE_GXM_MULTISAMPLE_NONE,&none,vp,s->basic+i)<0)s->basic[i]=NULL;
  }
 }
#endif
 if(!surface_white){surface_white=vita2d_create_empty_texture(8,8);if(!surface_white)goto fail;memset(vita2d_texture_get_datap(surface_white),255,256);}return 1;
fail:program_close(s);feature_stats.errors++;return 0;
}
int five_opaque_prepare(void){
 if(!initialized||drawing||!surface_open(0))return 0;
 if(opaque_registered==2)return 1;
 const void *sources[]={opaque_fast_f,opaque_lambert_f};
 SceGxmShaderPatcher *p=vita2d_get_shader_patcher();
 for(unsigned i=0;i<2;i++){
  if(sceGxmShaderPatcherRegisterProgram(p,sources[i],opaque_ids+i)<0)goto fail;
  opaque_registered++;
  if(sceGxmShaderPatcherCreateFragmentProgram(p,opaque_ids[i],SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4,
     SCE_GXM_MULTISAMPLE_NONE,NULL,(const void*)surface_v,opaque_programs+i)<0)goto fail;
 }
 return 1;
fail:opaque_close();feature_error();return 0;
}
/* Bytes of `levels` BC levels starting at w x h (4x4 blocks, at least one). */
static unsigned bc_chain_bytes(unsigned w,unsigned h,unsigned dxt,unsigned levels){
 unsigned total=0,stride=dxt==1?8:16;
 for(unsigned l=0;l<levels;l++){unsigned bw=(w>>l)/4,bh=(h>>l)/4;total+=(bw?bw:1)*(bh?bh:1)*stride;}
 return total;
}
FiveTexture five_texture_bc_levels(unsigned w,unsigned h,unsigned dxt,const void *blocks,unsigned bytes,unsigned levels){
 if(!initialized||drawing||!blocks||w<4||h<4||w>2048||h>2048||(w&(w-1))||(h&(h-1))||
    (dxt!=1&&dxt!=3&&dxt!=5)||!levels||levels>12)return 0;
 /* Every level keeps at least a 4x4 grid of blocks. */
 if(levels>1&&((w>>(levels-1))<16||(h>>(levels-1))<16))return 0;
 unsigned stride=dxt==1?8:16;
 if(bytes!=bc_chain_bytes(w,h,dxt,levels))return 0;
 unsigned i=0;while(i<RESOURCE_CAPACITY&&textures[i].texture)i++;
 if(i==RESOURCE_CAPACITY)return 0;
 /* Normal vita2d allocation and retirement; rows sized to hold the chain. */
 unsigned row=(w/4)*stride,rows=(bytes+row-1)/row;
 vita2d_texture *t=vita2d_create_empty_texture(row/4,rows);
 if(!t)return 0;
 unsigned char *dst=vita2d_texture_get_datap(t);
 const unsigned char *src=blocks;
 for(unsigned l=0;l<levels;l++){
  unsigned bw=(w>>l)/4,bh=(h>>l)/4,side=bw<bh?bw:bh;
  for(unsigned y=0;y<bh;y++)for(unsigned x=0;x<bw;x++){
   unsigned morton=((y/side)+(x/side))*side*side;
   for(unsigned bit=1,mask=1;bit<side;bit<<=1,mask<<=2){
    if(y&bit)morton|=mask;
    if(x&bit)morton|=mask<<1;
   }
   memcpy(dst+morton*stride,src+(y*bw+x)*stride,stride);
  }
  dst+=bw*bh*stride;src+=bw*bh*stride;
 }
 dst=vita2d_texture_get_datap(t);
 SceGxmTextureFormat format=dxt==1?SCE_GXM_TEXTURE_FORMAT_UBC1_ABGR:
                            dxt==3?SCE_GXM_TEXTURE_FORMAT_UBC2_ABGR:SCE_GXM_TEXTURE_FORMAT_UBC3_ABGR;
 if(sceGxmTextureInitSwizzled(&t->gxm_tex,dst,format,w,h,levels>1?levels:0)<0){vita2d_free_texture(t);return 0;}
 if(levels>1){
  sceGxmTextureSetMinFilter(&t->gxm_tex,SCE_GXM_TEXTURE_FILTER_LINEAR);
  sceGxmTextureSetMagFilter(&t->gxm_tex,SCE_GXM_TEXTURE_FILTER_LINEAR);
  sceGxmTextureSetMipFilter(&t->gxm_tex,SCE_GXM_TEXTURE_MIP_FILTER_ENABLED);
 }
 textures[i].texture=t;textures[i].references=0;textures[i].generation=generation(textures[i].generation);
 return (textures[i].generation<<8)|(i+1);
}
FiveTexture five_texture_bc(unsigned w,unsigned h,unsigned dxt,const void *blocks,unsigned bytes){
 return five_texture_bc_levels(w,h,dxt,blocks,bytes,1);
}
FiveTexture five_texture_rgba(unsigned width,unsigned height,const uint32_t *pixels){
 if(!initialized||drawing||!pixels||!width||!height||width>4096||height>4096)return 0;
 unsigned i=0;while(i<RESOURCE_CAPACITY&&textures[i].texture)i++;if(i==RESOURCE_CAPACITY)return 0;
 vita2d_texture *t=mip_texture(pixels,width,height);
 if(!t){
  t=vita2d_create_empty_texture(width,height);if(!t)return 0;
  unsigned stride=vita2d_texture_get_stride(t);unsigned char *out=vita2d_texture_get_datap(t);
  for(unsigned y=0;y<height;y++)memcpy(out+y*stride,pixels+y*width,width*4);
 }
 textures[i].texture=t;textures[i].references=0;textures[i].generation=generation(textures[i].generation);return (textures[i].generation<<8)|(i+1);
}
static uint32_t png_u32(const unsigned char *p){return (uint32_t)p[0]<<24|(uint32_t)p[1]<<16|(uint32_t)p[2]<<8|p[3];}
FiveTexture five_texture_from_memory(const void *data,size_t bytes){
 if(!initialized||drawing||!data||bytes<33)return 0;
 const unsigned char *p=data;
 const unsigned char sig[]={137,80,78,71,13,10,26,10};if(memcmp(p,sig,8)||png_u32(p+8)!=13||memcmp(p+12,"IHDR",4))return 0;
 unsigned w=png_u32(p+16),h=png_u32(p+20);if(!w||!h||w>4096||h>4096)return 0;
 size_t at=8;unsigned ended=0;while(at<=bytes-12){uint32_t n=png_u32(p+at);if(n>bytes-at-12)return 0;
  if(!memcmp(p+at+4,"IEND",4)){if(n||at+12!=bytes)return 0;ended=1;break;}at+=n+12;
 }if(!ended)return 0;
 unsigned i=0;while(i<RESOURCE_CAPACITY&&textures[i].texture)i++;if(i==RESOURCE_CAPACITY)return 0;
 vita2d_texture *t=vita2d_load_PNG_buffer(data);if(!t)return 0;
 t=mipmap_loaded(t);
 textures[i].texture=t;textures[i].references=0;textures[i].generation=generation(textures[i].generation);return (textures[i].generation<<8)|(i+1);
}
FiveMaterial five_material_create(const FiveMaterialDesc *d){
 if(!initialized||drawing||!d||!isfinite(d->emission)||d->emission<0||!isfinite(d->alpha_cutoff)||d->alpha_cutoff<0||d->alpha_cutoff>1)return 0;
 for(unsigned k=0;k<4;k++)if(!isfinite(d->tint[k])||d->tint[k]<0)return 0;
 unsigned ti=slot(d->texture);if(d->texture&&(ti==RESOURCE_CAPACITY||!textures[ti].texture||textures[ti].generation!=(d->texture>>8)))return 0;
 unsigned i=0;while(i<RESOURCE_CAPACITY&&materials[i].live)i++;if(i==RESOURCE_CAPACITY||!surface_open(0))return 0;
 if(d->texture)textures[ti].references++;
 materials[i].value=*d;materials[i].live=1;materials[i].generation=generation(materials[i].generation);return (materials[i].generation<<8)|(i+1);
}
void five_material_destroy(FiveMaterial h){
 unsigned i=slot(h);if(drawing||i==RESOURCE_CAPACITY||!materials[i].live||materials[i].generation!=(h>>8))return;
 if(materials[i].value.texture){unsigned t=slot(materials[i].value.texture);if(t<RESOURCE_CAPACITY&&textures[t].references)textures[t].references--;}materials[i].live=0;
}
int five_lighting_set(const FiveLighting *v){
 if(!v)return 0;
 float n=v->direction.x*v->direction.x+v->direction.y*v->direction.y+v->direction.z*v->direction.z;if(!isfinite(n)||n<1e-8f)return 0;
 for(unsigned i=0;i<3;i++)if(!isfinite(v->ambient[i])||!isfinite(v->color[i])||v->ambient[i]<0||v->color[i]<0)return 0;
 begin_surface_pass();lighting=*v;n=sqrtf(n);lighting.direction.x/=n;lighting.direction.y/=n;lighting.direction.z/=n;return 1;
}
int five_local_lights_set(const FiveLocalLight *v,unsigned n){
 if(n>4||(!v&&n))return 0;
 FiveLocalLight copy[4];
 for(unsigned i=0;i<n;i++){
  FiveLocalLight a=v[i];const float *p=&a.position.x;for(unsigned k=0;k<3;k++)if(!isfinite(p[k]))return 0;
  float length=a.direction.x*a.direction.x+a.direction.y*a.direction.y+a.direction.z*a.direction.z;
  if(!isfinite(length)||!isfinite(a.radius)||a.radius<=0||!isfinite(a.intensity)||a.intensity<0||!isfinite(a.cone_cos)||a.cone_cos< -1||a.cone_cos>=1)return 0;
  for(unsigned k=0;k<3;k++)if(!isfinite(a.color[k])||a.color[k]<0||!isfinite(a.color[k]*a.intensity))return 0;
  if(length>1e-8f){length=sqrtf(length);a.direction.x/=length;a.direction.y/=length;a.direction.z/=length;}else a.cone_cos=-2;
  copy[i]=a;
 }
 begin_surface_pass();memcpy(local_lights,copy,n*sizeof *v);local_count=n;feature_stats.local_lights=n;return 1;
}
int five_climate_apply(const FiveClimateKey *c,FiveVec3 eye){
 if(!initialized||drawing||!five_climate_valid(c)||!isfinite(eye.x)||!isfinite(eye.y)||!isfinite(eye.z)||!five_lighting_set(&c->lighting))return 0;
 memcpy(fog_value,c->fog,12);fog_value[3]=c->fog_density;camera_eye=eye;hdr_environment_bias(c->exposure_bias);
 config.clear_color=FIVE_RGBA((unsigned)(c->fog[0]*255),(unsigned)(c->fog[1]*255),(unsigned)(c->fog[2]*255),255);vita2d_set_clear_color(config.clear_color);return 1;
}
typedef struct {float position[3];int8_t normal[4];uint16_t uv[2];} CompactVertex;
_Static_assert(sizeof(CompactVertex)==20,"compact ABI");
static int compact_open(void){
 if(compact_program)return 1;
 if(!surface_open(0))return 0;
 const char *names[]={"position","normal","texcoord"};
 const unsigned offsets[]={0,12,16},sizes[]={3,3,2};
 const unsigned formats[]={SCE_GXM_ATTRIBUTE_FORMAT_F32,SCE_GXM_ATTRIBUTE_FORMAT_S8N,SCE_GXM_ATTRIBUTE_FORMAT_U16N};
 SceGxmVertexAttribute a[3];
 for(unsigned i=0;i<3;i++){
    const SceGxmProgramParameter *v=sceGxmProgramFindParameterByName((const void*)surface_v,names[i]);
    if(!v)return 0;
    a[i]=(SceGxmVertexAttribute){0,offsets[i],formats[i],sizes[i],sceGxmProgramParameterGetResourceIndex(v)};
 }
 SceGxmVertexStream stream={sizeof(CompactVertex),SCE_GXM_INDEX_SOURCE_INDEX_16BIT};
 return sceGxmShaderPatcherCreateVertexProgram(vita2d_get_shader_patcher(),programs[0].ids[0],a,3,&stream,1,&compact_program)>=0;
}
static FiveMesh upload_surface(const void *vertices,unsigned stride,unsigned count,const uint16_t *ix,unsigned n,unsigned kind,unsigned bones){
 if(!initialized||drawing||!vertices||!count||count>65535||!ix||!n||n%3||n>65535)return 0;
 for(unsigned i=0;i<n;i++)if(ix[i]>=count)return 0;
 unsigned s=0;while(s<RESOURCE_CAPACITY&&meshes[s].vertices)s++;if(s==RESOURCE_CAPACITY)return 0;
 unsigned bytes=count*stride+n*sizeof(uint16_t),aligned=(bytes+4095u)&~4095u;
 /* Prefer the CDRAM pool (memory 0 marks a pool block); fall back to main memory. */
 SceUID mem=0;void *base=gpu_pool_alloc(aligned);
 if(!base){
  mem=sceKernelAllocMemBlock("FiveSurface",SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE,aligned,NULL);
  if(mem<0)return 0;
  if(sceKernelGetMemBlockBase(mem,&base)<0||sceGxmMapMemory(base,aligned,SCE_GXM_MEMORY_ATTRIB_READ)<0){sceKernelFreeMemBlock(mem);return 0;}
 }
 if(kind==4){
  CompactVertex *dst=base;const FiveSurfaceVertex *src=vertices;
  for(unsigned j=0;j<count;j++){
   FiveSurfaceVertex v=src[j];
   dst[j]=(CompactVertex){{v.x,v.y,v.z},
    {(int8_t)roundf(v.nx*127),(int8_t)roundf(v.ny*127),(int8_t)roundf(v.nz*127),0},
    {(uint16_t)(v.u*65535+.5f),(uint16_t)(v.v*65535+.5f)}};
  }
 }else memcpy(base,vertices,count*stride);
 uint16_t *gpu_indices=(uint16_t*)((unsigned char*)base+count*stride);
 memcpy(gpu_indices,ix,n*sizeof *ix);
 meshes[s].indices=gpu_indices;
 Mesh *m=meshes+s;m->vertices=base;m->memory=mem;m->count=n;m->bytes=aligned;m->kind=kind;m->bones=bones;m->instances=0;m->vertex_count=count;m->twin=0;m->generation=generation(m->generation);stats.mesh_bytes+=aligned;return (m->generation<<8)|(s+1);
}
FiveMesh five_surface_create(const FiveSurfaceVertex *v,unsigned count,const uint16_t *ix,unsigned n){
 if(!v||!count||count>65535)return 0;
 for(unsigned i=0;i<count;i++){const float *f=&v[i].x;for(unsigned k=0;k<8;k++)if(!isfinite(f[k]))return 0;}
 return upload_surface(v,sizeof *v,count,ix,n,1,0);
}
FiveMesh five_surface_compact(const FiveSurfaceVertex *v,unsigned count,const uint16_t *ix,unsigned n){
 if(!initialized||drawing||!v||!count||count>65535)return 0;
 for(unsigned i=0;i<count;i++){
    if(!isfinite(v[i].x)||!isfinite(v[i].y)||!isfinite(v[i].z))return 0;
    if(!(fabsf(v[i].nx)<=1&&fabsf(v[i].ny)<=1&&fabsf(v[i].nz)<=1&&
         v[i].u>=0&&v[i].u<=1&&v[i].v>=0&&v[i].v<=1))return five_surface_create(v,count,ix,n);
 }
 if(!compact_open())return 0;
 return upload_surface(v,sizeof(CompactVertex),count,ix,n,4,0);
}
FiveMesh five_skin_mesh_create(const FiveGpuSkinVertex *v,unsigned count,const uint16_t *ix,unsigned n,unsigned bones){
 if(!initialized||drawing||!v||!count||count>65535||!bones||bones>64)return 0;
 for(unsigned i=0;i<count;i++){
  const float *f=&v[i].vertex.x;for(unsigned k=0;k<8;k++)if(!isfinite(f[k]))return 0;
  float sum=0;for(unsigned k=0;k<4;k++){if(!isfinite(v[i].weight[k])||v[i].weight[k]<0||v[i].joint[k]>=bones)return 0;sum+=v[i].weight[k];}
  if(!isfinite(sum)||fabsf(sum-1)>.0001f)return 0;
 }
 if(!surface_open(1))return 0;
 return upload_surface(v,sizeof *v,count,ix,n,2,bones);
}
FiveMesh five_water_create(const FiveWaterConfig *c){
 if(!initialized||drawing||!five_water_valid(c))return 0;
 unsigned count=(c->columns+1)*(c->rows+1),n=c->columns*c->rows*6;
 FiveSurfaceVertex *v=malloc(count*sizeof *v);uint16_t *indices=malloc(n*2);if(!v||!indices){free(v);free(indices);return 0;}
 for(unsigned z=0;z<=c->rows;z++)for(unsigned x=0;x<=c->columns;x++)v[z*(c->columns+1)+x]=(FiveSurfaceVertex){(x/(float)c->columns-.5f)*c->width,0,(z/(float)c->rows-.5f)*c->depth,0,1,0,x/(float)c->columns,z/(float)c->rows};
 unsigned at=0;for(unsigned z=0;z<c->rows;z++)for(unsigned x=0;x<c->columns;x++){unsigned a=z*(c->columns+1)+x,b=a+c->columns+1;uint16_t q[]={a,b,a+1,a+1,b,b+1};memcpy(indices+at,q,12);at+=6;}
 FiveMesh mesh=five_surface_create(v,count,indices,n);free(v);free(indices);if(mesh){Mesh *m=meshes+slot(mesh);m->kind=3;m->water=*c;}return mesh;
}
static int surface_normal(const FiveMat4 *model,FiveMat4 *out){
 const float *m=model->m;float a=m[0],b=m[4],c=m[8],d=m[1],e=m[5],f=m[9],g=m[2],h=m[6],i=m[10];
 float det=a*(e*i-f*h)-b*(d*i-f*g)+c*(d*h-e*g);if(!isfinite(det)||fabsf(det)<1e-8f)return 0;*out=five_identity();
 float q[]={e*i-f*h,f*g-d*i,d*h-e*g,c*h-b*i,a*i-c*g,b*g-a*h,b*f-c*e,c*d-a*f,a*e-b*d};
 for(unsigned col=0;col<3;col++)for(unsigned row=0;row<3;row++)out->m[col*4+row]=q[row*3+col]/det;
 return 1;
}
static FiveVec3 batch_point(const float *m,float x,float y,float z){
 return (FiveVec3){m[0]*x+m[4]*y+m[8]*z+m[12],
                   m[1]*x+m[5]*y+m[9]*z+m[13],
                   m[2]*x+m[6]*y+m[10]*z+m[14]};
}
FiveMesh five_static_batch_create(const FiveStaticPart *parts,unsigned count){
 if(!initialized||drawing||!parts||!count||count>FIVE_WORLD_CAPACITY)return 0;
 unsigned nv=0,ni=0;
 for(unsigned i=0;i<count;i++){
  const FiveStaticPart *p=parts+i;
  if(!p->vertices||!p->indices||!p->vertex_count||!p->index_count||p->index_count%3||
     p->vertex_count>65535-nv||p->index_count>65535-ni)return 0;
  nv+=p->vertex_count;ni+=p->index_count;
 }
 FiveSurfaceVertex *v=malloc(nv*sizeof *v);
 uint16_t *ix=malloc(ni*sizeof *ix);
 FiveMesh result=0;
 if(!v||!ix)goto done;
 nv=ni=0;
 for(unsigned i=0;i<count;i++){
  const FiveStaticPart *p=parts+i;
  const float *m=p->transform.m;
  FiveMat4 normal;
  for(unsigned k=0;k<16;k++)if(!isfinite(m[k]))goto done;
  if(m[3]||m[7]||m[11]||m[15]!=1||!surface_normal(&p->transform,&normal))goto done;
  float det=m[0]*(m[5]*m[10]-m[6]*m[9])-m[4]*(m[1]*m[10]-m[2]*m[9])+m[8]*(m[1]*m[6]-m[2]*m[5]);
  if(det<=0)goto done;
  for(unsigned j=0;j<p->index_count;j++){
   if(p->indices[j]>=p->vertex_count)goto done;
   ix[ni++]=(uint16_t)(nv+p->indices[j]);
  }
  for(unsigned j=0;j<p->vertex_count;j++){
   FiveSurfaceVertex a=p->vertices[j];
   FiveVec3 pos=batch_point(m,a.x,a.y,a.z);
   FiveVec3 n=batch_point(normal.m,a.nx,a.ny,a.nz);
   v[nv++]=(FiveSurfaceVertex){pos.x,pos.y,pos.z,n.x,n.y,n.z,a.u,a.v};
  }
 }
 result=five_surface_create(v,nv,ix,ni);
done:
 free(v);free(ix);
 return result;
}
static void surface_submit_range(FiveMesh mesh,FiveMaterial material,const FiveMat4 *model,const FiveMat4 *vp,const FiveBone *pose,unsigned bones,float seconds,int depth,unsigned first,unsigned triangles,unsigned style){
 unsigned i=slot(mesh),mi=slot(material);
 if(!drawing||!model||!vp||i==RESOURCE_CAPACITY||!meshes[i].vertices||!meshes[i].kind||meshes[i].generation!=(mesh>>8)||mi==RESOURCE_CAPACITY||!materials[mi].live||materials[mi].generation!=(material>>8)){feature_error();return;}
 for(unsigned k=0;k<16;k++)if(!isfinite(model->m[k])||!isfinite(vp->m[k])){feature_error();return;}
 Mesh *m=meshes+i;unsigned skin=m->kind==2;
 if(!triangles)triangles=m->count/3;
 if(first>m->count/3||triangles>m->count/3-first){feature_error();return;}
 if(skin){if(!pose||(m->instances?(!bones||bones>m->bones):bones!=m->bones)){feature_error();return;}for(unsigned b=0;b<bones;b++)for(unsigned k=0;k<12;k++)if(!isfinite(pose[b].m[k])){feature_error();return;}}

 SurfaceProgram *s=programs+skin;if(!s->vertex){feature_error();return;}
 Material *mat=materials+mi;unsigned variant=(mat->value.transparent?1:0)|(hdr_scene_active()?2:0);SceGxmContext *ctx=vita2d_get_context();
 if(style&&(style>2||!opaque_programs[style-1]||variant||depth||skin||m->kind==3||mat->value.alpha_cutoff>0)){feature_error();return;}
 /* Basic program: same result as surface_f when no shadow map, local light,
  * alpha test, transparency or water is involved. */
 int basic=!depth&&!style&&m->kind!=3&&!mat->value.transparent&&!(mat->value.alpha_cutoff>0)&&!shadow_valid&&!local_count&&s->basic[variant>>1];
 const SceGxmProgram *v=(const void*)(skin?skin_v:surface_v),*f=(const void*)(depth?shadow_f:basic?surface_basic_f:surface_f);
 const SceGxmProgramParameter *const *pp=basic?s->basic_params:s->params;
 void **cached=&fragment_cache[mi][skin][basic?2:m->kind==3];
 int reuse_model=(m->kind==1||m->kind==4)&&last_transform.buffer&&
  !memcmp(model,&last_transform.model,sizeof *model)&&!memcmp(vp,&last_transform.vp,sizeof *vp);
 const Prepared *pre=active_prepared;
 void *vu=pre?NULL:reuse_model?last_transform.buffer:frame_uniforms_allocate(sceGxmProgramGetDefaultUniformBufferSize(v));
 void *fu=*cached?*cached:frame_uniforms_allocate(sceGxmProgramGetDefaultUniformBufferSize(f));
 const uint16_t *indices=m->indices;if((!vu&&!pre)||!fu||!indices){feature_error();return;}
 int rc=0;if(!pre)rc|=sceGxmSetVertexDefaultUniformBuffer(ctx,vu);
 if(!batch.on||batch.uniforms!=fu){rc|=sceGxmSetFragmentDefaultUniformBuffer(ctx,fu);if(batch.on)batch.uniforms=fu;}
 if(pre){}
 else if(reuse_model)stats.matrix_hits++;
 else {
 FiveMat4 normal,mvp=five_multiply(*vp,*model),light=five_multiply(shadow_matrix,*model);
 if(!surface_normal(model,&normal)){feature_error();return;}
 const FiveMat4 *matrix[]={&mvp,&normal,model,&light};for(unsigned p=0;p<4;p++)rc|=sceGxmSetUniformDataF(vu,s->matrices[p],0,16,matrix[p]->m);
 if(skin){
  /* The palette lives in its own buffer sized to the bones actually used
   * (48 bytes each) instead of the 3 KiB default-buffer array. */
  void *palette=frame_uniforms_allocate(bones*48u);if(!palette){feature_error();return;}
  rc|=sceGxmSetUniformDataF(palette,s->bones,0,bones*12,pose[0].m);
  rc|=sceGxmSetVertexUniformBuffer(ctx,sceGxmProgramParameterGetContainerIndex(s->bones),palette);
 }
 else {
  float wa[4][4]={{0}},wb[4][4]={{0}},water[]={seconds,m->kind==3,m->kind==3?m->water.wave_count:0,0};
  if(m->kind==3)for(unsigned j=0;j<m->water.wave_count;j++){FiveWave *w=m->water.waves+j;float inv=1/sqrtf(w->direction_x*w->direction_x+w->direction_z*w->direction_z);
   wa[j][0]=w->direction_x*inv;wa[j][1]=w->direction_z*inv;wa[j][2]=w->amplitude;wa[j][3]=6.283185307f/w->wavelength;wb[j][0]=w->speed;wb[j][1]=w->phase;}
  rc|=sceGxmSetUniformDataF(vu,s->wave_a,0,16,wa[0]);rc|=sceGxmSetUniformDataF(vu,s->wave_b,0,16,wb[0]);rc|=sceGxmSetUniformDataF(vu,s->water,0,4,water);
 }
 if(rc>=0&&(m->kind==1||m->kind==4)){
  last_transform.model=*model;last_transform.vp=*vp;last_transform.buffer=vu;
 }
 }
 if(*cached)stats.material_hits++;
 else {
 if(depth){float alpha[]={mat->value.alpha_cutoff,mat->value.tint[3],0,0};rc|=sceGxmSetUniformDataF(fu,s->alpha,0,4,alpha);}
 else {
  float values[5][4]={{0},{lighting.ambient[0],lighting.ambient[1],lighting.ambient[2],0},{lighting.color[0],lighting.color[1],lighting.color[2],0},
   {lighting.direction.x,lighting.direction.y,lighting.direction.z,0},{mat->value.alpha_cutoff,mat->value.emission,hdr_scene_active()!=0,local_count}};memcpy(values[0],mat->value.tint,16);
#ifdef FIVE_DISTRICT_EFFECTS
  values[4][1]=district_effect==1?-2.f:district_detail?-1.f:0.f;
#endif
  for(unsigned p=0;p<5;p++)if(pp[p])rc|=sceGxmSetUniformDataF(fu,pp[p],0,4,values[p]);
  float pos[4][4]={{0}},rgb[4][4]={{0}},cone[4][4]={{0}};
  for(unsigned j=0;j<4;j++){pos[j][3]=1;cone[j][3]=-2;if(j<local_count){FiveLocalLight *l=local_lights+j;memcpy(pos[j],&l->position,12);pos[j][3]=l->radius;
   for(unsigned k=0;k<3;k++)rgb[j][k]=l->color[k]*l->intensity;
   memcpy(cone[j],&l->direction,12);cone[j][3]=l->cone_cos;}}
  if(pp[5])rc|=sceGxmSetUniformDataF(fu,pp[5],0,16,pos[0]);
  if(pp[6])rc|=sceGxmSetUniformDataF(fu,pp[6],0,16,rgb[0]);
  if(pp[7])rc|=sceGxmSetUniformDataF(fu,pp[7],0,16,cone[0]);
  float shadow[]={shadow_valid,shadow_config.bias,shadow_config.strength,shadow_config.pcf&&shadow_config.size?1.f/shadow_config.size:0},eye[]={camera_eye.x,camera_eye.y,camera_eye.z,m->kind==3};
  if(pp[8])rc|=sceGxmSetUniformDataF(fu,pp[8],0,4,shadow);
  if(pp[9])rc|=sceGxmSetUniformDataF(fu,pp[9],0,4,fog_value);
  if(pp[10])rc|=sceGxmSetUniformDataF(fu,pp[10],0,4,eye);
 }
 if(rc>=0)*cached=fu;
 }
 if(!depth){
#ifdef FIVE_DISTRICT_EFFECTS
  rc|=set_fragment_texture(ctx,2,district_detail?&textures[slot(district_detail)].texture->gxm_tex:&surface_white->gxm_tex);
#endif
  rc|=set_fragment_texture(ctx,1,shadow_valid?&shadow_target->gxm_tex:&surface_white->gxm_tex);
 }
 vita2d_texture *texture=mat->value.texture?textures[slot(mat->value.texture)].texture:surface_white;
 SceGxmVertexProgram *vertex_program=m->kind==4?compact_program:s->vertex;
 if(!batch.on||batch.vertex!=vertex_program){sceGxmSetVertexProgram(ctx,vertex_program);if(batch.on)batch.vertex=vertex_program;}
 SceGxmFragmentProgram *program=s->fragments[variant];
 if(basic){program=s->basic[variant>>1];feature_stats.basic_draws++;}
 else if(!mat->value.transparent&&!(mat->value.alpha_cutoff>0)&&s->solid[variant>>1]){program=s->solid[variant>>1];feature_stats.solid_draws++;}
 SceGxmFragmentProgram *fragment_program=style?opaque_programs[style-1]:depth?s->shadow:program;
 if(!batch.on||batch.fragment!=fragment_program){sceGxmSetFragmentProgram(ctx,fragment_program);if(batch.on)batch.fragment=fragment_program;}
 rc|=set_fragment_texture(ctx,0,&texture->gxm_tex);if(!pre)rc|=sceGxmSetVertexStream(ctx,0,m->vertices);
 int cull=mat->value.double_sided?SCE_GXM_CULL_NONE:SCE_GXM_CULL_CW;
 if(!batch.on||batch.cull!=cull){sceGxmSetCullMode(ctx,cull);if(batch.on)batch.cull=cull;}
 if(!batch.on||!batch.depth){sceGxmSetFrontDepthFunc(ctx,SCE_GXM_DEPTH_FUNC_LESS_EQUAL);sceGxmSetBackDepthFunc(ctx,SCE_GXM_DEPTH_FUNC_LESS_EQUAL);if(batch.on)batch.depth=1;}
 SceGxmDepthWriteMode write=mat->value.transparent&&!depth?SCE_GXM_DEPTH_WRITE_DISABLED:SCE_GXM_DEPTH_WRITE_ENABLED;
 if(!batch.on||batch.write!=(int)write){sceGxmSetFrontDepthWriteEnable(ctx,write);sceGxmSetBackDepthWriteEnable(ctx,write);if(batch.on)batch.write=(int)write;}
 int failed;
 if(pre){
  sceGxmSetPrecomputedVertexState(ctx,&pre->state);
  failed=rc<0||sceGxmDrawPrecomputed(ctx,&pre->draw)<0;
  if(batch.on)batch.precomputed=1;else sceGxmSetPrecomputedVertexState(ctx,NULL);
  if(!failed)feature_stats.prepared_draws++;
 }else{
  if(batch.precomputed){sceGxmSetPrecomputedVertexState(ctx,NULL);batch.precomputed=0;}
  failed=rc<0||sceGxmDraw(ctx,SCE_GXM_PRIMITIVE_TRIANGLES,SCE_GXM_INDEX_FORMAT_U16,indices+3*first,3*triangles)<0;
 }
 if(!batch.on)batch_restore(ctx);
 if(failed){feature_error();return;}
 if(depth)feature_stats.shadow_draws++;else{stats.draw_calls++;stats.triangles+=triangles;if(skin)feature_stats.skin_draws++;if(m->kind==3)feature_stats.water_draws++;}
}
static void surface_submit(FiveMesh mesh,FiveMaterial mat,const FiveMat4 *model,const FiveMat4 *vp,
                           const FiveBone *pose,unsigned bones,float seconds,int depth){
 surface_submit_range(mesh,mat,model,vp,pose,bones,seconds,depth,0,0,0);
}
void five_surface_draw_range(FiveMesh mesh,FiveMaterial mat,const FiveMat4 *model,
                             const FiveMat4 *vp,unsigned first,unsigned triangles){
 unsigned i=slot(mesh);
 if(!triangles||i==RESOURCE_CAPACITY||(meshes[i].kind!=1&&meshes[i].kind!=4)){feature_error();return;}
 surface_submit_range(mesh,mat,model,vp,NULL,0,0,0,first,triangles,0);
}
void five_opaque_draw(FiveMesh mesh,FiveMaterial material,const FiveMat4 *model,const FiveMat4 *vp,FiveOpaqueStyle style){
 if(style!=FIVE_FAST&&style!=FIVE_LAMBERT){feature_error();return;}
 surface_submit_range(mesh,material,model,vp,NULL,0,0,0,0,0,style);
}
void five_surface_draw(FiveMesh mesh,FiveMaterial mat,const FiveMat4 *model,const FiveMat4 *vp){surface_submit(mesh,mat,model,vp,NULL,0,0,0);}
void five_skin_mesh_draw(FiveMesh mesh,FiveMaterial mat,const FiveMat4 *model,const FiveMat4 *vp,const FiveBone *pose,unsigned bones){
 unsigned i=slot(mesh);if(i==RESOURCE_CAPACITY||meshes[i].kind!=2){feature_error();return;}surface_submit(mesh,mat,model,vp,pose,bones,0,0);
}
/* Rigid instancing on the skinning path: copy c of the mesh is bound to
 * palette entry c, which holds that instance's affine world transform. */
static FiveBone instance_bone(const FiveMat4 *m){
 FiveBone b;for(unsigned r=0;r<3;r++)for(unsigned c=0;c<4;c++)b.m[r*4+c]=m->m[c*4+r];return b;
}
FiveMesh five_instanced_create(const FiveSurfaceVertex *v,unsigned count,const uint16_t *ix,unsigned n,unsigned copies){
 if(!initialized||drawing||!v||!ix||!count||!n||n%3||!copies||copies>FIVE_INSTANCE_MAX||count*copies>65535||n*copies>65535)return 0;
 for(unsigned i=0;i<n;i++)if(ix[i]>=count)return 0;
 FiveGpuSkinVertex *sv=malloc(count*copies*sizeof *sv);uint16_t *si=malloc(n*copies*sizeof *si);
 if(!sv||!si){free(sv);free(si);return 0;}
 for(unsigned c=0;c<copies;c++){
  for(unsigned i=0;i<count;i++)sv[c*count+i]=(FiveGpuSkinVertex){v[i],{1,0,0,0},{(uint8_t)c,0,0,0}};
  for(unsigned i=0;i<n;i++)si[c*n+i]=(uint16_t)(ix[i]+c*count);
 }
 FiveMesh mesh=five_skin_mesh_create(sv,count*copies,si,n*copies,copies);free(sv);free(si);
 if(mesh)meshes[slot(mesh)].instances=copies;
 return mesh;
}
/* Instanced copy of a rigid surface mesh for automatic instancing; cached on
 * the source and destroyed with it. Reads the source buffers back once. */
FiveMesh five_mesh_instanced_twin(FiveMesh mesh){
 unsigned i=slot(mesh);
 if(!initialized||drawing||i==RESOURCE_CAPACITY||!meshes[i].vertices||meshes[i].generation!=(mesh>>8)||meshes[i].kind!=1)return 0;
 Mesh *m=meshes+i;
 if(m->twin){unsigned t=slot(m->twin);if(t!=RESOURCE_CAPACITY&&meshes[t].vertices&&meshes[t].generation==(m->twin>>8))return m->twin;m->twin=0;}
 unsigned copies=FIVE_INSTANCE_MAX;
 if(m->vertex_count*copies>65535)copies=65535/m->vertex_count;
 if(m->count*copies>65535)copies=65535/m->count;
 if(copies<4)return 0;
 FiveMesh twin=five_instanced_create((const FiveSurfaceVertex*)m->vertices,m->vertex_count,m->indices,m->count,copies);
 if(twin)meshes[i].twin=twin;
 return twin;
}
unsigned five_mesh_instances(FiveMesh mesh){
 unsigned i=slot(mesh);
 if(i==RESOURCE_CAPACITY||!meshes[i].vertices||meshes[i].generation!=(mesh>>8)||meshes[i].kind!=2)return 0;
 return meshes[i].instances;
}
void five_instanced_draw(FiveMesh mesh,FiveMaterial mat,const FiveMat4 *vp,const FiveBone *transforms,unsigned count){
 unsigned i=slot(mesh),copies=five_mesh_instances(mesh);
 if(!copies||!transforms||!count||count>copies){feature_error();return;}
 FiveMat4 identity=five_identity();
 surface_submit_range(mesh,mat,&identity,vp,transforms,count,0,0,0,meshes[i].count/3/copies*count,0);
}
void five_water_draw(FiveMesh mesh,FiveMaterial mat,const FiveMat4 *vp,float seconds){
 unsigned i=slot(mesh);if(i==RESOURCE_CAPACITY||meshes[i].kind!=3||!isfinite(seconds)||fabsf(seconds)>100000){feature_error();return;}
 FiveMat4 model=five_translation(meshes[i].water.center);surface_submit(mesh,mat,&model,vp,NULL,0,seconds,0);
}
int five_water_move(FiveMesh mesh,FiveVec3 center){
 unsigned i=slot(mesh);
 if(i==RESOURCE_CAPACITY||meshes[i].kind!=3||meshes[i].generation!=(mesh>>8)||!isfinite(center.x)||!isfinite(center.y)||!isfinite(center.z))return 0;
 meshes[i].water.center=center;return 1;
}
int five_shadow_configure(const FiveShadowConfig *c){
 if(!initialized||drawing)return 0;
 if(c&&((c->size!=128&&c->size!=256&&c->size!=512)||!c->update_hz||c->update_hz>60||!c->max_casters||c->max_casters>FIVE_WORLD_CAPACITY||c->pcf>1||!isfinite(c->bias)||c->bias<0||c->bias>.1f||!isfinite(c->strength)||c->strength<0||c->strength>1))return 0;
 vita2d_texture *next=NULL;if(c){next=vita2d_create_empty_texture_rendertarget(c->size,c->size,SCE_GXM_TEXTURE_FORMAT_A8B8G8R8);if(!next)return 0;
  sceGxmTextureSetMinFilter(&next->gxm_tex,SCE_GXM_TEXTURE_FILTER_POINT);sceGxmTextureSetMagFilter(&next->gxm_tex,SCE_GXM_TEXTURE_FILTER_POINT);sceGxmTextureSetUAddrMode(&next->gxm_tex,SCE_GXM_TEXTURE_ADDR_CLAMP);sceGxmTextureSetVAddrMode(&next->gxm_tex,SCE_GXM_TEXTURE_ADDR_CLAMP);}
 frame_buffers_wait_idle();if(shadow_target)vita2d_free_texture(shadow_target);shadow_target=next;shadow_valid=0;shadow_time=0;
 shadow_config=c?*c:(FiveShadowConfig){0};feature_stats.shadow_bytes=c?c->size*c->size*4:0;if(!c)shadow_world=NULL;return 1;
}
int five_shadow_scene(const FiveWorld *world,const FiveMat4 *matrix){
 if(drawing)return 0;
 if(!world){shadow_world=NULL;shadow_valid=0;return 1;}if(!matrix)return 0;
 for(unsigned i=0;i<16;i++)if(!isfinite(matrix->m[i]))return 0;
 if(shadow_world!=world||memcmp(&shadow_matrix,matrix,sizeof *matrix)){shadow_time=0;shadow_valid=0;}
 shadow_world=world;shadow_matrix=*matrix;return 1;
}
static void shadow_render(void){
 if(!shadow_target||!shadow_world)return;
 uint64_t now=sceKernelGetProcessTimeWide();if(shadow_valid&&now-shadow_time<1000000u/shadow_config.update_hz)return;
 vita2d_wait_rendering_done();vita2d_set_clear_color(0xffffffffu);vita2d_start_drawing_advanced(shadow_target,0);sceGxmSetDefaultRegionClipAndViewport(vita2d_get_context(),shadow_config.size-1,shadow_config.size-1);vita2d_clear_screen();
 drawing=1;unsigned drawn=0;
 for(unsigned i=0;i<FIVE_WORLD_CAPACITY&&drawn<shadow_config.max_casters;i++){
  const FiveObject *o=shadow_world->objects+i;if(!o->live||o->no_shadow||o->transparent)continue;
  unsigned slot_id=slot(o->mesh);if(slot_id==RESOURCE_CAPACITY||meshes[slot_id].kind==3||!meshes[slot_id].kind)continue;
  FiveMat4 clip=five_multiply(shadow_matrix,o->transform);if(!five_bounds_visible(o->bounds,&clip))continue;
  if(meshes[slot_id].instances&&!o->pose){
   FiveBone bone=instance_bone(&o->transform);FiveMat4 identity=five_identity();
   surface_submit_range(o->mesh,o->material,&identity,&shadow_matrix,&bone,1,0,1,0,meshes[slot_id].count/3/meshes[slot_id].instances,0);
  }else surface_submit(o->mesh,o->material,&o->transform,&shadow_matrix,o->pose,o->bone_count,0,1);
  drawn++;
 }
 drawing=0;vita2d_end_drawing();vita2d_wait_rendering_done();vita2d_set_clear_color(config.clear_color);shadow_valid=1;shadow_time=now;feature_stats.shadow_updates++;
}
#include "prepared.inc"
