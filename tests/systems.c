#include "five_systems.h"
#include "internal/mixer.h"
#include <math.h>
#include <string.h>
#define CHECK(x) do{if(!(x))return 1000+__LINE__;}while(0)
static unsigned drawn[256],draw_count;
static unsigned requests,releases,destroyed,promoted;
static FiveStreamState blob_state;
static uint32_t fixture[4]={0x314d3546,1,3,3};
int five_runtime_drawing(void){return 0;}
FiveBlob five_stream_request(const char *name,uint32_t offset,unsigned bytes){(void)name;(void)offset;(void)bytes;requests++;return 1;}
FiveStreamState five_stream_state(FiveBlob blob){(void)blob;return blob_state;}
void five_stream_release(FiveBlob blob){(void)blob;releases++;}
const void *five_stream_data(FiveBlob blob,unsigned *bytes){(void)blob;*bytes=16;return fixture;}
FiveMesh five_surface_from_memory(const void *data,size_t bytes){(void)data;(void)bytes;promoted++;return 42;}
void five_mesh_destroy(FiveMesh mesh){(void)mesh;destroyed++;}
void five_surface_draw(FiveMesh m,FiveMaterial t,const FiveMat4 *model,const FiveMat4 *vp){(void)t;(void)model;(void)vp;drawn[draw_count++]=m;}
void five_skin_mesh_draw(FiveMesh m,FiveMaterial t,const FiveMat4 *model,const FiveMat4 *vp,const FiveBone *pose,unsigned bones){(void)pose;(void)bones;five_surface_draw(m,t,model,vp);}
int test_systems(void){
    FiveWorld world;five_world_init(&world);FiveMat4 identity=five_identity();
    FiveObject object={.transform=identity,.mesh=1,.material=1,.bounds={{-.1f,-.1f,-.1f},{.1f,.1f,.1f}}};
    FiveEntity old=five_world_add(&world,&object);CHECK(old&&five_world_get(&world,old));
    CHECK(five_world_remove(&world,old));FiveEntity fresh=five_world_add(&world,&object);
    CHECK(fresh!=old&&!five_world_get(&world,old)&&!five_world_remove(&world,old));
    object.mesh=2;object.transform=five_translation((FiveVec3){.5f,0,0});CHECK(five_world_add(&world,&object));
    object.mesh=3;object.transform=five_translation((FiveVec3){10,0,0});CHECK(five_world_add(&world,&object));
    five_world_draw(&world,&identity,(FiveVec3){0,0,0});CHECK(draw_count==2&&drawn[0]==1&&drawn[1]==2);
    five_world_get(&world,fresh)->transparent=1;draw_count=0;five_world_draw(&world,&identity,(FiveVec3){0});CHECK(drawn[0]==2&&drawn[1]==1);
    CHECK(!five_bounds_visible((FiveBounds){{2,2,2},{3,3,3}},&identity));
    float thresholds[]={5,10};CHECK(five_lod_select(6,thresholds,3,7)==1);
    CHECK(five_lod_select(6,thresholds,3,5)==2&&five_lod_select(20,thresholds,3,1)==0&&five_lod_select(0,thresholds,3,0)==3);
    FiveCharacter body={.position={0,0,0},.radius=.2f,.height=1};
    FiveBounds floor={{-10,-1,-10},{10,0,10}};
    CHECK(five_character_step(&body,&floor,1,(FiveVec3){.1f,0,0},.1f,-10)&&body.grounded&&body.position.x==.1f&&body.position.y==0);
    FiveCharacter saved=body;CHECK(!five_character_step(&body,&floor,1,(FiveVec3){1e30f,0,0},.1f,-10));CHECK(!memcmp(&saved,&body,sizeof body));
    FiveParticle particles[2]={{{0,0,0},{0,0,0},.01f,1,0},{{1,0,0},{1,0,0},2,1,0}};
    CHECK(five_particles_step(particles,2,.1f,(FiveVec3){0,-10,0})==1&&particles[0].position.x>1&&particles[0].velocity.y== -1);
    FiveBone frames[2]={{{1,0,0,0,0,1,0,0,0,0,1,0}},{{1,0,0,10,0,1,0,0,0,0,1,0}}},pose;
    CHECK(five_clip_sample(frames,2,1,.5f,1,0,&pose)&&pose.m[3]==5);
    CHECK(five_clip_sample(frames,2,1,2.5f,1,1,&pose)&&pose.m[3]==5);
    FiveNavNode nodes[4]={{{0},0,2},{{0},2,1},{{0},3,0},{{0},3,0}};
    FiveNavEdge edges[]={{1,1},{2,5},{2,1}};FiveNavScratch scratch;uint16_t path[4]={99,99,99,99};
    CHECK(five_nav_path(nodes,4,edges,3,0,2,&scratch,path,4)==3&&path[0]==0&&path[1]==1&&path[2]==2);
    path[0]=99;CHECK(!five_nav_path(nodes,4,edges,3,0,2,&scratch,path,2)&&path[0]==99);
    CHECK(!five_nav_path(nodes,4,edges,3,0,3,&scratch,path,4));edges[0].cost=-1;CHECK(!five_nav_path(nodes,4,edges,3,0,2,&scratch,path,4));
    FiveMixer mix={0};int16_t mono[]={20000,-20000},out[8];
    mix.voice[0]=(FiveVoice){mono,2,1,0,1,1,1,0};mix.voice[1]=mix.voice[0];five_mix(&mix,out,4);
    CHECK(out[0]==32767&&out[1]==32767&&out[2]== -32768&&out[3]== -32768&&out[4]==0&&!mix.voice[0].samples);
    memset(&mix,0,sizeof mix);mix.voice[0]=(FiveVoice){mono,2,1,0,1,1,0,1};five_mix(&mix,out,4);
    CHECK(out[0]==20000&&out[1]==0&&out[4]==20000&&out[5]==0);
    five_world_init(&world);FiveWorldStream stream;
    FiveCellDesc cell={.name="cell.f5m",.bytes=16,.load_distance=10,.unload_distance=14,.object={.transform=identity,.material=1}};
    CHECK(five_world_stream_init(&stream,&world,&cell,1,4096));
    blob_state=FIVE_STREAM_READING;five_world_stream_update(&stream,(FiveVec3){0},1);CHECK(requests==1&&!promoted);
    blob_state=FIVE_STREAM_READY;five_world_stream_update(&stream,(FiveVec3){0},0);CHECK(!promoted);
    five_world_stream_update(&stream,(FiveVec3){0},1);CHECK(promoted==1&&releases==1&&stream.gpu_used==4096);
    FiveEntity resident=stream.state[0].entity;CHECK(five_world_get(&world,resident));
    five_world_stream_update(&stream,(FiveVec3){12,0,0},1);CHECK(!destroyed&&requests==1);
    five_world_stream_update(&stream,(FiveVec3){15,0,0},1);CHECK(destroyed==1&&!stream.gpu_used&&!five_world_get(&world,resident));
    five_world_stream_update(&stream,(FiveVec3){0},1);CHECK(requests==2&&promoted==2);
    five_world_stream_shutdown(&stream);CHECK(destroyed==2&&!stream.world);
    CHECK(five_world_stream_init(&stream,&world,&cell,1,4096));blob_state=FIVE_STREAM_FAILED;
    five_world_stream_update(&stream,(FiveVec3){0},1);CHECK(stream.state[0].failed&&releases==3);
    five_world_stream_update(&stream,(FiveVec3){0},1);CHECK(requests==3);
    five_world_stream_shutdown(&stream);
    return 0;
}
