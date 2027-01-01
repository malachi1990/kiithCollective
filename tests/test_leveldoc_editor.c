#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "Campaign.h"
#include "Editor.h"
#include "EngineAPI.h"
#include "Faction.h"
#include "LevelDoc.h"

static const char *kSampleLevel =
    "; MissionMan script\n"
    "; Sample test level\n"
    "\n"
    "[Gardens Test Arena]\n"
    "\n"
    "MissionSphere    -1,?,ResourceSphere,0.0,0.0,0.0,30000.0,0.0,ResourceSphere_1.missphere,?\n"
    "MissionSphere    0,R1,Mothership,12000.0,-8000.0,500.0,30000.0,0.0,Mothership_0.missphere,1500\n"
    "Ships    RaiderAlpha,1000.0,2000.0,-300.0,45.0,P1,P1StandardCorvette,4,PARADE_FORMATION|?|?,0,?\n"
    "Ships    ,4000.0,-5000.0,100.0,90.0,R1,LightInterceptor,6,NULL_FORMATION|?|?,0,?\n"
    "Derelict    Crate,500.0,600.0,700.0,0.0,15.0,0,0,colorScheme(0)\n"
    "Resources    Asteroid0,9000.0,1000.0,0.0,Sphere,AsteroidDust.dist,12,4000.0,0.0,0.0,0.0,0,0\n"
    "AIPoint    StartCameraPosition,1500.0,2500.0,800.0,0.0\n"
    "AISphere    AmbushZone,-3000.0,4000.0,0.0,8000.0\n"
    "AIBox    SafeBox,0.0,0.0,0.0,5000.0,5000.0,2000.0\n"
    "Lighting    default\n"
    "Background    ez07,10.0,20.0\n"
    "smZoomMax    250000\n"
    "smZoomMin    30000\n"
    "SongNumber    7\n"
    "RenderStars    0\n"
    "ExcludeShips    P3,All\n";

static void test_lossless_roundtrip(void)
{
    LevelDoc doc, reparsed;
    size_t outLen = 0;
    char *saved;
    LevelShipInfo ship;
    real32 pos[3];
    sdword ship0;

    assert(levelDocLoadFromText(&doc, kSampleLevel, strlen(kSampleLevel)));
    assert(levelDocCountKind(&doc, LD_MISSION_SPHERE) == 2);
    assert(levelDocCountKind(&doc, LD_SHIPS) == 2);
    assert(levelDocCountKind(&doc, LD_DERELICT) == 1);
    assert(levelDocCountKind(&doc, LD_RESOURCES) == 1);
    assert(levelDocCountKind(&doc, LD_AIPOINT) == 1);
    assert(levelDocCountKind(&doc, LD_AISPHERE) == 1);
    assert(levelDocCountKind(&doc, LD_AIBOX) == 1);
    assert(levelDocGetPropInt(&doc, "SongNumber", -1) == 7);
    assert(levelDocGetPropInt(&doc, "RenderStars", 1) == 0);
    assert(fabsf(levelDocGetPropFloat(&doc, "smZoomMax", 0.0f) - 250000.0f) < 0.5f);

    /* Unedited save must reproduce the exact input byte-for-byte */
    saved = levelDocSaveToText(&doc, &outLen);
    assert(saved != NULL);
    assert(outLen == strlen(kSampleLevel));
    assert(memcmp(saved, kSampleLevel, outLen) == 0);

    /* Re-parse and verify structural equality */
    assert(levelDocLoadFromText(&reparsed, saved, outLen));
    assert(levelDocEquals(&doc, &reparsed));
    free(saved);

    /* Typed ship inspection and mutation */
    ship0 = levelDocFindKind(&doc, LD_SHIPS, 0);
    assert(ship0 >= 0);
    assert(levelDocGetShip(&doc, ship0, &ship));
    assert(strcmp(ship.label, "RaiderAlpha") == 0);
    assert(strcmp(ship.race, "P1") == 0);
    assert(strcmp(ship.shipType, "P1StandardCorvette") == 0);
    assert(ship.count == 4);
    assert(fabsf(ship.position[0] - 1000.0f) < 0.1f);

    pos[0] = -2500.0f; pos[1] = 3500.0f; pos[2] = 750.0f;
    assert(levelDocSetPosition(&doc, ship0, pos));
    assert(levelDocSetShipRace(&doc, ship0, "P2"));
    assert(levelDocSetShipType(&doc, ship0, "P2Swarmer"));
    assert(levelDocSetShipCount(&doc, ship0, 9));

    saved = levelDocSaveToText(&doc, &outLen);
    assert(saved != NULL);
    levelDocFree(&reparsed);
    assert(levelDocLoadFromText(&reparsed, saved, outLen));
    free(saved);

    ship0 = levelDocFindKind(&reparsed, LD_SHIPS, 0);
    assert(levelDocGetShip(&reparsed, ship0, &ship));
    assert(strcmp(ship.label, "RaiderAlpha") == 0);
    assert(strcmp(ship.race, "P2") == 0);
    assert(strcmp(ship.shipType, "P2Swarmer") == 0);
    assert(ship.count == 9);
    assert(fabsf(ship.position[0] - (-2500.0f)) < 0.2f);
    assert(fabsf(ship.position[1] - 3500.0f) < 0.2f);
    assert(fabsf(ship.position[2] - 750.0f) < 0.2f);

    levelDocFree(&doc);
    levelDocFree(&reparsed);
}

static void test_editor_undo_picking_and_playtest_restore(void)
{
    EditorState *ed;
    char rows[32][ED_ROW_MAX];
    sdword entryMap[32];
    sdword addedShip, picked;
    real32 screenPt[2];
    LevelShipInfo si;

    factionSystemReset();
    campaignSystemReset();
    /* Register a custom faction to verify editor race cycling includes modded factions */
    assert(factionRegisterOrUpdateFromText(
        "[faction]\nid = \"turanic_elite\"\ninternal_name = \"TuranicElite\"\nplayable_in_skirmish = true\n") >= 6);

    editorInit();
    editorSetActive(TRUE);
    ed = editorGet();
    assert(editorIsActive());
    assert(hwEngineIsSimPaused());

    /* Add a ship at camera target (0,0,0), verify projection & 2D viewport picking */
    addedShip = editorAddShipAtTarget("R1", "HeavyCorvette", 3);
    assert(addedShip >= 0);
    assert(editorGetSelected() == addedShip);
    assert(editorOutlinerRows(rows, 32, entryMap) == 1);
    assert(entryMap[0] == addedShip);

    assert(editorProject(ed, ed->camTarget, 800, 600, screenPt));
    picked = editorPickAt(ed, (sdword)screenPt[0], (sdword)screenPt[1], 800, 600);
    assert(picked == addedShip);

    /* Move, cycle race across all registered factions, adjust count, then undo */
    assert(editorHandleKey(ED_KEY_MOVE_PX));
    assert(levelDocGetShip(&ed->doc, addedShip, &si));
    assert(fabsf(si.position[0] - ed->moveStep) < 0.2f);

    {
        sdword totalFactions = factionGetCount();
        sdword i;
        bool32 sawCustom = FALSE;
        for (i = 0; i < totalFactions; i++)
        {
            assert(editorHandleKey(ED_KEY_CYCLE_RACE));
            assert(levelDocGetShip(&ed->doc, addedShip, &si));
            if (strcmp(si.race, "TuranicElite") == 0)
            {
                sawCustom = TRUE;
            }
        }
        assert(sawCustom);
    }

    /* Undo last race cycle */
    assert(editorHandleKey(ED_KEY_UNDO));

    /* Snapshot -> Playtest -> Mutate during playtest -> Stop playtest restores snapshot! */
    {
        LevelDoc beforePlaytest;
        assert(levelDocClone(&beforePlaytest, &ed->doc));

        assert(editorBeginPlaytest());
        assert(ed->playtesting);
        assert(!hwEngineIsSimPaused());

        /* Mutate level while playtesting (e.g. add extra entities / move ships) */
        editorAddAIPointAtTarget("TempPlaytestMarker");
        assert(levelDocCountKind(&ed->doc, LD_AIPOINT) == 1);
        editorTick(0.5f);

        /* Ending playtest must restore the exact pre-playtest LevelDoc */
        assert(editorEndPlaytest());
        assert(!ed->playtesting);
        assert(hwEngineIsSimPaused());
        assert(levelDocCountKind(&ed->doc, LD_AIPOINT) == 0);
        assert(levelDocEquals(&ed->doc, &beforePlaytest));

        levelDocFree(&beforePlaytest);
    }

    /* Headless smoke test via EngineAPI */
    assert(hwEngineRunHeadlessSmokeTest(40) == 0);

    editorShutdown();
}

