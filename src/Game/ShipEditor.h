#ifndef ___SHIPEDITOR_H
#define ___SHIPEDITOR_H

#include <stddef.h>
#include "Types.h"
#include "ShipDoc.h"

/*
 * Render-API agnostic Ship Editor core. Supports:
 *  1) Importing existing .shp ship files (from disk/VFS or memory buffer loaded from .big)
 *  2) Adding / removing / editing guns
 *  3) Copying existing turrets / gun blocks (exact copy or X-mirrored copy)
 *  4) Exporting the .shp file (and optional companion *_research.script unlock snippet)
 *  5) Viewing & editing what the research tree unlocks for the ship
 */

#define SE_UNDO_DEPTH       24
#define SE_PATH_MAX         512
#define SE_ROW_MAX          160

typedef struct
{
    bool32 active;
    bool32 hasDoc;
    bool32 dirty;
    char sourceRace[32];
    char sourceShip[64];
    char docPath[SE_PATH_MAX];
    ShipDoc doc;

    sdword selectedGun;             /* 0..gunCount-1, or -1 */
    sdword selectedTech;            /* 0..SD_NUM_TECHS-1 */
    sdword techScroll;
    real32 offsetStep;              /* world units per nudge */

    udword researchUnlockMask;      /* techs required to build this ship */
    char researchContext[16];       /* "SPR1", "SPR2", "MPR1", "MPR2" */

    ShipDoc undo[SE_UNDO_DEPTH];
    sdword undoCount;

    char status[SE_ROW_MAX];
} ShipEditorState;

ShipEditorState *shipEditorGet(void);
void shipEditorInit(void);
void shipEditorShutdown(void);
void shipEditorSetActive(bool32 active);
bool32 shipEditorIsActive(void);

/* Document lifecycle */
bool32 shipEditorNewShip(const char *raceSlug, const char *shipName);
bool32 shipEditorImportFromBuffer(const char *raceSlug, const char *shipName, const char *sourceLabel, const char *data, size_t len);
bool32 shipEditorImportFromFile(const char *path);
bool32 shipEditorExportToFile(const char *path);
bool32 shipEditorExportResearchSnippet(const char *path);

/* Undo */
void shipEditorPushUndo(void);
bool32 shipEditorUndo(void);

/* Guns / turrets editing */
sdword shipEditorAddGun(void);
sdword shipEditorDuplicateSelectedGun(void);
sdword shipEditorDuplicateSelectedGunMirroredX(void);
bool32 shipEditorRemoveSelectedGun(void);
void shipEditorSelectGun(sdword gunIndex);
bool32 shipEditorCycleSelectedGunType(sdword dir);
bool32 shipEditorAdjustSelectedGunOffset(real32 dx, real32 dy, real32 dz);
bool32 shipEditorAdjustSelectedGunDamage(real32 delta);
bool32 shipEditorAdjustSelectedGunRange(real32 delta);
bool32 shipEditorAdjustSelectedGunFireTime(real32 delta);

/* Research tree unlocks */
void shipEditorSetResearchMask(udword mask);
udword shipEditorGetResearchMask(void);
bool32 shipEditorToggleTech(sdword techIndex);
void shipEditorCycleResearchContext(void);

/* Panel rows for UI */
sdword shipEditorGunRows(char rows[][SE_ROW_MAX], sdword maxRows, sdword *outGunIndexPerRow);
sdword shipEditorInspectorRows(char rows[][SE_ROW_MAX], sdword maxRows);
sdword shipEditorResearchRows(char rows[][SE_ROW_MAX], sdword maxRows, sdword *outTechIndexPerRow);

/* Built-in faction ship catalogs (0 = Kushan/r1, 1 = Taiidan/r2) */
sdword shipEditorGetFactionCount(void);
const char *shipEditorGetFactionSlug(sdword factionIdx);
const char *shipEditorGetFactionName(sdword factionIdx);
sdword shipEditorGetFactionShipCount(sdword factionIdx);
const char *shipEditorGetFactionShipName(sdword factionIdx, sdword shipIdx);

#endif
