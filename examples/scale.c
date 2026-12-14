/* Procedural scale benchmark. Eighteen fixed phases measure the same rotating
 * camera over 256, 512 and 1000 objects, with distance or state ordering and
 * individual meshes, batched instancing, or one instanced draw per object
 * (a skinning-path stress test), always prepared by the draw worker.
 * One JSON line per phase is appended to
 * ux0:data/fiveengine/scale.jsonl. No external content is required. */
#include "five_systems.h"
#include <psp2/kernel/processmgr.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/sysmem.h>
#include <stdio.h>
#include <math.h>
#include <string.h>
enum {MESHES=4,MATERIALS=8,PHASES=20,TEXTURE=64,PHASE_US=5000000,WARMUP_US=500000};
static const unsigned counts[]={256,512,1000};
static const FiveVec3 sizes[MESHES]={{1,1,1},{2,.5f,2},{.6f,3,.6f},{1.5f,1.5f,.4f}};
static FiveWorld world;
static FiveDrawList serial;
static FiveDrawWorker *worker;
static FiveMesh meshes[MESHES],instanced[MESHES];
static FiveMaterial materials[MATERIALS],flat_materials[MATERIALS];
static FiveTexture textures[MATERIALS],flat_textures[MATERIALS];
static FiveMat4 vp;
static unsigned phase,errors,finished,pending;
static uint64_t phase_start,last;
static struct {
    uint64_t prep,wait,submit,frame;
    unsigned frames,peak,visible,material_changes,mesh_changes,draw_calls;
} acc;
/* Mesh mode: 0 individual, 1 batched instances, 2 one instanced draw per object. */
/* Phases 18 and 19 repeat 1000 objects, distance order, individual and
 * batched instances, with textures created without mipmaps. */
static unsigned mip_phase(void){return phase<18;}
static unsigned objects(void){return phase<18?counts[phase/6]:1000;}
static unsigned order(void){return phase<18?(phase/3)%2:0;}
static unsigned use_instances(void){return phase<18?phase%3:phase-18;}
static unsigned parallel(void){return 1;}
static int box(unsigned k){
    static const float n[6][3]={{1,0,0},{-1,0,0},{0,1,0},{0,-1,0},{0,0,1},{0,0,-1}};
    FiveSurfaceVertex v[24];uint16_t ix[36];FiveVec3 s=sizes[k];
    for(unsigned f=0;f<6;f++){
        unsigned a=f/2,b=(a+1)%3,c=(a+2)%3;
        for(unsigned j=0;j<4;j++){
            float p[3],u=j&1?1.f:-1.f,w=j&2?1.f:-1.f;
            p[a]=n[f][a];p[b]=u;p[c]=w;
            v[f*4+j]=(FiveSurfaceVertex){p[0]*s.x*.5f,(p[1]+1)*s.y*.5f,p[2]*s.z*.5f,n[f][0],n[f][1],n[f][2],(u+1)*.5f,(w+1)*.5f};
        }
        int flip=n[f][a]<0;
        uint16_t q[6]={0,1,2,2,1,3};
        for(unsigned j=0;j<6;j++)ix[f*6+j]=(uint16_t)(f*4+(flip?q[5-j]:q[j]));
    }
    meshes[k]=five_surface_create(v,24,ix,36);
    instanced[k]=five_instanced_create(v,24,ix,36,FIVE_INSTANCE_MAX);
    return meshes[k]&&instanced[k];
}
static unsigned seed;
static unsigned next(void){seed=seed*1664525u+1013904223u;return seed>>8;}
static float rnd(float lo,float hi){return lo+(hi-lo)*(next()/16777216.f);}
/* Same layout for every phase with the same count, so phases are comparable. */
static int populate(void){
    five_world_init(&world);
    if(!five_world_set_order(&world,(FiveDrawOrder)order()))return 0;
    seed=0x5ca1e;
    for(unsigned i=0;i<objects();i++){
        unsigned m=next()%MESHES,t=i%10==0?MATERIALS-1:next()%(MATERIALS-1);
        float r=rnd(8,160),a=rnd(0,6.2831853f);
        FiveVec3 s=sizes[m];
        FiveObject o={.transform=five_multiply(five_translation((FiveVec3){r*cosf(a),0,r*sinf(a)}),five_rotation_y(rnd(0,6.2831853f))),
            .mesh=use_instances()?instanced[m]:meshes[m],.material=mip_phase()?materials[t]:flat_materials[t],.bounds={{-s.x*.5f,0,-s.z*.5f},{s.x*.5f,s.y,s.z*.5f}},
            .transparent=t==MATERIALS-1};
        if(!five_world_add(&world,&o))return 0;
    }
    memset(&acc,0,sizeof acc);
    phase_start=sceKernelGetProcessTimeWide();
    return 1;
}
static void record(void){
    FILE *f=fopen("ux0:data/fiveengine/scale.jsonl","ab");
    if(!f){errors++;return;}
    unsigned n=acc.frames?acc.frames:1;
    fprintf(f,"{\"phase\":%u,\"objects\":%u,\"order\":%u,\"instanced\":%u,\"mipmaps\":%u,\"frames\":%u,"
        "\"prep_us\":%.2f,\"wait_us\":%.2f,\"submit_us\":%.2f,\"frame_us\":%.2f,\"peak_us\":%u,"
        "\"visible\":%.2f,\"material_changes\":%.2f,\"mesh_changes\":%.2f,\"draw_calls\":%.2f,\"errors\":%u}\n",
        phase,objects(),order(),use_instances(),mip_phase(),acc.frames,
        (double)acc.prep/n,(double)acc.wait/n,(double)acc.submit/n,(double)acc.frame/n,acc.peak,
        (double)acc.visible/n,(double)acc.material_changes/n,(double)acc.mesh_changes/n,(double)acc.draw_calls/n,
        errors+five_stats()->resource_errors);
    fclose(f);
}
/* Load progress goes to scale.jsonl first, so a failed start on hardware is
 * visible: "boot" means this build ran, "failed" names the step. */