static void test_resources_derelicts_hazards_and_map_params(void)
{
    EditorState *ed;
    sdword resIdx, derIdx, hazIdx;
    LevelResourceInfo ri;
    LevelDerelictInfo di;
    LevelHazardInfo hi;
    char rows[16][ED_ROW_MAX];
    sdword n;

    editorInit();
    editorSetActive(TRUE);
    ed = editorGet();
    assert(editorNewDocument());

    /* Resources using existing assets (.dist + ObjType + render variant + RU value) */
    resIdx = editorAddResourceAtTarget("Asteroid", "Sphere", "AsteroidCentre.dist", 12, 3000.0f);
    assert(resIdx >= 0);
    assert(editorHandleKey(ED_KEY_CYCLE_SHIPTYPE));        /* Asteroid -> DustCloud */
    assert(editorHandleKey(ED_KEY_CYCLE_RACE));            /* AsteroidCentre.dist -> AsteroidLong.dist */
    assert(editorHandleKey(ED_KEY_CYCLE_RESOURCE_RENDER)); /* -> render:DustCloud0 */
    assert(editorHandleKey(ED_KEY_COUNT_UP));              /* 12 -> 14 */
    assert(editorHandleKey(ED_KEY_RU_UP));                 /* 0 -> 100 RUs */
    assert(editorHandleKey(ED_KEY_RU_UP));                 /* 100 -> 200 RUs */
    assert(levelDocGetResource(&ed->doc, resIdx, &ri));
    assert(strcmp(ri.objType, "DustCloud") == 0);
    assert(strcmp(ri.distFile, "render:DustCloud0") == 0);
    assert(ri.count == 14);
    assert(ri.resourceValue == 200);

    /* Derelicts using existing DerelictType assets */
    derIdx = editorAddDerelictAtTarget("Scaffold");
    assert(derIdx >= 0);
    assert(editorHandleKey(ED_KEY_CYCLE_SHIPTYPE));
    assert(levelDocGetDerelict(&ed->doc, derIdx, &di));
    assert(strcmp(di.derelictType, "Scaffold") != 0);

    /* Single-player style HazardZone (area damage + optional dust shielding) */
    hazIdx = editorAddHazardAtTarget("RadiationZone", 5000.0f, 15.0f, 1.0f, TRUE);
    assert(hazIdx >= 0);
    assert(editorHandleKey(ED_KEY_CYCLE_RACE));     /* 15 -> 30 DPS */
    assert(editorHandleKey(ED_KEY_CYCLE_SHIPTYPE)); /* toggle shieldedByDust TRUE -> FALSE */
    assert(editorHandleKey(ED_KEY_COUNT_UP));       /* radius 5000 -> 6000 */
    assert(levelDocGetHazard(&ed->doc, hazIdx, &hi));
    assert(fabsf(hi.dps - 30.0f) < 0.1f);
    assert(hi.shieldedByDust == FALSE);
    assert(fabsf(hi.radius - 6000.0f) < 0.1f);

    /* Map parameters (smZoomMax, Lighting, Background, etc.) */
    assert(editorHandleKey(ED_KEY_MAP_PARAM_UP));   /* smZoomMax 250000 -> 275000 */
    assert(fabsf(levelDocGetPropFloat(&ed->doc, "smZoomMax", 0.0f) - 275000.0f) < 1.0f);
    n = editorInspectorRows(rows, 16);
    assert(n >= 4);

    /* Unproject & mouse-only resource placement */
    {
        real32 wp[3];
        sdword dupIdx;
        LevelResourceInfo dupRi;
        editorSelect(resIdx);
        assert(editorUnprojectToPlane(ed, 640, 360, 1280, 720, 0.0f, wp));
        dupIdx = editorDuplicateResourceAt(resIdx, wp);
        assert(dupIdx >= 0 && dupIdx != resIdx);
        assert(levelDocGetResource(&ed->doc, dupIdx, &dupRi));
        assert(strcmp(dupRi.objType, "DustCloud") == 0);
        assert(strcmp(dupRi.distFile, "render:DustCloud0") == 0);
        assert(dupRi.count == 14);
        assert(dupRi.resourceValue == 200);
    }

    /* Loading a level frames camera on StartPointPlayer / smInitialDistance */
    {
        static const char *lvlText =
            "smInitialDistance    80000\n"
            "AIPoint    StartPointPlayer,1200.0,-3400.0,500.0,0.0\n";
        levelDocFree(&ed->doc);
        assert(levelDocLoadFromText(&ed->doc, lvlText, strlen(lvlText)));
        assert(levelDocSaveToFile(&ed->doc, "test_frame_start.level"));
        assert(editorOpenLevel("test_frame_start.level"));
        assert(fabsf(ed->camTarget[0] - 1200.0f) < 1.0f);
        assert(fabsf(ed->camTarget[1] - (-3400.0f)) < 1.0f);
        assert(fabsf(ed->camDist - 80000.0f) < 1.0f);
        remove("test_frame_start.level");
    }

    /* Expanding MissionSphere *.missphere references into LevelDoc */
    {
        static const char *sphereText =
            "AIPoint    StartPointPlayer,100.0,200.0,300.0,90.0\n"
            "Resources  Nebula,344.5,-19431.9,-2545.0,Nebula,nebula.dist,20,30000.0,30000.0,30000.0,10000,0,?\n"
            "Ships      P2Mothership,0.0,-794.0,0.0,90.0,P2,P2Mothership,1,NULL_FORMATION|?|?,0,?,1\n";
        static const char *missionText =
            "[]\n"
            "MissionSphere -1,?,ResourceSphere,0.0,0.0,0.0,30000.0,0.0,TestSphere_1.missphere\n";
        FILE *fp = fopen("testsphere_1.missphere", "wb");
        assert(fp != NULL);
        fwrite(sphereText, 1, strlen(sphereText), fp);
        fclose(fp);
        fp = fopen("test_mission_expand.mission", "wb");
        assert(fp != NULL);
        fwrite(missionText, 1, strlen(missionText), fp);
        fclose(fp);

        assert(editorOpenLevel("test_mission_expand.mission"));
        assert(levelDocCountKind(&ed->doc, LD_AIPOINT) == 1);
        assert(levelDocCountKind(&ed->doc, LD_RESOURCES) == 1);
        assert(levelDocCountKind(&ed->doc, LD_SHIPS) == 1);
        assert(fabsf(ed->camTarget[0] - 100.0f) < 1.0f);
        assert(fabsf(ed->camTarget[1] - 200.0f) < 1.0f);

        remove("testsphere_1.missphere");
        remove("test_mission_expand.mission");
    }

    /* Skirmish map discovery and template creation */
    {
        sdword cnt = editorScanSkirmishMaps();
        if (cnt > 0)
        {
            assert(editorNewSkirmishFromTemplate(0));
            assert(editorIsSkirmishMode());
            assert(ed->hasDoc);
            assert(ed->dirty);
            assert(ed->docPath[0] == '\0');
            assert(levelDocCountKind(&ed->doc, LD_SHIPS) > 0 || levelDocCountKind(&ed->doc, LD_RESOURCES) > 0);
        }
    }

    editorShutdown();
}

