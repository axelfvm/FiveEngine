#include "five_systems.h"
#include <math.h>
#include <string.h>
#define CHECK(x) do{if(!(x))return 2000+__LINE__;}while(0)
int test_environment(void){
 FiveGpuSkinVertex vertex={.vertex={1,2,3,0,1,0,.2f,.3f},.weight={.5f,.5f},.joint={0,1}};
 FiveBone bones[2]={{{1,0,0,0,0,1,0,0,0,0,1,0}},{{1,0,0,2,0,1,0,4,0,0,1,6}}};FiveSurfaceVertex skinned;
 CHECK(five_skin_surface(&vertex,1,bones,2,&skinned)&&skinned.x==2&&skinned.y==4&&skinned.z==6&&skinned.ny==1&&skinned.u==.2f);
 vertex.joint[1]=2;CHECK(!five_skin_surface(&vertex,1,bones,2,&skinned));vertex.joint[1]=1;vertex.weight[0]=1;CHECK(!five_skin_surface(&vertex,1,bones,2,&skinned));
 FiveMat4 ortho=five_orthographic(-2,2,-4,4,1,11);CHECK(ortho.m[0]==.5f&&ortho.m[5]==.25f&&fabsf(ortho.m[10]+.2f)<.0001f);
 CHECK(five_orthographic(1,1,-1,1,1,2).m[15]==0);
 FiveWaterConfig c={.center={2,2,3},.width=8,.depth=8,.columns=16,.rows=16,.wave_count=1,.waves={{1,0,1,6.283185307f,1,0}}};
 float h;FiveVec3 n;CHECK(five_water_sample(&c,0,2,3,&h,&n)&&h==2&&fabsf(n.x+.7071068f)<.0001f&&fabsf(n.y-.7071068f)<.0001f);
 CHECK(five_water_sample(&c,1.5707963f,2,3,&h,&n)&&fabsf(h-3)<.0001f&&n.y>.9999f);
 float lo,hi;CHECK(five_water_sample(&c,0,2-.001f,3,&lo,&n)&&five_water_sample(&c,0,2+.001f,3,&hi,&n));
 CHECK(fabsf((hi-lo)/.002f+n.x/n.y)<.001f);
 c.wave_count=0;CHECK(five_water_sample(&c,9,100,100,&h,&n)&&h==2&&n.y==1);
 c.columns=65;h=99;CHECK(!five_water_sample(&c,0,0,0,&h,&n)&&h==99);c.columns=16;
 CHECK(!five_water_sample(&c,INFINITY,0,0,&h,&n));
 FiveClimateKey keys[2]={
  {.hour=0,.lighting={{0,1,0},{.05f,.05f,.05f},{.1f,.1f,.2f}},.fog={.1f,.1f,.2f},.fog_density=.1f,.rain=1,.wind_x=2,.temperature=10},
  {.hour=12,.lighting={{0,1,0},{.4f,.4f,.4f},{1,1,1}},.fog={.6f,.7f,.9f},.fog_density=0,.rain=0,.wind_x=6,.temperature=30}
 };FiveClimateKey out;
 CHECK(five_climate_sample(keys,2,6,&out)&&fabsf(out.lighting.ambient[0]-.225f)<.0001f&&out.rain==.5f&&out.wind_x==4);
 CHECK(five_climate_sample(keys,2,-6,&out)&&out.hour==18&&out.rain==.5f);
 CHECK(five_climate_sample(keys,2,24,&out)&&out.hour==0&&out.rain==1);
 CHECK(five_climate_sample(keys,1,100,&out)&&out.rain==1&&out.hour==4);
 FiveClimateTransition fade={.current=keys[0]};CHECK(five_climate_transition(&fade,keys+1,4)&&five_climate_step(&fade,2)&&fade.current.rain==.5f);
 CHECK(five_climate_transition(&fade,keys,2)&&fade.from.rain==.5f&&fade.current.rain==.5f);
 CHECK(five_climate_step(&fade,1)&&fade.current.rain==.75f);CHECK(!five_climate_step(&fade,INFINITY));
 CHECK(five_climate_step(&fade,50)&&fade.current.rain==1);
 FiveClimateKey saved=out;keys[1].hour=0;CHECK(!five_climate_sample(keys,2,6,&out)&&!memcmp(&saved,&out,sizeof out));
 keys[1].hour=12;keys[1].fog[0]=NAN;CHECK(!five_climate_blend(keys,keys+1,.5f,&out));
 return 0;
}
