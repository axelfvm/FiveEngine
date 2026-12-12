#include "five_systems.h"
#include <math.h>
#include <string.h>
void five_world_init(FiveWorld *w){if(w)memset(w,0,sizeof *w);}
FiveEntity five_world_add(FiveWorld *w,const FiveObject *o){
    if(!w||!o)return 0;
    for(unsigned i=0;i<FIVE_WORLD_CAPACITY;i++)if(!w->objects[i].live){unsigned g=w->objects[i].generation%0x7ffffeu+1;w->objects[i]=*o;w->objects[i].live=1;w->objects[i].generation=g;return g*512+i+1;}return 0;
}
FiveObject *five_world_get(FiveWorld *w,FiveEntity e){unsigned i=(e&511u)-1;if(!w||i>=FIVE_WORLD_CAPACITY||!w->objects[i].live||w->objects[i].generation!=(e>>9))return NULL;return w->objects+i;}
int five_world_remove(FiveWorld *w,FiveEntity e){FiveObject *o=five_world_get(w,e);if(!o)return 0;o->live=0;return 1;}
int five_bounds_visible(FiveBounds b,const FiveMat4 *m){
    if(!m)return 0;
    for(unsigned plane=0;plane<6;plane++){
        unsigned axis=plane/2;float sign=plane&1?-1.f:1.f,p[4];
        for(unsigned k=0;k<4;k++)p[k]=m->m[k*4+3]+sign*m->m[k*4+axis];
        float x=p[0]>=0?b.max.x:b.min.x,y=p[1]>=0?b.max.y:b.min.y,z=p[2]>=0?b.max.z:b.min.z;
        if(p[0]*x+p[1]*y+p[2]*z+p[3]<0)return 0;
    }return 1;
}
unsigned five_lod_select(float distance,const float *thresholds,unsigned n,unsigned resident){
    if(!thresholds||!n||n>32||!isfinite(distance)||distance<0)return n;
    unsigned selected=0;while(selected+1<n&&distance>=thresholds[selected])selected++;
    for(unsigned i=selected;i<n;i++)if(resident&(1u<<i))return i;
    for(unsigned i=selected;i>0;i--)if(resident&(1u<<(i-1)))return i-1;return n;
}
void five_world_draw(FiveWorld *w,const FiveMat4 *vp,FiveVec3 eye){
    if(!w||!vp)return;
    /* Opaque front-to-back reduces overdraw; transparent back-to-front blends. */
    unsigned order[FIVE_WORLD_CAPACITY],n=0;float distances[FIVE_WORLD_CAPACITY];
    for(unsigned i=0;i<FIVE_WORLD_CAPACITY;i++){
        FiveObject *o=w->objects+i;if(!o->live||!o->mesh)continue;
        float dx=o->transform.m[12]-eye.x,dy=o->transform.m[13]-eye.y,dz=o->transform.m[14]-eye.z,d=dx*dx+dy*dy+dz*dz;
        if(o->lod_distance>0&&d>o->lod_distance*o->lod_distance)continue;
        FiveMat4 clip=five_multiply(*vp,o->transform);if(!five_bounds_visible(o->bounds,&clip))continue;
        unsigned at=n;while(at){
            FiveObject *previous=w->objects+order[at-1];
            int move=(previous->transparent!=0)>(o->transparent!=0)||
                ((previous->transparent!=0)==(o->transparent!=0)&&(o->transparent?distances[at-1]<d:distances[at-1]>d));
            if(!move)break;distances[at]=distances[at-1];order[at]=order[at-1];at--;
        }
        order[at]=i;distances[at]=d;n++;
    }
    for(unsigned i=0;i<n;i++){FiveObject *o=w->objects+order[i];if(o->pose)five_skin_mesh_draw(o->mesh,o->material,&o->transform,vp,o->pose,o->bone_count);else five_surface_draw(o->mesh,o->material,&o->transform,vp);}
}
static int overlap(FiveBounds a,FiveBounds b){return a.min.x<b.max.x&&a.max.x>b.min.x&&a.min.y<b.max.y&&a.max.y>b.min.y&&a.min.z<b.max.z&&a.max.z>b.min.z;}
static FiveBounds character_box(const FiveCharacter *b){return (FiveBounds){{b->position.x-b->radius,b->position.y,b->position.z-b->radius},{b->position.x+b->radius,b->position.y+b->height,b->position.z+b->radius}};}
int five_character_step(FiveCharacter *b,const FiveBounds *obstacles,unsigned n,FiveVec3 move,float dt,float gravity){
    if(!b||(!obstacles&&n)||!isfinite(dt)||dt<=0||dt>.25f||!isfinite(gravity)||!isfinite(b->radius)||!isfinite(b->height)||b->radius<=0||b->height<=0)return 0;
    if(!isfinite(b->position.x)||!isfinite(b->position.y)||!isfinite(b->position.z)||!isfinite(b->velocity.y))return 0;
    if(!isfinite(move.x)||!isfinite(move.y)||!isfinite(move.z))return 0;
    float velocity=b->velocity.y+gravity*dt;move.y+=velocity*dt;
    float required=1+ceilf(fmaxf(fabsf(move.x),fmaxf(fabsf(move.y),fabsf(move.z)))/fmaxf(.01f,b->radius*.5f));
    if(!isfinite(velocity)||!isfinite(required)||required>256)return 0;
    unsigned steps=(unsigned)required;b->velocity.y=velocity;
    b->grounded=0;float v[3]={move.x/steps,move.y/steps,move.z/steps};
    for(unsigned s=0;s<steps;s++)for(unsigned axis=0;axis<3;axis++){
        float *p=axis==0?&b->position.x:axis==1?&b->position.y:&b->position.z;float old=*p;*p+=v[axis];
        FiveBounds box=character_box(b);for(unsigned i=0;i<n;i++)if(overlap(box,obstacles[i])){*p=old;if(axis==1){if(v[axis]<0)b->grounded=1;b->velocity.y=0;}break;}
    }return 1;
}
unsigned five_particles_step(FiveParticle *p,unsigned n,float dt,FiveVec3 acceleration){
    if(!p||!isfinite(dt)||dt<0)return n;
    unsigned live=0;for(unsigned i=0;i<n;i++){
        FiveParticle a=p[i];a.life-=dt;if(a.life<=0)continue;
        a.velocity.x+=acceleration.x*dt;a.velocity.y+=acceleration.y*dt;a.velocity.z+=acceleration.z*dt;
        a.position.x+=a.velocity.x*dt;a.position.y+=a.velocity.y*dt;a.position.z+=a.velocity.z*dt;p[live++]=a;
    }return live;
}
int five_clip_sample(const FiveBone *frames,unsigned n,unsigned bones,float seconds,float fps,int loop,FiveBone *pose){
    if(!frames||!pose||!n||!bones||n>1000000/bones||!isfinite(seconds)||!isfinite(fps)||seconds<0||fps<=0)return 0;
    float t=seconds*fps;if(!isfinite(t))return 0;if(loop)t=fmodf(t,(float)n);else t=fminf(t,n-1.f);
    unsigned a=(unsigned)t,b=a+1;if(b==n)b=loop?0:a;return five_pose_blend(frames+a*bones,frames+b*bones,bones,t-a,pose);
}
