/* Floating-origin route: about 7 km across the procedural city at absolute
 * x = 18..25 km. The world, the city streamer and the walker are rebased every
 * 1024 m. Each rebase checks that no object moves in absolute space, that a
 * rebase without a page change causes no loads or evictions, and that bridge,
 * tunnel and wall collision still hold in local coordinates. Results go to
 * ux0:data/fiveengine/origin.jsonl. */
#include "five_city.h"
#include <math.h>
#include <stdio.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/io/stat.h>

enum {ROUTE_SECONDS=70};
static const double START_X=18020,ROUTE_Z=5000,SPEED=100;
static FiveCity city;
static FiveWorld world;
static FiveOrigin origin;
static FiveMat4 vp;
static FiveVec3 eye;
static FiveCharacter street;
static uint64_t start,last_log;
static unsigned rebases,crossings,failures;
static double max_route_error,max_jump;

static void log_line(const char *text){
    FILE *f=fopen("ux0:data/fiveengine/origin.jsonl","ab");
    if(f){fputs(text,f);fclose(f);}
}
static void fail(const char *reason){
    char line[160];snprintf(line,sizeof line,"{\"event\":\"failed\",\"reason\":\"%s\",\"t\":%.3f}\n",reason,
        start?(sceKernelGetProcessTimeWide()-start)*1e-6:0.0);
    log_line(line);failures++;five_quit();
}
static float local_x(double x){return (float)(x-origin.x);}
static float local_z(double z){return (float)(z-origin.z);}
static double absolute_x(float x){return x+origin.x;}
/* Same checks as the city route, expressed in absolute coordinates. */
static int verify_crossing(void){
    double page=floor(absolute_x(street.position.x)/400)*400;
    FiveCharacter b=street;
    b.position=(FiveVec3){local_x(page+200),11,local_z(ROUTE_Z-4)};
    if(!five_city_step(&city,&b,(FiveVec3){0,0,8},.02f,-10)||!b.grounded||b.position.y!=11)return 0;
    b.position=(FiveVec3){local_x(page+100),0,local_z(ROUTE_Z)};
    if(!five_city_step(&city,&b,(FiveVec3){0,9,0},.02f,0)||b.position.y!=4)return 0;
    b.position.y=0;
    if(!five_city_step(&city,&b,(FiveVec3){0,0,30},.02f,-10)||fabsf(b.position.z-local_z(ROUTE_Z+10.5))>.001f)return 0;
    b.position=(FiveVec3){local_x(page+200),0,local_z(ROUTE_Z)};
    return five_city_step(&city,&b,(FiveVec3){0,16,0},.02f,0)&&b.position.y==7;
}
static int load(void *user){
    (void)user;
    sceIoMkdir("ux0:data/fiveengine",0777);
    FILE *f=fopen("ux0:data/fiveengine/origin.jsonl","wb");if(f)fclose(f);
    if(!five_stream_start(2048*1024)||!five_debug_start(31338,"ux0:data/fiveengine"))return 0;
    /* Place the local origin near the start before anything is created. */
    FiveVec3 shift;
    if(!five_origin_init(&origin,1024,1024)||!five_origin_update(&origin,(FiveVec3){(float)START_X,0,(float)ROUTE_Z},&shift))return 0;
    FiveCityDesc desc={.file="city.bin",.columns=64,.rows=64,.size=400,
        .origin=five_origin_local(&origin,0,0,0),
        .near_distance=175,.mid_distance=625,.hysteresis=48,
        .mesh_budget=12*1024*1024,.texture_budget=2*1024*1024,.upload_bytes=320*1024};
    five_world_init(&world);
    FiveLighting sun={{.55f,1,.32f},{.48f,.51f,.56f},{.71f,.65f,.53f}};
    street=(FiveCharacter){.position={local_x(START_X),0,local_z(ROUTE_Z)},.radius=.5f,.height=2,.grounded=1};
    char line[200];snprintf(line,sizeof line,"{\"event\":\"start\",\"origin_x\":%.1f,\"origin_z\":%.1f,\"local_x\":%.3f,\"local_z\":%.3f}\n",
        origin.x,origin.z,street.position.x,street.position.z);
    log_line(line);
    return five_lighting_set(&sun)&&five_city_init(&city,&world,&desc);
}
/* Called after this frame's city update. Same absolute focus, so a second
 * update after the shift must keep every slot's page and target level and
 * must not evict anything. */
