#include "five.h"
#include "internal/frame_alignment.h"
#include "internal/index_batch_cache.h"
#include <math.h>
#include <string.h>
#define CHECK(x) do{if(!(x))return __LINE__;}while(0)
/* The isolated ARM harness does not initialize the process runtime. */
void _free_vita_newlib(void){}
int test_frames(void);
int test_systems(void);
int test_environment(void);
int test_profile(void);
int test_main(void){
    int profile_line=test_profile();if(profile_line)return profile_line;
    FiveMat4 a=five_translation((FiveVec3){2,3,4}),b=five_multiply(a,five_identity());
    CHECK(b.m[12]==2&&b.m[13]==3&&b.m[14]==4);
    b=five_multiply(a,five_translation((FiveVec3){-2,1,3}));CHECK(b.m[12]==0&&b.m[13]==4&&b.m[14]==7);
    CHECK(five_axis(128,.15f)==0&&five_axis(0,.15f)==-1&&five_axis(255,.15f)==1);
    char path[64];CHECK(five_data_path(path,sizeof path,"ux0:data/demo","models/a.mesh"));
    CHECK(!strcmp(path,"ux0:data/demo/models/a.mesh"));
    CHECK(!five_data_path(path,sizeof path,"root","../file"));CHECK(!five_data_path(path,sizeof path,"root","a/../file"));
    CHECK(!five_data_path(path,sizeof path,"root","ux0:file"));CHECK(!five_data_path(path,sizeof path,"root","/file"));
    CHECK(!five_data_path(path,3,"root","file"));
    FiveBounds box={{-1,-1,-1},{1,1,1}};float t;
    CHECK(five_ray_bounds((FiveVec3){0,0,5},(FiveVec3){0,0,-1},box,10,&t)&&t==4);
    CHECK(!five_ray_bounds((FiveVec3){2,0,5},(FiveVec3){0,0,-1},box,10,&t));
    CHECK(!five_ray_bounds((FiveVec3){0,0,5},(FiveVec3){0,0,-1},box,3,&t));
    CHECK(five_ray_bounds((FiveVec3){0,0,0},(FiveVec3){0,1,0},box,3,&t)&&t==0);
    unsigned at;CHECK(five_frame_aligned_offset(3,0,20,20,80,&at)&&at==17);
    CHECK(!five_frame_aligned_offset(0,70,20,16,80,&at));
    static unsigned char data[FIVE_INDEX_BYTES];FiveIndexCache c={0};
    uint16_t x[]={1,2,3},y[]={4,5,6};const uint16_t *parts[]={x,y};unsigned counts[]={3,3},hit;
    five_index_cache_begin(&c);const uint16_t *first=five_index_cache_get(&c,data,1,1,parts,counts,2,6,&hit);CHECK(first&&!hit&&first[5]==6);
    CHECK(five_index_cache_get(&c,data,1,1,parts,counts,2,6,&hit)==first&&hit);
    CHECK(!five_index_cache_get(&c,data,1,2,parts,counts,2,6,&hit));
    five_index_cache_begin(&c);CHECK(five_index_cache_get(&c,data,1,2,parts,counts,2,6,&hit)&&!hit);
    FiveBone bone={ {1,0,0,2,0,1,0,3,0,0,1,4} },pose;
    FiveSkinVertex vertex={{1,2,3},{0,0,0,0},{1,0,0,0}};FiveVec3 skinned;
    CHECK(five_skin(&vertex,1,&bone,1,&skinned)&&skinned.x==3&&skinned.y==5&&skinned.z==7);
    vertex.joint[0]=1;CHECK(!five_skin(&vertex,1,&bone,1,&skinned));
    CHECK(five_pose_blend(&bone,&bone,1,.5f,&pose)&&pose.m[3]==2);
    CHECK(test_frames()==0);
    int systems=test_systems();if(systems)return systems;
    int environment=test_environment();if(environment)return environment;
    return 0;
}