typedef struct
{
    sdword clearCalls;
    sdword lastClearIdx;
    sdword resourceCalls;
    sdword lastResourceIdx;
    char lastResourceType[32];
    char lastResourceDist[64];
    sdword shipCalls;
    sdword lastShipIdx;
    char lastShipRace[32];
    char lastShipType[64];
    sdword lastShipCount;
    real32 lastShipPos[3];
    sdword derelictCalls;
    sdword lastDerelictIdx;
    char lastDerelictType[64];
    real32 lastDerelictPos[3];
    real32 lastDerelictRotY;
    real32 lastDerelictRotZ;
    sdword hazardResyncCalls;
} MockLiveOpsState;

static MockLiveOpsState g_mockLive;

static void mockClearEntity(sdword entryIdx)
{
    g_mockLive.clearCalls++;
    g_mockLive.lastClearIdx = entryIdx;
}

static void mockSpawnResource(sdword entryIdx, const LevelResourceInfo *info)
{
    assert(info != NULL);
    g_mockLive.resourceCalls++;
    g_mockLive.lastResourceIdx = entryIdx;
    snprintf(g_mockLive.lastResourceType, sizeof(g_mockLive.lastResourceType), "%s", info->objType);
    snprintf(g_mockLive.lastResourceDist, sizeof(g_mockLive.lastResourceDist), "%s", info->distFile);
}

static void mockSpawnShip(sdword entryIdx, const LevelShipInfo *info)
{
    assert(info != NULL);
    g_mockLive.shipCalls++;
    g_mockLive.lastShipIdx = entryIdx;
    snprintf(g_mockLive.lastShipRace, sizeof(g_mockLive.lastShipRace), "%s", info->race);
    snprintf(g_mockLive.lastShipType, sizeof(g_mockLive.lastShipType), "%s", info->shipType);
    g_mockLive.lastShipCount = info->count;
    g_mockLive.lastShipPos[0] = info->position[0];
    g_mockLive.lastShipPos[1] = info->position[1];
    g_mockLive.lastShipPos[2] = info->position[2];
}

static void mockSpawnDerelict(sdword entryIdx, const LevelDerelictInfo *info)
{
    assert(info != NULL);
    g_mockLive.derelictCalls++;
    g_mockLive.lastDerelictIdx = entryIdx;
    snprintf(g_mockLive.lastDerelictType, sizeof(g_mockLive.lastDerelictType), "%s", info->derelictType);
    g_mockLive.lastDerelictPos[0] = info->position[0];
    g_mockLive.lastDerelictPos[1] = info->position[1];
    g_mockLive.lastDerelictPos[2] = info->position[2];
    g_mockLive.lastDerelictRotY = info->roty;
    g_mockLive.lastDerelictRotZ = info->rotz;
}

static void mockResyncHazards(const LevelDoc *doc)
{
    assert(doc != NULL);
    g_mockLive.hazardResyncCalls++;
}

static void test_live_entity_sync_generalized(void)
{
    EditorState *ed;
    EditorLiveOps ops;
    sdword shipIdx, derelictIdx, resIdx, aiIdx, hzIdx;
    real32 target[3] = { 100.0f, 200.0f, 300.0f };

    memset(&g_mockLive, 0, sizeof(g_mockLive));
    editorInit();
    editorSetLiveOps(NULL);

    /* Unset ops and no document must never crash */
    assert(!editorSyncEntityLive(0));
    assert(!editorSyncEntityLive(-1));
    editorClearEntityLive(-1);
    editorClearEntityLive(0);
    editorResyncAllEntitiesLive();

    ed = editorGet();
    assert(levelDocLoadFromText(&ed->doc, kSampleLevel, strlen(kSampleLevel)));
    ed->hasDoc = TRUE;
    ed->camTarget[0] = target[0];
    ed->camTarget[1] = target[1];
    ed->camTarget[2] = target[2];

    /* Still safe with NULL ops and a loaded document */
    shipIdx = levelDocFindKind(&ed->doc, LD_SHIPS, 0);
    assert(shipIdx >= 0);
    assert(!editorSyncEntityLive(shipIdx));
    editorResyncAllEntitiesLive();

    /* Partial ops (only some callbacks set) must not dereference NULL callbacks */
    memset(&ops, 0, sizeof(ops));
    ops.spawnShip = mockSpawnShip;
    editorSetLiveOps(&ops);
    assert(editorSyncEntityLive(shipIdx));
    assert(g_mockLive.shipCalls == 1);
    resIdx = levelDocFindKind(&ed->doc, LD_RESOURCES, 0);
    derelictIdx = levelDocFindKind(&ed->doc, LD_DERELICT, 0);
    assert(resIdx >= 0 && derelictIdx >= 0);
    assert(!editorSyncEntityLive(resIdx));
    assert(!editorSyncEntityLive(derelictIdx));

    /* Full ops dispatch for every supported asset kind */
    memset(&g_mockLive, 0, sizeof(g_mockLive));
    ops.clearEntity = mockClearEntity;
    ops.spawnResource = mockSpawnResource;
    ops.spawnShip = mockSpawnShip;
    ops.spawnDerelict = mockSpawnDerelict;
    ops.resyncHazards = mockResyncHazards;
    editorSetLiveOps(&ops);

    /* Out-of-bounds and negative indices are rejected safely */
    assert(!editorSyncEntityLive(-1));
    assert(!editorSyncEntityLive(ed->doc.count));
    assert(!editorSyncEntityLive(9999));
    editorClearEntityLive(-5);
    assert(g_mockLive.clearCalls == 0);

    /* AI point / raw line do not trigger spawn hooks */
    aiIdx = levelDocFindKind(&ed->doc, LD_AIPOINT, 0);
    assert(aiIdx >= 0);
    assert(!editorSyncEntityLive(aiIdx));
    assert(g_mockLive.resourceCalls == 0 && g_mockLive.shipCalls == 0 && g_mockLive.derelictCalls == 0);

    /* Resource sync + render variant cycling preserves existing behavior */
    assert(editorSyncEntityLive(resIdx));
    assert(g_mockLive.resourceCalls == 1);
    assert(g_mockLive.lastResourceIdx == resIdx);
    editorSelect(resIdx);
    assert(editorHandleKey(ED_KEY_CYCLE_RESOURCE_RENDER));
    assert(editorSyncEntityLive(resIdx));
    assert(g_mockLive.resourceCalls == 2);
    assert(strncmp(g_mockLive.lastResourceDist, "render:", 7) == 0);

    /* Ship sync + movement updates live position */
    editorSelect(shipIdx);
    assert(editorSyncEntityLive(shipIdx));
    assert(g_mockLive.shipCalls == 1);
    assert(g_mockLive.lastShipIdx == shipIdx);
    assert(strcmp(g_mockLive.lastShipRace, "P1") == 0);
    assert(strcmp(g_mockLive.lastShipType, "P1StandardCorvette") == 0);
    assert(g_mockLive.lastShipCount == 4);
    assert(editorMoveSelected(500.0f, -250.0f, 100.0f));
    assert(editorSyncEntityLive(shipIdx));
    assert(fabsf(g_mockLive.lastShipPos[0] - 1500.0f) < 0.5f);
    assert(fabsf(g_mockLive.lastShipPos[1] - 1750.0f) < 0.5f);
    assert(fabsf(g_mockLive.lastShipPos[2] - (-200.0f)) < 0.5f);

    /* Derelict sync + add + rotate (including wraparound and non-derelict safety) */
    assert(editorSyncEntityLive(derelictIdx));
    assert(g_mockLive.derelictCalls == 1);
    assert(strcmp(g_mockLive.lastDerelictType, "Crate") == 0);
    editorSelect(shipIdx);
    assert(!editorHandleKey(ED_KEY_ROT_Y_UP));
    editorSelect(derelictIdx);
    assert(editorHandleKey(ED_KEY_ROT_Y_UP));
    assert(editorHandleKey(ED_KEY_ROT_Z_DOWN));
    assert(editorSyncEntityLive(derelictIdx));
    assert(fabsf(g_mockLive.lastDerelictRotY - 15.0f) < 0.2f);
    assert(fabsf(g_mockLive.lastDerelictRotZ - 0.0f) < 0.2f);
    assert(editorHandleKey(ED_KEY_ROT_Z_DOWN));
    assert(editorSyncEntityLive(derelictIdx));
    assert(fabsf(g_mockLive.lastDerelictRotZ - 345.0f) < 0.2f);
    assert(editorHandleKey(ED_KEY_ADD_DERELICT));
    assert(editorSyncEntityLive(ed->selected));
    assert(g_mockLive.derelictCalls == 4);

    /* Hazard add + sync + resyncAll calls resyncHazards once */
    hzIdx = editorAddHazardAtTarget("TestRad", 4000.0f, 20.0f, 1.0f, TRUE);
    assert(hzIdx >= 0);
    assert(editorSyncEntityLive(hzIdx));
    assert(g_mockLive.hazardResyncCalls == 1);

    memset(&g_mockLive, 0, sizeof(g_mockLive));
    editorResyncAllEntitiesLive();
    assert(g_mockLive.resourceCalls == 1);
    assert(g_mockLive.shipCalls == 2);
    assert(g_mockLive.derelictCalls == 2);
    assert(g_mockLive.hazardResyncCalls == 1);

    /* Deleting an entry causes editorSyncEntityLive to return FALSE and skips it on resync */
    editorSelect(derelictIdx);
    assert(editorDeleteSelected());
    editorClearEntityLive(derelictIdx);
    assert(g_mockLive.clearCalls == 1);
    assert(g_mockLive.lastClearIdx == derelictIdx);
    assert(!editorSyncEntityLive(derelictIdx));

    memset(&g_mockLive, 0, sizeof(g_mockLive));
    editorResyncAllEntitiesLive();
    assert(g_mockLive.derelictCalls == 1);

    /* Resetting ops clears callbacks safely */
    editorSetLiveOps(NULL);
    assert(!editorSyncEntityLive(shipIdx));
    assert(g_mockLive.shipCalls == 2);

    editorShutdown();
}

