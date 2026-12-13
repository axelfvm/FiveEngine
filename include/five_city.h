#ifndef FIVE_CITY_H
#define FIVE_CITY_H
#include "five_systems.h"
#ifdef __cplusplus
extern "C" {
#endif
/* A square page contains pre-grouped opaque geometry, a shared atlas and
 * independent solid volumes. Public handles belong to the caller except for
 * the resources created internally by the streamer. Y is up. */
enum { FIVE_CITY_SLOTS=49, FIVE_CITY_ATLASES=12, FIVE_CITY_SOLIDS=128 };
typedef struct {uint32_t offset,bytes,crc;} FiveCityRange;
typedef struct {
    uint32_t magic,key;
    FiveCityRange levels[3],atlas,solids;
    uint32_t side,buildings,props,trees;
    float floor,top;
    uint32_t crc;
} FiveCityRecord;
typedef struct {
    const char *file;
    unsigned columns,rows;
    FiveVec3 origin;
    float size,near_distance,mid_distance,hysteresis;
    unsigned mesh_budget,texture_budget,upload_bytes;
} FiveCityDesc;
typedef struct {
    unsigned pages,hd,lod,slod,atlases,mesh_bytes,texture_bytes,peak_mesh,peak_texture;
    unsigned pending,reads,swaps,evictions,atlas_loads,atlas_hits,errors,blocked;
    unsigned buildings,props,trees,steps,contacts,ceilings,walls,missing;
} FiveCityStats;
typedef struct {
    FiveCityRange range;
    unsigned side,refs,bytes;
    FiveTexture texture;
    FiveMaterial material;
} FiveCityAtlas;
typedef struct {
    FiveCityRecord record;
    FiveBounds boxes[FIVE_CITY_SOLIDS];
    unsigned key,phase,count,target,level,requested,atlas,bytes,failed;
    FiveBlob blob;
    FiveMesh mesh;
    FiveEntity entity;
} FiveCityPage;
typedef struct {
    FiveWorld *world;
    FiveCityDesc desc;
    FiveCityPage pages[FIVE_CITY_SLOTS];
    FiveCityAtlas atlases[FIVE_CITY_ATLASES];
    FiveCityStats stats;
} FiveCity;
/* Allocate this bounded working set in static storage or on the heap. */
int five_city_init(FiveCity *city,FiveWorld *world,const FiveCityDesc *desc);
void five_city_update(FiveCity *city,FiveVec3 focus);
void five_city_shutdown(FiveCity *city);
/* Floating origin: shifts the page origin. Pages move with five_world_rebase. */
void five_city_rebase(FiveCity *city,FiveVec3 shift);
FiveCityStats five_city_stats(void);
/* A failed step (including missing destination pages) leaves the body intact. */
int five_city_step(FiveCity *city,FiveCharacter *body,FiveVec3 move,float dt,float gravity);
#ifdef __cplusplus
}
#endif
#endif
