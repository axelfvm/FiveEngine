#include "five.h"
#include "five_systems.h"
#include <stdio.h>
#include <stdint.h>

#define DATA "ux0:data/five_fxaa/"
static FiveMesh geometry;
static unsigned hdr_active,ticks;
static float clock_for_log;
static void overlay(void *u){
    (void)u;
    five_rectangle(20,460,136,53,FIVE_RGBA(19,35,57,255));
    five_rectangle(30,470,116,2,FIVE_RGBA(237,246,252,255));
    for(unsigned x=0;x<9;x++)five_rectangle(31+12*x,481,2,20,FIVE_RGBA(36,240,175,255));
}
static int load(void *u){
    (void)u;
    const FiveVertex v[]={
        {-.82f,-.43f,.5f,FIVE_RGBA(246,247,248,255)},{.79f,.56f,.5f,FIVE_RGBA(246,247,248,255)},{.62f,-.47f,.5f,FIVE_RGBA(246,247,248,255)},
        {-.74f,.72f,.15f,FIVE_RGBA(245,112,24,255)},{-.11f,.68f,.15f,FIVE_RGBA(245,112,24,255)},{-.63f,-.15f,.15f,FIVE_RGBA(245,112,24,255)},
        {.22f,.42f,.1f,FIVE_RGBA(41,183,242,255)},{.91f,.66f,.1f,FIVE_RGBA(41,183,242,255)},{.85f,-.57f,.1f,FIVE_RGBA(41,183,242,255)}};
    const uint16_t i[]={0,1,2,3,4,5,6,7,8};
    geometry=five_mesh_create(v,9,i,9);
    return geometry&&five_post_overlay(overlay,NULL);
}
static void update(void *u,const FiveInput *input,float dt){
    (void)u;
    if(input->pressed&FIVE_START)five_quit();
    if(input->pressed&FIVE_LEFT)five_post_mode(FIVE_POST_DIRECT);
    if(input->pressed&FIVE_RIGHT)five_post_mode(FIVE_POST_COPY);
    if(input->pressed&FIVE_UP)five_post_mode(FIVE_POST_FXAA);
    if(input->pressed&FIVE_DOWN){
        if(hdr_active){five_hdr_configure(NULL);hdr_active=0;}
        else{FiveHdrConfig c=five_hdr_defaults();hdr_active=five_hdr_configure(&c);}
    }
    clock_for_log+=dt;
    if(clock_for_log<.3f)return;
    clock_for_log=0;
    FivePostStats ps=five_post_stats();const FiveStats *s=five_stats();FILE *f=fopen(DATA "metrics.jsonl","ab");
    if(f){
        fprintf(f,"{\"tick\":%u,\"mode\":%u,\"hdr\":%u,\"copy\":%u,\"fxaa\":%u,\"fallback\":%u,\"errors\":%u,\"resources\":%u,\"wait_us\":%u,\"submit_us\":%u}\n",
            ++ticks,ps.mode,hdr_active,ps.copy_frames,ps.fxaa_frames,ps.fallback_frames,ps.errors,s->resource_errors,ps.scene_wait_us,ps.present_submit_us);fclose(f);
    }
}
static void draw(void *u){(void)u;FiveMat4 m=five_identity();five_mesh_draw(geometry,&m);}
static void unload(void *u){(void)u;if(geometry)five_mesh_destroy(geometry);}
int main(void){return five_run(&(FiveConfig){DATA,0,.15f,FIVE_RGBA(24,28,34,255)},&(FiveApplication){load,update,draw,unload,NULL});}