static void rebase(FiveVec3 shift,double before_x,double before_z){
    static double ax[FIVE_WORLD_CAPACITY],az[FIVE_WORLD_CAPACITY];
    unsigned keys[FIVE_CITY_SLOTS],targets[FIVE_CITY_SLOTS];
    for(unsigned i=0;i<FIVE_WORLD_CAPACITY;i++)if(world.objects[i].live){
        ax[i]=world.objects[i].transform.m[12]+before_x;az[i]=world.objects[i].transform.m[14]+before_z;}
    for(unsigned i=0;i<FIVE_CITY_SLOTS;i++){keys[i]=city.pages[i].key;targets[i]=city.pages[i].target;}
    unsigned evictions=city.stats.evictions,pages=city.stats.pages;
    unsigned moved=five_world_rebase(&world,shift);
    five_city_rebase(&city,shift);
    street.position.x-=shift.x;street.position.y-=shift.y;street.position.z-=shift.z;
    double jump=0;
    for(unsigned i=0;i<FIVE_WORLD_CAPACITY;i++)if(world.objects[i].live){
        double dx=world.objects[i].transform.m[12]+origin.x-ax[i],dz=world.objects[i].transform.m[14]+origin.z-az[i];
        jump=fmax(jump,fmax(fabs(dx),fabs(dz)));}
    if(jump>max_jump)max_jump=jump;
    five_city_update(&city,street.position);
    unsigned changed=0;
    for(unsigned i=0;i<FIVE_CITY_SLOTS;i++)changed+=keys[i]!=city.pages[i].key||targets[i]!=city.pages[i].target;
    unsigned de=city.stats.evictions-evictions;
    rebases++;
    char line[320];snprintf(line,sizeof line,"{\"event\":\"rebase\",\"n\":%u,\"shift_x\":%.1f,\"shift_z\":%.1f,\"origin_x\":%.1f,\"origin_z\":%.1f,"
        "\"moved\":%u,\"pages\":%u,\"max_jump\":%.6f,\"slot_changes\":%u,\"evictions\":%u}\n",
        rebases,shift.x,shift.z,origin.x,origin.z,moved,pages,jump,changed,de);
    log_line(line);
    if(jump>.01)fail("object moved in absolute space");
    else if(changed||de)fail("rebase changed streaming state");
}
static void update(void *user,const FiveInput *in,float dt){
    (void)user;(void)in;
    if(failures)return;
    uint64_t now=sceKernelGetProcessTimeWide();
    if(!start&&city.stats.pages==49)start=last_log=now;
    double seconds=start?(now-start)*1e-6:0;
    double t=fmin(seconds,ROUTE_SECONDS),target=START_X+SPEED*t;
    if(start){
        FiveVec3 move={(float)(target-absolute_x(street.position.x)),0,0};
        if(!five_city_step(&city,&street,move,dt>0?dt:.0001f,-10)||street.position.y!=0||!street.grounded){fail("route step");return;}
        double error=fabs(absolute_x(street.position.x)-target);
        if(error>max_route_error)max_route_error=error;
        if(error>.01){fail("route drift");return;}
        if(!verify_crossing()){fail("collision");return;}
        crossings++;
        five_city_update(&city,street.position);
        double before_x=origin.x,before_z=origin.z;FiveVec3 shift;
        if(five_origin_update(&origin,street.position,&shift)){rebase(shift,before_x,before_z);if(failures)return;}
        if(now-last_log>=1000000){
            last_log=now;
            char line[300];snprintf(line,sizeof line,"{\"event\":\"tick\",\"t\":%.2f,\"abs_x\":%.3f,\"local_x\":%.3f,\"rebases\":%u,\"pages\":%u,"
                "\"reads\":%u,\"evictions\":%u,\"missing\":%u,\"errors\":%u,\"route_error\":%.6f,\"crossings\":%u}\n",
                seconds,absolute_x(street.position.x),street.position.x,rebases,city.stats.pages,city.stats.reads,city.stats.evictions,
                city.stats.missing,city.stats.errors,max_route_error,crossings);
            log_line(line);
            if(seconds>=ROUTE_SECONDS&&seconds<ROUTE_SECONDS+1.2){
                snprintf(line,sizeof line,"{\"event\":\"done\",\"rebases\":%u,\"max_jump\":%.6f,\"route_error\":%.6f,\"abs_x\":%.3f}\n",
                    rebases,max_jump,max_route_error,absolute_x(street.position.x));
                log_line(line);
            }
        }
    }else five_city_update(&city,street.position);
    float zoom=.5f+.5f*cosf((float)seconds*.36f),width=170+830*zoom;
    eye=street.position;eye.x+=620*(1-zoom);eye.y+=470+440*zoom;eye.z+=680;
    FiveMat4 view=five_look_at(eye,street.position,(FiveVec3){0,1,0});
    vp=five_multiply(five_orthographic(-width,width,-width*544/960,width*544/960,1,2200),view);
}
static void draw(void *user){(void)user;five_world_draw(&world,&vp,eye);}
static void unload(void *user){(void)user;five_city_shutdown(&city);}
int main(void){
    return five_run(&(FiveConfig){"app0:",0,.15f,FIVE_RGBA(17,17,17,255)},
        &(FiveApplication){load,update,draw,unload,0});
}
