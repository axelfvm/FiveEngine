#ifndef FIVE_BEHAVIOR_H
#define FIVE_BEHAVIOR_H
#include "five.h"
#ifdef __cplusplus
extern "C" {
#endif
typedef uint64_t FiveActor;
typedef uint64_t FiveBehavior;
typedef uint64_t FiveTimer;
typedef struct FiveLogic FiveLogic;
enum {FIVE_LOGIC_ACTORS=256,FIVE_LOGIC_BEHAVIORS=256,FIVE_LOGIC_EVENTS=128,FIVE_LOGIC_TIMERS=64,FIVE_LOGIC_TYPES=32,FIVE_BEHAVIOR_STATE_BYTES=128,FIVE_BEHAVIOR_PARAM_BYTES=64,FIVE_BEHAVIOR_LISTENERS=4};
#define FIVE_EVENT_ANY UINT32_MAX
typedef union {uint32_t words[4];float values[4];unsigned char bytes[16];} FiveEventData;
typedef struct {uint32_t type;FiveActor source,target;FiveEventData data;} FiveEvent;
typedef struct {uint32_t id,tags;FiveActor parent;FiveMat4 local,world;void *user;unsigned enabled,effective_enabled;} FiveActorData;
typedef struct {
 FiveLogic *logic;FiveActor actor;FiveBehavior behavior;void *state;const void *params;unsigned param_bytes;
 const uint32_t *events;unsigned event_count;void *user,*owner;
} FiveBehaviorContext;
typedef struct {
 uint32_t id;unsigned state_bytes,param_bytes;void *user;
 int (*create)(FiveBehaviorContext *context);
 void (*start)(FiveBehaviorContext *context);
 void (*enable)(FiveBehaviorContext *context);
 void (*disable)(FiveBehaviorContext *context);
 void (*update)(FiveBehaviorContext *context,float dt);
 void (*fixed)(FiveBehaviorContext *context,float dt);
 void (*event)(FiveBehaviorContext *context,const FiveEvent *event);
 void (*destroy)(FiveBehaviorContext *context);
} FiveBehaviorType;
typedef struct {unsigned actors,behaviors,events,timers,event_budget,max_fixed_steps;float fixed_dt;void *owner;} FiveLogicConfig;
typedef struct {unsigned actors,behaviors,timers,queued,events_sent,events_delivered,events_dropped,events_discarded,callbacks,fixed_steps,fixed_skipped,init_failures,invalid_calls;uint64_t ticks;} FiveLogicStats;
FiveLogicConfig five_logic_defaults(void);
size_t five_logic_bytes(void);
FiveLogic *five_logic_init(void *memory,size_t bytes,const FiveLogicConfig *config);
FiveLogic *five_logic_create(const FiveLogicConfig *config);
int five_logic_destroy(FiveLogic *logic);
int five_logic_busy(const FiveLogic *logic);
int five_logic_set_active(FiveLogic *logic,int active);
int five_logic_register(FiveLogic *logic,const FiveBehaviorType *type);
int five_logic_register_builtins(FiveLogic *logic);
int five_logic_prepare(FiveLogic *logic); /* Constructors only; no gameplay update. */
int five_logic_tick(FiveLogic *logic,float dt);
int five_logic_sync(FiveLogic *logic);
uint32_t five_logic_revision(const FiveLogic *logic);
FiveLogicStats five_logic_stats(const FiveLogic *logic);
FiveActor five_actor_create(FiveLogic *logic,const FiveActorData *description);
const FiveActorData *five_actor_get(const FiveLogic *logic,FiveActor actor);
FiveActor five_actor_find(const FiveLogic *logic,uint32_t id);
int five_actor_destroy(FiveLogic *logic,FiveActor actor); /* Cascades to descendants. */
int five_actor_set_transform(FiveLogic *logic,FiveActor actor,const FiveMat4 *local);
int five_actor_set_parent(FiveLogic *logic,FiveActor actor,FiveActor parent);
int five_actor_set_enabled(FiveLogic *logic,FiveActor actor,int enabled);
int five_actor_set_tags(FiveLogic *logic,FiveActor actor,uint32_t tags);
FiveBehavior five_behavior_attach(FiveLogic *logic,FiveActor actor,uint32_t type,const void *params,unsigned bytes);
int five_behavior_remove(FiveLogic *logic,FiveBehavior behavior);
int five_behavior_set_enabled(FiveLogic *logic,FiveBehavior behavior,int enabled);
int five_behavior_listen(FiveLogic *logic,FiveBehavior behavior,uint32_t event_type);
int five_behavior_unlisten(FiveLogic *logic,FiveBehavior behavior,uint32_t event_type);
int five_event_post(FiveLogic *logic,const FiveEvent *event);
FiveTimer five_timer_start(FiveLogic *logic,FiveActor owner,const FiveEvent *event,float delay,float interval);
int five_timer_cancel(FiveLogic *logic,FiveTimer timer);
#ifdef __cplusplus
}
#endif
#endif
