#ifndef ___EDITOR_H
#define ___EDITOR_H

#include <stddef.h>
#include "Types.h"
#include "LevelDoc.h"

/*
 * In-engine level & campaign editor core. This module is render-API agnostic: it owns the
 * document, selection, camera, undo stack and playtest lifecycle, and exposes text rows for
 * the outliner / inspector / campaign / script-debugger panels. src/SDL/editorui.c draws
 * those rows with the engine's 2D primitives and forwards input events.
 */

#define ED_UNDO_DEPTH       32
#define ED_PATH_MAX         512
#define ED_ROW_MAX          160

typedef enum
{
    ED_KEY_NONE = 0,
    ED_KEY_DELETE,
    ED_KEY_UNDO,            /* Ctrl+Z */
    ED_KEY_SAVE,            /* Ctrl+S */
    ED_KEY_PLAYTEST,        /* F5 */
    ED_KEY_ADD_SHIP,
    ED_KEY_ADD_AIPOINT,
    ED_KEY_ADD_RESOURCE,
    ED_KEY_ADD_DERELICT,
    ED_KEY_ADD_HAZARD,
    ED_KEY_CYCLE_RACE,
    ED_KEY_CYCLE_SHIPTYPE,
    ED_KEY_CYCLE_RESOURCE_RENDER,
    ED_KEY_COUNT_UP,
    ED_KEY_COUNT_DOWN,
    ED_KEY_RU_UP,
    ED_KEY_RU_DOWN,
    ED_KEY_ROT_Y_UP,
    ED_KEY_ROT_Y_DOWN,
    ED_KEY_ROT_Z_UP,
    ED_KEY_ROT_Z_DOWN,
    ED_KEY_CYCLE_MAP_PARAM,
    ED_KEY_MAP_PARAM_UP,
    ED_KEY_MAP_PARAM_DOWN,
    ED_KEY_MOVE_PX, ED_KEY_MOVE_NX,
    ED_KEY_MOVE_PY, ED_KEY_MOVE_NY,
    ED_KEY_MOVE_PZ, ED_KEY_MOVE_NZ,
    ED_KEY_NEXT_CAMPAIGN,
    ED_KEY_NEXT_MISSION,
    ED_KEY_TOGGLE_RENDER_STARS,
    ED_KEY_TOGGLE_PLAYABLE_AREA,
    ED_KEY_SELECT_NEXT,
    ED_KEY_SELECT_PREV
} EditorKey;

typedef struct
{
    bool32 active;
    bool32 hasDoc;
    bool32 dirty;
    bool32 skirmishMode;
    sdword skirmishIndex;
    char docPath[ED_PATH_MAX];
    LevelDoc doc;

    sdword selected;                /* entry index in doc, or -1 */
    sdword mapParamIndex;           /* active map parameter in inspector */

    real32 camYaw, camPitch, camDist;
    real32 camFovDeg;               /* vertical FOV in degrees, matches Camera.fieldofview */
    real32 camTarget[3];
    real32 moveStep;                /* world units per nudge key */

    LevelDoc undo[ED_UNDO_DEPTH];
    sdword undoCount;

    bool32 playtesting;
    real32 playtestTime;
    bool32 showPlayableArea;        /* draw 3D elliptical cylinder for smUniverseSizeX/Y/Z */
    char status[ED_ROW_MAX];
} EditorState;

EditorState *editorGet(void);
void editorInit(void);
void editorShutdown(void);
void editorSetActive(bool32 active);
bool32 editorIsActive(void);

typedef enum
{
    ED_MAP_TYPE_UNKNOWN = 0,
    ED_MAP_TYPE_SKIRMISH,
    ED_MAP_TYPE_CAMPAIGN
} EditorMapType;