static void test_editor_import_external_map(void)
{
    EditorState *ed;
    const char *bundlePath = "/tmp/hw_test_editor_import.hwmap";
    const char *mpRoot = "/tmp/hw_test_editor_mp_root";
    const char *plainPath = "/tmp/hw_test_editor_plain.level";

    /* Start from a clean temp MultiPlayer root so test is idempotent */
    (void)system("rm -rf /tmp/hw_test_editor_mp_root");

    editorInit();
    ed = editorGet();

    /* Invalid inputs fail safely without crashing */
    assert(!editorImportMap(NULL, mpRoot));
    assert(!editorImportMap("", mpRoot));
    assert(!editorImportMap("/tmp/definitely_missing_hw_map.hwmap", mpRoot));
    assert(!editorImportMap("/tmp/definitely_missing_hw_map.level", mpRoot));

    /* Export a .hwmap bundle from a sample LevelDoc */
    assert(levelDocLoadFromText(&ed->doc, kSampleLevel, strlen(kSampleLevel)));
    ed->hasDoc = TRUE;
    snprintf(ed->docPath, sizeof(ed->docPath), "%s", plainPath);
    assert(levelDocSaveToFile(&ed->doc, plainPath));
    assert(editorSaveAs(bundlePath));

    /* Importing a .hwmap without a target MultiPlayer directory fails safely */
    assert(!editorImportMap(bundlePath, NULL));
    assert(!editorImportMap(bundlePath, ""));

    /* Bundle name lacking trailing player count digit fails validation until renamed */
    assert(!editorImportMap(bundlePath, mpRoot));

    /* Importing with a valid name extracts it and opens it in skirmish mode */
    editorShutdown();
    editorInit();
    ed = editorGet();
    assert(editorImportMapAs(bundlePath, mpRoot, ED_MAP_TYPE_SKIRMISH, "TestImportBundle4"));
    assert(ed->hasDoc);
    assert(editorIsSkirmishMode());
    assert(levelDocCountKind(&ed->doc, LD_SHIPS) == 2);
    assert(levelDocCountKind(&ed->doc, LD_DERELICT) == 1);
    assert(levelDocCountKind(&ed->doc, LD_RESOURCES) == 1);

    /* Importing a plain external .level file with 2+ player spheres auto-detects as Skirmish and imports into mpRoot */
    {
        const char *twoPlayerPath = "/tmp/hw_test_editor_2p2.level";
        const char *ambigPath = "/tmp/hw_test_editor_ambig.level";
        const char *twoPlayerText =
            "[Twin Arena]\n"
            "MissionSphere    0,R1,Mothership,0,0,0,30000,0,m0.missphere,1000\n"
            "MissionSphere    1,R2,Mothership,10000,0,0,30000,0,m1.missphere,1000\n";
        const char *ambigText =
            "[Mystery Sector]\n"
            "SongNumber    1\n";
        FILE *f = fopen(twoPlayerPath, "wb");
        assert(f != NULL);
        fwrite(twoPlayerText, 1, strlen(twoPlayerText), f);
        fclose(f);
        f = fopen(ambigPath, "wb");
        assert(f != NULL);
        fwrite(ambigText, 1, strlen(ambigText), f);
        fclose(f);

        assert(editorDetectMapType(bundlePath) == ED_MAP_TYPE_SKIRMISH);
        assert(editorDetectMapType(plainPath) == ED_MAP_TYPE_CAMPAIGN);
        assert(editorDetectMapType(twoPlayerPath) == ED_MAP_TYPE_SKIRMISH);
        assert(editorDetectMapType(ambigPath) == ED_MAP_TYPE_UNKNOWN);

        /* Ambiguous map without explicit type returns FALSE so UI prompts user */
        assert(!editorImportMap(ambigPath, mpRoot));

        /* Plain 2p skirmish map imports into mpRoot and activates skirmishMode */
        assert(editorImportMap(twoPlayerPath, mpRoot));
        assert(ed->hasDoc);
        assert(editorIsSkirmishMode());

        /* Ambiguous map succeeds once user picks Campaign */
        assert(editorImportMapAs(ambigPath, mpRoot, ED_MAP_TYPE_CAMPAIGN, "User Named Mission"));
        assert(ed->hasDoc);
        assert(!editorIsSkirmishMode());
        {
            char title[128];
            assert(editorGetMapTitle(title, sizeof(title)));
            assert(strcmp(title, "User Named Mission") == 0);
        }

        remove(twoPlayerPath);
        remove(ambigPath);
    }

    remove(bundlePath);
    remove(plainPath);
    (void)system("rm -rf /tmp/hw_test_editor_mp_root");
    editorShutdown();
}

