#include "five_project.h"
#include <math.h>
#include <string.h>
#define CHECK(x) do{if(!(x))return 3000+__LINE__;}while(0)
static unsigned char memory[192*1024] __attribute__((aligned(16)));
typedef struct {unsigned create,start,enable,disable,event,fixed,update,destroy,spawn,echo,remove,kill,fail;FiveActor victim,spawn_actor;unsigned trace[64],n;} Record;
static void trace(Record *r,unsigned v){if(r->n<64)r->trace[r->n++]=v;}
static int create(FiveBehaviorContext *c){Record *r=c->user;r->create++;trace(r,1);return !r->fail;}
static void start(FiveBehaviorContext *c){Record *r=c->user;r->start++;trace(r,2);}
static void enable(FiveBehaviorContext *c){Record *r=c->user;r->enable++;trace(r,3);}
static void disable(FiveBehaviorContext *c){Record *r=c->user;r->disable++;trace(r,7);}
static void destroy(FiveBehaviorContext *c){Record *r=c->user;r->destroy++;trace(r,8);}
static void event(FiveBehaviorContext *c,const FiveEvent *e){
 Record *r=c->user;r->event++;trace(r,4);
 if(r->echo){r->echo=0;FiveEvent reply=*e;five_event_post(c->logic,&reply);}
 if(r->kill){r->kill=0;five_actor_destroy(c->logic,r->victim);}
}
static void fixed(FiveBehaviorContext *c,float dt){(void)dt;Record *r=c->user;r->fixed++;trace(r,5);}
static void update(FiveBehaviorContext *c,float dt){(void)dt;Record *r=c->user;r->update++;trace(r,6);
 if(r->spawn){r->spawn=0;five_behavior_attach(c->logic,r->spawn_actor,100,NULL,0);}
 if(r->remove){r->remove=0;five_behavior_remove(c->logic,c->behavior);}
}
static FiveBehaviorType type(Record *r){return (FiveBehaviorType){.id=100,.state_bytes=16,.user=r,.create=create,.start=start,.enable=enable,.disable=disable,.update=update,.fixed=fixed,.event=event,.destroy=destroy};}
static FiveLogic *logic(float step){FiveLogicConfig c=five_logic_defaults();c.actors=8;c.behaviors=8;c.events=4;c.timers=4;c.event_budget=1;c.max_fixed_steps=2;c.fixed_dt=step;return five_logic_init(memory,sizeof memory,&c);}
static FiveActor actor(FiveLogic *l,unsigned id,FiveActor parent,int enabled){FiveActorData a={.id=id,.parent=parent,.local=five_identity(),.enabled=enabled};return five_actor_create(l,&a);}
int test_behaviors(void){
 FiveLogic *l=logic(0);CHECK(l&&five_logic_bytes()<=sizeof memory);
 FiveActor root=actor(l,1,0,1),child=actor(l,2,root,1);FiveMat4 translated=five_translation((FiveVec3){2,0,0});
 CHECK(root&&child&&five_actor_set_transform(l,root,&translated)&&five_logic_sync(l)&&five_actor_get(l,child)->world.m[12]==2);
 CHECK(!five_actor_set_parent(l,root,child)&&!five_behavior_remove(l,(FiveBehavior)root));
 CHECK(five_actor_destroy(l,root)&&!five_actor_get(l,child));CHECK(five_logic_prepare(l));
 FiveActor next=actor(l,3,0,1);CHECK(next!=root&&!five_actor_get(l,root));CHECK(five_logic_destroy(l));
 l=logic(0);CHECK(l&&!five_actor_get(l,next));CHECK(five_logic_destroy(l));

 Record r={0};l=logic(.01f);FiveBehaviorType t=type(&r);CHECK(five_logic_register(l,&t));root=actor(l,1,0,1);FiveBehavior b=five_behavior_attach(l,root,100,NULL,0);
 CHECK(b&&five_behavior_listen(l,b,10));FiveEvent e={.type=10,.target=root};CHECK(five_event_post(l,&e));
 CHECK(five_logic_prepare(l)&&r.create==1&&!r.start&&!r.enable);
 r.echo=1;CHECK(five_logic_tick(l,.025f)&&r.event==1&&r.fixed==2&&r.update==1&&r.start==1&&r.enable==1);
 CHECK(r.trace[0]==1&&r.trace[1]==3&&r.trace[2]==2&&r.trace[3]==4&&r.trace[4]==5&&r.trace[6]==6);
 CHECK(five_logic_stats(l).queued==1);CHECK(five_logic_tick(l,0)&&r.event==2&&five_logic_stats(l).queued==0);
 r.remove=1;CHECK(five_logic_tick(l,0)&&r.destroy==1&&r.disable==1&&five_logic_stats(l).behaviors==0);CHECK(five_logic_destroy(l)&&r.destroy==1);

 r=(Record){0};l=logic(0);t=type(&r);CHECK(five_logic_register(l,&t));root=actor(l,1,0,1);child=actor(l,2,0,1);b=five_behavior_attach(l,root,100,NULL,0);CHECK(b);
 r.spawn=1;r.spawn_actor=child;CHECK(five_logic_tick(l,0)&&r.update==1&&r.create==1&&five_logic_stats(l).behaviors==2);
 CHECK(five_logic_tick(l,0)&&r.create==2&&r.update==3);CHECK(five_logic_destroy(l)&&r.destroy==2);

 Record killer={0},receiver={0};l=logic(0);FiveBehaviorType kt=type(&killer),rt=type(&receiver);rt.id=101;CHECK(five_logic_register(l,&kt)&&five_logic_register(l,&rt));
 root=actor(l,1,0,1);child=actor(l,2,0,1);b=five_behavior_attach(l,root,100,NULL,0);FiveBehavior victim=five_behavior_attach(l,child,101,NULL,0);
 CHECK(five_behavior_listen(l,b,10)&&five_behavior_listen(l,victim,10));killer.victim=child;killer.kill=1;
 e=(FiveEvent){.type=10};CHECK(five_event_post(l,&e));e.target=child;CHECK(five_event_post(l,&e));
 CHECK(five_logic_tick(l,0)&&!five_actor_get(l,child)&&!receiver.event&&receiver.destroy==1);
 CHECK(five_logic_tick(l,0)&&five_logic_stats(l).events_discarded==1);CHECK(five_logic_destroy(l));

 r=(Record){0};l=logic(0);t=type(&r);CHECK(five_logic_register(l,&t));root=actor(l,1,0,0);child=actor(l,2,root,1);b=five_behavior_attach(l,child,100,NULL,0);CHECK(b);
 CHECK(five_logic_tick(l,.01f)&&r.create==1&&r.update==0);CHECK(five_actor_set_enabled(l,root,1)&&five_logic_tick(l,.01f)&&r.update==1);
 CHECK(five_actor_set_enabled(l,root,0)&&five_logic_tick(l,0)&&r.disable==1&&r.update==1);
 CHECK(five_actor_set_enabled(l,root,1)&&five_logic_tick(l,0)&&r.enable==2&&r.start==1&&r.update==2);CHECK(five_logic_destroy(l));

 r=(Record){0};l=logic(0);t=type(&r);CHECK(five_logic_register(l,&t));root=actor(l,1,0,1);b=five_behavior_attach(l,root,100,NULL,0);CHECK(five_behavior_listen(l,b,FIVE_EVENT_ANY));
 e=(FiveEvent){.type=10,.target=root};FiveTimer timer=five_timer_start(l,root,&e,0,.01f);CHECK(timer);
 CHECK(five_logic_tick(l,.05f)&&r.event==1);CHECK(five_logic_tick(l,0)&&r.event==1);CHECK(five_logic_tick(l,.05f)&&r.event==2);
 CHECK(five_timer_cancel(l,timer));e.type=11;CHECK(five_event_post(l,&e));
 FiveTimer one=five_timer_start(l,root,&e,0,0),two=five_timer_start(l,root,&e,0,0);CHECK(one&&two);
 CHECK(five_logic_tick(l,0)&&r.event==3&&five_logic_stats(l).queued==2);CHECK(five_timer_cancel(l,one));
 CHECK(five_logic_tick(l,0)&&r.event==3&&five_logic_stats(l).events_discarded==1);
 CHECK(five_logic_tick(l,0)&&r.event==4&&five_logic_stats(l).timers==0);
 for(unsigned i=0;i<4;i++)CHECK(five_event_post(l,&e));CHECK(!five_event_post(l,&e)&&five_logic_stats(l).events_dropped==1&&five_logic_stats(l).queued==4);
 CHECK(five_logic_tick(l,0)&&five_logic_stats(l).queued==3);CHECK(five_logic_destroy(l));

 r=(Record){.fail=1};l=logic(0);t=type(&r);CHECK(five_logic_register(l,&t));root=actor(l,1,0,1);CHECK(five_behavior_attach(l,root,100,NULL,0));
 CHECK(!five_logic_prepare(l)&&r.create==1&&r.destroy==1&&five_logic_stats(l).init_failures==1&&!five_logic_stats(l).behaviors);CHECK(five_logic_destroy(l)&&r.destroy==1);

 r=(Record){0};l=logic(.01f);t=type(&r);CHECK(five_logic_register(l,&t));root=actor(l,1,0,1);CHECK(five_behavior_attach(l,root,100,NULL,0));
 CHECK(five_logic_tick(l,.2f)&&r.fixed==2&&r.update==1&&five_logic_stats(l).fixed_skipped>=17);
 CHECK(five_logic_set_active(l,0)&&five_logic_tick(l,1)&&r.update==1&&r.disable==1);
 CHECK(!five_logic_tick(l,NAN));CHECK(five_logic_set_active(l,1)&&five_logic_tick(l,0)&&r.start==1&&r.enable==2);CHECK(five_logic_destroy(l));
 return 0;
}