/* Document */
bool32 editorNewDocument(void);
bool32 editorOpenLevel(const char *path);
EditorMapType editorDetectMapType(const char *path);
bool32 editorExtractSkirmishNameFromPath(const char *path, char *outName, size_t outMax);
bool32 editorValidateSkirmishName(const char *name, char *outErr, size_t outErrMax);
bool32 editorImportMapAs(const char *path, const char *multiPlayerRootDir, EditorMapType mapType, const char *overrideName);
bool32 editorImportMap(const char *path, const char *multiPlayerRootDir);
bool32 editorLoadCurrentCampaignMission(void);
bool32 editorSave(void);
bool32 editorSaveAs(const char *path);
bool32 editorSaveCopyByName(const char *newName);
bool32 editorRenameCurrentMap(const char *newName);

/* Selection & navigation */
void editorSelect(sdword entryIndex);
sdword editorGetSelected(void);
void editorSelectRelative(sdword delta);        /* skips non-entity rows */
void editorOrbit(real32 dYaw, real32 dPitch);
void editorZoom(real32 factor);
void editorPan(real32 dx, real32 dy);
bool32 editorProject(const EditorState *ed, const real32 world[3], sdword viewW, sdword viewH, real32 outScreen[2]);
bool32 editorUnprojectToPlane(const EditorState *ed, sdword mouseX, sdword mouseY, sdword viewW, sdword viewH, real32 planeZ, real32 outWorld[3]);
sdword editorPickAt(const EditorState *ed, sdword mouseX, sdword mouseY, sdword viewW, sdword viewH);
bool32 editorIsEntity(LevelEntryKind kind);

/* Editing (all push an undo snapshot first) */
void editorPushUndo(void);
bool32 editorUndo(void);
bool32 editorMoveSelected(real32 dx, real32 dy, real32 dz);
bool32 editorDeleteSelected(void);
sdword editorAddShipAtTarget(const char *race, const char *shipType, sdword count);
sdword editorAddAIPointAtTarget(const char *label);
sdword editorAddResourceAtTarget(const char *objType, const char *layout, const char *distFile, sdword count, real32 radius);
sdword editorDuplicateResourceAt(sdword templateIndex, const real32 worldPos[3]);
sdword editorAddDerelictAtTarget(const char *derelictType);
sdword editorAddHazardAtTarget(const char *label, real32 radius, real32 dps, real32 interval, bool32 shieldedByDust);
bool32 editorCycleMapParam(sdword dir);
bool32 editorAdjustMapParam(sdword dir);
sdword editorGetSkyboxCount(void);
const char *editorGetSkyboxName(sdword index);
const char *editorGetSkyboxLabel(sdword index);
sdword editorFindSkyboxIndex(const char *name);
bool32 editorGetMapBackground(char *outName, size_t outMax, real32 *outTheta, real32 *outPhi);
bool32 editorSetMapBackground(const char *name, real32 theta, real32 phi);
bool32 editorCycleMapBackground(sdword dir);
bool32 editorCycleSelectedRace(sdword dir);     /* cycles through every registered FactionDef */
bool32 editorCycleSelectedShipType(sdword dir);
bool32 editorCycleSelectedResourceRender(sdword dir);
bool32 editorAdjustSelectedCount(sdword delta);
bool32 editorAdjustSelectedResourceValue(sdword delta);
bool32 editorRotateSelectedDerelict(real32 deltaRotY, real32 deltaRotZ);
bool32 editorSetRenderStars(bool32 renderStars);
bool32 editorGetRenderStars(void);
void editorGetMapSize(real32 *outX, real32 *outY, real32 *outZ);
bool32 editorSetMapSize(real32 sizeX, real32 sizeY, real32 sizeZ);
bool32 editorTogglePlayableArea(void);
bool32 editorGetMapTitle(char *out, size_t outMax);
bool32 editorSetMapTitle(const char *title);
bool32 editorGetMapDescription(char *out, size_t outMax);
bool32 editorSetMapDescription(const char *description);
bool32 editorHandleKey(EditorKey key);

/* Campaign panel */
bool32 editorSaveActiveCampaign(const char *path);

/* Playtest ("Play from here"): snapshot the document, run the active mission script, restore on stop */
bool32 editorBeginPlaytest(void);
bool32 editorEndPlaytest(void);
void editorTick(real32 dtSeconds);

