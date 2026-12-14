#include "five_project.h"
#include "internal/content.h"
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "test-content-fixture.h"
#define CHECK(x) do{if(!(x))return __LINE__;}while(0)
static FiveProjectDescription description;static FiveSceneDescription scene;
static unsigned stream_active,audio_active,meshes,textures,materials,sounds,voices,generation=1,hold,fail_material,low_budget;
static struct {const void *data;unsigned bytes,refs,state;} blobs[32];
void _free_vita_newlib(void){}
int five_runtime_ready(void){return 1;}int five_runtime_drawing(void){return 0;}
void five_render_detach_world(const FiveWorld *w){(void)w;}
int five_content_read(const char *name,void **data,size_t *bytes){(void)name;*bytes=sizeof fixture_project;*data=malloc(*bytes);if(!*data)return 0;memcpy(*data,fixture_project,*bytes);if(low_budget)((uint32_t*)*data)[7]=4096;return 1;}
int five_stream_running(void){return stream_active;}
int five_stream_start(unsigned bytes){(void)bytes;if(stream_active)return 0;stream_active=1;return 1;}
void five_stream_shutdown(void){stream_active=0;}
FiveStreamStats five_stream_stats(void){return (FiveStreamStats){.budget_bytes=262144};}
FiveBlob five_stream_request_checked(const char *path,uint32_t offset,unsigned bytes,uint32_t crc){
 (void)offset;const void *data=NULL;unsigned size=0;
 for(unsigned i=0;i<fixture_count;i++)if(!strcmp(path,fixture_files[i].path)){data=fixture_files[i].data;size=fixture_files[i].bytes;break;}
 for(unsigned i=0;i<32;i++)if(!blobs[i].refs){blobs[i].data=data;blobs[i].bytes=size;blobs[i].refs=1;blobs[i].state=data&&bytes==size&&(five_crc32_step(0xffffffffu,data,size)^0xffffffffu)==crc?FIVE_STREAM_READY:FIVE_STREAM_FAILED;return i+1;}return 0;
}
FiveStreamState five_stream_state(FiveBlob b){return hold?FIVE_STREAM_READING:blobs[b-1].state;}
const void *five_stream_data(FiveBlob b,unsigned *bytes){*bytes=blobs[b-1].bytes;return blobs[b-1].data;}
void five_stream_release(FiveBlob b){if(b&&blobs[b-1].refs)blobs[b-1].refs--;}
FiveMesh five_surface_from_memory(const void *p,size_t n){(void)p;(void)n;meshes++;return generation++;}
void five_mesh_destroy(FiveMesh h){if(h)meshes--;}
FiveTexture five_texture_from_memory(const void *p,size_t n){(void)p;(void)n;textures++;return generation++;}
void five_texture_destroy(FiveTexture h){if(h)textures--;}
FiveMaterial five_material_create(const FiveMaterialDesc *d){(void)d;if(fail_material)return 0;materials++;return generation++;}
void five_material_destroy(FiveMaterial h){if(h)materials--;}
void five_surface_draw(FiveMesh m,FiveMaterial t,const FiveMat4 *a,const FiveMat4 *b){(void)m;(void)t;(void)a;(void)b;}
void five_skin_mesh_draw(FiveMesh m,FiveMaterial t,const FiveMat4 *a,const FiveMat4 *b,const FiveBone *p,unsigned n){(void)p;(void)n;five_surface_draw(m,t,a,b);}
int five_render_prepare_list(const FiveDrawList *l){(void)l;return 0;}
int five_render_draw_prepared(const FiveDrawList *l,unsigned p){(void)l;(void)p;return 0;}
void five_render_list_end(void){}
FiveMesh five_mesh_instanced_twin(FiveMesh m){(void)m;return 0;}
unsigned five_mesh_instances(FiveMesh m){(void)m;return 0;}
void five_instanced_draw(FiveMesh m,FiveMaterial t,const FiveMat4 *v,const FiveBone *b,unsigned n){(void)m;(void)t;(void)v;(void)b;(void)n;}
int five_audio_running(void){return audio_active;}int five_audio_start(void){audio_active=1;return 1;}void five_audio_shutdown(void){audio_active=0;}
FiveSound five_sound_create(const int16_t *p,unsigned f,unsigned c){(void)p;(void)f;(void)c;sounds++;return generation++;}
void five_sound_destroy(FiveSound h){if(h)sounds--;}
FiveVoiceToken five_sound_play_instance(FiveSound s,float g,float p,int l){(void)s;(void)g;(void)p;(void)l;voices++;return generation++;}
int five_sound_stop_instance(FiveVoiceToken v){if(v)voices--;return 1;}
void five_audio_release_voices(const uint32_t *v,unsigned n){for(unsigned i=0;i<n;i++)if(v[i])five_sound_stop_instance(v[i]);}
int five_climate_apply(const FiveClimateKey *c,FiveVec3 e){(void)c;(void)e;return 1;}
int five_local_lights_set(const FiveLocalLight *l,unsigned n){(void)l;(void)n;return 1;}
unsigned test_heap_live(void);
int test_behaviors(void);
static int ready(FiveScene *s){for(unsigned i=0;i<100&&five_scene_state(s)==FIVE_SCENE_LOADING;i++)five_scene_update(s,1,262144);return five_scene_state(s)==FIVE_SCENE_READY;}
int test_main(void){
 CHECK((five_crc32_step(0xffffffffu,"123456789",9)^0xffffffffu)==0xcbf43926u);
 CHECK(five_content_id("scene:gallery")==fixture_gallery_id);
 CHECK(five_project_decode(fixture_project,sizeof fixture_project,&description)&&description.asset_count==4&&description.scene_count==3);
 CHECK(five_scene_decode(fixture_gallery,sizeof fixture_gallery,&description,&scene)&&scene.node_count==4&&scene.material_count==3);
 CHECK(scene.behavior_count==5);
 unsigned char corrupted[65536];memcpy(corrupted,fixture_project,sizeof fixture_project);((uint32_t*)corrupted)[3]=129;CHECK(!five_project_decode(corrupted,sizeof fixture_project,&description));
 CHECK(five_project_decode(fixture_project,sizeof fixture_project,&description));
 memcpy(corrupted,fixture_gallery,sizeof fixture_gallery);uint32_t *legacy=(void*)corrupted;unsigned legacy_size=legacy[9]+legacy[5]*32;legacy[1]=1;legacy[2]=legacy_size;memset(legacy+10,0,24);CHECK(five_scene_decode(corrupted,legacy_size,&description,&scene)&&scene.behavior_count==0);
 memcpy(corrupted,fixture_gallery,sizeof fixture_gallery);legacy=(void*)corrupted;FiveSceneBehavior *binding=(void*)(corrupted+legacy[11]);binding[0].params[0]=NAN;CHECK(!five_scene_decode(corrupted,sizeof fixture_gallery,&description,&scene));
 memcpy(corrupted,fixture_gallery,sizeof fixture_gallery);uint32_t *h=(void*)corrupted;FiveSceneNode *node=(void*)(corrupted+h[8]);node[0].parent=0;CHECK(!five_scene_decode(corrupted,sizeof fixture_gallery,&description,&scene));
 memcpy(corrupted,fixture_gallery,sizeof fixture_gallery);node=(void*)(corrupted+h[8]);node[0].local.m[0]=NAN;CHECK(!five_scene_decode(corrupted,sizeof fixture_gallery,&description,&scene));
 memcpy(corrupted,fixture_gallery,sizeof fixture_gallery);node=(void*)(corrupted+h[8]);node[0].material_id=123;CHECK(!five_scene_decode(corrupted,sizeof fixture_gallery,&description,&scene));
 memcpy(corrupted,fixture_project,sizeof fixture_project);memcpy(((FiveAssetRecord*)(corrupted+64))->path,"../bad",7);CHECK(!five_project_decode(corrupted,sizeof fixture_project,&description));
 memcpy(corrupted,fixture_project,sizeof fixture_project);FiveAssetRecord *alias=(void*)(corrupted+64);alias->alias_id=alias->id;CHECK(!five_project_decode(corrupted,sizeof fixture_project,&description));
 FiveProject *p=five_project_open("project.f5p");CHECK(p&&stream_active&&five_project_register_builtins(p));
 FiveScene *cancel=five_scene_begin(p,0);five_scene_update(cancel,0,0);CHECK(!meshes&&!textures&&five_scene_state(cancel)==FIVE_SCENE_LOADING);five_scene_unload(cancel);
 FiveScene *a=five_scene_begin(p,0);CHECK(a&&!five_project_close(p)&&ready(a));CHECK(meshes==2&&textures==1&&sounds==1&&materials==3&&audio_active);
 CHECK(five_scene_activate(a)&&voices==1);CHECK(five_scene_activate(a)&&voices==1);
 FiveEntity child=five_scene_entity(a,five_content_id("node:gallery:pair/left"));CHECK(child);
 FiveMat4 moved=five_translation((FiveVec3){4,0,0});CHECK(five_scene_set_transform(a,five_content_id("node:gallery:pair"),&moved));five_scene_update(a,1,262144);
 CHECK(fabsf(five_world_get(five_scene_world(a),child)->transform.m[12]-3)<.0001f);
 unsigned nc=0;const FiveBounds *boxes=five_scene_colliders(a,&nc);CHECK(boxes&&nc==2&&fabsf(boxes[0].min.x-2.35f)<.0001f);
 CHECK(five_scene_asset(a,five_content_id("asset:tone"),FIVE_ASSET_PCM)&&!five_scene_asset(a,five_content_id("asset:tone"),FIVE_ASSET_MESH)&&five_scene_material(a,five_content_id("material:floor")));
 FiveScene *b=five_scene_begin(p,five_content_id("scene:sunset"));CHECK(b&&ready(b)&&meshes==2&&textures==1&&sounds==1&&materials==3);
 FiveActor logic_parent=five_scene_actor(b,five_content_id("node:sunset:pair"));CHECK(logic_parent&&five_scene_logic(b));
 CHECK(five_scene_activate(b)&&voices==2);five_scene_unload(a);CHECK(voices==1&&meshes==2&&materials==3);
 CHECK(five_scene_tick(b,.1f)&&five_logic_stats(five_scene_logic(b)).callbacks>0);
 FiveEvent hide={.type=five_content_id("event:visibility"),.target=logic_parent,.data.words={five_content_id("node:sunset:pair/left"),0}};
 CHECK(five_event_post(five_scene_logic(b),&hide)&&five_scene_tick(b,.01f));CHECK(!five_scene_entity(b,five_content_id("node:sunset:pair/left")));five_scene_colliders(b,&nc);CHECK(nc==1);
 hide.data.words[1]=1;CHECK(five_event_post(five_scene_logic(b),&hide)&&five_scene_tick(b,.01f)&&five_scene_tick(b,.01f)&&five_scene_entity(b,five_content_id("node:sunset:pair/left")));
 a=five_scene_begin(p,0);hold=1;five_scene_update(a,1,262144);CHECK(five_scene_state(a)==FIVE_SCENE_LOADING);five_scene_unload(a);hold=0;
 FiveProject *other=five_project_open("project.f5p");CHECK(other&&five_project_register_builtins(other));a=five_scene_begin(other,0);fail_material=1;CHECK(!ready(a)&&five_scene_error(a)==FIVE_CONTENT_RESOURCE&&five_scene_state(b)==FIVE_SCENE_READY&&meshes==2&&textures==1);five_scene_unload(a);CHECK(five_project_close(other));fail_material=0;
 low_budget=1;other=five_project_open("project.f5p");low_budget=0;CHECK(other&&five_project_register_builtins(other));a=five_scene_begin(other,0);CHECK(!ready(a)&&five_scene_error(a)==FIVE_CONTENT_BUDGET&&meshes==2);five_scene_unload(a);CHECK(five_project_close(other));
 other=five_project_open("project.f5p");CHECK(other);a=five_scene_begin(other,0);CHECK(!ready(a)&&five_scene_error(a)==FIVE_CONTENT_REFERENCE&&five_scene_state(b)==FIVE_SCENE_READY);five_scene_unload(a);CHECK(five_project_close(other));
 CHECK(five_content_stats().scenes==1&&five_content_stats().ready==1&&five_content_stats().loading==0);
 five_scene_unload(b);CHECK(!meshes&&!textures&&!sounds&&!materials&&!voices);CHECK(five_project_close(p)&&!stream_active&&!audio_active);
 CHECK(!five_content_stats().projects&&!five_content_stats().scenes&&!five_content_stats().mesh_bytes&&!test_heap_live());
 for(unsigned i=0;i<32;i++)CHECK(!blobs[i].refs);
 int logic=test_behaviors();if(logic)return logic;CHECK(!test_heap_live());return 0;
}
