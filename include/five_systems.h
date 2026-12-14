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
/* BC mip chain: `levels` consecutive levels in DDS order (row-major blocks),
 * each with sides of at least 16 pixels when levels > 1. Trilinear filtering. */
FiveTexture five_texture_bc_levels(unsigned width,unsigned height,unsigned dxt,const void *blocks,unsigned bytes,unsigned levels);
FiveMesh five_surface_compact(const FiveSurfaceVertex *vertices,unsigned count,const uint16_t *indices,unsigned index_count);
FiveTexture five_texture_rgba(unsigned width,unsigned height,const uint32_t *pixels);
/* Build and runtime information, for menus, logs or a custom HUD.
 * version: build identifier (commit, "-dirty" for uncommitted sources).
 * release: 1 for release builds. core3: 1 when the optional fourth core is
 * active (CapUnlocker plugin). main_pinned: presenting thread on core 0.
 * overlay: debug stamp currently shown. */
typedef struct {const char *version;int release,core3,main_pinned,overlay;} FiveRuntimeInfo;
FiveRuntimeInfo five_runtime_info(void);
/* Small debug stamp in the lower-right corner, drawn over everything:
 * version, build type and core 3 state (FPS stays in telemetry). Builds
 * from tools/build.py embed it pre-rasterized: one texture draw per frame.
 * On by default in debug builds, off in release builds. */
void five_debug_overlay(int enabled);
/* Mipmaps: power-of-two RGBA and PNG textures with sides of at least 8 pixels
 * get a full chain (down to 4 pixels) and trilinear filtering. Enabled by
 * default; the setting applies to textures created afterwards. BC textures
 * keep a single level. */
void five_texture_mipmaps(int enabled);
/* Page-rounded bytes the engine allocates for an RGBA texture of this size
 * under the current setting, for streaming budgets. */
unsigned five_texture_memory(unsigned width,unsigned height);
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
/* Optional LDR post-processing. DIRECT is the default and adds no target.
 * Set modes from load/update, not while drawing. COPY is a diagnostic control. */
typedef enum {FIVE_POST_DIRECT=0,FIVE_POST_COPY=1,FIVE_POST_FXAA=2} FivePostMode;
typedef struct {FivePostMode mode;unsigned copy_frames,fxaa_frames,fallback_frames,errors,scene_wait_us,present_submit_us;} FivePostStats;
int five_post_mode(FivePostMode mode);
/* Registers a separate native-resolution draw after the scene composition.
 * NULL clears it. App code must move HUD drawing out of its scene callback. */
int five_post_overlay(void (*draw)(void *),void *user);
FivePostStats five_post_stats(void);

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
/* Rigid instancing. Builds one GPU mesh with `copies` (1..FIVE_INSTANCE_MAX)
 * replicas of a static surface; copies*vertices and copies*indices must stay
 * within 65535. One draw renders `count` <= copies instances, each placed by
 * an affine FiveBone (row-major 3x4) world transform. Uses the GPU skinning
 * program: per-instance normals use the instance 3x3, exact for rotations and
 * uniform scale. five_draw_submit batches consecutive world objects that
 * share an instanced mesh and material (FIVE_ORDER_STATE groups them). */
enum {FIVE_INSTANCE_MAX=64};
FiveMesh five_instanced_create(const FiveSurfaceVertex *vertices,unsigned count,const uint16_t *indices,unsigned index_count,unsigned copies);
void five_instanced_draw(FiveMesh mesh,FiveMaterial material,const FiveMat4 *view_projection,const FiveBone *transforms,unsigned count);
/* Instanced copy of a rigid surface mesh, created once and cached on the
 * source (destroyed with it). 0 when unsupported (not a rigid surface, fewer
 * than 4 replicas fit, or called while drawing). */
FiveMesh five_mesh_instanced_twin(FiveMesh mesh);
/* Replica capacity of an instanced mesh, 0 for any other mesh or handle. */
unsigned five_mesh_instances(FiveMesh mesh);
/* Moves the grid center used by five_water_draw, e.g. after a rebase. */
int five_water_move(FiveMesh mesh,FiveVec3 center);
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
/* solid_draws: opaque draws using the discard-free program (hidden-surface removal friendly). */
/* prepared_draws: draws whose vertex work was precomputed by jobs.
 * basic_draws: opaque draws using the reduced program (no shadow, local
 * lights or water code). */
