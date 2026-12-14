#include "five_project.h"
#include "internal/content.h"
#include "internal/platform.h"
#include <stdlib.h>
#include <string.h>
#include <math.h>
typedef struct {unsigned refs,state,handle;FiveBlob blob;} AssetSlot;
typedef struct {FiveSceneMaterial description;FiveMaterial handle;unsigned refs;} MaterialSlot;
struct FiveProject {FiveProjectDescription description;AssetSlot slots[128];MaterialSlot materials[64];unsigned scenes,reserved[3],type_count;FiveBehaviorType types[32];char prefix[256];};
struct FiveScene {
 FiveProject *project;FiveSceneDescription description;FiveWorld world;FiveEntity entities[256];FiveMat4 transforms[256];FiveBounds colliders[256];unsigned collider_count;
 FiveMaterial materials[64];unsigned char material_slots[64];FiveVoiceToken voices[32];unsigned char needed[128];
 FiveSceneRecord record;FiveBlob file;FiveSceneState state;FiveContentError error;unsigned decoded,dirty,active;
 FiveLogic *logic;FiveActor actors[256];uint32_t logic_revision;
};
static FiveContentStats totals;static unsigned own_stream,own_audio;
static FiveScene *live_scenes[16];
FiveContentStats five_content_stats(void){FiveContentStats s=totals;for(unsigned i=0;i<16;i++)if(live_scenes[i]){FiveScene *scene=live_scenes[i];s.colliders+=scene->collider_count;if(scene->logic){FiveLogicStats l=five_logic_stats(scene->logic);s.actors+=l.actors;s.behaviors+=l.behaviors;s.timers+=l.timers;s.event_queue+=l.queued;s.events_delivered+=l.events_delivered;s.event_drops+=l.events_dropped;s.behavior_calls+=l.callbacks;s.behavior_failures+=l.init_failures;}}return s;}
const FiveProjectDescription *five_project_description(const FiveProject *p){return p?&p->description:NULL;}
int five_project_register_behavior(FiveProject *p,const FiveBehaviorType *t){if(!p||p->scenes||!t||!t->id||t->state_bytes>128||t->param_bytes>64||p->type_count>=32)return 0;for(unsigned i=0;i<p->type_count;i++)if(p->types[i].id==t->id)return 0;p->types[p->type_count++]=*t;return 1;}
static int content_path(FiveProject *p,const char *name,char out[512]){
 if(p->prefix[0])return five_data_path(out,512,p->prefix,name);
 if(strlen(name)>=512)return 0;
 strcpy(out,name);return 1;
}
static int asset_index(const FiveProject *p,uint32_t id){for(unsigned i=0;i<p->description.asset_count;i++)if(p->description.assets[i].id==id){if(!p->description.assets[i].alias_id)return i;id=p->description.assets[i].alias_id;for(unsigned j=0;j<i;j++)if(p->description.assets[j].id==id)return j;return -1;}return -1;}
static unsigned *resident(unsigned type){return type==1?&totals.mesh_bytes:type==2?&totals.texture_bytes:&totals.audio_bytes;}
static void release_assets(FiveScene *s){
 FiveProject *p=s->project;
 for(unsigned i=0;i<p->description.asset_count;i++)if(s->needed[i]){
  s->needed[i]=0;AssetSlot *slot=p->slots+i;const FiveAssetRecord *r=p->description.assets+i;
  if(slot->refs&&!--slot->refs){if(slot->blob)five_stream_release(slot->blob);
   if(slot->handle){if(r->type==1)five_mesh_destroy(slot->handle);else if(r->type==2)five_texture_destroy(slot->handle);else five_sound_destroy(slot->handle);*resident(r->type)-=r->gpu_bytes;}
   p->reserved[r->type-1]-=r->gpu_bytes;memset(slot,0,sizeof *slot);
  }
 }
}
static void clear_scene(FiveScene *s){
 if(s->logic){five_logic_destroy(s->logic);s->logic=NULL;}memset(s->actors,0,sizeof s->actors);
 s->collider_count=0;
 five_render_detach_world(&s->world);
 five_audio_release_voices(s->voices,32);memset(s->voices,0,sizeof s->voices);
 five_world_init(&s->world);memset(s->entities,0,sizeof s->entities);
 for(unsigned i=0;i<64;i++)if(s->materials[i]){MaterialSlot *m=s->project->materials+s->material_slots[i]-1;if(m->refs&&!--m->refs){five_material_destroy(m->handle);memset(m,0,sizeof *m);}s->materials[i]=0;s->material_slots[i]=0;}
 release_assets(s);if(s->file){five_stream_release(s->file);s->file=0;}
}
static void fail(FiveScene *s,FiveContentError error){if(s->state==FIVE_SCENE_FAILED)return;clear_scene(s);if(s->state==FIVE_SCENE_LOADING)totals.loading--;else totals.ready--;s->state=FIVE_SCENE_FAILED;s->error=error;totals.errors++;totals.last_error=error;}
FiveProject *five_project_open(const char *name){
 if(!five_runtime_ready()||five_runtime_drawing()||!name||totals.projects>=4)return NULL;
 FiveProject *p=NULL;void *data=NULL;size_t bytes=0;if(!five_content_read(name,&data,&bytes))return NULL;
 p=calloc(1,sizeof *p);if(!p||!five_project_decode(data,bytes,&p->description))goto bad;
 const char *slash=strrchr(name,'/');if(slash){size_t n=slash-name;if(n>=sizeof p->prefix)goto bad;memcpy(p->prefix,name,n);p->prefix[n]=0;}
 if(five_stream_running()){if(five_stream_stats().budget_bytes<p->description.stream_budget)goto bad;}
 else {if(!five_stream_start(p->description.stream_budget))goto bad;own_stream=1;}
 totals.projects++;goto done;
bad:free(p);p=NULL;
done:free(data);return p;
}
int five_project_close(FiveProject *p){
 if(!p||p->scenes||five_runtime_drawing())return 0;
 free(p);totals.projects--;
 if(!totals.projects){if(own_audio){five_audio_shutdown();own_audio=0;}if(own_stream){five_stream_shutdown();own_stream=0;}}return 1;
}
FiveScene *five_scene_begin(FiveProject *p,uint32_t id){
 if(!p||five_runtime_drawing()||p->scenes>=4)return NULL;
 if(!id)id=p->description.default_scene;
 const FiveSceneRecord *r=NULL;for(unsigned i=0;i<p->description.scene_count;i++)if(p->description.scenes[i].id==id)r=p->description.scenes+i;if(!r)return NULL;
 unsigned index=0;while(index<16&&live_scenes[index])index++;if(index==16)return NULL;
 FiveScene *s=calloc(1,sizeof *s);if(!s)return NULL;s->project=p;s->record=*r;s->state=FIVE_SCENE_LOADING;s->dirty=1;p->scenes++;totals.scenes++;totals.loading++;live_scenes[index]=s;return s;
}
static int plan(FiveScene *s){
 unsigned char need[128]={0};FiveProject *p=s->project;FiveSceneDescription *d=&s->description;
 for(unsigned i=0;i<d->node_count;i++)if(d->nodes[i].mesh_id){int a=asset_index(p,d->nodes[i].mesh_id);if(a<0)return 0;need[a]=1;}
 for(unsigned i=0;i<d->material_count;i++)if(d->materials[i].texture_id){int a=asset_index(p,d->materials[i].texture_id);if(a<0)return 0;need[a]=1;}
 for(unsigned i=0;i<d->audio_count;i++){int a=asset_index(p,d->audio[i].asset_id);if(a<0)return 0;need[a]=1;}
 uint64_t add[3]={0};for(unsigned i=0;i<p->description.asset_count;i++)if(need[i]&&!p->slots[i].refs){const FiveAssetRecord *r=p->description.assets+i;add[r->type-1]+=r->gpu_bytes;}
 unsigned limits[]={p->description.mesh_budget,p->description.texture_budget,p->description.audio_budget};
 for(unsigned k=0;k<3;k++)if(add[k]+p->reserved[k]>limits[k])return 0;
 for(unsigned i=0;i<p->description.asset_count;i++)if(need[i]){const FiveAssetRecord *r=p->description.assets+i;if(!p->slots[i].refs)p->reserved[r->type-1]+=r->gpu_bytes;p->slots[i].refs++;s->needed[i]=1;}
 return 1;
}
static int promote(FiveProject *p,unsigned index,const void *data,unsigned bytes){
 const FiveAssetRecord *r=p->description.assets+index;AssetSlot *slot=p->slots+index;uint32_t h[4];if(bytes<16)return 0;memcpy(h,data,16);unsigned handle=0;
 if(r->type==1){if(memcmp(h,"F5M1",4)||!h[2]||h[2]>65535||h[3]>65535||r->gpu_bytes!=((h[2]*32u+h[3]*2u+4095u)&~4095u))return 0;handle=five_surface_from_memory(data,bytes);}
 else if(r->type==2){const unsigned char *png=data;if(bytes<24)return 0;unsigned w=(unsigned)png[16]<<24|(unsigned)png[17]<<16|(unsigned)png[18]<<8|png[19],height=(unsigned)png[20]<<24|(unsigned)png[21]<<16|(unsigned)png[22]<<8|png[23];
  if(w!=r->width||height!=r->height)return 0;
  handle=five_texture_from_memory(data,bytes);
 }else {
  if(memcmp(h,"F5A1",4)||h[1]!=1||!h[2]||h[2]>48000*120||(h[3]!=1&&h[3]!=2)||bytes!=16+h[2]*h[3]*2)return 0;
  if(!five_audio_running()){if(!five_audio_start())return 0;own_audio=1;}handle=five_sound_create((const void*)((const unsigned char*)data+16),h[2],h[3]);
 }
 if(!handle)return 0;
 slot->handle=handle;slot->state=2;*resident(r->type)+=r->gpu_bytes;return 1;
}
static int update_transforms(FiveScene *s){
 uint32_t revision=s->logic?five_logic_revision(s->logic):0;if(!s->dirty&&s->logic_revision==revision)return 1;
 if(s->logic&&!five_logic_sync(s->logic))return 0;
 s->collider_count=0;for(unsigned i=0;i<s->description.node_count;i++){
  FiveSceneNode *n=s->description.nodes+i;const FiveActorData *actor=s->logic?five_actor_get(s->logic,s->actors[i]):NULL;
  if(s->logic&&(!actor||!actor->effective_enabled)){if(s->entities[i]){five_world_remove(&s->world,s->entities[i]);s->entities[i]=0;}continue;}
  s->transforms[i]=actor?actor->world:(n->parent==UINT32_MAX?n->local:five_multiply(s->transforms[n->parent],n->local));
  if(!five_content_matrix_valid(s->transforms+i))return 0;
  if(n->flags&2){FiveBounds box={{INFINITY,INFINITY,INFINITY},{-INFINITY,-INFINITY,-INFINITY}};float *lo=&box.min.x,*hi=&box.max.x;
   const float *a=&n->collider.min.x,*b=&n->collider.max.x,*m=s->transforms[i].m;
   for(unsigned corner=0;corner<8;corner++){float p[]={corner&1?b[0]:a[0],corner&2?b[1]:a[1],corner&4?b[2]:a[2]};for(unsigned k=0;k<3;k++){float v=m[k]*p[0]+m[4+k]*p[1]+m[8+k]*p[2]+m[12+k];if(!isfinite(v))return 0;lo[k]=fminf(lo[k],v);hi[k]=fmaxf(hi[k],v);}}
   s->colliders[s->collider_count++]=box;
  }
  if(s->entities[i]){FiveObject *o=five_world_get(&s->world,s->entities[i]);if(o)o->transform=s->transforms[i];}
  else if(n->mesh_id){unsigned mat=0;while(mat<s->description.material_count&&s->description.materials[mat].id!=n->material_id)mat++;
   FiveObject o={.transform=s->transforms[i],.mesh=s->project->slots[asset_index(s->project,n->mesh_id)].handle,.material=s->materials[mat],.bounds=n->bounds,.lod_distance=n->lod_distance,.transparent=s->description.materials[mat].flags&1,.no_shadow=n->flags&1};
   s->entities[i]=five_world_add(&s->world,&o);if(!s->entities[i])return 0;
  }
 }s->dirty=0;s->logic_revision=revision;return 1;
}
static int setup_logic(FiveScene *s){
 FiveLogicConfig config=five_logic_defaults();config.owner=s;s->logic=five_logic_create(&config);if(!s->logic)return 0;five_logic_set_active(s->logic,0);
 for(unsigned i=0;i<s->project->type_count;i++)if(!five_logic_register(s->logic,s->project->types+i))return 0;
 for(unsigned i=0;i<s->description.node_count;i++){FiveSceneNode *n=s->description.nodes+i;FiveActorData a={.id=n->id,.parent=n->parent==UINT32_MAX?0:s->actors[n->parent],.local=n->local,.enabled=1};s->actors[i]=five_actor_create(s->logic,&a);if(!s->actors[i])return 0;}
 for(unsigned i=0;i<s->description.behavior_count;i++){FiveSceneBehavior *r=s->description.behaviors+i;FiveBehavior b=five_behavior_attach(s->logic,s->actors[r->node],r->type,r->params,r->param_count*4);if(!b)return 0;if(!r->flags)five_behavior_set_enabled(s->logic,b,0);for(unsigned k=0;k<4&&r->events[k];k++)if(!five_behavior_listen(s->logic,b,r->events[k]))return 0;}
 return five_logic_prepare(s->logic);
}
void five_scene_update(FiveScene *s,unsigned promotions,unsigned upload_bytes){
 if(!s||five_runtime_drawing()||(s->logic&&five_logic_busy(s->logic))||s->state==FIVE_SCENE_FAILED)return;
 if(s->state==FIVE_SCENE_READY){if(!update_transforms(s))fail(s,FIVE_CONTENT_FORMAT);return;}
 if(promotions>4)promotions=4;
 FiveProject *p=s->project;char path[512];
 if(!s->decoded){
  if(!s->file){if(!content_path(p,s->record.path,path)){fail(s,FIVE_CONTENT_FORMAT);return;}s->file=five_stream_request_checked(path,0,s->record.bytes,s->record.crc);if(!s->file)return;}
  FiveStreamState state=five_stream_state(s->file);if(state==FIVE_STREAM_FAILED||state==FIVE_STREAM_INVALID){fail(s,FIVE_CONTENT_IO);return;}if(state!=FIVE_STREAM_READY)return;
  unsigned bytes=0;const void *data=five_stream_data(s->file,&bytes);int ok=five_scene_decode(data,bytes,&p->description,&s->description);five_stream_release(s->file);s->file=0;
  if(!ok){fail(s,FIVE_CONTENT_FORMAT);return;}
  for(unsigned i=0;i<s->description.behavior_count;i++){FiveSceneBehavior *b=s->description.behaviors+i;unsigned t=0;while(t<p->type_count&&p->types[t].id!=b->type)t++;if(t==p->type_count||p->types[t].param_bytes!=b->param_count*4){fail(s,FIVE_CONTENT_REFERENCE);return;}}
  if(!plan(s)){fail(s,FIVE_CONTENT_BUDGET);return;}s->decoded=1;
 }
 /* One outstanding asset per update path avoids pinning the entire CPU cache. */
 for(unsigned i=0;i<p->description.asset_count;i++)if(s->needed[i]&&p->slots[i].state!=2){
  AssetSlot *slot=p->slots+i;const FiveAssetRecord *r=p->description.assets+i;
  if(slot->state==3){fail(s,FIVE_CONTENT_RESOURCE);return;}
  if(!slot->blob){if(!content_path(p,r->path,path)){fail(s,FIVE_CONTENT_FORMAT);return;}slot->blob=five_stream_request_checked(path,0,r->bytes,r->crc);if(!slot->blob)return;slot->state=1;}
  FiveStreamState state=five_stream_state(slot->blob);if(state==FIVE_STREAM_FAILED||state==FIVE_STREAM_INVALID){slot->state=3;fail(s,FIVE_CONTENT_IO);return;}
  if(state!=FIVE_STREAM_READY||!promotions||r->gpu_bytes>upload_bytes)return;
  unsigned bytes=0;const void *data=five_stream_data(slot->blob,&bytes);int ok=promote(p,i,data,bytes);five_stream_release(slot->blob);slot->blob=0;
  if(!ok){slot->state=3;fail(s,FIVE_CONTENT_RESOURCE);return;}promotions--;upload_bytes-=r->gpu_bytes;if(!promotions)return;
 }
 for(unsigned i=0;i<s->description.material_count;i++)if(!s->materials[i]){
  FiveSceneMaterial *r=s->description.materials+i;unsigned existing=64,empty=64;
  for(unsigned j=0;j<64;j++){if(!p->materials[j].refs){if(empty==64)empty=j;}else if(!memcmp(&p->materials[j].description,r,sizeof *r)){existing=j;break;}}
  if(existing<64){p->materials[existing].refs++;s->materials[i]=p->materials[existing].handle;s->material_slots[i]=existing+1;continue;}
  if(!promotions)return;
  if(empty==64){fail(s,FIVE_CONTENT_RESOURCE);return;}int a=asset_index(p,r->texture_id);
  FiveMaterialDesc d={.texture=a>=0?p->slots[a].handle:0,.emission=r->emission,.alpha_cutoff=r->alpha_cutoff,.transparent=r->flags&1,.double_sided=(r->flags>>1)&1};memcpy(d.tint,r->tint,16);
  s->materials[i]=five_material_create(&d);if(!s->materials[i]){fail(s,FIVE_CONTENT_RESOURCE);return;}
  p->materials[empty]=(MaterialSlot){.description=*r,.handle=s->materials[i],.refs=1};s->material_slots[i]=empty+1;promotions--;
 }
 if(!setup_logic(s)){fail(s,FIVE_CONTENT_RESOURCE);return;}
 if(!update_transforms(s)){fail(s,FIVE_CONTENT_FORMAT);return;}
 s->state=FIVE_SCENE_READY;totals.loading--;totals.ready++;
}
FiveSceneState five_scene_state(const FiveScene *s){return s?s->state:FIVE_SCENE_FAILED;}
FiveContentError five_scene_error(const FiveScene *s){return s?s->error:FIVE_CONTENT_FORMAT;}
FiveWorld *five_scene_world(FiveScene *s){return s&&s->state==FIVE_SCENE_READY?&s->world:NULL;}
const FiveSceneCamera *five_scene_camera(const FiveScene *s){return s&&s->state==FIVE_SCENE_READY?&s->description.settings.camera:NULL;}
const FiveSceneSettings *five_scene_settings(const FiveScene *s){return s&&s->state==FIVE_SCENE_READY?&s->description.settings:NULL;}
const FiveBounds *five_scene_colliders(const FiveScene *s,unsigned *count){if(count)*count=0;if(!s||s->state!=FIVE_SCENE_READY)return NULL;if(count)*count=s->collider_count;return s->colliders;}
int five_scene_activate(FiveScene *s){
 if(!s||s->state!=FIVE_SCENE_READY||five_runtime_drawing()||five_logic_busy(s->logic))return 0;
 FiveSceneSettings *v=&s->description.settings;
 if(!five_climate_apply(&v->climate,v->camera.eye)||!five_local_lights_set(v->lights,v->light_count))return 0;
 if(!s->active){unsigned ok=1;for(unsigned i=0;i<s->description.audio_count;i++){FiveSceneAudio *a=s->description.audio+i;if((a->flags&1)&&!s->voices[i]){s->voices[i]=five_sound_play_instance(s->project->slots[asset_index(s->project,a->asset_id)].handle,a->gain,a->pan,a->flags&2);if(!s->voices[i])ok=0;}}s->active=ok;}if(s->active)five_logic_set_active(s->logic,1);return s->active;
}
void five_scene_deactivate(FiveScene *s){if(!s||five_runtime_drawing()||five_logic_busy(s->logic))return;five_logic_set_active(s->logic,0);five_audio_release_voices(s->voices,32);memset(s->voices,0,sizeof s->voices);s->active=0;}
void five_scene_draw(FiveScene *s,float aspect){
 if(!s||s->state!=FIVE_SCENE_READY||!isfinite(aspect)||aspect<=0)return;
 FiveSceneCamera *c=&s->description.settings.camera;
 FiveMat4 vp=five_multiply(five_perspective(c->fov,aspect,c->near_z,c->far_z),five_look_at(c->eye,c->target,c->up));five_world_draw(&s->world,&vp,c->eye);
}
FiveEntity five_scene_entity(const FiveScene *s,uint32_t id){if(s&&s->state==FIVE_SCENE_READY)for(unsigned i=0;i<s->description.node_count;i++)if(s->description.nodes[i].id==id)return s->entities[i];return 0;}
uint32_t five_scene_asset(const FiveScene *s,uint32_t id,unsigned type){if(!s||s->state!=FIVE_SCENE_READY)return 0;int i=asset_index(s->project,id);return i>=0&&s->needed[i]&&s->project->description.assets[i].type==type?s->project->slots[i].handle:0;}
FiveMaterial five_scene_material(const FiveScene *s,uint32_t id){if(s&&s->state==FIVE_SCENE_READY)for(unsigned i=0;i<s->description.material_count;i++)if(s->description.materials[i].id==id)return s->materials[i];return 0;}
int five_scene_set_transform(FiveScene *s,uint32_t id,const FiveMat4 *local){
 if(!s||s->state!=FIVE_SCENE_READY||five_runtime_drawing()||!five_content_matrix_valid(local))return 0;
 for(unsigned i=0;i<s->description.node_count;i++)if(s->description.nodes[i].id==id){if(s->logic&&!five_actor_set_transform(s->logic,s->actors[i],local))return 0;s->description.nodes[i].local=*local;s->dirty=1;return 1;}
 return 0;
}
FiveLogic *five_scene_logic(FiveScene *s){return s&&s->state==FIVE_SCENE_READY?s->logic:NULL;}
FiveActor five_scene_actor(const FiveScene *s,uint32_t id){return s&&s->state==FIVE_SCENE_READY?five_actor_find(s->logic,id):0;}
int five_scene_tick(FiveScene *s,float dt){if(!s||s->state!=FIVE_SCENE_READY||!s->active||five_runtime_drawing()||five_logic_busy(s->logic))return 0;if(!five_logic_tick(s->logic,dt)||!update_transforms(s))return 0;return 1;}
void five_scene_unload(FiveScene *s){
 if(!s||five_runtime_drawing()||five_logic_busy(s->logic))return;
 clear_scene(s);s->project->scenes--;totals.scenes--;if(s->state==FIVE_SCENE_LOADING)totals.loading--;else if(s->state==FIVE_SCENE_READY)totals.ready--;for(unsigned i=0;i<16;i++)if(live_scenes[i]==s)live_scenes[i]=NULL;free(s);
}