static void test_map_title_and_description(void)
{
    EditorState *ed;
    char buf[256];
    char *saved;
    size_t len = 0;
    LevelDoc reparsed;
    const char *minimal = "SongNumber    1\n";

    editorInit();
    ed = editorGet();

    /* No document loaded: safe FALSE */
    assert(!editorGetMapTitle(buf, sizeof(buf)));
    assert(!editorSetMapTitle("Nope"));
    assert(!editorGetMapDescription(buf, sizeof(buf)));
    assert(!editorSetMapDescription("Nope"));

    /* Sample level has [Gardens Test Arena] and no ; Info: line yet */
    assert(levelDocLoadFromText(&ed->doc, kSampleLevel, strlen(kSampleLevel)));
    ed->hasDoc = TRUE;
    assert(editorGetMapTitle(buf, sizeof(buf)));
    assert(strcmp(buf, "Gardens Test Arena") == 0);
    assert(!editorGetMapDescription(buf, sizeof(buf)));

    /* Reject empty title safely */
    assert(!editorSetMapTitle(""));

    /* Edit title and insert description */
    assert(editorSetMapTitle("Hiigara Orbit (2-6)"));
    assert(editorGetMapTitle(buf, sizeof(buf)));
    assert(strcmp(buf, "Hiigara Orbit (2-6)") == 0);

    assert(editorSetMapDescription("Twin planet skirmish field"));
    assert(editorGetMapDescription(buf, sizeof(buf)));
    assert(strcmp(buf, "Twin planet skirmish field") == 0);

    /* Round-trip preserves updated title and description */
    saved = levelDocSaveToText(&ed->doc, &len);
    assert(saved != NULL);
    assert(strstr(saved, "; Info: Twin planet skirmish field") != NULL);
    assert(strstr(saved, "[Hiigara Orbit (2-6)]") != NULL);
    assert(strstr(saved, "; Info: Twin planet skirmish field") < strstr(saved, "[Hiigara Orbit (2-6)]"));
    assert(levelDocLoadFromText(&reparsed, saved, len));
    assert(levelDocGetMapTitle(&reparsed, buf, sizeof(buf)));
    assert(strcmp(buf, "Hiigara Orbit (2-6)") == 0);
    assert(levelDocGetMapDescription(&reparsed, buf, sizeof(buf)));
    assert(strcmp(buf, "Twin planet skirmish field") == 0);
    levelDocFree(&reparsed);
    free(saved);

    /* Undo restores previous description and title */
    assert(editorUndo());
    assert(!editorGetMapDescription(buf, sizeof(buf)));
    assert(editorUndo());
    assert(editorGetMapTitle(buf, sizeof(buf)));
    assert(strcmp(buf, "Gardens Test Arena") == 0);

    /* Minimal level lacking both lines inserts both cleanly */
    levelDocFree(&ed->doc);
    assert(levelDocLoadFromText(&ed->doc, minimal, strlen(minimal)));
    assert(editorSetMapTitle("Fresh Arena"));
    assert(editorSetMapDescription("Custom description"));
    assert(editorGetMapTitle(buf, sizeof(buf)));
    assert(strcmp(buf, "Fresh Arena") == 0);
    assert(editorGetMapDescription(buf, sizeof(buf)));
    assert(strcmp(buf, "Custom description") == 0);

    /* Updating description again overwrites in place */
    assert(editorSetMapDescription("Updated description"));
    assert(editorGetMapDescription(buf, sizeof(buf)));
    assert(strcmp(buf, "Updated description") == 0);

    editorShutdown();
}

static void test_outliner_scrolling(void)
{
    EditorState *ed;
    char rows[8][ED_ROW_MAX];
    sdword entryIdx[8];
    sdword total, n, i;
    real32 pos[3] = { 0.0f, 0.0f, 0.0f };

    editorInit();
    ed = editorGet();
    assert(levelDocLoadFromText(&ed->doc, kSampleLevel, strlen(kSampleLevel)));
    ed->hasDoc = TRUE;

    for (i = 0; i < 12; i++)
    {
        char label[32];
        snprintf(label, sizeof(label), "Pt%02d", (int)i);
        assert(levelDocAddAIPoint(&ed->doc, label, pos) >= 0);
    }

    total = editorOutlinerEntityCount();
    assert(total > 8);

    editorOutlinerSetScroll(0);
    n = editorOutlinerRows(rows, 5, entryIdx);
    assert(n == 5);
    assert(editorOutlinerGetScroll() == 0);

    /* Scroll down clamps cleanly at total - visibleRows */
    editorOutlinerScrollBy(3, 5);
    assert(editorOutlinerGetScroll() == 3);
    n = editorOutlinerRows(rows, 5, entryIdx);
    assert(n == 5);

    editorOutlinerScrollBy(1000, 5);
    assert(editorOutlinerGetScroll() == total - 5);
    editorOutlinerScrollBy(-1000, 5);
    assert(editorOutlinerGetScroll() == 0);

    /* Selecting an entry beyond the window auto-scrolls it into view */
    editorSelect(ed->doc.count - 1);
    n = editorOutlinerRows(rows, 5, entryIdx);
    assert(n == 5);
    assert(entryIdx[n - 1] == ed->doc.count - 1);

    /* Manual scroll stays put without snapping back to selection */
    editorOutlinerSetScroll(0);
    n = editorOutlinerRows(rows, 5, entryIdx);
    assert(n == 5);
    assert(editorOutlinerGetScroll() == 0);

    editorShutdown();
}

static void test_template_requires_new_name_and_clears_index(void)
{
    EditorState *ed;
    char title[128];
    char err[160];

    editorInit();
    ed = editorGet();

    /* Naming scheme validation rules */
    assert(!editorValidateSkirmishName(NULL, err, sizeof(err)));
    assert(!editorValidateSkirmishName("", err, sizeof(err)));
    assert(!editorValidateSkirmishName(".hidden4", err, sizeof(err)));
    assert(!editorValidateSkirmishName("has space4", err, sizeof(err)));
    assert(!editorValidateSkirmishName("war-of-the-worlds", err, sizeof(err)));
    assert(!editorValidateSkirmishName("MyMap1", err, sizeof(err)));
    assert(!editorValidateSkirmishName("MyMap9", err, sizeof(err)));
    assert(editorValidateSkirmishName("TwinMoonsArena4", err, sizeof(err)));
    assert(editorValidateSkirmishName("war-of-the-worlds6", err, sizeof(err)));

    if (editorScanSkirmishMaps() > 0)
    {
        const char *existing = editorGetSkirmishMapName(0);
        /* Duplicate existing map name must be rejected */
        assert(!editorValidateSkirmishName(existing, err, sizeof(err)));
        assert(!editorNewSkirmishFromTemplateNamed(0, existing));

        /* Invalid naming scheme must be rejected */
        assert(!editorNewSkirmishFromTemplateNamed(0, NULL));
        assert(!editorNewSkirmishFromTemplateNamed(0, ""));
        assert(!editorNewSkirmishFromTemplateNamed(0, "   \t  "));
        assert(!editorNewSkirmishFromTemplateNamed(0, "NoDigitName"));
        assert(!editorNewSkirmishFromTemplateNamed(0, "Has Space4"));

        /* Creating from template with a valid unique name clears skirmishIndex and docPath */
        assert(editorNewSkirmishFromTemplateNamed(0, "  TwinMoonsArena4  "));
        assert(ed->hasDoc);
        assert(ed->dirty);
        assert(editorIsSkirmishMode());
        assert(ed->skirmishIndex == -1);
        assert(ed->docPath[0] == '\0');
        assert(editorGetMapTitle(title, sizeof(title)));
        assert(strcmp(title, "TwinMoonsArena4") == 0);

        /* Legacy helper also clears skirmishIndex */
        assert(editorNewSkirmishFromTemplate(0));
        assert(ed->skirmishIndex == -1);
        assert(ed->docPath[0] == '\0');
    }
    editorShutdown();
}