typedef struct {unsigned shadow_updates,shadow_draws,skin_draws,water_draws,local_lights,shadow_bytes,errors,solid_draws,prepared_draws,basic_draws;} FiveRenderFeaturesStats;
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
/* Objects per world. Override with -DFIVE_WORLD_CAPACITY=N (1..2047) for the
 * library and every application that shares FiveWorld. */
#ifndef FIVE_WORLD_CAPACITY
#define FIVE_WORLD_CAPACITY 1024
#endif
typedef uint32_t FiveEntity;
/* Automatic LOD: lod_meshes[k] replaces mesh from lod_ranges[k] metres
 * (increasing; zero entries unused). The draw list records the chosen mesh;
 * shadows keep the base mesh. lod_distance remains the maximum draw range. */
enum {FIVE_LOD_LEVELS=3};
typedef struct {FiveMat4 transform;FiveMesh mesh;FiveMaterial material;FiveBounds bounds;float lod_distance;unsigned generation,live,transparent,no_shadow;const FiveBone *pose;unsigned bone_count;
    FiveMesh lod_meshes[FIVE_LOD_LEVELS];float lod_ranges[FIVE_LOD_LEVELS];} FiveObject;
/* DISTANCE: opaque near-first. STATE: opaque grouped by material, then mesh,
 * then distance, reducing GPU state changes on tile-based hardware.
 * Transparent objects are always drawn last, far-first. */
typedef enum {FIVE_ORDER_DISTANCE=0,FIVE_ORDER_STATE=1} FiveDrawOrder;
typedef struct FiveWorldTag {FiveObject objects[FIVE_WORLD_CAPACITY];unsigned order;} FiveWorld;
void five_world_init(FiveWorld *world);
FiveEntity five_world_add(FiveWorld *world,const FiveObject *object);
int five_world_remove(FiveWorld *world,FiveEntity entity);
FiveObject *five_world_get(FiveWorld *world,FiveEntity entity);
int five_world_set_order(FiveWorld *world,FiveDrawOrder order);
/* Automatic instancing. Outside draw (load/update): every rigid mesh (base or
 * LOD) used by at least min_objects live objects without pose is replaced in
 * those objects by its instanced twin, so five_draw_submit batches them.
 * Returns the number of mesh references replaced. Call again after adding
 * objects; already-instanced meshes are left as they are. */
unsigned five_world_auto_instance(FiveWorld *world,unsigned min_objects);
/* Floating origin. Positions stay small floats around the camera; the
 * accumulated absolute offset is kept in double precision. */
typedef struct {double x,y,z;float threshold,snap;} FiveOrigin;
/* threshold: distance from the local origin that triggers a shift.
 * snap: shift granularity; a power of two keeps the subtraction exact. */
int five_origin_init(FiveOrigin *origin,float threshold,float snap);
/* Returns 1 and writes a nonzero shift when focus left the threshold. Apply
 * the same shift with five_world_rebase and each streamer's rebase, and
 * subtract it from caller-owned positions (camera, bodies, lights). */
int five_origin_update(FiveOrigin *origin,FiveVec3 focus,FiveVec3 *shift);
FiveVec3 five_origin_local(const FiveOrigin *origin,double x,double y,double z);
void five_origin_absolute(const FiveOrigin *origin,FiveVec3 local,double out[3]);
/* Subtracts shift from every live object translation. Returns moved objects.
 * Call outside draw and outside a draw-worker job. */
unsigned five_world_rebase(FiveWorld *world,FiveVec3 shift);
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
    FiveMesh meshes[FIVE_WORLD_CAPACITY]; /* mesh chosen by automatic LOD */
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
typedef struct {FiveWorld *world;const FiveCellDesc *cells;unsigned count,gpu_budget,gpu_used;FiveCellState state[FIVE_CELL_CAPACITY];FiveVec3 offset;} FiveWorldStream;
int five_world_stream_init(FiveWorldStream *stream,FiveWorld *world,const FiveCellDesc *cells,unsigned count,unsigned gpu_budget);
void five_world_stream_update(FiveWorldStream *stream,FiveVec3 eye,unsigned uploads_per_update);
void five_world_stream_shutdown(FiveWorldStream *stream);
/* Floating origin: cell centers and new objects are shifted by the accumulated
 * offset. Loaded objects move with five_world_rebase. */
void five_world_stream_rebase(FiveWorldStream *stream,FiveVec3 shift);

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
