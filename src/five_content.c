#include "internal/content.h"
#include "internal/environment.h"
#include <string.h>
#include <math.h>
#include <stdint.h>
_Static_assert(sizeof(FiveAssetRecord)==128&&sizeof(FiveSceneRecord)==112&&sizeof(FiveSceneMaterial)==64&&sizeof(FiveSceneNode)==160&&sizeof(FiveSceneAudio)==32&&sizeof(FiveSceneSettings)==320&&sizeof(FiveSceneBehavior)==64,"content wire ABI");
uint32_t five_crc32_step(uint32_t c,const void *data,size_t bytes){
 static const uint32_t t[16]={0,0x1db71064,0x3b6e20c8,0x26d930ac,0x76dc4190,0x6b6b51f4,0x4db26158,0x5005713c,0xedb88320,0xf00f9344,0xd6d6a3e8,0xcb61b38c,0x9b64c2b0,0x86d3d2d4,0xa00ae278,0xbdbdf21c};
 const unsigned char *p=data;while(bytes--){c^=*p++;c=(c>>4)^t[c&15];c=(c>>4)^t[c&15];}return c;
}
uint32_t five_content_id(const char *name){return name?five_crc32_step(0xffffffffu,name,strlen(name))^0xffffffffu:0;}
static int path_valid(const char *p){unsigned n=0;while(n<96&&p[n])n++;if(!n||n==96)return 0;char joined[128];return five_data_path(joined,sizeof joined,"root",p);}
static int zeros(const uint32_t *p,unsigned n){while(n--)if(*p++)return 0;return 1;}
int five_content_matrix_valid(const FiveMat4 *m){
 if(!m)return 0;
 for(unsigned i=0;i<16;i++)if(!isfinite(m->m[i]))return 0;
 if(m->m[3]!=0||m->m[7]!=0||m->m[11]!=0||m->m[15]!=1)return 0;
 const float *a=m->m;float det=a[0]*(a[5]*a[10]-a[9]*a[6])-a[4]*(a[1]*a[10]-a[9]*a[2])+a[8]*(a[1]*a[6]-a[5]*a[2]);return isfinite(det)&&fabsf(det)>1e-8f;
}
static const FiveAssetRecord *asset(const FiveProjectDescription *p,uint32_t id,unsigned type){for(unsigned i=0;i<p->asset_count;i++)if(p->assets[i].id==id)return p->assets[i].type==type?p->assets+i:NULL;return NULL;}
int five_project_decode(const void *data,size_t bytes,FiveProjectDescription *out){
 if(!data||!out||bytes<64||bytes>65536)return 0;
 uint32_t h[16];memcpy(h,data,64);
 if(memcmp(h,"F5P1",4)||h[1]!=1||h[2]!=bytes||h[3]>128||!h[4]||h[4]>32||!h[5]||h[6]<65536||h[6]>128u*1024*1024||!h[7]||!h[8]||h[9]>8u*1024*1024||(h[12]!=30&&h[12]!=60)||!zeros(h+13,3))return 0;
 if(h[10]!=64||h[11]!=64+h[3]*128||bytes!=h[11]+h[4]*112)return 0;
 out->asset_count=h[3];out->scene_count=h[4];out->default_scene=h[5];out->stream_budget=h[6];out->mesh_budget=h[7];out->texture_budget=h[8];out->audio_budget=h[9];out->fps=h[12];
 memcpy(out->assets,(const unsigned char*)data+h[10],h[3]*128);memcpy(out->scenes,(const unsigned char*)data+h[11],h[4]*112);
 for(unsigned i=0;i<h[3];i++){
  FiveAssetRecord *a=out->assets+i;if(!a->id||a->type<1||a->type>3||a->bytes<16||a->bytes>h[6]||!path_valid(a->path)||!a->gpu_bytes)return 0;
  if(a->type==1&&(a->width||a->height||a->bytes>3u*1024*1024||a->gpu_bytes>h[7]))return 0;
  if(a->type==2&&(!a->width||!a->height||a->width>4096||a->height>4096||a->gpu_bytes>h[8]||a->gpu_bytes!=((((a->width+7)&~7u)*a->height*4+4095u)&~4095u)))return 0;
  if(a->type==3&&(a->width||a->height||a->gpu_bytes>h[9]||a->bytes!=a->gpu_bytes+16))return 0;
  unsigned alias_ok=!a->alias_id;
  for(unsigned j=0;j<i;j++){FiveAssetRecord *b=out->assets+j;if(b->id==a->id)return 0;
   if(a->alias_id==b->id&&!b->alias_id&&a->type==b->type&&a->bytes==b->bytes&&a->crc==b->crc&&a->gpu_bytes==b->gpu_bytes&&a->width==b->width&&a->height==b->height&&!strcmp(a->path,b->path))alias_ok=1;
   if(!strcmp(a->path,b->path)&&!a->alias_id)return 0;
  }if(!alias_ok)return 0;
 }
 unsigned found=0;for(unsigned i=0;i<h[4];i++){FiveSceneRecord *s=out->scenes+i;
  if(!s->id||s->bytes<384||s->bytes>h[6]||s->bytes>65536||s->reserved||!path_valid(s->path))return 0;
  if(s->id==h[5])found=1;
  for(unsigned j=0;j<i;j++)if(out->scenes[j].id==s->id||!strcmp(out->scenes[j].path,s->path))return 0;
 }return found;
}
static int settings_valid(const FiveSceneSettings *s){
 const FiveSceneCamera *c=&s->camera;const float *f=(const float*)c;for(unsigned k=0;k<12;k++)if(!isfinite(f[k]))return 0;
 if(c->fov<=0||c->fov>=3.14159f||c->near_z<=0||c->far_z<=c->near_z||!five_climate_valid(&s->climate)||s->light_count>4)return 0;
 FiveVec3 d={c->target.x-c->eye.x,c->target.y-c->eye.y,c->target.z-c->eye.z};float x=d.y*c->up.z-d.z*c->up.y,y=d.z*c->up.x-d.x*c->up.z,z=d.x*c->up.y-d.y*c->up.x;
 if(!isfinite(x*x+y*y+z*z)||x*x+y*y+z*z<1e-8f)return 0;
 for(unsigned i=0;i<s->light_count;i++){const FiveLocalLight *l=s->lights+i;const float *v=(const float*)l;for(unsigned k=0;k<12;k++)if(!isfinite(v[k]))return 0;
  if(l->radius<=0||l->intensity<0||l->cone_cos< -1||l->cone_cos>=1)return 0;
  for(unsigned k=0;k<3;k++)if(l->color[k]<0||!isfinite(l->color[k]*l->intensity))return 0;
 }return 1;
}
int five_scene_decode(const void *data,size_t bytes,const FiveProjectDescription *p,FiveSceneDescription *out){
 if(!data||!p||!out||bytes<384||bytes>65536||p->asset_count>128)return 0;
 uint32_t h[16];memcpy(h,data,64);
 if(memcmp(h,"F5S1",4)||(h[1]!=1&&h[1]!=2)||h[2]!=bytes||h[3]>256||h[4]>64||h[5]>32||h[6]!=64||h[7]!=384||h[8]!=384+h[4]*64||h[9]!=h[8]+h[3]*160)return 0;
 unsigned end=h[9]+h[5]*32;
 if(h[1]==1){if(bytes!=end||!zeros(h+10,6))return 0;out->behavior_count=0;}
 else {if(h[10]>256||h[11]!=end||bytes!=end+h[10]*64||!zeros(h+12,4))return 0;out->behavior_count=h[10];memcpy(out->behaviors,(const unsigned char*)data+end,h[10]*64);}
 out->node_count=h[3];out->material_count=h[4];out->audio_count=h[5];memcpy(&out->settings,(const unsigned char*)data+64,320);if(!settings_valid(&out->settings))return 0;
 memcpy(out->materials,(const unsigned char*)data+h[7],h[4]*64);memcpy(out->nodes,(const unsigned char*)data+h[8],h[3]*160);memcpy(out->audio,(const unsigned char*)data+h[9],h[5]*32);
 for(unsigned i=0;i<h[4];i++){FiveSceneMaterial *m=out->materials+i;if(!m->id||m->flags>3||m->reserved||!zeros(m->padding,6)||(m->texture_id&&!asset(p,m->texture_id,2)))return 0;
  for(unsigned k=0;k<4;k++)if(!isfinite(m->tint[k])||m->tint[k]<0)return 0;
  if(!isfinite(m->emission)||m->emission<0||!isfinite(m->alpha_cutoff)||m->alpha_cutoff<0||m->alpha_cutoff>1)return 0;
  for(unsigned j=0;j<i;j++)if(out->materials[j].id==m->id)return 0;
 }
 for(unsigned i=0;i<h[3];i++){FiveSceneNode *n=out->nodes+i;if(!n->id||(n->parent!=UINT32_MAX&&n->parent>=i)||n->flags>3||!zeros(n->reserved,3)||n->padding||!zeros(n->collision_reserved,2)||!five_content_matrix_valid(&n->local)||!isfinite(n->lod_distance)||n->lod_distance<0)return 0;
  if(n->mesh_id){if(!asset(p,n->mesh_id,1))return 0;unsigned found=0;for(unsigned j=0;j<h[4];j++)found|=out->materials[j].id==n->material_id;if(!found)return 0;}
  else if(n->material_id)return 0;
  const float *lo=&n->bounds.min.x,*hi=&n->bounds.max.x;for(unsigned k=0;k<3;k++)if(!isfinite(lo[k])||!isfinite(hi[k])||lo[k]>hi[k])return 0;
  lo=&n->collider.min.x;hi=&n->collider.max.x;for(unsigned k=0;k<3;k++)if(!isfinite(lo[k])||!isfinite(hi[k])||lo[k]>hi[k])return 0;
  for(unsigned j=0;j<i;j++)if(out->nodes[j].id==n->id)return 0;
 }
 unsigned autoplay=0;for(unsigned i=0;i<h[5];i++){FiveSceneAudio *a=out->audio+i;if(!asset(p,a->asset_id,3)||a->flags>3||!zeros(a->padding,4)||!isfinite(a->gain)||a->gain<0||a->gain>4||!isfinite(a->pan)||a->pan< -1||a->pan>1)return 0;if(a->flags&1)autoplay++;}if(autoplay>16)return 0;
 for(unsigned i=0;i<out->behavior_count;i++){FiveSceneBehavior *b=out->behaviors+i;if(b->node>=out->node_count||!b->type||b->flags>1||b->param_count>8)return 0;
  for(unsigned k=0;k<8;k++)if(!isfinite(b->params[k])||(k>=b->param_count&&b->params[k]!=0))return 0;
  unsigned ended=0;for(unsigned k=0;k<4;k++){if(!b->events[k])ended=1;else{if(ended)return 0;for(unsigned j=0;j<k;j++)if(b->events[j]==b->events[k])return 0;}}
 }
 return 1;
}
