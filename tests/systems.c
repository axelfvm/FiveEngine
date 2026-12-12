#include "five_systems.h"
#include "five_terrain.h"
#include "five_city.h"
#include "internal/visibility.h"
#include "internal/content.h"
#include "internal/mixer.h"
#include <math.h>
#include <string.h>
#define CHECK(x) do{if(!(x))return 1000+__LINE__;}while(0)
static unsigned drawn[256],draw_count;
static unsigned requests,releases,destroyed,promoted;
static FiveStreamState blob_state;
static int city_mode;
static FiveCityRecord directory[2];
static FiveBounds solids[]={{{1,6,0},{9,7,10}},{{8,0,0},{9,6,10}}};
int five_stream_running(void){return 1;}
const char *five_runtime_root(void){return "app0:";}
static unsigned terrain_mode,first_request,issued,fail_texture;
static uint32_t fixture[100]={0x314d3546,1,3,3};
int five_runtime_drawing(void){return 0;}
FiveBlob five_stream_request(const char *name,uint32_t offset,unsigned bytes){(void)name;(void)offset;(void)bytes;requests++;return city_mode?100+offset/96:1;}
FiveStreamState five_stream_state(FiveBlob blob){(void)blob;return blob_state;}
void five_stream_release(FiveBlob blob){(void)blob;releases++;}
const void *five_stream_data(FiveBlob blob,unsigned *bytes){if(city_mode){
        if(blob>=100){*bytes=96;return &directory[blob-100];}
        if(blob==2){*bytes=sizeof solids;return solids;}
        *bytes=blob==3?256:32;
        return fixture;
    }
    *bytes=terrain_mode?288:16;return fixture;}