static void test_planet_derelict_scaling(void)
{
    EditorState *ed = editorGet();
    real32 pos[3] = { 1000.0f, 2000.0f, 0.0f };
    sdword planetIdx, junkIdx;
    LevelDerelictInfo di;

    editorInit();
    assert(editorNewDocument());

    /* Planets support per-instance scale; non-planet derelicts do not */
    assert(levelDocIsPlanetDerelict("Homeworld"));
    assert(levelDocIsPlanetDerelict("AngelMoon"));
    assert(levelDocIsPlanetDerelict("PlanetOfOrigin"));
    assert(!levelDocIsPlanetDerelict("Scaffold"));

    planetIdx = levelDocAddDerelict(&ed->doc, "Homeworld", pos, 0.0f, 0.0f);
    assert(planetIdx >= 0);
    assert(levelDocGetDerelict(&ed->doc, planetIdx, &di));
    assert(fabsf(di.scale - 1.0f) < 0.001f);

    editorSelect(planetIdx);
    assert(editorAdjustSelectedCount(5));   /* +0.50 -> 1.50x */
    assert(levelDocGetDerelict(&ed->doc, planetIdx, &di));
    assert(fabsf(di.scale - 1.50f) < 0.01f);

    junkIdx = levelDocAddDerelict(&ed->doc, "Scaffold", pos, 0.0f, 0.0f);
    assert(junkIdx >= 0);
    assert(!levelDocSetDerelictScale(&ed->doc, junkIdx, 2.0f));
    editorSelect(junkIdx);
    assert(!editorAdjustSelectedCount(1));

    /* Solar-system planet derelicts all support planet scaling */
    {
        const char *planets[] = { "Saturn", "Neptune", "Mercury", "Venus", "Earth", "Mars", "Jupiter", "Uranus" };
        size_t pi;
        for (pi = 0; pi < sizeof(planets) / sizeof(planets[0]); pi++)
        {
            sdword pIdx;
            assert(levelDocIsPlanetDerelict(planets[pi]));
            pIdx = levelDocAddDerelict(&ed->doc, planets[pi], pos, 0.0f, 0.0f);
            assert(pIdx >= 0);
            assert(levelDocSetDerelictScale(&ed->doc, pIdx, 1.50f));
            assert(levelDocGetDerelict(&ed->doc, pIdx, &di) && fabsf(di.scale - 1.50f) < 0.01f);
        }
    }

    editorShutdown();
}

static void test_missphere_expansion_not_saved_back(void)
{
    LevelDoc doc;
    const char *src =
        "[TestMap2]\n"
        "MissionSphere    0,R1,Mothership,0.0,0.0,0.0,40000,0.0,Mothership_0.missphere,1000\n"
        "SongNumber    1\n";
    char *saved;
    size_t savedLen = 0;

    levelDocInit(&doc);
    assert(levelDocLoadFromText(&doc, src, strlen(src)));
    assert(levelDocAddTransientEntry(&doc, "Ships", ",0.0,0.0,0.0,0.0,R1,Mothership,1,NULL_FORMATION|?|?,?,?") >= 0);
    assert(levelDocCountKind(&doc, LD_SHIPS) == 1);

    saved = levelDocSaveToText(&doc, &savedLen);
    assert(saved != NULL);
    assert(strstr(saved, "Ships") == NULL);
    assert(strstr(saved, "MissionSphere") != NULL);
    assert(strcmp(saved, src) == 0);

    free(saved);
    levelDocFree(&doc);
}

static void test_mothership_missphere_and_parade_placement(void)
{
    EditorState *ed = editorGet();
    const char *dir = "/tmp/hw_test_ms_parade";
    char levelPath[256];
    char spherePath[256];
    real32 msPos[3] = { 10000.0f, -5000.0f, 500.0f };
    real32 movedPos[3] = { 12000.0f, -4000.0f, 500.0f };
    real32 freePos[3] = { 15000.0f, -2000.0f, 100.0f };
    LevelDoc msDoc;
    LevelShipInfo si;
    sdword msCount = 0, paradeCount = 0, freeCount = 0, i;

    mkdir(dir, 0755);
    snprintf(levelPath, sizeof(levelPath), "%s/parade2.level", dir);
    snprintf(spherePath, sizeof(spherePath), "%s/Mothership_0.missphere", dir);
    remove(levelPath);
    remove(spherePath);

    editorInit();
    assert(editorNewDocument());
    editorSetSkirmishMode(TRUE);
    assert(editorSaveAs(levelPath));

    /* Placing a Mothership stages MissionSphere at (0,0,0) + default parade fleet without writing disk yet */
    assert(editorSyncMothershipMissionSphere(0, "R1", msPos, 90.0f, TRUE));
    assert(ed->dirty);
    assert(levelDocCountKind(&ed->doc, LD_MISSION_SPHERE) == 1);
    {
        FILE *fp = fopen(spherePath, "rb");
        assert(fp == NULL); /* must NOT write to disk before explicit editorSave() */
    }
    assert(editorSave());
    {
        real32 origin[3];
        sdword msIdx = levelDocFindKind(&ed->doc, LD_MISSION_SPHERE, 0);
        assert(msIdx >= 0);
        assert(levelDocGetPosition(&ed->doc, msIdx, origin));
        assert(fabsf(origin[0]) < 0.01f && fabsf(origin[1]) < 0.01f && fabsf(origin[2]) < 0.01f);
    }

    levelDocInit(&msDoc);
    assert(levelDocLoadFromFile(&msDoc, spherePath));
    for (i = 0; i < msDoc.count; i++)
    {
        if (levelDocGetShip(&msDoc, i, &si))
        {
            if (strcmp(si.shipType, "Mothership") == 0)
            {
                msCount++;
                assert(fabsf(si.position[0] - msPos[0]) < 1.0f);
                assert(fabsf(si.position[1] - msPos[1]) < 1.0f);
            }
            else
            {
                paradeCount++;
            }
        }
    }
    assert(msCount == 1);
    assert(paradeCount == 3); /* LightInterceptor, ResourceCollector, ResearchShip */
    levelDocFree(&msDoc);

    /* Moving the Mothership + free-placing a ship stages both in memory until explicit save */
    assert(editorSyncMothershipMissionSphere(0, "R1", movedPos, 90.0f, FALSE));
    assert(levelDocCountKind(&ed->doc, LD_MISSION_SPHERE) == 1);
    assert(editorAddShipToMissionSphere(0, "R1", "HeavyCruiser", freePos, 45.0f, 1));
    assert(editorSave());
    levelDocInit(&msDoc);
    assert(levelDocLoadFromFile(&msDoc, spherePath));
    msCount = 0;
    for (i = 0; i < msDoc.count; i++)
    {
        if (levelDocGetShip(&msDoc, i, &si))
        {
            if (strcmp(si.shipType, "Mothership") == 0)
            {
                msCount++;
                assert(fabsf(si.position[0] - movedPos[0]) < 1.0f);
            }
            else if (strcmp(si.shipType, "HeavyCruiser") == 0)
            {
                freeCount++;
                assert(fabsf(si.position[0] - freePos[0]) < 1.0f);
                assert(fabsf(si.position[1] - freePos[1]) < 1.0f);
            }
        }
    }
    assert(msCount == 1);
    assert(freeCount == 1);
    levelDocFree(&msDoc);

    /* Minor-faction ship routed to ResourceSphere (-1): auto-creates MissionSphere -1 at (0,0,0),
       adds IncludeShips, stages in memory until explicit editorSave() */
    {
        real32 p3Pos[3] = { -5000.0f, 3000.0f, 0.0f };
        char rsPath[256];
        FILE *fp;
        snprintf(rsPath, sizeof(rsPath), "%s/ResourceSphere_0.missphere", dir);
        remove(rsPath);
        levelDocAddEntry(&ed->doc, "ExcludeShips", "P3,All");
        assert(editorAddShipToResourceSphere("P3", "P3Megaship", p3Pos, 180.0f, 1));
        fp = fopen(rsPath, "rb");
        assert(fp == NULL); /* staged until Ctrl+S */
        assert(editorSave());
        levelDocInit(&msDoc);
        assert(levelDocLoadFromFile(&msDoc, rsPath));
        assert(levelDocCountKind(&msDoc, LD_SHIPS) == 1);
        levelDocFree(&msDoc);
        remove(rsPath);
    }

    remove(levelPath);
    remove(spherePath);
    editorShutdown();
}

