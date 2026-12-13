#ifndef FIVE_TERRAIN_H
#define FIVE_TERRAIN_H
#include "five_systems.h"
#ifdef __cplusplus
extern "C" {
#endif

/* Row-major XZ grid. All descriptors and coarse handles are borrowed.
 * Every streamed range contains F5M1 followed by square RGBA8 pixels.
 * Each F5M1 must end on a 4-byte boundary. */
typedef struct {
    uint32_t offset,mesh_bytes,side,crc;
} FiveTerrainRange;
typedef struct {
    FiveMesh coarse;
    FiveMaterial material;
    FiveBounds bounds;
    FiveTerrainRange levels[2]; /* HD, LOD. Coarse is the permanent SLOD. */
    const float *heights; /* (subdivisions+1)^2, same local origin as mesh */
} FiveTerrainTile;
typedef struct {
    const char *file;
    const FiveTerrainTile *tiles;
    unsigned columns,rows,subdivisions;
    FiveVec3 origin;
    float size,near_distance,mid_distance,hysteresis;
    unsigned mesh_budget,texture_budget,upload_bytes;
} FiveTerrainDesc;
typedef struct {
    unsigned hd,lod,coarse,pending,mesh_bytes,texture_bytes;
    unsigned changes,loads,evictions,blocked,errors,gaps,queries,misses;
} FiveTerrainStats;
enum {FIVE_TERRAIN_SIDE=7, FIVE_TERRAIN_SLOTS=49};
typedef struct {
    FiveEntity entity;
    unsigned key,level,target,failed;
    FiveBlob blob;
    FiveMesh mesh,staged;
    FiveTexture texture;
    FiveMaterial material;
    unsigned mesh_bytes,texture_bytes,staged_bytes;
} FiveTerrainSlot;
typedef struct {
    FiveWorld *world;
    FiveTerrainDesc desc;
    FiveTerrainSlot slots[FIVE_TERRAIN_SLOTS];
    FiveTerrainStats stats;
} FiveTerrain;
/* Initialize once on a fresh object. Call update before drawing, on the
 * presenting thread. Shutdown before the world, streamer and coarse handles. */
int five_terrain_init(FiveTerrain *t,FiveWorld *w,const FiveTerrainDesc *desc);
void five_terrain_update(FiveTerrain *t,FiveVec3 eye);
void five_terrain_shutdown(FiveTerrain *t);
/* Floating origin: shifts the grid origin. Tiles move with five_world_rebase. */
void five_terrain_rebase(FiveTerrain *t,FiveVec3 shift);
int five_terrain_ground(FiveTerrain *t,float x,float z,float *height,FiveVec3 *normal);
int five_terrain_step(FiveTerrain *t,FiveCharacter *body,FiveVec3 move,float dt,float gravity,float step);
FiveTerrainStats five_terrain_stats(void);
#ifdef __cplusplus
}
#endif
#endif
