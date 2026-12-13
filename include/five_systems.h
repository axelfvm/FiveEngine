#ifndef FIVE_SYSTEMS_H
#define FIVE_SYSTEMS_H
#include "five.h"
#ifdef __cplusplus
extern "C" {
#endif
/* An asynchronous CPU blob is published only after the complete read. */
typedef uint32_t FiveBlob;
typedef enum {FIVE_STREAM_INVALID,FIVE_STREAM_QUEUED,FIVE_STREAM_READING,FIVE_STREAM_READY,FIVE_STREAM_FAILED} FiveStreamState;
typedef struct {unsigned budget_bytes,used_bytes,reads,errors,evictions,pending;} FiveStreamStats;
int five_stream_start(unsigned budget_bytes);
void five_stream_shutdown(void);
FiveBlob five_stream_request(const char *name,uint32_t offset,unsigned bytes);
FiveBlob five_stream_request_checked(const char *name,uint32_t offset,unsigned bytes,uint32_t crc32);
int five_stream_running(void);
FiveStreamState five_stream_state(FiveBlob blob);
const void *five_stream_data(FiveBlob blob,unsigned *size);
void five_stream_release(FiveBlob blob);
/* Release this reference and discard an unshared queued or stale range. */
void five_stream_discard(FiveBlob blob);
FiveStreamStats five_stream_stats(void);
/* Clip resources are immutable copies; playback commands are nonblocking. */
typedef uint32_t FiveSound;
int five_audio_start(void);
int five_audio_running(void);
void five_audio_shutdown(void);
FiveSound five_sound_create(const int16_t *samples,unsigned frames,unsigned channels);
FiveSound five_sound_load_wav(const char *name);
void five_sound_destroy(FiveSound sound);
int five_sound_play(FiveSound sound,float gain,float pan,int loop);
typedef uint32_t FiveVoiceToken;
FiveVoiceToken five_sound_play_instance(FiveSound sound,float gain,float pan,int loop);
int five_sound_stop_instance(FiveVoiceToken voice);
int five_sound_stop(FiveSound sound);
typedef struct {unsigned active_voices,dropped_commands,underruns;uint64_t mixed_frames;} FiveAudioStats;
FiveAudioStats five_audio_stats(void);

typedef struct {float x,y,z,nx,ny,nz,u,v;} FiveSurfaceVertex;
typedef uint32_t FiveMaterial;
typedef struct {
    FiveTexture texture; /* Zero selects the built-in white texture. */
    float tint[4],emission,alpha_cutoff;
    int transparent,double_sided;
} FiveMaterialDesc;
typedef struct {FiveVec3 direction;float ambient[3],color[3];} FiveLighting;
/* Opaque BC1/2/3 (DDS DXT1/3/5), row-major blocks and power-of-two dimensions. */
FiveTexture five_texture_bc(unsigned width,unsigned height,unsigned dxt,const void *blocks,unsigned bytes);
FiveMesh five_surface_compact(const FiveSurfaceVertex *vertices,unsigned count,const uint16_t *indices,unsigned index_count);
FiveTexture five_texture_rgba(unsigned width,unsigned height,const uint32_t *pixels);
FiveTexture five_texture_from_memory(const void *png,size_t bytes);
FiveMaterial five_material_create(const FiveMaterialDesc *description);
void five_material_destroy(FiveMaterial material);
FiveMesh five_surface_create(const FiveSurfaceVertex *vertices,unsigned count,const uint16_t *indices,unsigned index_count);
/* Build a single rigid surface from compatible opaque parts, once at load.
 * One material, visibility region and LOD per batch. Inputs remain caller-owned.
 * Supply affine transforms with positive determinant. Returns 0 on overflow. */
typedef struct {
    const FiveSurfaceVertex *vertices;
    unsigned vertex_count;
    const uint16_t *indices;
    unsigned index_count;
    FiveMat4 transform;
} FiveStaticPart;
FiveMesh five_static_batch_create(const FiveStaticPart *parts,unsigned count);
FiveMesh five_surface_from_memory(const void *data,size_t bytes);
FiveMesh five_surface_load(const char *name);
/* Draw a contiguous subset of a rigid triangle list. Units are triangles. */
void five_surface_draw_range(FiveMesh mesh,FiveMaterial material,const FiveMat4 *model,
                             const FiveMat4 *vp,unsigned first,unsigned triangles);
/* Static opaque LDR surfaces, texture only or fixed daylight. No material tint. */
typedef enum { FIVE_FAST=1, FIVE_LAMBERT=2 } FiveOpaqueStyle;
int five_opaque_prepare(void);
void five_opaque_draw(FiveMesh mesh,FiveMaterial material,const FiveMat4 *model,const FiveMat4 *vp,FiveOpaqueStyle style);
void five_surface_draw(FiveMesh mesh,FiveMaterial material,const FiveMat4 *model,const FiveMat4 *view_projection);
int five_lighting_set(const FiveLighting *lighting);
/* Bounded forward lights. direction=(0,0,0) selects a point light; otherwise
 * cone_cos in [-1,1) selects a spot. All positions are world-space. */
typedef struct {FiveVec3 position,direction;float color[3],radius,intensity,cone_cos;} FiveLocalLight;
int five_local_lights_set(const FiveLocalLight *lights,unsigned count);
typedef struct {FiveSurfaceVertex vertex;float weight[4];uint8_t joint[4];} FiveGpuSkinVertex;
int five_skin_surface(const FiveGpuSkinVertex *vertices,unsigned count,const FiveBone *pose,unsigned bones,FiveSurfaceVertex *out);
FiveMesh five_skin_mesh_create(const FiveGpuSkinVertex *vertices,unsigned count,const uint16_t *indices,unsigned index_count,unsigned bones);
void five_skin_mesh_draw(FiveMesh mesh,FiveMaterial material,const FiveMat4 *model,const FiveMat4 *view_projection,const FiveBone *pose,unsigned bones);
typedef struct {float direction_x,direction_z,amplitude,wavelength,speed,phase;} FiveWave;
typedef struct {FiveVec3 center;float width,depth;unsigned columns,rows,wave_count;FiveWave waves[4];} FiveWaterConfig;
int five_water_sample(const FiveWaterConfig *config,float seconds,float x,float z,float *height,FiveVec3 *normal);
FiveMesh five_water_create(const FiveWaterConfig *config);
void five_water_draw(FiveMesh mesh,FiveMaterial material,const FiveMat4 *view_projection,float seconds);
typedef struct {float hour;FiveLighting lighting;float fog[3],fog_density,wind_x,wind_z,rain,temperature,exposure_bias;} FiveClimateKey;
typedef struct {FiveClimateKey from,to,current;float elapsed,duration;} FiveClimateTransition;
int five_climate_sample(const FiveClimateKey *keys,unsigned count,float hour,FiveClimateKey *out);
int five_climate_blend(const FiveClimateKey *a,const FiveClimateKey *b,float weight,FiveClimateKey *out);
int five_climate_transition(FiveClimateTransition *state,const FiveClimateKey *target,float seconds);
int five_climate_step(FiveClimateTransition *state,float dt);
int five_climate_apply(const FiveClimateKey *climate,FiveVec3 eye);
typedef struct {unsigned size,update_hz,max_casters,pcf;float bias,strength;} FiveShadowConfig;
struct FiveWorldTag;
int five_shadow_configure(const FiveShadowConfig *config); /* NULL disables. */
/* Borrowed world/poses must remain alive until detached or shutdown. */
int five_shadow_scene(const struct FiveWorldTag *world,const FiveMat4 *light_view_projection);
typedef struct {unsigned shadow_updates,shadow_draws,skin_draws,water_draws,local_lights,shadow_bytes,errors;} FiveRenderFeaturesStats;
FiveRenderFeaturesStats five_render_features_stats(void);

typedef struct {
    unsigned width,height,meter_hz;
    float minimum_ev,maximum_ev,exposure_bias,adaptation_speed;
    float curve[3],dark[7],bright[7],dark_at,bright_at;
} FiveHdrConfig;
FiveHdrConfig five_hdr_defaults(void);
int five_hdr_configure(const FiveHdrConfig *config); /* NULL disables HDR. */
void five_hdr_camera_cut(void);
typedef struct {unsigned enabled,ready,frames,errors,meter_updates;} FiveHdrStats;
FiveHdrStats five_hdr_stats(void);
/* Optional read-only HTTP telemetry and asynchronous JSONL logging. */
int five_debug_start(unsigned port,const char *log_directory);
void five_debug_shutdown(void);

/* Scene instances are caller-owned and bounded; zero ids are invalid. */
enum {FIVE_WORLD_CAPACITY=256};
typedef uint32_t FiveEntity;
typedef struct {FiveMat4 transform;FiveMesh mesh;FiveMaterial material;FiveBounds bounds;float lod_distance;unsigned generation,live,transparent,no_shadow;const FiveBone *pose;unsigned bone_count;} FiveObject;
typedef struct FiveWorldTag {FiveObject objects[FIVE_WORLD_CAPACITY];} FiveWorld;
void five_world_init(FiveWorld *world);
FiveEntity five_world_add(FiveWorld *world,const FiveObject *object);
int five_world_remove(FiveWorld *world,FiveEntity entity);
FiveObject *five_world_get(FiveWorld *world,FiveEntity entity);
/* Occluders must be entirely inside solid opaque geometry in world space.
 * The camera must be perspective. Do not mutate the world or blockers
 * between begin and submit. One outstanding job per worker. */
typedef struct {
    const FiveWorld *world;
    FiveMat4 vp;
    FiveVec3 eye;
    const FiveBounds *blockers;
    unsigned blocker_count;
    unsigned order[FIVE_WORLD_CAPACITY],count,occluded;
    float distance[FIVE_WORLD_CAPACITY];
} FiveDrawList;
typedef struct FiveDrawWorker FiveDrawWorker;
int five_draw_prepare(FiveDrawList *list,const FiveWorld *world,const FiveMat4 *vp,FiveVec3 eye,
                      const FiveBounds *blockers,unsigned count);
void five_draw_submit(const FiveDrawList *list);
FiveDrawWorker *five_draw_worker_create(void);
int five_draw_worker_begin(FiveDrawWorker *worker,const FiveWorld *world,const FiveMat4 *vp,FiveVec3 eye,
                           const FiveBounds *blockers,unsigned count);
const FiveDrawList *five_draw_worker_finish(FiveDrawWorker *worker);
void five_draw_worker_destroy(FiveDrawWorker *worker);
void five_world_draw(FiveWorld *world,const FiveMat4 *view_projection,FiveVec3 eye);
/* Distance-driven mesh cells. Descriptions/world must outlive the streamer.
 * Call update on the presenting thread, outside draw. Hysteresis avoids churn. */
enum {FIVE_CELL_CAPACITY=32};
typedef struct {const char *name;uint32_t offset;unsigned bytes;FiveVec3 center;float load_distance,unload_distance;FiveObject object;} FiveCellDesc;
typedef struct {FiveBlob blob;FiveMesh mesh;FiveEntity entity;unsigned gpu_bytes,failed;} FiveCellState;
typedef struct {FiveWorld *world;const FiveCellDesc *cells;unsigned count,gpu_budget,gpu_used;FiveCellState state[FIVE_CELL_CAPACITY];} FiveWorldStream;
int five_world_stream_init(FiveWorldStream *stream,FiveWorld *world,const FiveCellDesc *cells,unsigned count,unsigned gpu_budget);
void five_world_stream_update(FiveWorldStream *stream,FiveVec3 eye,unsigned uploads_per_update);
void five_world_stream_shutdown(FiveWorldStream *stream);

/* Reusable, deterministic CPU helpers. No resource allocation per update. */
typedef struct {FiveVec3 position,velocity;float radius,height;int grounded;} FiveCharacter;
int five_character_step(FiveCharacter *body,const FiveBounds *obstacles,unsigned count,FiveVec3 displacement,float dt,float gravity);
typedef struct {FiveVec3 position,velocity;float life,size;uint32_t color;} FiveParticle;
unsigned five_particles_step(FiveParticle *particles,unsigned count,float dt,FiveVec3 acceleration);
int five_clip_sample(const FiveBone *frames,unsigned frame_count,unsigned bones,float seconds,float fps,int loop,FiveBone *pose);
/* Bounds visibility and LOD helpers accept caller-authored values. */
int five_bounds_visible(FiveBounds bounds,const FiveMat4 *clip);
unsigned five_lod_select(float distance,const float *thresholds,unsigned count,unsigned resident_mask);
/* Directed graph navigation; scratch is caller-owned, maximum 256 nodes. */
typedef struct {FiveVec3 position;unsigned first,count;} FiveNavNode;
typedef struct {unsigned destination;float cost;} FiveNavEdge;
typedef struct {float cost[256];uint16_t parent[256];unsigned char closed[256];} FiveNavScratch;
unsigned five_nav_path(const FiveNavNode *nodes,unsigned count,const FiveNavEdge *edges,unsigned edge_count,unsigned from,unsigned to,FiveNavScratch *scratch,uint16_t *path,unsigned capacity);
#ifdef __cplusplus
}
#endif
#endif