FiveMesh five_surface_from_memory(const void *data,size_t bytes){(void)data;(void)bytes;promoted++;return 42;}
void five_mesh_destroy(FiveMesh mesh){(void)mesh;destroyed++;}
void five_surface_draw(FiveMesh m,FiveMaterial t,const FiveMat4 *model,const FiveMat4 *vp){(void)t;(void)model;(void)vp;drawn[draw_count++]=m;}
void five_skin_mesh_draw(FiveMesh m,FiveMaterial t,const FiveMat4 *model,const FiveMat4 *vp,const FiveBone *pose,unsigned bones){(void)pose;(void)bones;five_surface_draw(m,t,model,vp);}
FiveStreamStats five_stream_stats(void){return (FiveStreamStats){.budget_bytes=65536};}
FiveBlob five_stream_request_checked(const char *name,uint32_t offset,unsigned bytes,uint32_t crc){
    (void)name;(void)bytes;(void)crc;
    if(city_mode)return offset==192?2:offset==256?3:4;
    if(!issued++)first_request=offset;
    return 1;
}
FiveTexture five_texture_rgba(unsigned w,unsigned h,const uint32_t *p){return fail_texture?0:8;}
void five_texture_destroy(FiveTexture h){(void)h;}
FiveMaterial five_material_create(const FiveMaterialDesc *d){return d->texture?9:0;}
void five_material_destroy(FiveMaterial h){(void)h;}
static int test_terrain(FiveWorld *w){
    static FiveTerrain t;
    float heights[]={0,2,4,8},h;
    FiveTerrainTile tiles[3];
    for(unsigned i=0;i<3;i++)tiles[i]=(FiveTerrainTile){.coarse=2,.material=3,.heights=heights,
        .levels={{i*600,32,8,0},{i*600+300,32,8,0}}};
    FiveTerrainDesc d={.file="world.bin",.tiles=tiles,.columns=3,.rows=1,.size=10,
        .subdivisions=1,.near_distance=2,.mid_distance=7,.hysteresis=1,
        .mesh_budget=16384,.texture_budget=16384,.upload_bytes=255};
    terrain_mode=1;five_world_init(w);
    CHECK(!five_terrain_init(&t,w,&d));
    d.upload_bytes=256;
    CHECK(five_terrain_init(&t,w,&d));
    FiveVec3 normal;
    CHECK(five_terrain_ground(&t,2.5f,2.5f,&h,&normal)&&h==1.5f&&normal.y>.8f);
    CHECK(five_terrain_ground(&t,7.5f,7.5f,&h,NULL)&&h==5.5f);
    CHECK(!five_terrain_ground(&t,-1,0,&h,NULL)&&!five_terrain_ground(&t,30,0,&h,NULL));
    FiveCharacter c={.position={2.5f,1.5f,2.5f},.radius=.5f,.height=2,.grounded=1};
    CHECK(five_terrain_step(&t,&c,(FiveVec3){1,0,0},.01f,-10,1)&&c.grounded&&fabsf(c.position.y-1.7f)<.001f);
    CHECK(!five_terrain_step(&t,&c,(FiveVec3){5,0,0},.01f,-10,.1f)&&fabsf(c.position.x-3.5f)<.001f);
    FiveVec3 eye={15,0,5};
    blob_state=FIVE_STREAM_READING;
    five_terrain_update(&t,eye);
    CHECK(first_request==600&&t.stats.coarse==3&&t.stats.pending==3);
    FiveObject *o=five_world_get(w,t.slots[1].entity);
    CHECK(o&&o->mesh==2);
    blob_state=FIVE_STREAM_READY;
    five_terrain_update(&t,eye);CHECK(o->mesh==2&&t.stats.mesh_bytes==4096);
    five_terrain_update(&t,eye);CHECK(o->mesh==42&&o->material==9&&t.stats.hd==1);
    eye.x=22.5f;five_terrain_update(&t,eye);CHECK(t.slots[1].target==0);
    eye.x=23.5f;fail_texture=1;
    for(unsigned i=0;i<6;i++)five_terrain_update(&t,eye);
    CHECK(o->mesh==42&&t.slots[1].failed&&t.stats.errors);
    eye.x=29;five_terrain_update(&t,eye);CHECK(o->mesh==2);
    five_terrain_shutdown(&t);CHECK(!o->live&&!t.world);
    fail_texture=0;blob_state=FIVE_STREAM_FAILED;
    CHECK(five_terrain_init(&t,w,&d));five_terrain_update(&t,eye);
    CHECK(t.stats.errors&&t.stats.coarse==3&&!t.stats.gaps);
    five_terrain_shutdown(&t);
    blob_state=FIVE_STREAM_READY;d.mesh_budget=d.texture_budget=4096;
    CHECK(five_terrain_init(&t,w,&d));
    eye.x=15;
    for(unsigned i=0;i<5;i++)five_terrain_update(&t,eye);
    CHECK(t.stats.hd==1&&t.stats.coarse==2&&t.stats.blocked&&!t.stats.errors);
    unsigned previous=issued;
    five_terrain_update(&t,eye);CHECK(issued==previous);
    eye.x=25;
    for(unsigned i=0;i<5;i++)five_terrain_update(&t,eye);
    CHECK(t.slots[2].level==0&&t.stats.mesh_bytes==4096&&t.stats.texture_bytes==4096);
    five_terrain_shutdown(&t);
    return 0;
}
static int test_city(FiveWorld *w){
    static FiveCity c;
    FiveCityDesc d={"blocks.bin",2,1,{0,0,0},10,2,7,1,12288,4096,256};
    for(unsigned i=0;i<2;i++){
        FiveCityRecord r={.magic=0x31433546,.key=i,.atlas={256,256,0},.side=8,
            .solids={192,sizeof solids,0},.top=10};
        for(unsigned k=0;k<3;k++)r.levels[k]=(FiveCityRange){512+32*k,32,0};
        r.crc=five_crc32_step(UINT32_MAX,&r,92)^UINT32_MAX;
        directory[i]=r;
    }
    five_world_init(w);city_mode=1;
    FiveVec3 center={5,0,5};
    FiveCharacter b={.position=center,.radius=.5f,.height=2};
    CHECK(five_city_init(&c,w,&d));
    CHECK(!five_city_step(&c,&b,(FiveVec3){0},.1f,-10)&&b.position.y==0);
    blob_state=FIVE_STREAM_READY;
    for(unsigned i=0;i<6;i++)five_city_update(&c,center);
    CHECK(c.stats.pages==2&&c.stats.atlases==1&&c.stats.atlas_hits==1&&c.stats.mesh_bytes==8192);
    CHECK(five_city_step(&c,&b,(FiveVec3){0,10,0},.1f,0)&&b.position.y==4);
    CHECK(five_city_step(&c,&b,(FiveVec3){0,-4,0},.1f,0)&&b.position.y==0&&b.grounded);
    CHECK(five_city_step(&c,&b,(FiveVec3){8,0,0},.1f,-10)&&b.position.x==7.5f);
    b.position=(FiveVec3){5,9,5};
    CHECK(five_city_step(&c,&b,(FiveVec3){0,-10,0},.1f,0)&&b.position.y==7&&b.grounded);
    b.position=(FiveVec3){9,7,5};
    CHECK(five_city_step(&c,&b,(FiveVec3){2,0,0},.1f,-10)&&b.position.x==11);
    FiveEntity saved=c.pages[0].entity;
    blob_state=FIVE_STREAM_FAILED;
    five_city_update(&c,(FiveVec3){15,0,5});
    CHECK(c.stats.errors&&five_world_get(w,saved)&&c.stats.pages==2);
    five_city_shutdown(&c);CHECK(!five_world_get(w,saved));
    directory[0].crc^=1;
    blob_state=FIVE_STREAM_READY;
    CHECK(five_city_init(&c,w,&d));five_city_update(&c,center);
    CHECK(c.stats.errors==1&&!c.stats.pages);
    five_city_shutdown(&c);
    return 0;
}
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
    FiveDrawList serial,odd,even;
    FiveMat4 perspective=five_multiply(five_perspective(1,1,.1f,100),five_translation((FiveVec3){0,0,-5}));
    FiveBounds wall={{-.15f,-1,1},{.15f,1,2}};
    CHECK(five_draw_prepare(&serial,&world,&perspective,(FiveVec3){0,0,5},&wall,1));
    CHECK(serial.occluded==1&&serial.count==1&&serial.order[0]==1);
    wall.max.x=.25f; /* only part of the right target is covered */
    CHECK(five_draw_prepare(&serial,&world,&perspective,(FiveVec3){0,0,5},&wall,1)&&serial.count==1);
    wall.min.z=4.96f;wall.max.z=4.97f;
    CHECK(five_draw_prepare(&serial,&world,&perspective,(FiveVec3){0,0,5},&wall,1)&&serial.count==2);
    odd=even=serial;
    five_draw_partition(&even,0,2);five_draw_partition(&odd,1,2);
    five_draw_merge(&even,&odd);
    CHECK(even.count==serial.count&&even.order[0]==serial.order[0]&&even.order[1]==serial.order[1]);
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
    int status=test_terrain(&world);return status?status:test_city(&world);
}
