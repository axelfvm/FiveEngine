#include "five_systems.h"
#include <float.h>
#include <math.h>
unsigned five_nav_path(const FiveNavNode *nodes,unsigned n,const FiveNavEdge *edges,unsigned ne,unsigned from,unsigned to,FiveNavScratch *s,uint16_t *out,unsigned capacity){
    if(!nodes||(!edges&&ne)||!s||!out||!capacity||!n||n>256||from>=n||to>=n)return 0;
    for(unsigned i=0;i<n;i++)if(nodes[i].first>ne||nodes[i].count>ne-nodes[i].first)return 0;
    for(unsigned i=0;i<ne;i++)if(edges[i].destination>=n||!isfinite(edges[i].cost)||edges[i].cost<0)return 0;
    for(unsigned i=0;i<n;i++){s->cost[i]=FLT_MAX;s->parent[i]=65535;s->closed[i]=0;}s->cost[from]=0;
    for(unsigned step=0;step<n;step++){
        unsigned current=n;float best=FLT_MAX;
        for(unsigned i=0;i<n;i++)if(!s->closed[i]&&s->cost[i]<best){current=i;best=s->cost[i];}
        if(current==n)break;
        s->closed[current]=1;if(current==to)break;
        for(unsigned i=0;i<nodes[current].count;i++){const FiveNavEdge *e=edges+nodes[current].first+i;
            float cost=best+e->cost;if(cost<s->cost[e->destination]){s->cost[e->destination]=cost;s->parent[e->destination]=current;}
        }
    }
    if(s->cost[to]==FLT_MAX)return 0;
    unsigned length=1,cursor=to;
    while(cursor!=from){if(s->parent[cursor]==65535||length>=n)return 0;cursor=s->parent[cursor];length++;}
    if(length>capacity)return 0;
    cursor=to;for(unsigned i=length;i>0;i--){out[i-1]=cursor;if(i>1)cursor=s->parent[cursor];}return length;
}
