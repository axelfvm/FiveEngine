#include "five_behavior.h"
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <stdint.h>
typedef struct {FiveActorData data;unsigned generation,live,dead,not_before;} Actor;
typedef struct {
 unsigned generation,live,removed,type,enabled,created,started,running,born,resume,filters[4],count,next_filters[4],next_count,filter_dirty;
 FiveActor actor;unsigned char state[128] __attribute__((aligned(16)));unsigned char params[64] __attribute__((aligned(16)));
} Behavior;
typedef struct {FiveEvent event;FiveActor owner;FiveTimer timer;} Message;
typedef struct {unsigned generation,live,pending;FiveActor owner;FiveEvent event;uint64_t due,interval;} Timer;
struct FiveLogic {
 FiveLogicConfig config;FiveLogicStats stats;unsigned scope,owned,busy,closing,active,dirty,revision,type_count,head,count,serial;
 uint64_t time;double fraction;float accumulator;
 FiveBehaviorType types[32];Actor actors[256];Behavior behaviors[256];Message queue[128];Timer timers[64];
};
static unsigned next_scope;
static int invalid(FiveLogic *l){if(l)l->stats.invalid_calls++;return 0;}
static uint64_t handle(FiveLogic *l,unsigned kind,unsigned i,unsigned gen){return ((uint64_t)l->scope<<32)|((uint64_t)kind<<30)|((uint64_t)gen<<9)|(i+1);}
static unsigned index_of(const FiveLogic *l,uint64_t h,unsigned kind,unsigned capacity){
 unsigned i=((uint32_t)h&511u)-1;if(!l||!h||(h>>32)!=l->scope||(((uint32_t)h>>30)&3)!=kind||i>=capacity)return capacity;return i;
}
static unsigned actor_index(const FiveLogic *l,FiveActor h){unsigned i=index_of(l,h,1,l?l->config.actors:0);return l&&i<l->config.actors&&l->actors[i].live&&!l->actors[i].dead&&l->actors[i].generation==(((uint32_t)h>>9)&0x1fffffu)?i:256;}
static unsigned behavior_index(const FiveLogic *l,FiveBehavior h){unsigned i=index_of(l,h,2,l?l->config.behaviors:0);return l&&i<l->config.behaviors&&l->behaviors[i].live&&!l->behaviors[i].removed&&l->behaviors[i].generation==(((uint32_t)h>>9)&0x1fffffu)?i:256;}
static unsigned timer_index(const FiveLogic *l,FiveTimer h){unsigned i=index_of(l,h,3,l?l->config.timers:0);return l&&i<l->config.timers&&l->timers[i].live&&l->timers[i].generation==(((uint32_t)h>>9)&0x1fffffu)?i:64;}
static int matrix_valid(const FiveMat4 *m){if(!m)return 0;for(unsigned i=0;i<16;i++)if(!isfinite(m->m[i]))return 0;if(m->m[3]||m->m[7]||m->m[11]||m->m[15]!=1)return 0;const float *a=m->m;float det=a[0]*(a[5]*a[10]-a[9]*a[6])-a[4]*(a[1]*a[10]-a[9]*a[2])+a[8]*(a[1]*a[6]-a[5]*a[2]);return isfinite(det)&&fabsf(det)>1e-8f;}
static void changed(FiveLogic *l){l->dirty=1;if(!++l->revision)++l->revision;}
FiveLogicConfig five_logic_defaults(void){return (FiveLogicConfig){256,256,128,64,64,4,1.f/60,NULL};}
size_t five_logic_bytes(void){return sizeof(FiveLogic);}
FiveLogic *five_logic_init(void *memory,size_t bytes,const FiveLogicConfig *c){
 if(!memory||bytes<sizeof(FiveLogic)||((uintptr_t)memory&15)||!c||!c->actors||c->actors>256||c->behaviors>256||!c->events||c->events>128||c->timers>64||!c->event_budget||c->event_budget>128||!c->max_fixed_steps||c->max_fixed_steps>8||!isfinite(c->fixed_dt)||c->fixed_dt<0||(c->fixed_dt>0&&c->fixed_dt<.001f)||c->fixed_dt>1||next_scope==UINT32_MAX)return NULL;
 FiveLogic *l=memory;memset(l,0,sizeof *l);l->config=*c;l->scope=++next_scope;l->active=1;changed(l);return l;
}
FiveLogic *five_logic_create(const FiveLogicConfig *c){
 /* malloc is at least 8-byte aligned on Vita; reserve room for explicit 16-byte alignment. */
 void *allocation=malloc(sizeof(FiveLogic)+16+sizeof(void*));if(!allocation)return NULL;
 uintptr_t at=((uintptr_t)allocation+sizeof(void*)+15)&~(uintptr_t)15;((void**)at)[-1]=allocation;FiveLogic *l=five_logic_init((void*)at,sizeof *l,c);if(!l){free(allocation);return NULL;}l->owned=1;return l;
}
int five_logic_busy(const FiveLogic *l){return l&&l->busy;}
FiveLogicStats five_logic_stats(const FiveLogic *l){FiveLogicStats s={0};if(l){s=l->stats;s.queued=l->count;}return s;}
uint32_t five_logic_revision(const FiveLogic *l){return l?l->revision:0;}
const FiveActorData *five_actor_get(const FiveLogic *l,FiveActor h){unsigned i=actor_index(l,h);return i<256?&l->actors[i].data:NULL;}
FiveActor five_actor_find(const FiveLogic *l,uint32_t id){if(l&&id)for(unsigned i=0;i<l->config.actors;i++)if(l->actors[i].live&&!l->actors[i].dead&&l->actors[i].data.id==id)return handle((FiveLogic*)l,1,i,l->actors[i].generation);return 0;}
FiveActor five_actor_create(FiveLogic *l,const FiveActorData *d){
 if(!l||l->closing||!d||!matrix_valid(&d->local)||(d->id&&five_actor_find(l,d->id))||(d->parent&&actor_index(l,d->parent)==256)){invalid(l);return 0;}
 for(unsigned i=0;i<l->config.actors;i++)if(!l->actors[i].live&&l->actors[i].generation<0x1fffffu){Actor *a=l->actors+i;a->generation++;a->data=*d;a->data.enabled=d->enabled!=0;a->data.effective_enabled=0;a->live=1;a->dead=0;a->not_before=l->busy?l->serial+1:0;l->stats.actors++;changed(l);return handle(l,1,i,a->generation);}
 invalid(l);return 0;
}
int five_actor_set_transform(FiveLogic *l,FiveActor h,const FiveMat4 *m){unsigned i=actor_index(l,h);if(i==256||!matrix_valid(m))return invalid(l);if(memcmp(&l->actors[i].data.local,m,sizeof *m)){l->actors[i].data.local=*m;changed(l);}return 1;}
int five_actor_set_parent(FiveLogic *l,FiveActor h,FiveActor p){
 unsigned i=actor_index(l,h);if(i==256||(p&&actor_index(l,p)==256))return invalid(l);FiveActor ancestor=p;for(unsigned depth=0;ancestor&&depth<256;depth++){if(ancestor==h)return invalid(l);unsigned j=actor_index(l,ancestor);if(j==256)return invalid(l);ancestor=l->actors[j].data.parent;}
 if(l->actors[i].data.parent!=p){l->actors[i].data.parent=p;changed(l);}return 1;
}
int five_actor_set_enabled(FiveLogic *l,FiveActor h,int enabled){unsigned i=actor_index(l,h);if(i==256)return invalid(l);if(l->actors[i].data.enabled!=(enabled!=0)){l->actors[i].data.enabled=enabled!=0;if(enabled&&l->busy)l->actors[i].not_before=l->serial+1;changed(l);}return 1;}
int five_actor_set_tags(FiveLogic *l,FiveActor h,uint32_t tags){unsigned i=actor_index(l,h);if(i==256)return invalid(l);l->actors[i].data.tags=tags;return 1;}
int five_actor_destroy(FiveLogic *l,FiveActor h){
 unsigned i=actor_index(l,h);if(i==256)return invalid(l);l->actors[i].dead=1;
 for(unsigned pass=0;pass<l->config.actors;pass++){unsigned more=0;for(unsigned j=0;j<l->config.actors;j++)if(l->actors[j].live&&!l->actors[j].dead&&l->actors[j].data.parent){unsigned p=index_of(l,l->actors[j].data.parent,1,l->config.actors);if(p<l->config.actors&&l->actors[p].dead){l->actors[j].dead=1;more=1;}}if(!more)break;}
 for(unsigned j=0;j<l->config.behaviors;j++)if(l->behaviors[j].live&&actor_index(l,l->behaviors[j].actor)==256)l->behaviors[j].removed=1;
 for(unsigned j=0;j<l->config.timers;j++)if(l->timers[j].live&&((l->timers[j].owner&&actor_index(l,l->timers[j].owner)==256)||(l->timers[j].event.target&&actor_index(l,l->timers[j].event.target)==256))){l->timers[j].live=0;l->stats.timers--;}
 changed(l);return 1;
}
int five_logic_sync(FiveLogic *l){
 if(!l)return 0;
 if(!l->dirty)return 1;
 unsigned char visited[256]={0};unsigned stack[256];
 for(unsigned i=0;i<l->config.actors;i++)if(l->actors[i].live&&!l->actors[i].dead&&!visited[i]){
  unsigned n=0,j=i;
  while(!visited[j]){if(n>=256)return invalid(l);visited[j]=1;stack[n++]=j;FiveActor p=l->actors[j].data.parent;if(!p)break;unsigned k=actor_index(l,p);if(k==256)return invalid(l);if(visited[k]==1)return invalid(l);if(visited[k]==2)break;j=k;}
  while(n){j=stack[--n];Actor *a=l->actors+j;unsigned enabled=a->data.enabled&&(!a->not_before||a->not_before<=l->serial);if(a->data.parent){unsigned k=actor_index(l,a->data.parent);if(k==256)return invalid(l);a->data.world=five_multiply(l->actors[k].data.world,a->data.local);a->data.effective_enabled=enabled&&l->actors[k].data.effective_enabled;}else{a->data.world=a->data.local;a->data.effective_enabled=enabled;}
   if(!matrix_valid(&a->data.world))return invalid(l);
   visited[j]=2;
  }
 }l->dirty=0;return 1;
}
int five_logic_register(FiveLogic *l,const FiveBehaviorType *t){if(!l||l->busy||l->closing||!t||!t->id||t->state_bytes>128||t->param_bytes>64||l->type_count==32)return invalid(l);for(unsigned i=0;i<l->type_count;i++)if(l->types[i].id==t->id)return invalid(l);l->types[l->type_count++]=*t;return 1;}
FiveBehavior five_behavior_attach(FiveLogic *l,FiveActor a,uint32_t type,const void *params,unsigned bytes){
 if(!l||l->closing||actor_index(l,a)==256||(!params&&bytes)){invalid(l);return 0;}unsigned t=0;while(t<l->type_count&&l->types[t].id!=type)t++;if(t==l->type_count||bytes!=l->types[t].param_bytes){invalid(l);return 0;}
 for(unsigned i=0;i<l->config.behaviors;i++)if(!l->behaviors[i].live&&l->behaviors[i].generation<0x1fffffu){Behavior *b=l->behaviors+i;unsigned g=b->generation+1;memset(b,0,sizeof *b);b->generation=g;b->live=1;b->enabled=1;b->type=t;b->actor=a;b->born=l->serial;if(bytes)memcpy(b->params,params,bytes);l->stats.behaviors++;return handle(l,2,i,g);}
 invalid(l);return 0;
}
int five_behavior_remove(FiveLogic *l,FiveBehavior h){unsigned i=behavior_index(l,h);if(i==256)return invalid(l);l->behaviors[i].removed=1;return 1;}
int five_behavior_set_enabled(FiveLogic *l,FiveBehavior h,int enabled){unsigned i=behavior_index(l,h);if(i==256)return invalid(l);if(enabled&&!l->behaviors[i].enabled&&l->busy)l->behaviors[i].resume=l->serial+1;l->behaviors[i].enabled=enabled!=0;return 1;}
static int listener(FiveLogic *l,FiveBehavior h,uint32_t event,int add){
 unsigned i=behavior_index(l,h);if(i==256||!event)return invalid(l);Behavior *b=l->behaviors+i;
 if(!b->filter_dirty){memcpy(b->next_filters,b->filters,sizeof b->filters);b->next_count=b->count;}
 unsigned j=0;while(j<b->next_count&&b->next_filters[j]!=event)j++;
 if(add){if(j<b->next_count)return 1;if(j==4)return invalid(l);b->next_filters[b->next_count++]=event;}
 else {if(j==b->next_count)return 0;for(unsigned k=j;k+1<b->next_count;k++)b->next_filters[k]=b->next_filters[k+1];b->next_count--;}
 b->filter_dirty=1;return 1;
}
int five_behavior_listen(FiveLogic *l,FiveBehavior h,uint32_t event){return listener(l,h,event,1);}
int five_behavior_unlisten(FiveLogic *l,FiveBehavior h,uint32_t event){return listener(l,h,event,0);}
static int enqueue(FiveLogic *l,const FiveEvent *e,FiveActor owner,FiveTimer timer){
 if(!l||l->closing||!e||!e->type||e->type==FIVE_EVENT_ANY||(e->target&&actor_index(l,e->target)==256)||(!timer&&e->source&&actor_index(l,e->source)==256))return invalid(l);
 if(l->count==l->config.events){l->stats.events_dropped++;return 0;}l->queue[(l->head+l->count)%l->config.events]=(Message){*e,owner,timer};l->count++;l->stats.events_sent++;return 1;
}
int five_event_post(FiveLogic *l,const FiveEvent *e){return enqueue(l,e,0,0);}
FiveTimer five_timer_start(FiveLogic *l,FiveActor owner,const FiveEvent *e,float delay,float interval){
 if(!l||l->closing||!e||!e->type||e->type==FIVE_EVENT_ANY||(owner&&actor_index(l,owner)==256)||(e->target&&actor_index(l,e->target)==256)||(e->source&&actor_index(l,e->source)==256)||!isfinite(delay)||delay<0||delay>86400||!isfinite(interval)||interval<0||interval>86400||(interval>0&&interval<.001f)){invalid(l);return 0;}
 for(unsigned i=0;i<l->config.timers;i++)if(!l->timers[i].live&&l->timers[i].generation<0x1fffffu){Timer *t=l->timers+i;t->generation++;t->live=1;t->pending=0;t->owner=owner;t->event=*e;t->due=l->time+(uint64_t)((double)delay*1000000+.5);t->interval=(uint64_t)((double)interval*1000000+.5);l->stats.timers++;return handle(l,3,i,t->generation);}
 invalid(l);return 0;
}
int five_timer_cancel(FiveLogic *l,FiveTimer h){unsigned i=timer_index(l,h);if(i==64)return 0;l->timers[i].live=0;l->stats.timers--;return 1;}
static FiveBehaviorContext context(FiveLogic *l,unsigned i){Behavior *b=l->behaviors+i;FiveBehaviorType *t=l->types+b->type;return (FiveBehaviorContext){l,b->actor,handle(l,2,i,b->generation),b->state,b->params,t->param_bytes,b->filters,b->count,t->user,l->config.owner};}
static int actor_enabled(FiveLogic *l,FiveActor actor){const FiveActorData *a=five_actor_get(l,actor);
 for(unsigned depth=0;a&&depth<256;depth++){if(!a->enabled||!a->effective_enabled)return 0;if(!a->parent)return 1;a=five_actor_get(l,a->parent);}return 0;
}
static int eligible(FiveLogic *l,Behavior *b){return l->active&&!b->removed&&b->enabled&&(!b->resume||b->resume<=l->serial)&&actor_enabled(l,b->actor);}
static void call(FiveLogic *l,unsigned i,void (*fn)(FiveBehaviorContext*)){if(fn){FiveBehaviorContext c=context(l,i);l->stats.callbacks++;fn(&c);}}
static void cleanup(FiveLogic *l){
 for(unsigned pass=0;pass<=l->config.behaviors;pass++){unsigned more=0;
  for(unsigned i=0;i<l->config.behaviors;i++){Behavior *b=l->behaviors+i;if(!b->live)continue;if(actor_index(l,b->actor)==256)b->removed=1;
   FiveBehaviorType *t=l->types+b->type;
   if(b->running&&(!eligible(l,b)||b->removed)){b->running=0;call(l,i,t->disable);}
   if(b->removed){if(b->created)call(l,i,t->destroy);b->live=0;l->stats.behaviors--;more=1;}
  }
  if(!more)break;
 }
 for(unsigned i=0;i<l->config.actors;i++)if(l->actors[i].live&&l->actors[i].dead){l->actors[i].live=0;l->stats.actors--;}
}
static void constructors(FiveLogic *l,unsigned before){
 for(unsigned i=0;i<l->config.behaviors;i++){Behavior *b=l->behaviors+i;if(!b->live||b->removed||b->born>=before)continue;
  if(b->filter_dirty){memcpy(b->filters,b->next_filters,sizeof b->filters);b->count=b->next_count;b->filter_dirty=0;}
  if(!b->created){b->created=1;FiveBehaviorType *t=l->types+b->type;if(t->create){FiveBehaviorContext c=context(l,i);l->stats.callbacks++;if(!t->create(&c)){l->stats.init_failures++;b->removed=1;}}}
 }
}
int five_logic_prepare(FiveLogic *l){if(!l||l->busy||l->closing||l->serial==UINT32_MAX)return invalid(l);l->busy=1;unsigned before=++l->serial,failed=l->stats.init_failures;constructors(l,before);cleanup(l);int ok=five_logic_sync(l)&&failed==l->stats.init_failures;l->busy=0;return ok;}
int five_logic_set_active(FiveLogic *l,int active){if(!l||l->closing)return invalid(l);l->active=active!=0;if(!l->busy&&!l->active){l->busy=1;cleanup(l);l->busy=0;}return 1;}
static void pump_timers(FiveLogic *l){
 for(unsigned i=0;i<l->config.timers;i++){Timer *t=l->timers+i;if(!t->live||t->pending||t->due>l->time)continue;
  if(t->owner){const FiveActorData *a=five_actor_get(l,t->owner);if(!a){t->live=0;l->stats.timers--;continue;}if(!actor_enabled(l,t->owner))continue;}
  if(enqueue(l,&t->event,t->owner,handle(l,3,i,t->generation))){t->pending=1;if(t->interval)t->due+=(1+(l->time-t->due)/t->interval)*t->interval;}
 }
}
static void dispatch(FiveLogic *l,unsigned n){
 if(n>l->config.event_budget)n=l->config.event_budget;
 while(n--&&l->count&&l->active){Message m=l->queue[l->head];l->head=(l->head+1)%l->config.events;l->count--;
  unsigned valid=(!m.event.target||actor_index(l,m.event.target)<256)&&(!m.owner||actor_enabled(l,m.owner))&&(!m.timer||timer_index(l,m.timer)<64);
  if(valid){l->stats.events_delivered++;for(unsigned i=0;i<l->config.behaviors;i++){Behavior *b=l->behaviors+i;if(!b->live||!b->created||!b->running||!eligible(l,b)||(m.event.target&&m.event.target!=b->actor))continue;
   unsigned match=0;for(unsigned k=0;k<b->count;k++)match|=b->filters[k]==FIVE_EVENT_ANY||b->filters[k]==m.event.type;
   FiveBehaviorType *t=l->types+b->type;if(match&&t->event){FiveBehaviorContext c=context(l,i);l->stats.callbacks++;t->event(&c,&m.event);}
  }}else l->stats.events_discarded++;
  unsigned ti=timer_index(l,m.timer);if(ti<64){Timer *t=l->timers+ti;if(t->interval)t->pending=0;else{t->live=0;l->stats.timers--;}}
 }
}
int five_logic_tick(FiveLogic *l,float dt){
 if(!l||l->busy||l->closing||l->serial==UINT32_MAX||!isfinite(dt)||dt<0||dt>1)return invalid(l);
 if(!l->active)return 1;
 l->busy=1;l->stats.ticks++;
 double us=(double)dt*1000000+l->fraction;uint64_t whole=(uint64_t)us;l->fraction=us-whole;l->time+=whole;
 unsigned before=++l->serial;for(unsigned i=0;i<l->config.actors;i++)if(l->actors[i].not_before&&l->actors[i].not_before<=before){l->actors[i].not_before=0;changed(l);}
 cleanup(l);if(!five_logic_sync(l)){l->busy=0;return 0;}pump_timers(l);unsigned ready=l->count;
 constructors(l,before);if(!five_logic_sync(l)){l->busy=0;return 0;}
 for(unsigned i=0;i<l->config.behaviors;i++){Behavior *b=l->behaviors+i;if(!b->live||!b->created||!eligible(l,b)||b->born>=before)continue;FiveBehaviorType *t=l->types+b->type;
  if(!b->running){b->running=1;call(l,i,t->enable);}if(eligible(l,b)&&!b->started){b->started=1;call(l,i,t->start);}
 }
 dispatch(l,ready);if(!five_logic_sync(l)){l->busy=0;return 0;}
 if(l->config.fixed_dt>0){l->accumulator+=dt;unsigned steps=0;while(l->accumulator>=l->config.fixed_dt&&steps<l->config.max_fixed_steps){
   for(unsigned i=0;i<l->config.behaviors;i++){Behavior *b=l->behaviors+i;FiveBehaviorType *t=l->types+b->type;if(b->live&&b->running&&eligible(l,b)&&t->fixed){FiveBehaviorContext c=context(l,i);l->stats.callbacks++;t->fixed(&c,l->config.fixed_dt);}}
   l->accumulator-=l->config.fixed_dt;l->stats.fixed_steps++;steps++;if(!five_logic_sync(l)){l->busy=0;return 0;}
  }
  if(l->accumulator>=l->config.fixed_dt){unsigned skipped=(unsigned)(l->accumulator/l->config.fixed_dt);l->stats.fixed_skipped+=skipped;l->accumulator=fmodf(l->accumulator,l->config.fixed_dt);}
 }
 for(unsigned i=0;i<l->config.behaviors;i++){Behavior *b=l->behaviors+i;FiveBehaviorType *t=l->types+b->type;if(b->live&&b->running&&eligible(l,b)&&t->update){FiveBehaviorContext c=context(l,i);l->stats.callbacks++;t->update(&c,dt);}}
 cleanup(l);int ok=five_logic_sync(l);l->busy=0;return ok;
}
int five_logic_destroy(FiveLogic *l){
 if(!l||l->busy||l->closing)return invalid(l);
 l->closing=1;l->busy=1;l->active=0;
 for(unsigned i=0;i<l->config.behaviors;i++)if(l->behaviors[i].live)l->behaviors[i].removed=1;
 cleanup(l);
 l->count=0;for(unsigned i=0;i<l->config.actors;i++)l->actors[i].live=0;for(unsigned i=0;i<l->config.timers;i++)l->timers[i].live=0;
 unsigned owned=l->owned;void *allocation=owned?((void**)l)[-1]:NULL;l->scope=0;l->busy=0;if(owned)free(allocation);return 1;
}
