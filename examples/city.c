/* Native MCP route through the procedural district. */
#include "five_city.h"
#ifdef FIVE_HARDWARE_DEBUG
#include "five_profile.h"
#include <psp2/io/stat.h>
#endif
#include <math.h>
#include <psp2/kernel/processmgr.h>

static FiveCity city;
static FiveWorld world;
static FiveMat4 vp;
static FiveVec3 eye;
static FiveCharacter street;
static uint64_t start;

static int load(void *user){
    (void)user;
    if(!five_stream_start(2048*1024))return 0;
#ifdef FIVE_HARDWARE_DEBUG
    sceIoMkdir("ux0:data/fiveengine",0777);
    if(!five_profile_start(120000))return 0;
#else
    if(!five_debug_start(31338,"ux0:data/fiveengine"))return 0;
#endif
    FiveCityDesc desc={.file="city.bin",.columns=64,.rows=64,.size=400,
        .near_distance=175,.mid_distance=625,.hysteresis=48,
        .mesh_budget=12*1024*1024,.texture_budget=2*1024*1024,.upload_bytes=320*1024};
    five_world_init(&world);
    FiveLighting sun={{.55f,1,.32f},{.48f,.51f,.56f},{.71f,.65f,.53f}};
    street=(FiveCharacter){.position={4820,0,5000},.radius=.5f,.height=2,.grounded=1};
    return five_lighting_set(&sun)&&five_city_init(&city,&world,&desc);
}
static int verify_crossing(void){
    float x=floorf(street.position.x/400)*400;
    FiveCharacter b=street;
    /* A walker on the deck crosses the same XZ as the route below. */
    b.position=(FiveVec3){x+200,11,4996};
    if(!five_city_step(&city,&b,(FiveVec3){0,0,8},.02f,-10)||!b.grounded||b.position.y!=11)return 0;
    /* Tunnel ceiling and wall, then bridge underside. */
    b.position=(FiveVec3){x+100,0,5000};
    if(!five_city_step(&city,&b,(FiveVec3){0,9,0},.02f,0)||b.position.y!=4)return 0;
    b.position.y=0;
    if(!five_city_step(&city,&b,(FiveVec3){0,0,30},.02f,-10)||b.position.z!=5010.5f)return 0;
    b.position=(FiveVec3){x+200,0,5000};
    return five_city_step(&city,&b,(FiveVec3){0,16,0},.02f,0)&&b.position.y==7;
}
static void update(void *user,const FiveInput *in,float dt){
    (void)user;(void)in;
#ifdef FIVE_HARDWARE_DEBUG
    if(in->pressed&FIVE_START){five_quit();return;}
    if((in->pressed&FIVE_SELECT)&&!five_profile_active())five_profile_start(120000);
#endif
    uint64_t now=sceKernelGetProcessTimeWide();
    if(!start&&city.stats.pages==49)start=now;
    float seconds=start?(now-start)*.000001f:0;
    float t=17.5f-fabsf(fmodf(seconds,35)-17.5f);
    if(start){
        FiveVec3 move={4820+100*t-street.position.x,0,0};
        if(!five_city_step(&city,&street,move,dt>0?dt:.0001f,-10)||
           street.position.y!=0||!street.grounded||fabsf(street.position.x-(4820+100*t))>.01f||
           !verify_crossing()){five_quit();return;}
    }
    five_city_update(&city,street.position);
    float zoom=.5f+.5f*cosf(seconds*.36f);
    float width=170+830*zoom;
    eye=street.position;
    eye.x+=620*(1-zoom);eye.y+=470+440*zoom;eye.z+=680;
    FiveMat4 view=five_look_at(eye,street.position,(FiveVec3){0,1,0});
    vp=five_multiply(five_orthographic(-width,width,-width*544/960,width*544/960,1,2200),view);
}
static void draw(void *user){(void)user;five_world_draw(&world,&vp,eye);}
static void unload(void *user){(void)user;five_city_shutdown(&city);}
int main(void){
    return five_run(&(FiveConfig){"app0:",0,.15f,FIVE_RGBA(17,17,17,255)},
        &(FiveApplication){load,update,draw,unload,0});
}
