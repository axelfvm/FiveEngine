/* Deterministic camera path. Only authored sample data from the package. */
#include "five_terrain.h"
#include <psp2/kernel/processmgr.h>
#include <stdio.h>
#include <math.h>
#include <string.h>

enum { WIDTH=32, VARIANTS=16 };
static FiveWorld world;
static FiveTerrain terrain;
static FiveTerrainTile tiles[WIDTH*WIDTH];
static FiveTerrainRange ranges[VARIANTS][2];
static float heights[VARIANTS][33*33];
static FiveMesh bases[VARIANTS];
static FiveMaterial base_material;
static FiveCharacter walker;
static FiveVec3 eye;
static FiveMat4 vp;
static uint64_t start;

static FiveMesh base_mesh(const float *h){
    FiveSurfaceVertex v[81];uint16_t ix[384];unsigned at=0;
    for(unsigned j=0;j<=8;j++)for(unsigned i=0;i<=8;i++){
        unsigned a=j*9+i,b=a+9;
        v[a]=(FiveSurfaceVertex){50*i,h[j*4*33+4*i],50*j,0,1,0,i/8.f,j/8.f};
        if(i<8&&j<8){
            uint16_t q[]={a,b,a+1,b,b+1,a+1};
            memcpy(ix+at,q,sizeof q);at+=6;
        }
    }
    return five_surface_create(v,81,ix,384);
}
static int load(void *user){
    (void)user;
    FILE *file=fopen("app0:/terrain.bin","rb");
    if(!file)return 0;
    int ok=fread(ranges,1,sizeof ranges,file)==sizeof ranges&&
           fread(heights,1,sizeof heights,file)==sizeof heights;
    fclose(file);
    if(!ok||!five_stream_start(384*1024))return 0;
    five_world_init(&world);
    base_material=five_material_create(&(FiveMaterialDesc){.tint={.38f,.54f,.26f,1},.double_sided=1});
    for(unsigned i=0;i<VARIANTS;i++)if(!(bases[i]=base_mesh(heights[i])))return 0;
    for(unsigned i=0;i<WIDTH*WIDTH;i++){
        unsigned k=((i%WIDTH)*5+(i/WIDTH)*7)%VARIANTS;
        tiles[i]=(FiveTerrainTile){.coarse=bases[k],.material=base_material,
            .bounds={{0,-1,0},{400,28,400}},.heights=heights[k]};
        memcpy(tiles[i].levels,ranges[k],sizeof ranges[k]);
    }
    FiveTerrainDesc d={.file="terrain.bin",.tiles=tiles,.columns=WIDTH,.rows=WIDTH,
        .subdivisions=32,.size=400,.near_distance=150,.mid_distance=630,.hysteresis=50,
        .mesh_budget=768*1024,.texture_budget=512*1024,.upload_bytes=65536};
    if(!five_terrain_init(&terrain,&world,&d))return 0;
    walker=(FiveCharacter){.position={4800,0,5100},.radius=.4f,.height=1.8f,.grounded=1};
    if(!five_debug_start(31338,"ux0:data/fiveengine"))return 0;
    start=sceKernelGetProcessTimeWide();
    return 1;
}
static void update(void *user,const FiveInput *in,float dt){
    (void)user;(void)in;
    float seconds=(sceKernelGetProcessTimeWide()-start)*.000001f;
    float t=17.5f-fabsf(fmodf(seconds,35)-17.5f);
    FiveVec3 move={4800+96*t-walker.position.x,0,5100+48*t-walker.position.z};
    if(!five_terrain_step(&terrain,&walker,move,dt>0?dt:.0001f,-9.81f,4)||!walker.grounded){
        five_quit();return;
    }
    five_terrain_update(&terrain,walker.position);
    eye=walker.position;eye.y+=900;eye.z+=420;
    FiveMat4 view=five_look_at(eye,walker.position,(FiveVec3){0,1,0});
    vp=five_multiply(five_orthographic(-1000,1000,-566.6667f,566.6667f,1,2000),view);
}
static void draw(void *user){(void)user;five_world_draw(&world,&vp,eye);}
static void unload(void *user){
    (void)user;five_terrain_shutdown(&terrain);
    for(unsigned i=0;i<VARIANTS;i++)if(bases[i])five_mesh_destroy(bases[i]);
    if(base_material)five_material_destroy(base_material);
}
int main(void){
    FiveConfig config={"app0:",0,.15f,FIVE_RGBA(17,17,17,255)};
    FiveApplication app={load,update,draw,unload,0};
    return five_run(&config,&app);
}