/* Render-API-agnostic hooks for syncing editor entries into a live simulation. */
typedef struct
{
    void (*clearEntity)(sdword entryIdx);
    void (*spawnResource)(sdword entryIdx, const LevelResourceInfo *info);
    void (*spawnShip)(sdword entryIdx, const LevelShipInfo *info);
    void (*spawnDerelict)(sdword entryIdx, const LevelDerelictInfo *info);
    void (*resyncHazards)(const LevelDoc *doc);
} EditorLiveOps;

void editorSetLiveOps(const EditorLiveOps *ops);
void editorClearEntityLive(sdword entryIdx);
bool32 editorSyncEntityLive(sdword entryIdx);
void editorResyncAllEntitiesLive(void);

typedef enum
{
    ED_FILTER_ALL = 0,
    ED_FILTER_SHIPS,
    ED_FILTER_RESOURCES,
    ED_FILTER_DERELICTS
} EditorOutlinerFilter;

/* Panel rows (return number of rows; fill out[] up to maxRows). */
void editorOutlinerSetFilter(EditorOutlinerFilter filter);
EditorOutlinerFilter editorOutlinerGetFilter(void);
sdword editorOutlinerEntityCount(void);
void editorOutlinerSetScroll(sdword scroll);
sdword editorOutlinerGetScroll(void);
void editorOutlinerScrollBy(sdword delta, sdword visibleRows);
sdword editorOutlinerRows(char rows[][ED_ROW_MAX], sdword maxRows, sdword *outFirstEntryIndexPerRow);
sdword editorInspectorRows(char rows[][ED_ROW_MAX], sdword maxRows);
sdword editorCampaignRows(char rows[][ED_ROW_MAX], sdword maxRows);
sdword editorScriptDebugRows(char rows[][ED_ROW_MAX], sdword maxRows);

/* Skirmish map templates & editing */
sdword editorScanSkirmishMaps(void);
sdword editorGetSkirmishMapCount(void);
const char *editorGetSkirmishMapName(sdword idx);
const char *editorGetSkirmishMapTitle(sdword idx);
const char *editorGetSkirmishMapPath(sdword idx);
sdword editorGetSkirmishMapPlayers(sdword idx);
bool32 editorIsSkirmishMode(void);
void editorSetSkirmishMode(bool32 enable);
bool32 editorIsDerelictAllowedInSkirmish(const char *derelictType);
bool32 editorOpenSkirmishMap(sdword idx);
bool32 editorNewSkirmishFromTemplate(sdword templateIdx);
bool32 editorNewSkirmishFromTemplateNamed(sdword templateIdx, const char *newName);
sdword editorSkirmishRows(char rows[][ED_ROW_MAX], sdword maxRows, sdword *outMapIndexPerRow);
void editorSkirmishScrollBy(sdword delta, sdword visibleRows);
sdword editorSkirmishGetScroll(void);
const char *editorGetSkirmishMapGroup(sdword idx);
bool32 editorIsSkirmishMapCustom(sdword idx);
bool32 editorSetSkirmishMapGroup(sdword idx, const char *groupName);
bool32 editorRemoveSkirmishMap(sdword idx, bool32 deleteFilesOnDisk);
const char *editorSkirmishGetGroupFilter(void);
void editorSkirmishCycleGroupFilter(sdword dir);
sdword editorSkirmishFilteredCount(void);

/* MissionSphere Mothership & military parade placement helpers */
void editorComputeParadeWorldPos(const real32 msPos[3], real32 msRotDeg,
                                 const real32 localOffset[3], real32 outWorld[3]);
bool32 editorSyncMothershipMissionSphere(sdword playerIndex, const char *race,
                                         const real32 worldPos[3], real32 rotDeg,
                                         bool32 populateDefaultParade);
bool32 editorAddShipToMissionSphere(sdword playerIndex, const char *race,
                                    const char *shipType, const real32 worldPos[3],
                                    real32 rotDeg, sdword count);
bool32 editorAddShipToResourceSphere(const char *race, const char *shipType,
                                     const real32 worldPos[3], real32 rotDeg,
                                     sdword count);

#endif