static void test_resourcesphere_missionman_and_offset(void)
{
    EditorState *ed = editorGet();
    const char *dir = "/tmp/hw_test_rs_mm";
    char mmLevel[256], mmSphere[256];
    char nmLevel[256], nmSphere[256];
    real32 wp[3] = { 1000.0f, -2000.0f, 500.0f };
    LevelDoc rsDoc;
    LevelShipInfo si;
    FILE *fp;
    sdword sIdx;

    mkdir(dir, 0755);
    snprintf(mmLevel, sizeof(mmLevel), "%s/mm_test2.level", dir);
    snprintf(mmSphere, sizeof(mmSphere), "%s/ResourceSphere_3.missphere", dir);
    snprintf(nmLevel, sizeof(nmLevel), "%s/nm_test2.level", dir);
    snprintf(nmSphere, sizeof(nmSphere), "%s/ResourceSphere_3.missphere", dir);
    remove(mmLevel);
    remove(mmSphere);
    remove(nmLevel);

    /* 1. MissionMan map with non-zero ResourceSphere origin: .missphere stores world coords directly */
    fp = fopen(mmLevel, "wb");
    assert(fp != NULL);
    fputs("; MissionMan script, test\n"
          "[MM Test]\n"
          "MissionSphere    -1,?,ResourceSphere,-13000.0,24000.0,0.0,30000.0,0.0,ResourceSphere_3.missphere,1000\n"
          "ExcludeShips    P3,All\n", fp);
    fclose(fp);

    editorInit();
    assert(editorOpenLevel(mmLevel));
    assert(editorAddShipToResourceSphere("P3", "P3Megaship", wp, 0.0f, 1));
    assert(editorSave());

    /* Verify IncludeShips P3,P3Megaship was persisted in the .level file */
    {
        LevelDoc savedLvl;
        bool32 foundInclude = FALSE;
        sdword k;
        levelDocInit(&savedLvl);
        assert(levelDocLoadFromFile(&savedLvl, mmLevel));
        for (k = 0; k < savedLvl.count; k++)
        {
            const LevelEntry *e = levelDocGetEntry(&savedLvl, k);
            if (e != NULL && e->keyword != NULL && strcasecmp(e->keyword, "IncludeShips") == 0 &&
                e->args != NULL && strstr(e->args, "P3Megaship") != NULL)
            {
                foundInclude = TRUE;
                break;
            }
        }
        assert(foundInclude);
        levelDocFree(&savedLvl);
    }

    levelDocInit(&rsDoc);
    assert(levelDocLoadFromFile(&rsDoc, mmSphere));
    sIdx = levelDocFindKind(&rsDoc, LD_SHIPS, 0);
    assert(sIdx >= 0 && levelDocGetShip(&rsDoc, sIdx, &si));
    assert(fabsf(si.position[0] - 1000.0f) < 1.0f);
    assert(fabsf(si.position[1] - (-2000.0f)) < 1.0f);
    assert(fabsf(si.position[2] - 500.0f) < 1.0f);
    levelDocFree(&rsDoc);

    /* 2. Non-MissionMan map with non-zero ResourceSphere origin: stores sphere-local and expands back to world */
    remove(nmSphere);
    fp = fopen(nmLevel, "wb");
    assert(fp != NULL);
    fputs("[Non-MM Test]\n"
          "MissionSphere    -1,?,-13000.0,24000.0,0.0,30000.0,0.0,ResourceSphere_3.missphere,1000\n"
          "ExcludeShips    P3,All\n", fp);
    fclose(fp);

    assert(editorOpenLevel(nmLevel));
    assert(editorAddShipToResourceSphere("P3", "P3Megaship", wp, 0.0f, 1));
    assert(editorSave());

    levelDocInit(&rsDoc);
    assert(levelDocLoadFromFile(&rsDoc, nmSphere));
    sIdx = levelDocFindKind(&rsDoc, LD_SHIPS, 0);
    assert(sIdx >= 0 && levelDocGetShip(&rsDoc, sIdx, &si));
    assert(fabsf(si.position[0] - 14000.0f) < 1.0f);
    assert(fabsf(si.position[1] - (-26000.0f)) < 1.0f);
    levelDocFree(&rsDoc);

    /* Re-opening expands sphere-local back to world coords (1000, -2000, 500) */
    assert(editorOpenLevel(nmLevel));
    sIdx = levelDocFindKind(&ed->doc, LD_SHIPS, 0);
    assert(sIdx >= 0 && levelDocGetShip(&ed->doc, sIdx, &si));
    assert(fabsf(si.position[0] - 1000.0f) < 1.0f);
    assert(fabsf(si.position[1] - (-2000.0f)) < 1.0f);
    assert(fabsf(si.position[2] - 500.0f) < 1.0f);

    remove(mmLevel);
    remove(nmLevel);
    remove(nmSphere);
    editorShutdown();
}

static void test_save_as_copies_sibling_misspheres(void)
{
    EditorState *ed = editorGet();
    const char *srcDir = "/tmp/hw_test_saveas_src";
    const char *dstDir = "/tmp/hw_test_saveas_dst";
    char srcLevel[256], srcM0[256], srcR3[256];
    char dstLevel[256], dstM0[256], dstR3[256];
    FILE *fp;

    mkdir(srcDir, 0755);
    mkdir(dstDir, 0755);
    snprintf(srcLevel, sizeof(srcLevel), "%s/orig2.level", srcDir);
    snprintf(srcM0, sizeof(srcM0), "%s/Mothership_0.missphere", srcDir);
    snprintf(srcR3, sizeof(srcR3), "%s/ResourceSphere_3.missphere", srcDir);
    snprintf(dstLevel, sizeof(dstLevel), "%s/copy2.level", dstDir);
    snprintf(dstM0, sizeof(dstM0), "%s/Mothership_0.missphere", dstDir);
    snprintf(dstR3, sizeof(dstR3), "%s/ResourceSphere_3.missphere", dstDir);
    remove(dstLevel);
    remove(dstM0);
    remove(dstR3);

    fp = fopen(srcLevel, "wb");
    assert(fp != NULL);
    fputs("; MissionMan script, test\n"
          "[Orig2]\n"
          "MissionSphere    -1,?,ResourceSphere,0.0,0.0,0.0,30000.0,0.0,ResourceSphere_3.missphere,1000\n"
          "MissionSphere    0,R1,Mothership,0.0,0.0,0.0,30000.0,0.0,Mothership_0.missphere,5000\n", fp);
    fclose(fp);

    fp = fopen(srcM0, "wb");
    assert(fp != NULL);
    fputs("Ships    ,1000.0,0.0,0.0,0.0,R1,Mothership,1,PARADE_FORMATION|?|?,?,?\n", fp);
    fclose(fp);

    fp = fopen(srcR3, "wb");
    assert(fp != NULL);
    fputs("Ships    ,2000.0,500.0,0.0,0.0,P3,P3Megaship,1,NULL_FORMATION|?|?,?,?\n", fp);
    fclose(fp);

    editorInit();
    assert(editorOpenLevel(srcLevel));
    assert(levelDocCountKind(&ed->doc, LD_SHIPS) == 2);
    assert(editorSaveAs(dstLevel));

    /* Both sibling .missphere files must be copied to the new directory */
    fp = fopen(dstM0, "rb");
    assert(fp != NULL);
    fclose(fp);
    fp = fopen(dstR3, "rb");
    assert(fp != NULL);
    fclose(fp);

    /* Re-opening the saved copy expands both ships cleanly */
    assert(editorOpenLevel(dstLevel));
    assert(levelDocCountKind(&ed->doc, LD_SHIPS) == 2);

    remove(srcLevel);
    remove(srcM0);
    remove(srcR3);
    remove(dstLevel);
    remove(dstM0);
    remove(dstR3);
    editorShutdown();
}

