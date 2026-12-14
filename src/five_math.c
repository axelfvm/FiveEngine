#include "five.h"
#include <math.h>
#include <string.h>
FiveMat4 five_identity(void){FiveMat4 a={{0}};for(int i=0;i<4;i++)a.m[i*5]=1;return a;}
FiveMat4 five_multiply(FiveMat4 a,FiveMat4 b){
    FiveMat4 out={{0}};for(int c=0;c<4;c++)for(int r=0;r<4;r++)for(int k=0;k<4;k++)out.m[c*4+r]+=a.m[k*4+r]*b.m[c*4+k];return out;
}
FiveMat4 five_translation(FiveVec3 p){FiveMat4 a=five_identity();a.m[12]=p.x;a.m[13]=p.y;a.m[14]=p.z;return a;}
FiveMat4 five_rotation_y(float angle){FiveMat4 a=five_identity();float c=cosf(angle),s=sinf(angle);a.m[0]=a.m[10]=c;a.m[2]=-s;a.m[8]=s;return a;}
FiveMat4 five_perspective(float fov,float aspect,float near_z,float far_z){
    FiveMat4 a={{0}};if(!(fov>0&&fov<3.14159f&&aspect>0&&near_z>0&&far_z>near_z))return a;
    float f=1/tanf(fov*.5f);a.m[0]=f/aspect;a.m[5]=f;a.m[10]=(far_z+near_z)/(near_z-far_z);a.m[11]=-1;a.m[14]=2*far_z*near_z/(near_z-far_z);return a;
}
FiveMat4 five_orthographic(float left,float right,float bottom,float top,float near_z,float far_z){
    FiveMat4 m={{0}};if(!isfinite(left)||!isfinite(right)||!isfinite(bottom)||!isfinite(top)||!isfinite(near_z)||!isfinite(far_z)||right<=left||top<=bottom||near_z<0||far_z<=near_z)return m;
    m.m[0]=2/(right-left);m.m[5]=2/(top-bottom);m.m[10]=-2/(far_z-near_z);m.m[12]=-(right+left)/(right-left);m.m[13]=-(top+bottom)/(top-bottom);m.m[14]=-(far_z+near_z)/(far_z-near_z);m.m[15]=1;return m;
}
static FiveVec3 sub(FiveVec3 a,FiveVec3 b){return (FiveVec3){a.x-b.x,a.y-b.y,a.z-b.z};}
static float dot(FiveVec3 a,FiveVec3 b){return a.x*b.x+a.y*b.y+a.z*b.z;}
static FiveVec3 cross(FiveVec3 a,FiveVec3 b){return (FiveVec3){a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x};}
static FiveVec3 norm(FiveVec3 a){float n=sqrtf(dot(a,a));return n>1e-8f?(FiveVec3){a.x/n,a.y/n,a.z/n}:(FiveVec3){0,0,0};}
FiveMat4 five_look_at(FiveVec3 eye,FiveVec3 target,FiveVec3 up){
    FiveVec3 f=norm(sub(target,eye)),s=norm(cross(f,up)),u=cross(s,f);FiveMat4 a=five_identity();
    if(dot(s,s)<.5f)return a;
    a.m[0]=s.x;a.m[4]=s.y;a.m[8]=s.z;a.m[1]=u.x;a.m[5]=u.y;a.m[9]=u.z;
    a.m[2]=-f.x;a.m[6]=-f.y;a.m[10]=-f.z;a.m[12]=-dot(s,eye);a.m[13]=-dot(u,eye);a.m[14]=dot(f,eye);return a;
}
int five_ray_bounds(FiveVec3 o,FiveVec3 d,FiveBounds b,float max_distance,float *distance){
    float origins[]={o.x,o.y,o.z},directions[]={d.x,d.y,d.z},lo[]={b.min.x,b.min.y,b.min.z},hi[]={b.max.x,b.max.y,b.max.z};
    float start=0,end=max_distance;if(!isfinite(max_distance)||max_distance<0)return 0;
    for(unsigned i=0;i<3;i++){
        if(!isfinite(origins[i])||!isfinite(directions[i])||!isfinite(lo[i])||!isfinite(hi[i])||lo[i]>hi[i])return 0;
        if(fabsf(directions[i])<1e-8f){if(origins[i]<lo[i]||origins[i]>hi[i])return 0;continue;}
        float a=(lo[i]-origins[i])/directions[i],c=(hi[i]-origins[i])/directions[i];
        if(a>c){float t=a;a=c;c=t;}start=fmaxf(start,a);end=fminf(end,c);if(start>end)return 0;
    }
    if(distance)*distance=start;
    return 1;
}
float five_axis(unsigned char value,float dz){
    if(!isfinite(dz))dz=.15f;
    dz=fminf(.95f,fmaxf(0,dz));float a=((int)value-128)/(value<128?128.f:127.f),v=fabsf(a);
    return v<=dz?0:copysignf((v-dz)/(1-dz),a);
}
int five_data_path(char *out,size_t capacity,const char *root,const char *name){
    if(!out||!capacity||!root||!root[0]||!name||!name[0]||name[0]=='/'||name[0]=='\\'||strchr(name,':')||strchr(name,'\\'))return 0;
    const char *p=name;while(*p){const char *end=strchr(p,'/');size_t n=end?(size_t)(end-p):strlen(p);if(!n||(n==1&&p[0]=='.')||(n==2&&p[0]=='.'&&p[1]=='.'))return 0;if(!end)break;p=end+1;if(!*p)return 0;}
    size_t n=strlen(root),m=strlen(name),slash=root[n-1]!='/';if(n>=capacity||m>=capacity-n||slash>=capacity-n-m)return 0;memcpy(out,root,n);if(slash)out[n++]='/';memcpy(out+n,name,m+1);return 1;
}