static void event(const char *name,unsigned step){
    FILE *f=fopen("ux0:data/fiveengine/scale.jsonl","ab");if(!f)return;
    SceKernelFreeMemorySizeInfo mem={.size=sizeof mem};if(sceKernelGetFreeMemorySize(&mem)<0)mem=(SceKernelFreeMemorySizeInfo){0};
    fprintf(f,"{\"event\":\"%s\",\"step\":%u,\"free_user\":%d,\"free_cdram\":%d,\"free_phycont\":%d}\n",name,step,mem.size_user,mem.size_cdram,mem.size_phycont);
    fclose(f);
}
static int load(void *user){
    (void)user;
    sceIoMkdir("ux0:data/fiveengine",0777);
    FILE *f=fopen("ux0:data/fiveengine/scale.jsonl","wb");if(f)fclose(f);
    event("boot",0);
    FiveLighting sun={{.55f,1,.32f},{.56f,.58f,.62f},{.65f,.60f,.54f}};
    for(unsigned i=0;i<MESHES;i++)if(!box(i)){event("failed",1);return 0;}
    for(unsigned i=0;i<MATERIALS;i++){
        uint32_t c=FIVE_RGBA(60+i*24,200-i*18,90+(i*53)%140,255),d=FIVE_RGBA(30,30,30,255);
        /* 64x64 checker of 8-pixel squares: distant boxes alias without mips. */
        static uint32_t px[TEXTURE*TEXTURE];
        for(unsigned y=0;y<TEXTURE;y++)for(unsigned x=0;x<TEXTURE;x++)px[y*TEXTURE+x]=(((x>>3)^(y>>3))&1)?c:d;
        int glass=i==MATERIALS-1;
        FiveMaterialDesc desc={.tint={1,1,1,glass?.45f:1},.transparent=glass,.double_sided=1};
        five_texture_mipmaps(1);textures[i]=five_texture_rgba(TEXTURE,TEXTURE,px);
        five_texture_mipmaps(0);flat_textures[i]=five_texture_rgba(TEXTURE,TEXTURE,px);five_texture_mipmaps(1);
        desc.texture=textures[i];materials[i]=five_material_create(&desc);
        desc.texture=flat_textures[i];flat_materials[i]=five_material_create(&desc);
        if(!textures[i]||!materials[i]||!flat_textures[i]||!flat_materials[i]){event("failed",2);return 0;}
    }
    if(!(worker=five_draw_worker_create())){event("failed",3);return 0;}
    if(!five_lighting_set(&sun)){event("failed",4);return 0;}
    if(!populate()){event("failed",5);return 0;}
    if(!five_debug_start(31338,"ux0:data/fiveengine")){event("failed",6);return 0;}
    event("ready",7);
    return 1;
}
static void update(void *user,const FiveInput *in,float dt){
    (void)user;(void)dt;
    /* On hardware: START exits; an empty sky means every phase was recorded. */
    if(in&&(in->pressed&FIVE_START))five_quit();
    uint64_t now=sceKernelGetProcessTimeWide();
    if(last&&!finished&&now-phase_start>=WARMUP_US){unsigned us=(unsigned)(now-last);acc.frame+=us;acc.frames++;if(us>acc.peak)acc.peak=us;acc.draw_calls+=five_stats()->draw_calls;}
    last=now;
    if(!finished&&now-phase_start>=PHASE_US){
        record();
        if(phase+1==PHASES)finished=1;
        else{phase++;if(!populate()){errors++;finished=1;}}
    }
    now=sceKernelGetProcessTimeWide();
    float t=(float)(now-phase_start)*1e-6f,a=t*.6f;
    FiveVec3 eye={0,6,0},aim={sinf(a),5.9f,-cosf(a)}; /* near-horizontal view */
    vp=five_multiply(five_perspective(1.04f,960.f/544.f,.5f,400),five_look_at(eye,aim,(FiveVec3){0,1,0}));
    uint64_t before=sceKernelGetProcessTimeWide();
    if(parallel()){pending=five_draw_worker_begin(worker,&world,&vp,eye,NULL,0);if(!pending)errors++;}
    else if(!five_draw_prepare(&serial,&world,&vp,eye,NULL,0))errors++;
    if(!finished&&now-phase_start>=WARMUP_US)acc.prep+=sceKernelGetProcessTimeWide()-before;
}
static void draw(void *user){
    (void)user;
    if(finished){if(pending){five_draw_worker_finish(worker);pending=0;}return;}
    uint64_t before=sceKernelGetProcessTimeWide();
    const FiveDrawList *list=&serial;
    if(parallel()){if(!pending)return;list=five_draw_worker_finish(worker);pending=0;if(!list){errors++;return;}}
    uint64_t ready=sceKernelGetProcessTimeWide();
    unsigned materials_changed=0,meshes_changed=0;
    for(unsigned i=1;i<list->count;i++){
        const FiveObject *a=world.objects+list->order[i-1],*b=world.objects+list->order[i];
        materials_changed+=a->material!=b->material;meshes_changed+=a->mesh!=b->mesh;
    }
    if(use_instances()==2){
        for(unsigned i=0;i<list->count;i++){
            const FiveObject *o=world.objects+list->order[i];FiveBone b;
            for(unsigned r=0;r<3;r++)for(unsigned c=0;c<4;c++)b.m[r*4+c]=o->transform.m[c*4+r];
            five_instanced_draw(o->mesh,o->material,&list->vp,&b,1);
        }
    }else five_draw_submit(list);
    uint64_t done=sceKernelGetProcessTimeWide();
    if(!finished&&done>=phase_start+WARMUP_US){
        acc.wait+=ready-before;acc.submit+=done-ready;acc.visible+=list->count;
        acc.material_changes+=materials_changed;acc.mesh_changes+=meshes_changed;
    }
}
static void unload(void *user){
    (void)user;
    five_draw_worker_destroy(worker);
    for(unsigned i=0;i<MATERIALS;i++){if(materials[i])five_material_destroy(materials[i]);if(textures[i])five_texture_destroy(textures[i]);
        if(flat_materials[i])five_material_destroy(flat_materials[i]);
        if(flat_textures[i])five_texture_destroy(flat_textures[i]);
    }
    for(unsigned i=0;i<MESHES;i++){if(meshes[i])five_mesh_destroy(meshes[i]);if(instanced[i])five_mesh_destroy(instanced[i]);}
}
int main(void){
    return five_run(&(FiveConfig){"app0:",0,.15f,FIVE_RGBA(158,196,222,255)},
        &(FiveApplication){load,update,draw,unload,0});
}
