#include "five.h"
#include <math.h>
int five_pose_blend(const FiveBone *a,const FiveBone *b,unsigned count,float weight,FiveBone *out){
    if(!a||!b||!out||!count||!isfinite(weight)||weight<0||weight>1)return 0;
    for(unsigned i=0;i<count;i++)for(unsigned j=0;j<12;j++){
        if(!isfinite(a[i].m[j])||!isfinite(b[i].m[j]))return 0;
    }
    for(unsigned i=0;i<count;i++)for(unsigned j=0;j<12;j++)out[i].m[j]=a[i].m[j]+(b[i].m[j]-a[i].m[j])*weight;
    return 1;
}
int five_skin(const FiveSkinVertex *v,unsigned count,const FiveBone *bones,unsigned nb,FiveVec3 *out){
    if(!v||!bones||!nb||!count||!out)return 0;
    /* Validate before writing, so a malformed last vertex leaves output intact. */
    for(unsigned i=0;i<nb;i++)for(unsigned k=0;k<12;k++)if(!isfinite(bones[i].m[k]))return 0;
    for(unsigned i=0;i<count;i++){
        float sum=0;if(!isfinite(v[i].position.x)||!isfinite(v[i].position.y)||!isfinite(v[i].position.z))return 0;
        for(unsigned j=0;j<4;j++){if(v[i].joint[j]>=nb||!isfinite(v[i].weight[j])||v[i].weight[j]<0)return 0;sum+=v[i].weight[j];}
        if(fabsf(sum-1)>1e-4f)return 0;
    }
    for(unsigned i=0;i<count;i++){
        FiveVec3 p=v[i].position,o={0,0,0};
        for(unsigned j=0;j<4;j++)if(v[i].weight[j]>0){
            const float *m=bones[v[i].joint[j]].m;float w=v[i].weight[j];
            o.x+=(m[0]*p.x+m[1]*p.y+m[2]*p.z+m[3])*w;
            o.y+=(m[4]*p.x+m[5]*p.y+m[6]*p.z+m[7])*w;
            o.z+=(m[8]*p.x+m[9]*p.y+m[10]*p.z+m[11])*w;
        }out[i]=o;
    }return 1;
}