static void test_skirmish_name_with_digit_suffix(void)
{
    char out[128];

    /* Map names with digits followed by a suffix (e.g. coliseo2_custom, custom_coliseo2_custom)
       must keep their full name rather than truncating at the digit. */
    assert(editorExtractSkirmishNameFromPath(
        "GameData/MultiPlayer/custom_coliseo2_custom/custom_coliseo2_custom.level",
        out, sizeof(out)));
    assert(strcmp(out, "custom_coliseo2_custom") == 0);

    assert(editorExtractSkirmishNameFromPath(
        "GameData/MultiPlayer/coliseo2_custom/coliseo2_custom.level",
        out, sizeof(out)));
    assert(strcmp(out, "coliseo2_custom") == 0);

    assert(editorExtractSkirmishNameFromPath(
        "GameData/MultiPlayer/gardensalad4/gardensalad4.level",
        out, sizeof(out)));
    assert(strcmp(out, "gardensalad4") == 0);

    /* Trailing-digit rule mirrors ScenPick.c: only substitute %d when the digit ends the name. */
    {
        struct { const char *name; const char *expected; } cases[] = {
            { "custom_coliseo2_custom", "custom_coliseo2_custom" },
            { "coliseo2_custom",        "coliseo2_custom" },
            { "gardensalad4",           "gardensalad%d" },
            { "StdGame2",               "StdGame%d" },
        };
        size_t i;
        for (i = 0; i < sizeof(cases) / sizeof(cases[0]); i++)
        {
            char spec[128] = "";
            const char *p;
            for (p = cases[i].name; *p != '\0'; p++)
            {
                if (*p >= '0' && *p <= '9')
                {
                    if (p[1] == '\0')
                    {
                        size_t prefix = (size_t)(p - cases[i].name);
                        memcpy(spec, cases[i].name, prefix);
                        strcpy(spec + prefix, "%d");
                    }
                    else
                    {
                        snprintf(spec, sizeof(spec), "%s", cases[i].name);
                    }
                }
            }
            assert(strcmp(spec, cases[i].expected) == 0);
        }
    }
}

static void test_delete_missphere_ship_persists_on_save(void)
{
    EditorState *ed = editorGet();
    const char *dir = "/tmp/hw_test_del_ms";
    char levelPath[256], spherePath[256];
    LevelDoc rsDoc;
    FILE *fp;
    sdword shipIdx;

    mkdir(dir, 0755);
    snprintf(levelPath, sizeof(levelPath), "%s/deltest2.level", dir);
    snprintf(spherePath, sizeof(spherePath), "%s/ResourceSphere_3.missphere", dir);
    remove(levelPath);
    remove(spherePath);

    fp = fopen(levelPath, "wb");
    assert(fp != NULL);
    fputs("; MissionMan script, test\n"
          "[Delete Test]\n"
          "MissionSphere    -1,?,ResourceSphere,0.0,0.0,0.0,30000.0,0.0,ResourceSphere_3.missphere,1000\n", fp);
    fclose(fp);

    fp = fopen(spherePath, "wb");
    assert(fp != NULL);
    fputs("Ships    ,1000.0,0.0,0.0,0.0,P3,P3Megaship,1,NULL_FORMATION|?|?,?,?\n"
          "Ships    ,2000.0,0.0,0.0,0.0,P3,P3Frigate,1,NULL_FORMATION|?|?,?,?\n", fp);
    fclose(fp);

    editorInit();
    assert(editorOpenLevel(levelPath));
    assert(levelDocCountKind(&ed->doc, LD_SHIPS) == 2);

    /* Delete the first expanded .missphere ship (P3Megaship) */
    shipIdx = levelDocFindKind(&ed->doc, LD_SHIPS, 0);
    assert(shipIdx >= 0);
    editorSelect(shipIdx);
    assert(editorDeleteSelected());
    assert(levelDocCountKind(&ed->doc, LD_SHIPS) == 1);

    /* Disk must still have 2 ships before explicit save */
    levelDocInit(&rsDoc);
    assert(levelDocLoadFromFile(&rsDoc, spherePath));
    assert(levelDocCountKind(&rsDoc, LD_SHIPS) == 2);
    levelDocFree(&rsDoc);

    /* After editorSave(), only 1 ship remains on disk and after reload */
    assert(editorSave());
    levelDocInit(&rsDoc);
    assert(levelDocLoadFromFile(&rsDoc, spherePath));
    assert(levelDocCountKind(&rsDoc, LD_SHIPS) == 1);
    levelDocFree(&rsDoc);

    assert(editorOpenLevel(levelPath));
    assert(levelDocCountKind(&ed->doc, LD_SHIPS) == 1);

    remove(levelPath);
    remove(spherePath);
    editorShutdown();
}

static void test_skybox_selection(void)
{
    EditorState *ed = editorGet();
    char name[64];
    real32 theta = -1.0f, phi = -1.0f;
    sdword count;

    editorInit();
    assert(editorNewDocument());

    count = editorGetSkyboxCount();
    assert(count == 16);
    assert(editorFindSkyboxIndex("default") == 0);
    assert(editorFindSkyboxIndex("ez01") == 1);
    assert(editorFindSkyboxIndex("ez02") == 2);
    assert(editorFindSkyboxIndex("ez03") == -1);
    assert(editorFindSkyboxIndex("ez04.btg") == 3);
    assert(editorFindSkyboxIndex("ez16") == 15);

    /* Unset Background defaults to "default" */
    assert(!editorGetMapBackground(name, sizeof(name), &theta, &phi));
    assert(strcmp(name, "default") == 0);

    /* Setting strips optional .btg extension and preserves theta/phi */
    assert(editorSetMapBackground("ez08.btg", 180.0f, 15.0f));
    assert(editorGetMapBackground(name, sizeof(name), &theta, &phi));
    assert(strcmp(name, "ez08") == 0);
    assert(fabsf(theta - 180.0f) < 0.01f);
    assert(fabsf(phi - 15.0f) < 0.01f);

    /* Cycling skips missing ez03 and wraps cleanly while preserving theta/phi */
    assert(editorSetMapBackground("ez02", 90.0f, -5.0f));
    assert(editorCycleMapBackground(1));
    assert(editorGetMapBackground(name, sizeof(name), &theta, &phi));
    assert(strcmp(name, "ez04") == 0);
    assert(fabsf(theta - 90.0f) < 0.01f);
    assert(fabsf(phi - (-5.0f)) < 0.01f);
    assert(editorCycleMapBackground(-1));
    assert(editorGetMapBackground(name, sizeof(name), &theta, &phi));
    assert(strcmp(name, "ez02") == 0);

    /* Adjusting Background wraps from ez16 back to default */
    assert(editorSetMapBackground("ez16", 180.0f, 0.0f));
    assert(editorCycleMapBackground(1));
    assert(editorGetMapBackground(name, sizeof(name), &theta, &phi));
    assert(strcmp(name, "default") == 0);

    (void)ed;
    editorShutdown();
}

int main(void)
{
    test_lossless_roundtrip();
    test_editor_undo_picking_and_playtest_restore();
    test_resources_derelicts_hazards_and_map_params();
    test_live_entity_sync_generalized();
    test_editor_import_external_map();
    test_map_title_and_description();
    test_outliner_scrolling();
    test_template_requires_new_name_and_clears_index();
    test_planet_derelict_scaling();
    test_missphere_expansion_not_saved_back();
    test_mothership_missphere_and_parade_placement();
    test_resourcesphere_missionman_and_offset();
    test_save_as_copies_sibling_misspheres();
    test_skirmish_name_with_digit_suffix();
    test_delete_missphere_ship_persists_on_save();
    test_skybox_selection();
    puts("test_leveldoc_editor: OK");
    return 0;
}
