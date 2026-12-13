#ifndef FIVE_BUNDLE_H
#define FIVE_BUNDLE_H
#include "five_city.h"
#ifdef __cplusplus
extern "C" {
#endif
/* Borrowed immutable manifest and caller-owned token arena. Keep both alive
 * until the last lookup. No background reads, allocations or activation. */
typedef struct { unsigned start,end,next; } FiveBundleToken;
typedef struct {
    const char *json;
    FiveBundleToken *tokens;
    unsigned count,capacity,files,tasks,ready;
} FiveBundle;
typedef enum { FIVE_BUNDLE_PLAY, FIVE_BUNDLE_INSPECT } FiveBundleMode;
typedef struct { char name[73]; unsigned bytes; char kind[24]; } FiveBundleFile;
typedef struct { FiveBundleFile file; FiveCityDesc desc; } FiveBundleCity;
int five_bundle_open(FiveBundle *out,const char *json,size_t bytes,const char *format,
                     FiveBundleMode mode,FiveBundleToken *arena,unsigned capacity);
int five_bundle_file(const FiveBundle *b,const char *task,const char *role,FiveBundleFile *out);
int five_bundle_verify(const FiveBundleFile *file,const void *data,size_t bytes);
/* Fill distances and budgets before five_city_init. Do not move or release
 * this object while the city borrows its filename. */
int five_bundle_city(const FiveBundle *b,const char *task,FiveBundleCity *out);
int five_bundle_pcm(const FiveBundleFile *file,const void *data,size_t bytes,
                    const int16_t **pcm,unsigned *frames,unsigned *channels);
int five_bundle_water(const FiveBundleFile *file,const void *data,size_t bytes,FiveWaterConfig *out);
int five_bundle_lights(const FiveBundleFile *file,const void *data,size_t bytes,FiveLocalLight out[4],unsigned *count);
/* Validate the component envelope and all unique payload spans. The typed
 * object is borrowed JSON, not an instantiated actor or scene. */
/* Keep both file bytes and scratch tokens unchanged until decoding ends. */
typedef struct {
    const char *object;
    unsigned object_bytes,spans;
    FiveBundle footer;
    const unsigned char *payload;
    unsigned root;
    const FiveBundleFile *external;
    struct FiveBundleStreamTag *owner;
} FiveBundleComponent;
/* Reader returns nonzero only on exact reads. Keep file, footer and tokens alive. */
typedef int (*FiveBundleReadAt)(void *source,unsigned offset,void *dst,unsigned bytes);
int five_bundle_index(const FiveBundleFile *file,FiveBundleReadAt read_at,void *source,
                      void *footer,unsigned footer_capacity,FiveBundleToken *tokens,
                      unsigned token_capacity,FiveBundleComponent *out);
int five_bundle_index_load(const FiveBundleFile *file,void *footer,unsigned footer_capacity,
                           FiveBundleToken *tokens,unsigned token_capacity,FiveBundleComponent *out);
typedef struct { FiveVec3 p[3]; unsigned face,material; } FiveBundleTriangle;
typedef struct {
    FiveBundleTriangle *triangles;
    unsigned capacity,count;
    FiveBounds *boxes;
    unsigned box_capacity,box_count;
} FiveBundleCollision;
int five_bundle_collision(const FiveBundleComponent *c,unsigned cell,FiveBundleCollision *out);
int five_bundle_support(const FiveBundleCollision *page,float x,float z,float ceiling,
                        float *height,unsigned *face,unsigned *material);
typedef struct {
    FiveSurfaceVertex *vertices;
    uint16_t *indices;
    unsigned capacity;
    uint32_t *pixels;
    unsigned pixel_capacity;
} FiveBundleWorkspace;
typedef struct { FiveTexture handle; unsigned token,refs,bytes,stamp; } FiveBundleTexture;
typedef struct {
    FiveMesh mesh; FiveTexture texture; FiveMaterial material; FiveBounds bounds;
    FiveBundleTexture *shared;
} FiveBundleSurface;
/* Only opaque, single-diffuse surface packets. Caller supplies empty handles
 * and releases them outside drawing after the last use. */
int five_bundle_surface(const FiveBundleComponent *c,unsigned cell,unsigned tier,unsigned packet,
                        const FiveBundleWorkspace *work,FiveBundleSurface *out);
void five_bundle_surface_release(FiveBundleSurface *surface);
int five_bundle_component(const FiveBundleFile *file,const void *data,size_t bytes,
                          FiveBundleToken *scratch,unsigned capacity,FiveBundleComponent *out);
/* Rolling window of resident components. All buffers are caller-owned.
 * Initialize stream storage to zero. Keep the component and its tokens alive. */
enum { FIVE_BUNDLE_PARTS=16 };
typedef struct { unsigned packets,collision; } FiveBundleCellIndex;
typedef struct {
    FiveVec3 origin;
    float size,near_distance,mid_distance,far_distance,hysteresis;
    unsigned columns,rows;
    FiveBundleWorkspace work;
    FiveBundleTriangle *triangles;
    FiveBounds *boxes;
    unsigned triangles_per_slot,boxes_per_slot,triangle_capacity,box_capacity;
    unsigned texture_budget; /* bytes, zero selects 8 MiB */
    FiveBundleCellIndex *index; /* optional, columns * rows entries */
    unsigned index_capacity;
    unsigned compact_vertices,native_bc;
    /* Positive thresholds enable projected cell size in pixels. */
    float hd_pixels,lod_pixels,pixel_margin;
} FiveBundleGrid;
typedef struct {
    FiveBundleCollision collision;
    FiveBundleSurface surfaces[FIVE_BUNDLE_PARTS];
    FiveEntity entities[FIVE_BUNDLE_PARTS];
    unsigned key,live,initialized,counts[3],mask,tier,target,failed,count;
} FiveBundleSlot;
enum { FIVE_BUNDLE_READS=16, FIVE_BUNDLE_TEXTURES=96 };
typedef struct { FiveBlob blob; unsigned offset,bytes,verified; } FiveBundleRead;
typedef struct FiveBundleStreamTag {
    FiveWorld *world;
    FiveBundleComponent view;
    FiveVec3 eye;
    float focal_pixels;
    unsigned compressed_uploads;
    FiveBundleRead reads[FIVE_BUNDLE_READS];
    unsigned read_count,pending,io_error,requests,requested_bytes,cancelled;
    FiveBlob predicted[4];
    unsigned predicted_count,predicted_cell,prefetch_requests;
    FiveBundleTexture textures[FIVE_BUNDLE_TEXTURES];
    unsigned texture_bytes,texture_hits,texture_uploads,texture_evictions,stamp;
    const FiveBundleComponent *scene;
    FiveBundleGrid grid;
    FiveBundleSlot slots[FIVE_CITY_SLOTS];
    FiveBundleSurface staged[FIVE_BUNDLE_PARTS];
    unsigned side,building,built,loads,swaps,evictions,errors,skipped;
} FiveBundleStream;
/* Allocate (2*ceil(far_distance/size)+1)^2 slices of each collision buffer.
 * The update performs at most one packet upload per call, outside drawing. */
int five_bundle_stream_init(FiveBundleStream *s,FiveWorld *world,const FiveBundleComponent *scene,
                            const FiveBundleGrid *grid);
int five_bundle_stream_camera(FiveBundleStream *s,FiveVec3 eye,float fov_y,unsigned viewport_height);
int five_bundle_stream_update(FiveBundleStream *s,FiveVec3 focus);
/* Optional velocity in world units per second. Call after update.
 * A zero horizon drops speculative requests. */
unsigned five_bundle_stream_predict(FiveBundleStream *s,FiveVec3 focus,FiveVec3 velocity,float seconds);
int five_bundle_stream_support(const FiveBundleStream *s,float x,float z,float ceiling,
                               float *height,unsigned *face,unsigned *material);
void five_bundle_stream_retry(FiveBundleStream *s);
void five_bundle_stream_shutdown(FiveBundleStream *s);
/* Floating origin: shifts the grid origin and camera. Parts move with five_world_rebase. */
void five_bundle_stream_rebase(FiveBundleStream *s,FiveVec3 shift);
/* Vita only. Synchronous, for use outside the draw loop. */
int five_bundle_read(const FiveBundleFile *file,void *buffer,size_t capacity);
int five_bundle_load(FiveBundle *out,char *buffer,size_t bytes,const char *format,
                     FiveBundleMode mode,FiveBundleToken *arena,unsigned capacity);
#ifdef __cplusplus
}
#endif
#endif
