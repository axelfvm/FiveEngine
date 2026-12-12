#include "five_project.h"
#include <math.h>
#include <string.h>
typedef struct {FiveMat4 base;float phase[3];FiveTimer timer;} StandardState;
static int valid_params(FiveBehaviorContext *c){const float *p=c->params;for(unsigned i=0;i<c->param_bytes/4;i++)if(!isfinite(p[i])||fabsf(p[i])>1000000)return 0;return 1;}
static int base_create(FiveBehaviorContext *c){const FiveActorData *a=five_actor_get(c->logic,c->actor);if(!a||!valid_params(c))return 0;((StandardState*)c->state)->base=a->local;return 1;}
static void rotate(FiveBehaviorContext *c,float dt){
 StandardState *s=c->state;const float *speed=c->params;for(unsigned i=0;i<3;i++)s->phase[i]=fmodf(s->phase[i]+speed[i]*dt,6.283185307f);
 float x=s->phase[0],y=s->phase[1],z=s->phase[2],cx=cosf(x),sx=sinf(x),cy=cosf(y),sy=sinf(y),cz=cosf(z),sz=sinf(z);
 FiveMat4 r={{cz*cy,sz*cy,-sy,0,cz*sy*sx-sz*cx,sz*sy*sx+cz*cx,cy*sx,0,cz*sy*cx+sz*sx,sz*sy*cx-cz*sx,cy*cx,0,0,0,0,1}};
 FiveMat4 m=five_multiply(s->base,r);five_actor_set_transform(c->logic,c->actor,&m);
}
static int oscillate_create(FiveBehaviorContext *c){if(!base_create(c))return 0;const float *p=c->params;float n=p[0]*p[0]+p[1]*p[1]+p[2]*p[2];return isfinite(n)&&n>1e-8f&&p[3]>=0;}
static void oscillate(FiveBehaviorContext *c,float dt){
 StandardState *s=c->state;const float *p=c->params;s->phase[0]=fmodf(s->phase[0]+p[4]*dt,6.283185307f);float amplitude=p[3]*sinf(s->phase[0]+p[5]),n=sqrtf(p[0]*p[0]+p[1]*p[1]+p[2]*p[2]);FiveMat4 m=s->base;for(unsigned i=0;i<3;i++)m.m[12+i]+=p[i]/n*amplitude;five_actor_set_transform(c->logic,c->actor,&m);
}
static void gate(FiveBehaviorContext *c,const FiveEvent *event){FiveActor a=five_actor_find(c->logic,event->data.words[0]);if(a)five_actor_set_enabled(c->logic,a,event->data.words[1]!=0);}
static int timer_create(FiveBehaviorContext *c){const float *p=c->params;return valid_params(c)&&c->event_count&&c->events[0]!=FIVE_EVENT_ANY&&p[0]>=0&&p[0]<=86400&&p[1]>=.001f&&p[1]<=86400;}
static void timer_enable(FiveBehaviorContext *c){StandardState *s=c->state;const float *p=c->params;FiveEvent e={.type=c->events[0],.source=c->actor};s->timer=five_timer_start(c->logic,c->actor,&e,p[0],p[1]);}
static void timer_disable(FiveBehaviorContext *c){StandardState *s=c->state;if(s->timer){five_timer_cancel(c->logic,s->timer);s->timer=0;}}
static void types(FiveBehaviorType t[4]){
 t[0]=(FiveBehaviorType){.id=five_content_id("behavior:rotate"),.state_bytes=sizeof(StandardState),.param_bytes=12,.create=base_create,.update=rotate};
 t[1]=(FiveBehaviorType){.id=five_content_id("behavior:oscillate"),.state_bytes=sizeof(StandardState),.param_bytes=24,.create=oscillate_create,.update=oscillate};
 t[2]=(FiveBehaviorType){.id=five_content_id("behavior:event_gate"),.event=gate};
 t[3]=(FiveBehaviorType){.id=five_content_id("behavior:timer_emit"),.state_bytes=sizeof(StandardState),.param_bytes=8,.create=timer_create,.enable=timer_enable,.disable=timer_disable,.destroy=timer_disable};
}
int five_logic_register_builtins(FiveLogic *l){FiveBehaviorType t[4];types(t);for(unsigned i=0;i<4;i++)if(!five_logic_register(l,t+i))return 0;return 1;}
int five_project_register_builtins(FiveProject *p){FiveBehaviorType t[4];types(t);for(unsigned i=0;i<4;i++)if(!five_project_register_behavior(p,t+i))return 0;return 1;}
