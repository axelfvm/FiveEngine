#include "five_systems.h"
#include <math.h>
#include <stdio.h>
static FiveMesh mesh;
static FiveWorld world;
static FiveWorldStream cells;
static FiveCellDesc cell;
static FiveTexture checker;
static FiveMaterial material;
static FiveMaterial skin_material,water_material;
static FiveMesh skin_mesh,water_mesh;
static FiveBone pose[64];static FiveMat4 light_matrix;
static float clock_seconds,water_offset;static int features=1,frozen,night,shadow_enabled=1,cpu_reference,local_enabled=1;
static FiveMesh reference_mesh;static FiveEntity actor_entity;
static const FiveGpuSkinVertex bind[]={
 {{-.3f,0,0,0,0,1,0,0},{1,0,0,0},{0,0,0,0}},{{.3f,0,0,0,0,1,1,0},{1,0,0,0},{0,0,0,0}},
 {{.3f,1.5f,0,0,0,1,1,1},{.25f,.75f,0,0},{0,63,0,0}},{{-.3f,1.5f,0,0,0,1,0,1},{.25f,.75f,0,0},{0,63,0,0}}};
static const uint16_t skin_indices[]={0,1,2,0,2,3};
static const FiveClimateKey climate[]={
 {.hour=0,.lighting={{.4f,.8f,.5f},{.06f,.07f,.1f},{.15f,.2f,.35f}},.fog={.08f,.12f,.22f},.fog_density=.02f,.temperature=8},
 {.hour=12,.lighting={{.4f,.8f,.5f},{.25f,.25f,.25f},{1,.9f,.7f}},.fog={.35f,.5f,.7f},.fog_density=.015f,.wind_x=2,.temperature=24}
};
static FiveSound sound;
static int hdr_enabled;
static float angle;
static FiveMat4 view_projection;
static int load(void *user){
    (void)user;
    const FiveVertex vertices[]={
        {-1,-1,0,FIVE_RGBA(230,80,55,255)}, {1,-1,0,FIVE_RGBA(60,190,110,255)},
        {0,1,0,FIVE_RGBA(70,130,240,255)}, {0,0,-1,FIVE_RGBA(230,190,60,255)}};
    const uint16_t indices[]={0,1,2,0,3,1,1,3,2,2,3,0};
    mesh=five_mesh_create(vertices,4,indices,12);
    uint32_t pixels[64];for(unsigned y=0;y<8;y++)for(unsigned x=0;x<8;x++)pixels[y*8+x]=(x+y)&1?FIVE_RGBA(220,120,40,255):FIVE_RGBA(40,140,220,255);
    checker=five_texture_rgba(8,8,pixels);
    FiveMaterialDesc desc={.texture=checker,.tint={1,1,1,1},.double_sided=1};material=five_material_create(&desc);
    desc=(FiveMaterialDesc){.tint={.9f,.15f,.08f,1},.double_sided=1};skin_material=five_material_create(&desc);
    desc=(FiveMaterialDesc){.tint={.05f,.3f,.5f,.8f},.transparent=1,.double_sided=1};water_material=five_material_create(&desc);
    skin_mesh=five_skin_mesh_create(bind,4,skin_indices,6,64);
    for(unsigned i=0;i<64;i++)pose[i]=(FiveBone){{1,0,0,0,0,1,0,0,0,0,1,0}};
    FiveWaterConfig water={.center={2.1f,-1.4f,.5f},.width=2.4f,.depth=3,.columns=20,.rows=20,.wave_count=2,
      .waves={{1,.2f,.12f,1.8f,1.5f,0},{-.3f,1,.06f,.9f,2.3f,1}}};water_mesh=five_water_create(&water);
    if(!five_stream_start(65536)||!five_audio_start())return 0;
    five_debug_start(31338,"ux0:data/fiveengine");
    five_world_init(&world);
    FiveObject actor={.transform=five_translation((FiveVec3){-.9f,-1.4f,.2f}),.mesh=skin_mesh,.material=skin_material,
       .bounds={{-.8f,-.5f,-.1f},{.8f,2,.1f}},.pose=pose,.bone_count=64};actor_entity=five_world_add(&world,&actor);if(!actor_entity)return 0;
    light_matrix=five_multiply(five_orthographic(-4,4,-4,4,.1f,20),five_look_at((FiveVec3){3,6,4},(FiveVec3){0,-1,0},(FiveVec3){0,1,0}));
    FiveShadowConfig shadow={256,15,32,1,.002f,.8f};if(!five_shadow_configure(&shadow)||!five_shadow_scene(&world,&light_matrix))return 0;
    cell=(FiveCellDesc){.name="models/plane.f5m",.bytes=156,.load_distance=10,.unload_distance=14,
        .object={.transform=five_identity(),.material=material,.bounds={{-2,-1.5f,-1},{2,-1.5f,2}}}};
    if(!five_world_stream_init(&cells,&world,&cell,1,4096))return 0;
    static int16_t tone[4800];for(unsigned i=0;i<4800;i++)tone[i]=(int16_t)(4000*sinf(i*6.2831853f*440/48000));sound=five_sound_create(tone,4800,1);
    FiveHdrConfig hdr=five_hdr_defaults();hdr_enabled=five_hdr_configure(&hdr);
    view_projection=five_multiply(five_perspective(1.0472f,960.f/544,.1f,100),five_look_at((FiveVec3){0,0,5},(FiveVec3){0,0,0},(FiveVec3){0,1,0}));
    printf("FiveEngine sandbox resources mesh=%u material=%u sound=%u hdr=%d\n",mesh,material,sound,hdr_enabled);
    return mesh&&checker&&material&&sound&&hdr_enabled&&skin_mesh&&skin_material&&water_mesh&&water_material;
}
/* Last touch state, shown as markers: front white, back orange, size by force. */
static FiveTouchPanel touches[2];
static void update(void *user,const FiveInput *input,float dt){
    touches[FIVE_TOUCH_FRONT]=input->touch[FIVE_TOUCH_FRONT];touches[FIVE_TOUCH_BACK]=input->touch[FIVE_TOUCH_BACK];
    (void)user;if(input->pressed&FIVE_START)five_quit();if(input->pressed&FIVE_SELECT)frozen=!frozen;
    if(!frozen){angle+=(.5f+input->move_x*2)*dt;clock_seconds+=dt;}float a=.5f*sinf(clock_seconds),c=cosf(a),s=sinf(a);pose[63]=(FiveBone){{c,-s,0,s*.7f,s,c,0,.7f-c*.7f,0,0,1,0}};
    if(input->pressed&FIVE_L)night=!night;
    if(input->pressed&FIVE_UP)local_enabled=!local_enabled;
    if(input->pressed&FIVE_RIGHT)water_offset+=.5f;
    FiveClimateKey weather;five_climate_sample(climate,2,night?0:12,&weather);five_climate_apply(&weather,(FiveVec3){0,0,5});
    FiveLocalLight lights[2]={{{-1.2f,-.1f,1},{0,0,0},{1,.05f,.01f},4,2,0},{{2,1,2},{0,-1,-.3f},{.05f,.3f,1},5,3,.65f}};
    five_local_lights_set(features&&local_enabled?lights:NULL,features&&local_enabled?2:0);
    if(input->pressed&FIVE_SQUARE){features=!features;shadow_enabled=features;if(features){FiveShadowConfig shadow={256,15,32,1,.002f,.8f};five_shadow_configure(&shadow);five_shadow_scene(&world,&light_matrix);}else five_shadow_configure(NULL);}
    if(input->pressed&FIVE_R){shadow_enabled=!shadow_enabled;if(shadow_enabled){FiveShadowConfig shadow={256,15,32,1,.002f,.8f};five_shadow_configure(&shadow);five_shadow_scene(&world,&light_matrix);}else five_shadow_configure(NULL);}
    if(input->pressed&FIVE_DOWN){
       FiveObject *actor=five_world_get(&world,actor_entity);if(actor){cpu_reference=!cpu_reference;
        if(cpu_reference){FiveSurfaceVertex result[4];if(five_skin_surface(bind,4,pose,64,result)){reference_mesh=five_surface_create(result,4,skin_indices,6);if(reference_mesh){actor->mesh=reference_mesh;actor->pose=NULL;}}}
        else {actor->mesh=skin_mesh;actor->pose=pose;if(reference_mesh){five_mesh_destroy(reference_mesh);reference_mesh=0;}}
       }
    }
    if(input->pressed&FIVE_CROSS)five_sound_play(sound,.25f,0,0);
    if(input->pressed&FIVE_TRIANGLE){if(hdr_enabled){five_hdr_configure(NULL);hdr_enabled=0;}else{FiveHdrConfig config=five_hdr_defaults();hdr_enabled=five_hdr_configure(&config);}}
    FiveVec3 eye={0,0,5};if(input->held&FIVE_CIRCLE)eye.x=30;five_world_stream_update(&cells,eye,1);
}
static void draw(void *user){
    (void)user;FiveMat4 m=five_multiply(view_projection,five_rotation_y(angle));five_mesh_draw(mesh,&m);
    five_world_draw(&world,&view_projection,(FiveVec3){0,0,5});
    if(features)five_water_draw(water_mesh,water_material,&view_projection,clock_seconds+water_offset);
    /* A moving bar proves that update, input and presentation are independent. */
    five_rectangle(24,500,200,12,FIVE_RGBA(40,50,65,255));
    five_rectangle(24,500,100+90*sinf(angle),12,FIVE_RGBA(80,200,160,255));
    for(unsigned panel=0;panel<2;panel++)for(unsigned i=0;i<touches[panel].count;i++){
        const FiveTouch *t=touches[panel].points+i;
        if(t->phase==FIVE_TOUCH_ENDED)continue;
        float size=14+26*t->force;
        five_rectangle(t->x-size/2,t->y-size/2,size,size,panel?FIVE_RGBA(255,150,40,200):FIVE_RGBA(255,255,255,200));
    }
}
static void unload(void *user){(void)user;five_shadow_scene(NULL,NULL);five_world_stream_shutdown(&cells);five_mesh_destroy(mesh);five_mesh_destroy(skin_mesh);five_mesh_destroy(water_mesh);if(reference_mesh)five_mesh_destroy(reference_mesh);five_material_destroy(material);five_material_destroy(skin_material);five_material_destroy(water_material);five_texture_destroy(checker);five_sound_destroy(sound);}
int main(void){
    FiveConfig config={"app0:",60,.15f,FIVE_RGBA(18,24,36,255)};
    FiveApplication app={load,update,draw,unload,0};return five_run(&config,&app);
}
