#include "internal/environment.h"
#include <math.h>
static int finite3(FiveVec3 v){return isfinite(v.x)&&isfinite(v.y)&&isfinite(v.z);}
int five_skin_surface(const FiveGpuSkinVertex *v,unsigned count,const FiveBone *pose,unsigned bones,FiveSurfaceVertex *out){
 if(!v||!out||!pose||!count||count>65535||!bones||bones>64)return 0;
 for(unsigned b=0;b<bones;b++)for(unsigned k=0;k<12;k++)if(!isfinite(pose[b].m[k]))return 0;
 for(unsigned i=0;i<count;i++){float sum=0;const float *f=&v[i].vertex.x;for(unsigned k=0;k<8;k++)if(!isfinite(f[k]))return 0;
  for(unsigned k=0;k<4;k++){if(v[i].joint[k]>=bones||!isfinite(v[i].weight[k])||v[i].weight[k]<0)return 0;sum+=v[i].weight[k];}if(fabsf(sum-1)>.0001f)return 0;}
 for(unsigned i=0;i<count;i++){
  FiveSurfaceVertex a=v[i].vertex,r={.u=a.u,.v=a.v};float *p=&r.x,*n=&r.nx;
  for(unsigned k=0;k<4;k++){const float *m=pose[v[i].joint[k]].m;float w=v[i].weight[k];
   for(unsigned row=0;row<3;row++){p[row]+=(m[row*4]*a.x+m[row*4+1]*a.y+m[row*4+2]*a.z+m[row*4+3])*w;n[row]+=(m[row*4]*a.nx+m[row*4+1]*a.ny+m[row*4+2]*a.nz)*w;}}
  out[i]=r;
 }return 1;
}
int five_water_valid(const FiveWaterConfig *c){
    if(!c||!finite3(c->center)||!isfinite(c->width)||!isfinite(c->depth)||c->width<=0||c->depth<=0||!c->columns||!c->rows||c->columns>64||c->rows>64||c->wave_count>4)return 0;
    for(unsigned i=0;i<c->wave_count;i++){const FiveWave *w=c->waves+i;float n=w->direction_x*w->direction_x+w->direction_z*w->direction_z;
        if(!isfinite(n)||n<1e-8f||!isfinite(w->amplitude)||w->amplitude<0||!isfinite(w->wavelength)||w->wavelength<.01f||!isfinite(w->speed)||!isfinite(w->phase))return 0;
    }return 1;
}
int five_water_sample(const FiveWaterConfig *c,float time,float x,float z,float *height,FiveVec3 *normal){
    if(!five_water_valid(c)||!isfinite(time)||fabsf(time)>100000||!isfinite(x)||!isfinite(z)||!height||!normal)return 0;
    float h=c->center.y,dx=0,dz=0;
    for(unsigned i=0;i<c->wave_count;i++){
        const FiveWave *w=c->waves+i;float inverse=1/sqrtf(w->direction_x*w->direction_x+w->direction_z*w->direction_z),k=6.283185307f/w->wavelength;
        float a=w->direction_x*inverse,b=w->direction_z*inverse,p=k*(a*(x-c->center.x)+b*(z-c->center.z))+w->speed*time+w->phase;
        if(!isfinite(p))return 0;
        h+=w->amplitude*sinf(p);float derivative=w->amplitude*k*cosf(p);dx+=derivative*a;dz+=derivative*b;
    }
    float n=sqrtf(1+dx*dx+dz*dz);if(!isfinite(h)||!isfinite(n))return 0;
    *height=h;*normal=(FiveVec3){-dx/n,1/n,-dz/n};return 1;
}
int five_climate_valid(const FiveClimateKey *c){
    if(!c||!isfinite(c->hour)||c->hour<0||c->hour>=24||!finite3(c->lighting.direction))return 0;
    FiveVec3 d=c->lighting.direction;float n=d.x*d.x+d.y*d.y+d.z*d.z;if(!isfinite(n)||n<1e-8f)return 0;
    for(unsigned i=0;i<3;i++)if(!isfinite(c->lighting.ambient[i])||c->lighting.ambient[i]<0||!isfinite(c->lighting.color[i])||c->lighting.color[i]<0||!isfinite(c->fog[i])||c->fog[i]<0||c->fog[i]>1)return 0;
    return isfinite(c->fog_density)&&c->fog_density>=0&&c->fog_density<=10&&isfinite(c->wind_x)&&isfinite(c->wind_z)&&isfinite(c->rain)&&c->rain>=0&&c->rain<=1&&isfinite(c->temperature)&&isfinite(c->exposure_bias)&&fabsf(c->exposure_bias)<=16;
}
static float lerp(float a,float b,float t){return a+(b-a)*t;}
int five_climate_blend(const FiveClimateKey *a,const FiveClimateKey *b,float t,FiveClimateKey *out){
    if(!out||!five_climate_valid(a)||!five_climate_valid(b)||!isfinite(t)||t<0||t>1)return 0;
    FiveClimateKey c=*a;c.hour=lerp(a->hour,b->hour,t);
    c.lighting.direction=(FiveVec3){lerp(a->lighting.direction.x,b->lighting.direction.x,t),lerp(a->lighting.direction.y,b->lighting.direction.y,t),lerp(a->lighting.direction.z,b->lighting.direction.z,t)};
    FiveVec3 d=c.lighting.direction;float n=d.x*d.x+d.y*d.y+d.z*d.z;
    if(n<1e-8f)c.lighting.direction=t<.5f?a->lighting.direction:b->lighting.direction;
    else {n=sqrtf(n);c.lighting.direction=(FiveVec3){d.x/n,d.y/n,d.z/n};}
    for(unsigned i=0;i<3;i++){c.lighting.ambient[i]=lerp(a->lighting.ambient[i],b->lighting.ambient[i],t);c.lighting.color[i]=lerp(a->lighting.color[i],b->lighting.color[i],t);c.fog[i]=lerp(a->fog[i],b->fog[i],t);}
    c.fog_density=lerp(a->fog_density,b->fog_density,t);c.wind_x=lerp(a->wind_x,b->wind_x,t);c.wind_z=lerp(a->wind_z,b->wind_z,t);
    c.rain=lerp(a->rain,b->rain,t);c.temperature=lerp(a->temperature,b->temperature,t);c.exposure_bias=lerp(a->exposure_bias,b->exposure_bias,t);
    if(!five_climate_valid(&c))return 0;
    *out=c;return 1;
}
int five_climate_sample(const FiveClimateKey *keys,unsigned n,float hour,FiveClimateKey *out){
    if(!keys||!out||!n||n>64||!isfinite(hour))return 0;
    for(unsigned i=0;i<n;i++)if(!five_climate_valid(keys+i)||(i&&keys[i].hour<=keys[i-1].hour))return 0;
    hour=fmodf(hour,24);if(hour<0)hour+=24;
    unsigned a=n-1,b=0;float start=keys[a].hour,end=keys[0].hour+24,h=hour;
    for(unsigned i=0;i+1<n;i++)if(hour>=keys[i].hour&&hour<keys[i+1].hour){a=i;b=i+1;start=keys[a].hour;end=keys[b].hour;break;}
    if(h<start)h+=24;
    float t=n==1?0:(h-start)/(end-start);
    if(!five_climate_blend(keys+a,keys+b,t,out))return 0;
    out->hour=hour;return 1;
}
int five_climate_transition(FiveClimateTransition *s,const FiveClimateKey *target,float seconds){
    if(!s||!five_climate_valid(&s->current)||!five_climate_valid(target)||!isfinite(seconds)||seconds<0)return 0;
    s->from=s->current;s->to=*target;s->elapsed=0;s->duration=seconds;if(!seconds)s->current=*target;return 1;
}
int five_climate_step(FiveClimateTransition *s,float dt){
    if(!s||!isfinite(dt)||dt<0||!isfinite(s->duration)||s->duration<0||!isfinite(s->elapsed)||s->elapsed<0)return 0;
    float elapsed=fminf(s->duration,s->elapsed+dt);FiveClimateKey c;
    if(!five_climate_blend(&s->from,&s->to,s->duration?elapsed/s->duration:1,&c))return 0;
    s->elapsed=elapsed;s->current=c;return 1;
}
