#include "five_systems.h"
#include "five_terrain.h"
#include "five_city.h"
#include "internal/visibility.h"
#include "internal/content.h"
#include "internal/mixer.h"
#include "internal/jobs.h"
#include "internal/mipmap.h"
#include "internal/pool.h"
#include "internal/touch.h"
#include "five_jobs.h"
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
/* Meshes >=100 act as instanced meshes with three replicas. */
static unsigned batch_mesh[16],batch_material[16],batch_count[16],batches;static float batch_x[16];
int five_render_prepare_list(const FiveDrawList *l){(void)l;return 0;}
int five_render_draw_prepared(const FiveDrawList *l,unsigned p){(void)l;(void)p;return 0;}
void five_render_list_end(void){}
FiveMesh five_mesh_instanced_twin(FiveMesh m){return m>=50&&m<100?m+1000:0;}
unsigned five_mesh_instances(FiveMesh m){return m>=100?3:0;}
void five_instanced_draw(FiveMesh m,FiveMaterial t,const FiveMat4 *v,const FiveBone *b,unsigned n){(void)v;
    if(batches<16){batch_mesh[batches]=m;batch_material[batches]=t;batch_count[batches]=n;batch_x[batches]=b[0].m[3];}
    batches++;drawn[draw_count++]=m;}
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
/* Large worlds: handle range, exact culling parity, ordering, merge and rebase. */
static unsigned lcg_state=12345;
static float rnd(float lo,float hi){lcg_state=lcg_state*1664525u+1013904223u;return lo+(hi-lo)*((lcg_state>>8)/16777216.f);}
static int ordered(const FiveWorld *w,const FiveDrawList *l){
    for(unsigned i=1;i<l->count;i++){
        unsigned a=l->order[i-1],b=l->order[i];float da=l->distance[i-1],db=l->distance[i];
        const FiveObject *x=w->objects+a,*y=w->objects+b;
        if(!x->transparent&&y->transparent)continue;
        if(x->transparent&&!y->transparent)return 0;
        if(!x->transparent&&w->order==FIVE_ORDER_STATE){
            if(x->material!=y->material){if(x->material>y->material)return 0;continue;}
            if(x->mesh!=y->mesh){if(x->mesh>y->mesh)return 0;continue;}
        }
        if(da!=db){if(x->transparent?da<db:da>db)return 0;continue;}
        if(a>b)return 0;
    }
    return 1;
}
static FiveWorld big_world;
static FiveDrawList big_serial,big_even,big_odd,big_third;
static int test_scale(void){
    FiveWorld *w=&big_world;five_world_init(w);
    FiveObject o={.transform=five_identity(),.mesh=1,.material=1,.bounds={{-1,-1,-1},{1,1,1}}};
    FiveEntity last=0;
    for(unsigned i=0;i<FIVE_WORLD_CAPACITY;i++){last=five_world_add(w,&o);CHECK(last);}
    CHECK(!five_world_add(w,&o)&&five_world_get(w,last)==w->objects+FIVE_WORLD_CAPACITY-1);
    CHECK(five_world_remove(w,last)&&!five_world_get(w,last));
    FiveEntity again=five_world_add(w,&o);CHECK(again&&again!=last&&five_world_get(w,again)==w->objects+FIVE_WORLD_CAPACITY-1);
    CHECK(!five_world_set_order(w,(FiveDrawOrder)7)&&five_world_set_order(w,FIVE_ORDER_DISTANCE));
    /* Random rotated/scaled objects around and behind a perspective camera. */
    five_world_init(w);
    FiveMat4 vp=five_multiply(five_perspective(1.1f,1.6f,.5f,400),five_look_at((FiveVec3){0,2,0},(FiveVec3){0,2,-10},(FiveVec3){0,1,0}));
    unsigned n=600;
    for(unsigned i=0;i<n;i++){
        FiveMat4 t=five_multiply(five_translation((FiveVec3){rnd(-150,150),rnd(-10,10),rnd(-300,60)}),five_rotation_y(rnd(0,6.28f)));
        float s=rnd(.2f,4);for(unsigned k=0;k<3;k++){t.m[k]*=s;t.m[k+8]*=s*.5f;}
        FiveObject x={.transform=t,.mesh=1+i%7,.material=1+i%5,.bounds={{-1,0,-2},{1,rnd(.5f,6),2}},.transparent=i%9==0};
        CHECK(five_world_add(w,&x));
    }
    unsigned visible=0;
    for(unsigned i=0;i<n;i++){FiveMat4 clip=five_multiply(vp,w->objects[i].transform);visible+=five_bounds_visible(w->objects[i].bounds,&clip);}
    CHECK(visible>20&&visible<n);
    for(unsigned mode=0;mode<2;mode++){
        CHECK(five_world_set_order(w,(FiveDrawOrder)mode));
        CHECK(five_draw_prepare(&big_serial,w,&vp,(FiveVec3){0,2,0},NULL,0));
        CHECK(big_serial.count==visible&&ordered(w,&big_serial));
        big_even=big_odd=big_serial;
        five_draw_partition(&big_even,0,2);five_draw_partition(&big_odd,1,2);five_draw_merge(&big_even,&big_odd);
        CHECK(big_even.count==big_serial.count);
        for(unsigned i=0;i<big_serial.count;i++)CHECK(big_even.order[i]==big_serial.order[i]);
        /* Three-way split, as used by the draw worker on three cores. */
        big_even=big_odd=big_third=big_serial;
        five_draw_partition(&big_even,0,3);five_draw_partition(&big_odd,1,3);five_draw_partition(&big_third,2,3);
        five_draw_merge(&big_even,&big_odd);five_draw_merge(&big_even,&big_third);
        CHECK(big_even.count==big_serial.count);
        for(unsigned i=0;i<big_serial.count;i++)CHECK(big_even.order[i]==big_serial.order[i]&&big_even.distance[i]==big_serial.distance[i]);
    }
    /* State order groups opaque materials into contiguous runs. */
    unsigned runs=0,last_material=0;
    for(unsigned i=0;i<big_serial.count;i++){const FiveObject *x=w->objects+big_serial.order[i];if(x->transparent)break;if(x->material!=last_material){runs++;last_material=x->material;}}
    CHECK(runs<=5);
    /* Floating origin. */
    FiveOrigin origin;CHECK(!five_origin_init(&origin,10,0)&&five_origin_init(&origin,1000,256));
    FiveVec3 shift;CHECK(!five_origin_update(&origin,(FiveVec3){999,0,-999},&shift)&&shift.x==0);
    CHECK(five_origin_update(&origin,(FiveVec3){1300,5,-20},&shift)&&shift.x==1280&&shift.y==0&&shift.z==0);
    float before_x=w->objects[3].transform.m[12];
    CHECK(five_world_rebase(w,shift)==n&&w->objects[3].transform.m[12]==before_x-1280);
    for(unsigned i=0;i<40;i++)CHECK(five_origin_update(&origin,(FiveVec3){0,0,4096},&shift)&&shift.z==4096);
    double abs[3];five_origin_absolute(&origin,(FiveVec3){.25f,0,1},abs);
    CHECK(abs[0]==1280.25&&abs[2]==163841.0);
    FiveVec3 local=five_origin_local(&origin,1280.5,0,163840.5);CHECK(local.x==.5f&&local.z==.5f);
    CHECK(!five_world_rebase(w,(FiveVec3){NAN,0,0})&&w->objects[3].transform.m[12]==before_x-1280);
    FiveTerrain terrain={.world=w};terrain.desc.origin=(FiveVec3){100,1,-50};
    five_terrain_rebase(&terrain,(FiveVec3){256,0,-256});CHECK(terrain.desc.origin.x==-156&&terrain.desc.origin.z==206);
    FiveCity city={.world=w};city.desc.origin=(FiveVec3){0,0,0};
    five_city_rebase(&city,(FiveVec3){512,0,0});CHECK(city.desc.origin.x==-512);
    return 0;
}
static int test_instancing(void){
    FiveWorld *w=&big_world;five_world_init(w);FiveMat4 identity=five_identity();
    /* Distance order: A A B A A A A C, A=(100,m1), B=(2,m1), C=(100,m2). */
    const unsigned mesh[]={100,100,2,100,100,100,100,100},material[]={1,1,1,1,1,1,1,2};
    for(unsigned i=0;i<8;i++){
        FiveObject o={.transform=five_translation((FiveVec3){.05f*(i+1),0,0}),.mesh=mesh[i],.material=material[i],
            .bounds={{-.01f,-.01f,-.01f},{.01f,.01f,.01f}}};
        CHECK(five_world_add(w,&o));
    }
    /* Opaque A objects merge across B: batches of three, in list order. */
    draw_count=batches=0;five_world_draw(w,&identity,(FiveVec3){0,0,0});
    CHECK(batches==3&&draw_count==4&&drawn[1]==2);
    CHECK(batch_count[0]==3&&batch_count[1]==3&&batch_count[2]==1&&batch_material[2]==2);
    CHECK(batch_x[0]==.05f&&batch_x[1]==.25f&&batch_x[2]==.4f);
    /* Transparent A objects only merge when consecutive. */
    for(unsigned i=0;i<7;i++)w->objects[i].transparent=1;
    draw_count=batches=0;five_world_draw(w,&identity,(FiveVec3){0,0,0});
    CHECK(batch_mesh[0]==100&&batch_material[0]==2&&batches==4&&batch_count[1]==3&&batch_count[2]==1&&batch_count[3]==2);
    CHECK(batch_x[1]==.35f&&batch_x[2]==.2f&&batch_x[3]==.1f&&drawn[3]==2);
    for(unsigned i=0;i<7;i++)w->objects[i].transparent=0;
    /* State order groups material 1: B, then A in runs of three, then C. */
    CHECK(five_world_set_order(w,FIVE_ORDER_STATE));
    draw_count=batches=0;five_world_draw(w,&identity,(FiveVec3){0,0,0});
    CHECK(drawn[0]==2&&batches==3&&batch_count[0]==3&&batch_count[1]==3&&batch_count[2]==1&&batch_mesh[2]==100&&batch_material[2]==2);
    CHECK(batch_x[0]==.05f&&batch_x[1]==.25f);
    /* Skinned objects are never merged into a batch. */
    FiveBone pose[1]={{{1,0,0,0,0,1,0,0,0,0,1,0}}};
    w->objects[0].pose=pose;w->objects[0].bone_count=1;
    draw_count=batches=0;five_world_draw(w,&identity,(FiveVec3){0,0,0});
    CHECK(draw_count==5&&batches==3&&batch_count[0]==3&&batch_count[1]==2&&batch_x[0]==.1f);
    return 0;
}
/* No workers in the ARM harness: waiting threads run every job. */
void five_jobs_wake(unsigned count){(void)count;}
void five_jobs_pause(void){}
unsigned five_jobs_workers(void){return 0;}
/* Room for the FIVE_JOB_CAPACITY-1 jobs that write job_hits[4+index]. */
static unsigned job_hits[FIVE_JOB_CAPACITY+8];
static void count_job(void *data,unsigned index){unsigned *base=data;base[index]+=index+1;}
static int test_jobs(void){
    FiveJobGroup group={0};
    CHECK(five_jobs_submit(&group,count_job,job_hits,3)&&group.remaining==3);
    five_jobs_wait(&group);
    CHECK(!group.remaining&&job_hits[0]==1&&job_hits[1]==2&&job_hits[2]==3&&!job_hits[3]);
    /* Ring wraparound and group reuse. */
    for(unsigned r=0;r<200;r++){CHECK(five_jobs_submit(&group,count_job,job_hits,2));five_jobs_wait(&group);}
    CHECK(job_hits[0]==201&&job_hits[1]==402&&!group.remaining);
    /* All-or-nothing capacity and argument checks. */
    FiveJobGroup full={0},extra={0};
    CHECK(!five_jobs_submit(&full,count_job,job_hits,FIVE_JOB_CAPACITY+1)&&!five_jobs_submit(&full,NULL,job_hits,1));
    CHECK(five_jobs_submit(&full,count_job,job_hits+4,FIVE_JOB_CAPACITY-1)&&!five_jobs_submit(&extra,count_job,job_hits,2));
    CHECK(five_jobs_submit(&extra,count_job,job_hits+4,1));
    /* Waiting on one group also drains the others that are queued ahead. */
    five_jobs_wait(&extra);CHECK(!extra.remaining&&!full.remaining);
    FiveJobStats s=five_jobs_stats();
    CHECK(s.submitted==3+400+FIVE_JOB_CAPACITY&&s.executed==s.submitted&&s.helped==s.executed&&s.rejected==1&&s.peak==FIVE_JOB_CAPACITY&&!s.workers);
    return 0;
}
static uint32_t mip_src[16*8];static uint32_t mip_out[1024];
static int test_mipmaps(void){
    CHECK(five_mip_levels(256,256)==7&&five_mip_levels(16,8)==2&&five_mip_levels(8,8)==2);
    CHECK(five_mip_levels(4,4)==1&&five_mip_levels(48,48)==1&&five_mip_levels(64,4)==1);
    /* Rows are padded to 8 pixels: 16x8 + 8x4. */
    CHECK(five_mip_chain_bytes(16,8,2)==16*8*4+8*4*4&&five_mip_chain_bytes(8,8,2)==8*8*4+8*4*4);
    for(unsigned i=0;i<16*8;i++)mip_src[i]=(i%16<8)?0xff0000ffu:0x80ffffffu;
    mip_src[0]=0x01020304u;mip_src[1]=0x05060708u;mip_src[16]=0x090a0b0cu;mip_src[17]=0x0d0e0f10u;
    five_mip_build(mip_src,16,8,2,mip_out);
    CHECK(mip_out[0]==0x01020304u&&mip_out[17]==mip_src[17]&&mip_out[16+15]==mip_src[16+15]);
    const uint32_t *level1=mip_out+16*8;
    /* Rounded per-channel mean of the four source texels. */
    CHECK(level1[0]==0x0708090au);
    CHECK(level1[3]==0xff0000ffu&&level1[4]==0x80ffffffu&&level1[8*3+7]==0x80ffffffu);
    five_texture_mipmaps(0);CHECK(five_texture_memory(256,256)==256*256*4&&five_texture_memory(16,16)==4096);
    five_texture_mipmaps(1);CHECK(five_texture_memory(256,256)==((256u*256*4+128u*128*4+64u*64*4+32u*32*4+16u*16*4+8u*8*4+8u*4*4+4095u)&~4095u));
    return 0;
}
static FivePool test_pool;
static int test_pool_allocator(void){
    FivePool *p=&test_pool;unsigned a,b,c,d;
    CHECK(!five_pool_init(p,10000,4096)&&five_pool_init(p,16*4096,4096));
    CHECK(five_pool_alloc(p,1,&a)&&a==0&&five_pool_alloc(p,4096*2,&b)&&b==4096&&five_pool_alloc(p,4096,&c)&&c==3*4096);
    CHECK(p->used==4*4096&&p->count==4);
    /* Freeing the middle block leaves a hole that the next fit reuses. */
    CHECK(five_pool_free(p,b)&&!five_pool_free(p,b)&&!five_pool_free(p,4095));
    CHECK(five_pool_alloc(p,4096,&d)&&d==4096&&p->used==3*4096);
    /* Coalescing: freeing everything returns a single free block. */
    CHECK(five_pool_free(p,a)&&five_pool_free(p,d)&&five_pool_free(p,c)&&p->count==1&&!p->used&&p->blocks[0].size==16*4096);
    CHECK(!five_pool_alloc(p,17*4096,&a)&&p->failures==1&&p->peak==4*4096);
    /* Many small blocks fill the table without corrupting it. */
    unsigned n=0;while(five_pool_alloc(p,4096,&a))n++;
    CHECK(n==16&&p->used==16*4096);
    for(unsigned k=0;k<16;k+=2)CHECK(five_pool_free(p,k*4096));
    CHECK(!five_pool_alloc(p,2*4096,&a)&&five_pool_alloc(p,4096,&a)&&a==0);
    return 0;
}
static int test_lod_and_auto_instancing(void){
    FiveWorld *w=&big_world;five_world_init(w);FiveMat4 identity=five_identity();
    /* Base 2, LOD 3 from 0.3, LOD 4 from 0.6. */
    for(unsigned i=0;i<3;i++){
        FiveObject o={.transform=five_translation((FiveVec3){i==0?.1f:i==1?.45f:.8f,0,0}),.mesh=2,.material=1,
            .bounds={{-.01f,-.01f,-.01f},{.01f,.01f,.01f}},.lod_meshes={3,4},.lod_ranges={.3f,.6f}};
        CHECK(five_world_add(w,&o));
    }
    CHECK(five_draw_prepare(&big_serial,w,&identity,(FiveVec3){0,0,0},NULL,0)&&big_serial.count==3);
    CHECK(big_serial.meshes[0]==2&&big_serial.meshes[1]==3&&big_serial.meshes[2]==4);
    draw_count=batches=0;five_world_draw(w,&identity,(FiveVec3){0,0,0});
    CHECK(draw_count==3&&drawn[0]==2&&drawn[1]==3&&drawn[2]==4);
    /* A zero range stops the chain; the base mesh stays in use. */
    w->objects[2].lod_ranges[0]=0;
    CHECK(five_draw_prepare(&big_serial,w,&identity,(FiveVec3){0,0,0},NULL,0)&&big_serial.meshes[2]==2);
    /* Automatic instancing: mesh 60 on five objects, 61 on one, LOD 62 on three. */
    five_world_init(w);
    for(unsigned i=0;i<6;i++){
        FiveObject o={.transform=five_translation((FiveVec3){.1f*(i+1),0,0}),.mesh=i<5?60:61,.material=1,
            .bounds={{-.01f,-.01f,-.01f},{.01f,.01f,.01f}},.lod_meshes={i<3?62:0},.lod_ranges={i<3?50.f:0}};
        CHECK(five_world_add(w,&o));
    }
    CHECK(!five_world_auto_instance(w,1)&&five_world_auto_instance(w,3)==8);
    CHECK(w->objects[0].mesh==1060&&w->objects[4].mesh==1060&&w->objects[5].mesh==61&&w->objects[1].lod_meshes[0]==1062);
    /* Twins are instanced meshes already: a second pass changes nothing. */
    CHECK(five_world_auto_instance(w,3)==0);
    draw_count=batches=0;five_world_draw(w,&identity,(FiveVec3){0,0,0});
    CHECK(batches==2&&batch_count[0]==3&&batch_count[1]==2&&draw_count==3);
    return 0;
}
static FiveTouchPanel touch_panel;
static int test_touch(void){
    FiveTouchPanel *p=&touch_panel;
    FiveTouchArea front={0,0,1919,1087,1,128},back={0,108,1919,889,1,128};
    FiveTouchRaw a[2]={{7,0,0,1},{9,1919,1087,128}};
    five_touch_update(p,&front,a,2);
    CHECK(p->count==2&&p->points[0].phase==FIVE_TOUCH_BEGAN&&p->points[0].x==0&&p->points[0].y==0&&p->points[0].force==0);
    CHECK(p->points[1].x==960&&p->points[1].y==544&&p->points[1].force==1&&p->points[1].id==9);
    /* Finger 7 moves, 9 lifts: HELD, then ENDED at its last position. */
    FiveTouchRaw b[1]={{7,1919,0,64}};
    five_touch_update(p,&front,b,1);
    CHECK(p->count==2&&p->points[0].id==7&&p->points[0].phase==FIVE_TOUCH_HELD&&p->points[0].x==960);
    CHECK(p->points[1].id==9&&p->points[1].phase==FIVE_TOUCH_ENDED&&p->points[1].x==960);
    /* ENDED is reported once; a returning id is a new BEGAN. */
    five_touch_update(p,&front,b,1);CHECK(p->count==1&&p->points[0].phase==FIVE_TOUCH_HELD);
    five_touch_update(p,&front,NULL,0);CHECK(p->count==1&&p->points[0].phase==FIVE_TOUCH_ENDED);
    five_touch_update(p,&front,NULL,0);CHECK(p->count==0);
    five_touch_update(p,&front,b,1);CHECK(p->count==1&&p->points[0].phase==FIVE_TOUCH_BEGAN);
    /* Back panel: its own active area maps to the same screen range, clamped. */
    FiveTouchRaw c[1]={{1,960,50,0}};five_touch_update(p,&back,c,1);
    CHECK(p->points[0].y==0&&p->points[0].x>479.f&&p->points[0].x<481.f&&p->points[0].force==0);
    /* Capacity: never more than FIVE_TOUCH_POINTS entries. */
    FiveTouchRaw many[10];for(unsigned i=0;i<10;i++)many[i]=(FiveTouchRaw){20+i,100,100,10};
    five_touch_update(p,&front,many,10);CHECK(p->count==FIVE_TOUCH_POINTS);
    five_touch_update(p,&front,NULL,0);CHECK(p->count==FIVE_TOUCH_POINTS&&p->points[0].phase==FIVE_TOUCH_ENDED);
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
    /* Rebased cell streamer: the same absolute eye loads the same cell. */
    cell.center=(FiveVec3){5000,0,0};cell.object.transform=five_translation(cell.center);
    CHECK(five_world_stream_init(&stream,&world,&cell,1,4096));blob_state=FIVE_STREAM_READY;
    five_world_stream_rebase(&stream,(FiveVec3){4096,0,0});
    five_world_stream_update(&stream,(FiveVec3){0},1);CHECK(!stream.state[0].entity);
    five_world_stream_update(&stream,(FiveVec3){904,0,0},1);
    FiveObject *moved=five_world_get(&world,stream.state[0].entity);CHECK(moved&&moved->transform.m[12]==904);
    five_world_stream_shutdown(&stream);
    { int scale=test_scale();if(scale)return scale; }
    { int inst=test_instancing();if(inst)return inst; }
    { int jobs=test_jobs();if(jobs)return jobs; }
    { int mips=test_mipmaps();if(mips)return mips; }
    { int pool=test_pool_allocator();if(pool)return pool; }
    { int lod=test_lod_and_auto_instancing();if(lod)return lod; }
    { int touch=test_touch();if(touch)return touch; }
    int status=test_terrain(&world);return status?status:test_city(&world);
}
