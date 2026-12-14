/* Identical projected tiles for direct and static batch measurements. */
#include "five_systems.h"
#include <psp2/kernel/processmgr.h>
#include <stdio.h>
static const unsigned tiles[]={10,30,60,120,250},sides[]={22,29,29,29,28};
static FiveSurfaceVertex vertices[900];
static uint16_t indices[29*29*6];
static FiveMesh mesh;
static FiveMaterial material;
static FiveMat4 transforms[250],vp;
static unsigned stage,draws;
static uint64_t start;
static int prepare(void){
    if(mesh)five_mesh_destroy(mesh);
    unsigned n=sides[stage],cols=stage==0?5:stage==1?6:stage==2?10:stage==3?15:25;
    unsigned rows=tiles[stage]/cols,k=0;
    for(unsigned y=0;y<=n;y++)for(unsigned x=0;x<=n;x++){
        float u=(float)x/n,v=(float)y/n;
        vertices[y*(n+1)+x]=(FiveSurfaceVertex){u*2/cols,v*2/rows,0,0,0,1,u,v};
        if(x<n&&y<n){
            unsigned a=y*(n+1)+x,b=a+n+1;
            indices[k++]=a;indices[k++]=a+1;indices[k++]=b;
            indices[k++]=b;indices[k++]=a+1;indices[k++]=b+1;
        }
    }
    draws=tiles[stage];
    for(unsigned i=0;i<draws;i++)
        transforms[i]=five_translation((FiveVec3){-1+2.f*(i%cols)/cols,-1+2.f*(i/cols)/rows,0});
#ifdef FIVE_BATCHED
    unsigned width=cols%5?6:5,height=rows%2?1:2;
    FiveStaticPart parts[12];
    for(unsigned i=0;i<width*height;i++){
        FiveMat4 offset=five_translation((FiveVec3){2.f*(i%width)/cols,2.f*(i/width)/rows,0});
        parts[i]=(FiveStaticPart){vertices,(n+1)*(n+1),indices,k,offset};
    }
    mesh=five_static_batch_create(parts,width*height);
    draws=0;
    for(unsigned y=0;y<rows;y+=height)for(unsigned x=0;x<cols;x+=width)
        transforms[draws++]=five_translation((FiveVec3){-1+2.f*x/cols,-1+2.f*y/rows,0});
#else
    mesh=five_surface_create(vertices,(n+1)*(n+1),indices,k);
#endif
    start=sceKernelGetProcessTimeWide();
    return mesh!=0;
}
static int load(void *user){
    (void)user;
    vp=five_identity();
    uint32_t pixels[]={0xff609034,0xff225544,0xff225544,0xff609034};
    FiveTexture tex=five_texture_rgba(2,2,pixels);
    material=five_material_create(&(FiveMaterialDesc){.texture=tex,.tint={1,1,1,1},.double_sided=1});
    return tex&&material&&five_debug_start(31338,"ux0:data/fiveengine")&&prepare();
}
static void update(void *user,const FiveInput *in,float dt){
    (void)user;(void)in;(void)dt;
    if(stage<4&&sceKernelGetProcessTimeWide()-start>=7000000){
        stage++;
        if(!prepare())five_quit();
    }
}
static void draw(void *user){
    (void)user;
    for(unsigned i=0;i<draws;i++)five_surface_draw(mesh,material,&transforms[i],&vp);
}
int main(void){
    return five_run(&(FiveConfig){"app0:",0,.15f,0xff111111},&(FiveApplication){load,update,draw,0,0});
}
