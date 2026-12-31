
#ifndef ___LEVELLOAD_H
#define ___LEVELLOAD_H

#include "ObjTypes.h"
#include "ShipDefs.h"
#include "Universe.h"

/*=============================================================================
    Functions:
=============================================================================*/

void levelPreInit(char *directory,char *pickedMission);
void levelInit(char *directory,char *pickedMission);

void levelStartNext(char *directory,char *pickedMission);        // for single player game only

// utility functions
ShipType GetAppropriateShipTypeForRace(ShipType request,ShipRace shiprace);
void TryToFindMothershipsForPlayers(void);
ShipRace GetSinglePlayerRaceEquivalent(ShipRace race);

bool32 AddResourceToSphere(ResourceVolume *sphere,bool32 regrowing);
bool32 AddResourceToCylinder(ResourceVolume *cylinder,bool32 regrowing);
bool32 AddResourceToRectangle(ResourceVolume *rectangle,bool32 regrowing);

void SetInfoNeededForShipAndRelatedStaticInfo(ShipType type,ShipRace race,bool8 dataToFillIn);

void levelResetLiveObjects(void);
sdword levelGetLiveObjectCount(void);
void levelClearLiveEntityTag(sdword editorEntryIdx);
void levelDeleteLiveDerelictNear(const char *derelictType, const real32 pos[3]);
void levelClearLiveResourceTag(sdword editorEntryIdx);
void levelSpawnResourceLive(sdword editorEntryIdx,
                            const char *objType, const real32 xyz[3],
                            const char *layout, const char *distFile,
                            sdword count, real32 radius, sdword resourceValue);
void levelSpawnShipLive(sdword editorEntryIdx,
                        const char *race, const char *shipType,
                        const real32 xyz[3], real32 rotDeg, sdword count);
void levelSpawnDerelictLive(sdword editorEntryIdx,
                            const char *derelictType, const real32 xyz[3],
                            real32 roty, real32 rotz, real32 scale);

/* Environmental Hazard Zones (single-player style periodic area damage) */
void hazardZonesReset(void);
void hazardZoneAdd(const char *label, const vector *pos, real32 radius, real32 dps, real32 interval, bool32 shieldedByDust);
void hazardZonesUpdate(real32 dt);

/*=============================================================================
    Global variables:
=============================================================================*/

extern udword nebAttributes;
extern sdword SongNumber;
extern sdword RenderStars;

#endif

