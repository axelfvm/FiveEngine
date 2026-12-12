#ifndef FIVE_PROJECT_H
#define FIVE_PROJECT_H
#include "five_systems.h"
#include "five_behavior.h"
#ifdef __cplusplus
extern "C" {
#endif
enum {FIVE_PROJECT_ASSETS=128,FIVE_PROJECT_SCENES=32,FIVE_SCENE_MATERIALS=64,FIVE_SCENE_NODES=256,FIVE_SCENE_AUDIO=32};
enum {FIVE_ASSET_MESH=1,FIVE_ASSET_PNG=2,FIVE_ASSET_PCM=3};
/* Versioned little-endian wire records, without pointers or platform handles. */
typedef struct {uint32_t id,type,bytes,crc,gpu_bytes,width,height,alias_id;char path[96];} FiveAssetRecord;
typedef struct {uint32_t id,bytes,crc,reserved;char path[96];} FiveSceneRecord;
typedef struct {uint32_t id,texture_id,flags,reserved;float tint[4],emission,alpha_cutoff;uint32_t padding[6];} FiveSceneMaterial;
typedef struct {uint32_t id,parent,mesh_id,material_id,flags,reserved[3];FiveMat4 local;FiveBounds bounds;float lod_distance;uint32_t padding;FiveBounds collider;uint32_t collision_reserved[2];} FiveSceneNode;
typedef struct {uint32_t asset_id,flags;float gain,pan;uint32_t padding[4];} FiveSceneAudio;
typedef struct {uint32_t node,type,flags,param_count;float params[8];uint32_t events[4];} FiveSceneBehavior;
typedef struct {FiveVec3 eye,target,up;float fov,near_z,far_z;} FiveSceneCamera;
typedef struct {FiveSceneCamera camera;FiveClimateKey climate;FiveLocalLight lights[4];uint32_t light_count;} FiveSceneSettings;
typedef struct {
 uint32_t asset_count,scene_count,default_scene,stream_budget,mesh_budget,texture_budget,audio_budget,fps;
 FiveAssetRecord assets[FIVE_PROJECT_ASSETS];FiveSceneRecord scenes[FIVE_PROJECT_SCENES];
} FiveProjectDescription;
typedef struct {uint32_t node_count,material_count,audio_count,behavior_count;FiveSceneSettings settings;FiveSceneMaterial materials[FIVE_SCENE_MATERIALS];FiveSceneNode nodes[FIVE_SCENE_NODES];FiveSceneAudio audio[FIVE_SCENE_AUDIO];FiveSceneBehavior behaviors[256];} FiveSceneDescription;
/* Pure CPU validators; output belongs to the caller. Zero means invalid. */
int five_project_decode(const void *data,size_t bytes,FiveProjectDescription *out);
int five_scene_decode(const void *data,size_t bytes,const FiveProjectDescription *project,FiveSceneDescription *out);
uint32_t five_content_id(const char *name);
typedef struct FiveProject FiveProject;
typedef struct FiveScene FiveScene;
typedef enum {FIVE_SCENE_LOADING=1,FIVE_SCENE_READY=2,FIVE_SCENE_FAILED=3} FiveSceneState;
typedef enum {FIVE_CONTENT_OK,FIVE_CONTENT_FORMAT,FIVE_CONTENT_REFERENCE,FIVE_CONTENT_IO,FIVE_CONTENT_BUDGET,FIVE_CONTENT_RESOURCE} FiveContentError;
typedef struct {unsigned projects,scenes,loading,ready,errors,mesh_bytes,texture_bytes,audio_bytes,last_error,actors,behaviors,timers,event_queue,events_delivered,event_drops,behavior_calls,behavior_failures,colliders;} FiveContentStats;
FiveProject *five_project_open(const char *name);
int five_project_close(FiveProject *project); /* Refuses while scenes still exist. */
const FiveProjectDescription *five_project_description(const FiveProject *project);
int five_project_register_behavior(FiveProject *project,const FiveBehaviorType *type);
int five_project_register_builtins(FiveProject *project);
FiveScene *five_scene_begin(FiveProject *project,uint32_t scene_id); /* Zero selects default. */
void five_scene_update(FiveScene *scene,unsigned promotions,unsigned upload_bytes);
FiveSceneState five_scene_state(const FiveScene *scene);
FiveContentError five_scene_error(const FiveScene *scene);
FiveWorld *five_scene_world(FiveScene *scene); /* Only READY scenes expose their world. */
const FiveSceneCamera *five_scene_camera(const FiveScene *scene);
const FiveSceneSettings *five_scene_settings(const FiveScene *scene);
const FiveBounds *five_scene_colliders(const FiveScene *scene,unsigned *count);
int five_scene_activate(FiveScene *scene); /* Explicit environment and autoplay activation. */
void five_scene_deactivate(FiveScene *scene); /* Stop only this scene's autoplay voices. */
void five_scene_draw(FiveScene *scene,float aspect);
FiveEntity five_scene_entity(const FiveScene *scene,uint32_t node_id);
uint32_t five_scene_asset(const FiveScene *scene,uint32_t asset_id,unsigned type); /* Borrowed, do not destroy. */
FiveMaterial five_scene_material(const FiveScene *scene,uint32_t material_id);
int five_scene_set_transform(FiveScene *scene,uint32_t node_id,const FiveMat4 *local);
FiveLogic *five_scene_logic(FiveScene *scene);
FiveActor five_scene_actor(const FiveScene *scene,uint32_t node_id);
int five_scene_tick(FiveScene *scene,float dt);
void five_scene_unload(FiveScene *scene);
FiveContentStats five_content_stats(void);
#ifdef __cplusplus
}
#endif
#endif
