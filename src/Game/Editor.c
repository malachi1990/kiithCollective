#include "Editor.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <direct.h>
#include <io.h>
#else
#include <dirent.h>
#include <errno.h>
#include <sys/stat.h>
#endif

#include "Campaign.h"
#include "EngineAPI.h"
#include "Faction.h"
#include "MapBundle.h"
#include "MissionScript.h"
#include "ModManager.h"
#include "ObjTypes.h"

static EditorState g_ed;
static sdword g_outlinerScroll = 0;
static bool32 g_outlinerFollowSelected = FALSE;

EditorState *editorGet(void)
{
    return &g_ed;
}

static void editorSetStatus(const char *msg)
{
    snprintf(g_ed.status, sizeof(g_ed.status), "%s", msg);
}

static void editorClearUndo(void)
{
    sdword i;
    for (i = 0; i < g_ed.undoCount; i++)
    {
        levelDocFree(&g_ed.undo[i]);
    }
    g_ed.undoCount = 0;
}

static void editorResetCamera(void)
{
    g_ed.camYaw = 0.6f;
    g_ed.camPitch = 0.5f;
    g_ed.camDist = 60000.0f;
    g_ed.camFovDeg = 90.0f;
    g_ed.camTarget[0] = g_ed.camTarget[1] = g_ed.camTarget[2] = 0.0f;
    g_ed.moveStep = 500.0f;
}

void editorInit(void)
{
    memset(&g_ed, 0, sizeof(g_ed));
    g_ed.selected = -1;
    g_ed.skirmishIndex = -1;
    editorResetCamera();
    editorScanSkirmishMaps();
    editorSetStatus("Editor ready");
}

#define ED_MAX_PENDING_SPHERES 16

typedef struct
{
    bool32 used;
    char sphereFile[128];
    LevelDoc doc;
} PendingMissionSphere;

static PendingMissionSphere g_pendingSpheres[ED_MAX_PENDING_SPHERES];

static void edClearPendingSpheres(void)
{
    sdword i;
    for (i = 0; i < ED_MAX_PENDING_SPHERES; i++)
    {
        if (g_pendingSpheres[i].used)
        {
            levelDocFree(&g_pendingSpheres[i].doc);
            g_pendingSpheres[i].used = FALSE;
            g_pendingSpheres[i].sphereFile[0] = '\0';
        }
    }
}

static bool32 edFlushPendingSpheres(const char *levelPath);

void editorShutdown(void)
{
    if (g_ed.playtesting)
    {
        editorEndPlaytest();
    }
    editorClearUndo();
    edClearPendingSpheres();
    if (g_ed.hasDoc)
    {
        levelDocFree(&g_ed.doc);
    }
    memset(&g_ed, 0, sizeof(g_ed));
    g_ed.selected = -1;
}

void editorSetActive(bool32 active)
{
    g_ed.active = active;
    if (active)
    {
        hwEngineSetSimPaused(TRUE);
        if (!g_ed.hasDoc)
        {
            if (!editorLoadCurrentCampaignMission())
            {
                editorNewDocument();
            }
        }
    }
    else
    {
        hwEngineSetSimPaused(FALSE);
    }
}

bool32 editorIsActive(void)
{
    return g_ed.active;
}

bool32 editorNewDocument(void)
{
    static const char *header = "; New level created with the in-engine editor\n";
    if (g_ed.hasDoc)
    {
        levelDocFree(&g_ed.doc);
    }
    editorClearUndo();
    edClearPendingSpheres();
    if (!levelDocLoadFromText(&g_ed.doc, header, strlen(header)))
    {
        g_ed.hasDoc = FALSE;
        return FALSE;
    }
    g_ed.hasDoc = TRUE;
    g_ed.dirty = FALSE;
    g_ed.selected = -1;
    g_ed.docPath[0] = '\0';
    editorResetCamera();
    editorSetStatus("New document");
    return TRUE;
}

static void editorFrameMissionStart(void)
{
    sdword i;
    real32 initDist = levelDocGetPropFloat(&g_ed.doc, "smInitialDistance", 60000.0f);
    bool32 foundStart = FALSE;
    real32 startPos[3] = { 0.0f, 0.0f, 0.0f };

    if (initDist < 5000.0f) initDist = 60000.0f;
    g_ed.camDist = initDist;
    g_ed.camYaw = 0.6f;
    g_ed.camPitch = 0.45f;

    /* 1. Prefer StartPointPlayer AIPoint */
    for (i = 0; i < g_ed.doc.count; i++)
    {
        const LevelEntry *e = levelDocGetEntry(&g_ed.doc, i);
        if (e != NULL && e->kind == LD_AIPOINT)
        {
            char lbl[48] = "";
            if (levelDocGetField(&g_ed.doc, i, 0, lbl, sizeof(lbl)) &&
                strcasecmp(lbl, "StartPointPlayer") == 0 &&
                levelDocGetPosition(&g_ed.doc, i, startPos))
            {
                foundStart = TRUE;
                break;
            }
        }
    }

    /* 2. Fallback: first player Mothership / Ship or MissionSphere */
    if (!foundStart)
    {
        for (i = 0; i < g_ed.doc.count; i++)
        {
            const LevelEntry *e = levelDocGetEntry(&g_ed.doc, i);
            LevelShipInfo si;
            if (e != NULL && e->kind == LD_SHIPS && levelDocGetShip(&g_ed.doc, i, &si))
            {
                if (strcasecmp(si.shipType, "Mothership") == 0 || !foundStart)
                {
                    startPos[0] = si.position[0];
                    startPos[1] = si.position[1];
                    startPos[2] = si.position[2];
                    foundStart = TRUE;
                    if (strcasecmp(si.shipType, "Mothership") == 0) break;
                }
            }
        }
    }

    if (!foundStart)
    {
        for (i = 0; i < g_ed.doc.count; i++)
        {
            const LevelEntry *e = levelDocGetEntry(&g_ed.doc, i);
            if (e != NULL && (e->kind == LD_MISSION_SPHERE || e->kind == LD_RESOURCES) &&
                levelDocGetPosition(&g_ed.doc, i, startPos))
            {
                foundStart = TRUE;
                break;
            }
        }
    }

    g_ed.camTarget[0] = startPos[0];
    g_ed.camTarget[1] = startPos[1];
    g_ed.camTarget[2] = startPos[2];
}

static bool32 edEndsWithIgnoreCase(const char *s, const char *suffix)
{
    size_t sl, sufl;
    if (s == NULL || suffix == NULL) return FALSE;
    sl = strlen(s);
    sufl = strlen(suffix);
    if (sl < sufl) return FALSE;
    return (strcasecmp(s + sl - sufl, suffix) == 0) ? TRUE : FALSE;
}

static bool32 edResolveMissionSphereFile(const char *missionPath, const char *sphereFile, char *outPath, size_t outMax)
{
    char dir[ED_PATH_MAX];
    char lower[256];
    const char *slash = NULL, *bslash = NULL, *last = NULL;
    size_t dirLen = 0, i;
    FILE *fp;

    if (sphereFile == NULL || sphereFile[0] == '\0' || outPath == NULL || outMax == 0)
    {
        return FALSE;
    }
    if (missionPath != NULL)
    {
        slash = strrchr(missionPath, '/');
        bslash = strrchr(missionPath, '\\');
        last = (slash > bslash) ? slash : bslash;
        if (last != NULL)
        {
            dirLen = (size_t)(last - missionPath + 1);
            if (dirLen >= sizeof(dir)) dirLen = sizeof(dir) - 1;
            memcpy(dir, missionPath, dirLen);
        }
    }
    dir[dirLen] = '\0';

    snprintf(lower, sizeof(lower), "%s", sphereFile);
    for (i = 0; lower[i] != '\0'; i++)
    {
        lower[i] = (char)tolower((unsigned char)lower[i]);
    }

    /* 1. Direct relative to mission directory */
    snprintf(outPath, outMax, "%s%s", dir, sphereFile);
    fp = fopen(outPath, "rb");
    if (fp != NULL) { fclose(fp); return TRUE; }

    /* 2. Lowercase filename relative to mission directory (Linux case-sensitive FS) */
    snprintf(outPath, outMax, "%s%s", dir, lower);
    fp = fopen(outPath, "rb");
    if (fp != NULL) { fclose(fp); return TRUE; }

    /* 3. VFS resolution */
    {
        char vfsTry[ED_PATH_MAX];
        snprintf(vfsTry, sizeof(vfsTry), "%s%s", dir, sphereFile);
        if (vfsResolveReadPath(vfsTry, outPath, outMax)) return TRUE;
        snprintf(vfsTry, sizeof(vfsTry), "%s%s", dir, lower);
        if (vfsResolveReadPath(vfsTry, outPath, outMax)) return TRUE;
        if (vfsResolveReadPath(sphereFile, outPath, outMax)) return TRUE;
        if (vfsResolveReadPath(lower, outPath, outMax)) return TRUE;
    }
    return FALSE;
}

static bool32 edDocIsMissionMan(const LevelDoc *doc)
{
    sdword i;
    if (doc == NULL)
    {
        return FALSE;
    }
    for (i = 0; i < doc->count; i++)
    {
        const LevelEntry *e = levelDocGetEntry(doc, i);
        if (e == NULL || e->deleted || e->raw == NULL)
        {
            continue;
        }
        return (strncmp(e->raw, "; MissionMan", 12) == 0) ? TRUE : FALSE;
    }
    return FALSE;
}

static real32 edSphereRotRad(const real32 sphereOrigin[3], real32 sphereRotDeg)
{
    if (sphereRotDeg >= 1000.0f)
    {
        return atan2f(sphereOrigin[1], sphereOrigin[0]) - 1.5707963267948966f;
    }
    return sphereRotDeg * 0.017453292519943295f;
}

static void edSphereLocalToWorld(const real32 localPos[3], const real32 sphereOrigin[3],
                                 real32 sphereRotDeg, real32 outWorld[3])
{
    real32 rad = edSphereRotRad(sphereOrigin, sphereRotDeg);
    real32 c = cosf(rad);
    real32 s = sinf(rad);
    outWorld[0] = localPos[0] * c - localPos[1] * s + sphereOrigin[0];
    outWorld[1] = localPos[0] * s + localPos[1] * c + sphereOrigin[1];
    outWorld[2] = localPos[2] + sphereOrigin[2];
}

static sdword edMissionSpherePosBase(const LevelDoc *doc, sdword entryIdx)
{
    char f2[64];
    char *endp = NULL;
    if (!levelDocGetField(doc, entryIdx, 2, f2, sizeof(f2)) || f2[0] == '\0')
    {
        return 3;
    }
    (void)strtod(f2, &endp);
    return (endp != NULL && endp != f2 && *endp == '\0') ? 2 : 3;
}

static void edExpandMissionSpheres(LevelDoc *doc, const char *missionPath)
{
    sdword origCount;
    sdword i;
    bool32 isMissionMan;
    if (doc == NULL)
    {
        return;
    }
    isMissionMan = edDocIsMissionMan(doc);
    origCount = doc->count;
    for (i = 0; i < origCount; i++)
    {
        const LevelEntry *e = levelDocGetEntry(doc, i);
        sdword nf, f;
        real32 sphereOrigin[3] = { 0.0f, 0.0f, 0.0f };
        real32 sphereRotDeg = 0.0f;
        char tmp[64];
        if (e == NULL || e->keyword == NULL || strcasecmp(e->keyword, "MissionSphere") != 0)
        {
            continue;
        }
        if (!isMissionMan)
        {
            sdword posBase = edMissionSpherePosBase(doc, i);
            if (levelDocGetField(doc, i, posBase, tmp, sizeof(tmp))) sphereOrigin[0] = (real32)strtod(tmp, NULL);
            if (levelDocGetField(doc, i, posBase + 1, tmp, sizeof(tmp))) sphereOrigin[1] = (real32)strtod(tmp, NULL);
            if (levelDocGetField(doc, i, posBase + 2, tmp, sizeof(tmp))) sphereOrigin[2] = (real32)strtod(tmp, NULL);
            if (levelDocGetField(doc, i, posBase + 4, tmp, sizeof(tmp))) sphereRotDeg = (real32)strtod(tmp, NULL);
        }
        nf = levelDocFieldCount(doc, i);
        for (f = 0; f < nf; f++)
        {
            char fieldBuf[256];
            char spherePath[ED_PATH_MAX];
            LevelDoc sphereDoc;
            if (!levelDocGetField(doc, i, f, fieldBuf, sizeof(fieldBuf)))
            {
                continue;
            }
            if (!edEndsWithIgnoreCase(fieldBuf, ".missphere"))
            {
                continue;
            }
            if (edResolveMissionSphereFile(missionPath, fieldBuf, spherePath, sizeof(spherePath)) &&
                levelDocLoadFromFile(&sphereDoc, spherePath))
            {
                sdword j;
                for (j = 0; j < sphereDoc.count; j++)
                {
                    const LevelEntry *se = levelDocGetEntry(&sphereDoc, j);
                    if (se != NULL && se->keyword != NULL && se->keyword[0] != '\0' && editorIsEntity(se->kind))
                    {
                        sdword addedIdx = levelDocAddTransientEntry(doc, se->keyword, se->args);
                        if (addedIdx >= 0)
                        {
                            levelDocSetEntrySphereRef(doc, addedIdx, fieldBuf, j);
                            if (!isMissionMan)
                            {
                                real32 lpos[3], wpos[3];
                                if (levelDocGetPosition(doc, addedIdx, lpos))
                                {
                                    edSphereLocalToWorld(lpos, sphereOrigin, sphereRotDeg, wpos);
                                    levelDocSetPosition(doc, addedIdx, wpos);
                                }
                            }
                        }
                    }
                }
                levelDocFree(&sphereDoc);
            }
            break;
        }
    }
}

bool32 editorOpenLevel(const char *path)
{
    LevelDoc loaded;
    char resolved[ED_PATH_MAX];
    const char *usePath = path;
    if (path == NULL || path[0] == '\0')
    {
        editorSetStatus("Open failed");
        return FALSE;
    }
    if (!levelDocLoadFromFile(&loaded, usePath))
    {
        if (vfsResolveReadPath(path, resolved, sizeof(resolved)) &&
            levelDocLoadFromFile(&loaded, resolved))
        {
            usePath = resolved;
        }
        else
        {
            editorSetStatus("Open failed");
            return FALSE;
        }
    }
    edExpandMissionSpheres(&loaded, usePath);
    if (g_ed.hasDoc)
    {
        levelDocFree(&g_ed.doc);
    }
    editorClearUndo();
    edClearPendingSpheres();
    g_ed.doc = loaded;
    g_ed.hasDoc = TRUE;
    g_ed.dirty = FALSE;
    g_ed.selected = -1;
    g_outlinerScroll = 0;
    g_outlinerFollowSelected = FALSE;
    snprintf(g_ed.docPath, sizeof(g_ed.docPath), "%s", usePath);
    editorResetCamera();
    editorFrameMissionStart();
    editorSetStatus("Opened level at mission start");
    return TRUE;
}

static void edExpandHomePath(const char *path, char *out, size_t outMax);
static void edEnsureParentDirs(const char *path);

static bool32 edPathContainsCI(const char *haystack, const char *needle)
{
    size_t nlen;
    const char *p;
    if (haystack == NULL || needle == NULL) return FALSE;
    nlen = strlen(needle);
    if (nlen == 0) return FALSE;
    for (p = haystack; *p != '\0'; p++)
    {
        if (strncasecmp(p, needle, nlen) == 0) return TRUE;
    }
    return FALSE;
}

EditorMapType editorDetectMapType(const char *path)
{
    char resolved[ED_PATH_MAX];
    LevelDoc doc;
    sdword i, playerSpheres = 0, aiCount = 0;
    size_t len;

    if (path == NULL || path[0] == '\0')
    {
        return ED_MAP_TYPE_UNKNOWN;
    }
    edExpandHomePath(path, resolved, sizeof(resolved));
    if (mapBundleIsBundleFile(resolved))
    {
        return ED_MAP_TYPE_SKIRMISH;
    }
    if (!levelDocLoadFromFile(&doc, resolved))
    {
        return ED_MAP_TYPE_UNKNOWN;
    }
    for (i = 0; i < doc.count; i++)
    {
        const LevelEntry *e = levelDocGetEntry(&doc, i);
        if (e == NULL || e->deleted) continue;
        if (e->kind == LD_MISSION_SPHERE)
        {
            char pbuf[32] = "";
            if (levelDocGetField(&doc, i, 0, pbuf, sizeof(pbuf)))
            {
                sdword pnum = (sdword)strtol(pbuf, NULL, 10);
                if (pnum >= 0) playerSpheres++;
            }
        }
        else if (e->kind == LD_AIPOINT || e->kind == LD_AIPATH)
        {
            aiCount++;
        }
    }
    levelDocFree(&doc);

    if (playerSpheres >= 2 || edPathContainsCI(resolved, "/multiplayer/") || edPathContainsCI(resolved, "\\multiplayer\\"))
    {
        return ED_MAP_TYPE_SKIRMISH;
    }
    len = strlen(resolved);
    if (edPathContainsCI(resolved, "/singleplayer/") || edPathContainsCI(resolved, "\\singleplayer\\") ||
        (len >= 8 && strcasecmp(resolved + len - 8, ".mission") == 0))
    {
        return ED_MAP_TYPE_CAMPAIGN;
    }
    if (playerSpheres == 1 && aiCount > 0)
    {
        return ED_MAP_TYPE_CAMPAIGN;
    }
    return ED_MAP_TYPE_UNKNOWN;
}

static bool32 edRegisterCampaignMission(const char *levelPath, const char *overrideName)
{
    const CampaignDef *active = campaignGetActive();
    CampaignDef *mut;
    const char *slash, *fileName;
    char dir[ED_PATH_MAX];
    char id[64];
    char title[128];
    size_t dirLen, i;

    if (active == NULL || levelPath == NULL || levelPath[0] == '\0')
    {
        return FALSE;
    }
    mut = campaignFindMutableById(active->id);
    if (mut == NULL)
    {
        return FALSE;
    }

    slash = strrchr(levelPath, '/');
    if (slash == NULL) slash = strrchr(levelPath, '\\');
    if (slash != NULL)
    {
        dirLen = (size_t)(slash - levelPath + 1);
        if (dirLen >= sizeof(dir)) dirLen = sizeof(dir) - 1;
        memcpy(dir, levelPath, dirLen);
        dir[dirLen] = '\0';
        fileName = slash + 1;
    }
    else
    {
        dir[0] = '\0';
        fileName = levelPath;
    }

    snprintf(id, sizeof(id), "%s", fileName);
    for (i = 0; id[i] != '\0'; i++)
    {
        if (id[i] == '.') { id[i] = '\0'; break; }
    }
    if (id[0] == '\0') snprintf(id, sizeof(id), "imported_%d", (int)mut->num_missions);

    if (overrideName != NULL && overrideName[0] != '\0')
    {
        snprintf(title, sizeof(title), "%s", overrideName);
    }
    else if (!levelDocGetMapTitle(&g_ed.doc, title, sizeof(title)))
    {
        snprintf(title, sizeof(title), "%s", id);
    }

    for (i = 0; i < (size_t)mut->num_missions; i++)
    {
        if (strcasecmp(mut->missions[i].id, id) == 0)
        {
            snprintf(mut->missions[i].title, sizeof(mut->missions[i].title), "%s", title);
            snprintf(mut->missions[i].directory, sizeof(mut->missions[i].directory), "%s", dir);
            snprintf(mut->missions[i].level_file, sizeof(mut->missions[i].level_file), "%s", fileName);
            campaignSetCurrentMissionById(mut->missions[i].id);
            return TRUE;
        }
    }

    if (mut->num_missions >= CAMPAIGN_MAX_MISSIONS)
    {
        return FALSE;
    }
    {
        CampaignMissionDef *m = &mut->missions[mut->num_missions++];
        memset(m, 0, sizeof(*m));
        snprintf(m->id, sizeof(m->id), "%s", id);
        snprintf(m->title, sizeof(m->title), "%s", title);
        snprintf(m->directory, sizeof(m->directory), "%s", dir);
        snprintf(m->level_file, sizeof(m->level_file), "%s", fileName);
        m->render_stars = TRUE;
        campaignSetCurrentMissionById(m->id);
    }
    return TRUE;
}

bool32 editorExtractSkirmishNameFromPath(const char *path, char *outName, size_t outMax)
{
    char resolved[ED_PATH_MAX];
    const char *slash, *base;
    size_t i;

    if (outName == NULL || outMax == 0)
    {
        return FALSE;
    }
    outName[0] = '\0';
    if (path == NULL || path[0] == '\0')
    {
        return FALSE;
    }
    edExpandHomePath(path, resolved, sizeof(resolved));
    if (mapBundleIsBundleFile(resolved))
    {
        if (mapBundleReadInfo(resolved, outName, outMax, NULL, 0, NULL) && outName[0] != '\0')
        {
            return TRUE;
        }
    }
    slash = strrchr(resolved, '/');
    if (slash == NULL) slash = strrchr(resolved, '\\');
    base = (slash != NULL) ? (slash + 1) : resolved;
    snprintf(outName, outMax, "%s", base);
    for (i = strlen(outName); i > 0; i--)
    {
        if (outName[i - 1] == '.')
        {
            outName[i - 1] = '\0';
            break;
        }
    }
    return (outName[0] != '\0') ? TRUE : FALSE;
}

bool32 editorValidateSkirmishName(const char *name, char *outErr, size_t outErrMax)
{
    size_t len, i;
    char last;
    sdword count;

    if (outErr != NULL && outErrMax > 0)
    {
        outErr[0] = '\0';
    }
    if (name == NULL || name[0] == '\0')
    {
        if (outErr != NULL && outErrMax > 0)
            snprintf(outErr, outErrMax, "Name required. End with players 2-8 (e.g. MyMap4)");
        return FALSE;
    }
    if (name[0] == '.')
    {
        if (outErr != NULL && outErrMax > 0)
            snprintf(outErr, outErrMax, "Name cannot start with '.' (e.g. MyMap4)");
        return FALSE;
    }
    len = strlen(name);
    if (len >= 64)
    {
        if (outErr != NULL && outErrMax > 0)
            snprintf(outErr, outErrMax, "Name too long (max 63 chars, e.g. MyMap4)");
        return FALSE;
    }
    for (i = 0; i < len; i++)
    {
        char c = name[i];
        bool32 ok = ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                     (c >= '0' && c <= '9') || c == '_' || c == '-') ? TRUE : FALSE;
        if (!ok)
        {
            if (outErr != NULL && outErrMax > 0)
                snprintf(outErr, outErrMax, "Use only A-Z, 0-9, _ or - (e.g. MyMap4)");
            return FALSE;
        }
    }
    last = name[len - 1];
    if (last < '2' || last > '8')
    {
        if (outErr != NULL && outErrMax > 0)
            snprintf(outErr, outErrMax, "Must end with player count 2-8 (e.g. MyMap4)");
        return FALSE;
    }
    count = editorScanSkirmishMaps();
    for (i = 0; i < (size_t)count; i++)
    {
        const char *existing = editorGetSkirmishMapName((sdword)i);
        if (existing != NULL && strcasecmp(existing, name) == 0)
        {
            if (outErr != NULL && outErrMax > 0)
                snprintf(outErr, outErrMax, "Map '%s' already exists. Pick a new name (e.g. MyMap6)", name);
            return FALSE;
        }
    }
    return TRUE;
}

bool32 editorImportMapAs(const char *path, const char *multiPlayerRootDir, EditorMapType mapType, const char *overrideName)
{
    char resolved[ED_PATH_MAX];
    char mapName[MAP_BUNDLE_NAME_MAX];
    char mapTitle[MAP_BUNDLE_TITLE_MAX];
    char importedLevel[ED_PATH_MAX];
    sdword maxPlayers = 2;
    sdword i, count;

    if (path == NULL || path[0] == '\0')
    {
        return FALSE;
    }

    edExpandHomePath(path, resolved, sizeof(resolved));

    if (mapType == ED_MAP_TYPE_UNKNOWN)
    {
        mapType = editorDetectMapType(resolved);
        if (mapType == ED_MAP_TYPE_UNKNOWN)
        {
            editorSetStatus("Select map type (Skirmish or Campaign)");
            return FALSE;
        }
    }

    if (mapType == ED_MAP_TYPE_CAMPAIGN)
    {
        if (!editorOpenLevel(resolved))
        {
            editorSetStatus("Failed to import campaign map");
            return FALSE;
        }
        if (overrideName != NULL && overrideName[0] != '\0')
        {
            levelDocSetMapTitle(&g_ed.doc, overrideName);
            g_ed.dirty = TRUE;
        }
        edRegisterCampaignMission(resolved, overrideName);
        g_ed.skirmishMode = FALSE;
        g_ed.skirmishIndex = -1;
        editorSetStatus("Imported campaign map");
        return TRUE;
    }

    if (multiPlayerRootDir == NULL || multiPlayerRootDir[0] == '\0')
    {
        editorSetStatus("Import failed: missing MultiPlayer directory");
        return FALSE;
    }

    {
        char candidate[MAP_BUNDLE_NAME_MAX];
        char err[160];
        if (overrideName != NULL && overrideName[0] != '\0')
        {
            snprintf(candidate, sizeof(candidate), "%s", overrideName);
        }
        else
        {
            editorExtractSkirmishNameFromPath(resolved, candidate, sizeof(candidate));
        }
        if (!editorValidateSkirmishName(candidate, err, sizeof(err)))
        {
            snprintf(g_ed.status, sizeof(g_ed.status), "%s", err);
            return FALSE;
        }
    }

    edEnsureParentDirs(multiPlayerRootDir);
    if (!mapBundleImportToDir(resolved, multiPlayerRootDir,
                              mapName, sizeof(mapName),
                              mapTitle, sizeof(mapTitle),
                              &maxPlayers))
    {
        editorSetStatus("Map import failed");
        return FALSE;
    }

    if (overrideName != NULL && overrideName[0] != '\0' && strcasecmp(mapName, overrideName) != 0)
    {
        char oldDir[ED_PATH_MAX], newDir[ED_PATH_MAX];
        char oldLevel[ED_PATH_MAX], newLevel[ED_PATH_MAX];
        snprintf(oldDir, sizeof(oldDir), "%s/%s", multiPlayerRootDir, mapName);
        snprintf(newDir, sizeof(newDir), "%s/%s", multiPlayerRootDir, overrideName);
        snprintf(oldLevel, sizeof(oldLevel), "%s/%s.level", oldDir, mapName);
        snprintf(newLevel, sizeof(newLevel), "%s/%s.level", oldDir, overrideName);
        rename(oldLevel, newLevel);
        if (rename(oldDir, newDir) == 0)
        {
            snprintf(mapName, sizeof(mapName), "%s", overrideName);
        }
    }

    snprintf(importedLevel, sizeof(importedLevel), "%s/%s/%s.level",
             multiPlayerRootDir, mapName, mapName);
    if (!editorOpenLevel(importedLevel))
    {
        editorSetStatus("Imported map, but failed to open .level");
        return FALSE;
    }

    if (overrideName != NULL && overrideName[0] != '\0')
    {
        if (levelDocSetMapTitle(&g_ed.doc, overrideName))
        {
            levelDocSaveToFile(&g_ed.doc, importedLevel);
            snprintf(mapTitle, sizeof(mapTitle), "%s", overrideName);
        }
    }

    g_ed.skirmishMode = TRUE;
    g_ed.skirmishIndex = -1;
    count = editorScanSkirmishMaps();
    for (i = 0; i < count; i++)
    {
        const char *name = editorGetSkirmishMapName(i);
        if (name != NULL && strcasecmp(name, mapName) == 0)
        {
            g_ed.skirmishIndex = i;
            break;
        }
    }

    snprintf(g_ed.status, sizeof(g_ed.status), "Imported skirmish map: %s",
             mapTitle[0] ? mapTitle : mapName);
    return TRUE;
}

bool32 editorImportMap(const char *path, const char *multiPlayerRootDir)
{
    return editorImportMapAs(path, multiPlayerRootDir, ED_MAP_TYPE_UNKNOWN, NULL);
}

bool32 editorLoadCurrentCampaignMission(void)
{
    const CampaignMissionDef *cm = campaignGetCurrentMission();
    char fullPath[ED_PATH_MAX];
    if (cm == NULL || cm->level_file[0] == '\0')
    {
        return FALSE;
    }
    snprintf(fullPath, sizeof(fullPath), "%s%s", cm->directory, cm->level_file);
    g_ed.skirmishMode = FALSE;
    return editorOpenLevel(fullPath);
}

static void edExpandHomePath(const char *path, char *out, size_t outMax)
{
    if (path != NULL && path[0] == '~' && (path[1] == '/' || path[1] == '\\'))
    {
        const char *home = getenv("HOME");
        if (home != NULL && home[0] != '\0')
        {
            snprintf(out, outMax, "%s%s", home, path + 1);
            return;
        }
    }
    snprintf(out, outMax, "%s", path ? path : "");
}

static void edEnsureParentDirs(const char *path)
{
    char buf[ED_PATH_MAX];
    size_t i;
    if (path == NULL)
    {
        return;
    }
    snprintf(buf, sizeof(buf), "%s", path);
    for (i = 1; buf[i] != '\0'; i++)
    {
        if (buf[i] == '/' || buf[i] == '\\')
        {
            char saved = buf[i];
            buf[i] = '\0';
#ifdef _WIN32
            _mkdir(buf);
#else
            mkdir(buf, 0755);
#endif
            buf[i] = saved;
        }
    }
}

static void edCopyMissingMissionSpheres(const LevelDoc *doc, const char *oldLevelPath, const char *newLevelPath)
{
    char newDir[ED_PATH_MAX];
    const char *slash, *bslash, *last;
    size_t dirLen = 0;
    sdword i;

    if (doc == NULL || oldLevelPath == NULL || oldLevelPath[0] == '\0' ||
        newLevelPath == NULL || newLevelPath[0] == '\0')
    {
        return;
    }
    slash = strrchr(newLevelPath, '/');
    bslash = strrchr(newLevelPath, '\\');
    last = (slash > bslash) ? slash : bslash;
    if (last != NULL)
    {
        dirLen = (size_t)(last - newLevelPath + 1);
        if (dirLen >= sizeof(newDir)) dirLen = sizeof(newDir) - 1;
        memcpy(newDir, newLevelPath, dirLen);
    }
    newDir[dirLen] = '\0';

    for (i = 0; i < doc->count; i++)
    {
        const LevelEntry *e = levelDocGetEntry(doc, i);
        sdword nf, f;
        if (e == NULL || e->deleted || e->keyword == NULL || strcasecmp(e->keyword, "MissionSphere") != 0)
        {
            continue;
        }
        nf = levelDocFieldCount(doc, i);
        for (f = 0; f < nf; f++)
        {
            char fieldBuf[256];
            char srcPath[ED_PATH_MAX];
            char dstPath[ED_PATH_MAX];
            FILE *checkDst;
            LevelDoc tmpSphere;
            if (!levelDocGetField(doc, i, f, fieldBuf, sizeof(fieldBuf)) ||
                !edEndsWithIgnoreCase(fieldBuf, ".missphere"))
            {
                continue;
            }
            snprintf(dstPath, sizeof(dstPath), "%s%s", newDir, fieldBuf);
            checkDst = fopen(dstPath, "rb");
            if (checkDst != NULL)
            {
                fclose(checkDst);
                break;
            }
            if (edResolveMissionSphereFile(oldLevelPath, fieldBuf, srcPath, sizeof(srcPath)) &&
                levelDocLoadFromFile(&tmpSphere, srcPath))
            {
                levelDocSaveToFile(&tmpSphere, dstPath);
                levelDocFree(&tmpSphere);
            }
            break;
        }
    }
}

bool32 editorSaveAs(const char *path)
{
    char resolved[ED_PATH_MAX];
    if (!g_ed.hasDoc || path == NULL || path[0] == '\0')
    {
        return FALSE;
    }
    edExpandHomePath(path, resolved, sizeof(resolved));
    edEnsureParentDirs(resolved);
    if (mapBundleHasExtension(resolved))
    {
        if (!mapBundleExportFromLevelDoc(&g_ed.doc, g_ed.docPath, resolved))
        {
            editorSetStatus("Bundle export failed");
            return FALSE;
        }
        g_ed.dirty = FALSE;
        editorSetStatus("Exported skirmish bundle (.hwmap)");
        return TRUE;
    }
    if (!levelDocSaveToFile(&g_ed.doc, resolved))
    {
        editorSetStatus("Save failed");
        return FALSE;
    }
    if (!edFlushPendingSpheres(resolved))
    {
        editorSetStatus("Saved level, but failed to write .missphere");
        return FALSE;
    }
    edCopyMissingMissionSpheres(&g_ed.doc, g_ed.docPath, resolved);
    snprintf(g_ed.docPath, sizeof(g_ed.docPath), "%s", resolved);
    g_ed.dirty = FALSE;
    {
        const char *slash = strrchr(resolved, '/');
        const char *bslash = strrchr(resolved, '\\');
        const char *base = (slash > bslash) ? (slash + 1) : (bslash ? bslash + 1 : resolved);
        snprintf(g_ed.status, sizeof(g_ed.status), "Saved %s", base);
    }
    return TRUE;
}

static bool32 edCleanMapBaseName(const char *raw, char *out, size_t outMax)
{
    const char *p, *end;
    size_t len;
    if (raw == NULL || out == NULL || outMax == 0)
    {
        return FALSE;
    }
    p = raw;
    while (*p == ' ' || *p == '\t') p++;
    end = p + strlen(p);
    while (end > p && (end[-1] == ' ' || end[-1] == '\t' || end[-1] == '\r' || end[-1] == '\n')) end--;
    len = (size_t)(end - p);
    if (len == 0)
    {
        out[0] = '\0';
        return FALSE;
    }
    if (len >= outMax) len = outMax - 1;
    memcpy(out, p, len);
    out[len] = '\0';
    if (len > 6 && strcasecmp(out + len - 6, ".level") == 0)
    {
        out[len - 6] = '\0';
    }
    return (out[0] != '\0') ? TRUE : FALSE;
}

static sdword edFindSkirmishIndexByName(const char *name)
{
    sdword i, count;
    if (name == NULL || name[0] == '\0') return -1;
    count = editorGetSkirmishMapCount();
    for (i = 0; i < count; i++)
    {
        const char *mname = editorGetSkirmishMapName(i);
        if (mname != NULL && strcasecmp(mname, name) == 0)
        {
            return i;
        }
    }
    return -1;
}

static void edGetParentDir(const char *path, char *outDir, size_t outMax)
{
    const char *slash, *bslash, *last;
    size_t len;
    if (outDir == NULL || outMax == 0) return;
    outDir[0] = '\0';
    if (path == NULL || path[0] == '\0') return;
    slash = strrchr(path, '/');
    bslash = strrchr(path, '\\');
    last = (bslash != NULL && (slash == NULL || bslash > slash)) ? bslash : slash;
    if (last == NULL)
    {
        snprintf(outDir, outMax, ".");
        return;
    }
    len = (size_t)(last - path);
    if (len == 0)
    {
        snprintf(outDir, outMax, "/");
        return;
    }
    if (len >= outMax) len = outMax - 1;
    memcpy(outDir, path, len);
    outDir[len] = '\0';
}

bool32 editorSaveCopyByName(const char *newName)
{
    char clean[128];
    char destPath[ED_PATH_MAX];
    char err[160];

    if (!g_ed.hasDoc)
    {
        return FALSE;
    }
    if (!edCleanMapBaseName(newName, clean, sizeof(clean)))
    {
        editorSetStatus("Map name is required");
        return FALSE;
    }
    if (g_ed.skirmishMode)
    {
        if (!editorValidateSkirmishName(clean, err, sizeof(err)))
        {
            editorSetStatus(err);
            return FALSE;
        }
        snprintf(destPath, sizeof(destPath), "GameData/MultiPlayer/%s/%s.level", clean, clean);
    }
    else
    {
        char parent[ED_PATH_MAX];
        size_t i;
        for (i = 0; clean[i] != '\0'; i++)
        {
            char c = clean[i];
            if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                  (c >= '0' && c <= '9') || c == '_' || c == '-'))
            {
                editorSetStatus("Use only A-Z, 0-9, _ or - in map name");
                return FALSE;
            }
        }
        edGetParentDir(g_ed.docPath, parent, sizeof(parent));
        snprintf(destPath, sizeof(destPath), "%s/%s.level", parent[0] ? parent : ".", clean);
    }

    levelDocSetMapTitle(&g_ed.doc, clean);
    if (!editorSaveAs(destPath))
    {
        return FALSE;
    }
    if (g_ed.skirmishMode)
    {
        editorScanSkirmishMaps();
        g_ed.skirmishIndex = edFindSkirmishIndexByName(clean);
    }
    snprintf(g_ed.status, sizeof(g_ed.status), "Saved copy: %s (use Export to share)", clean);
    return TRUE;
}

bool32 editorRenameCurrentMap(const char *newName)
{
    char clean[128];
    char err[160];
    char oldPath[ED_PATH_MAX];
    char newPath[ED_PATH_MAX];

    if (!g_ed.hasDoc)
    {
        return FALSE;
    }
    if (!edCleanMapBaseName(newName, clean, sizeof(clean)))
    {
        editorSetStatus("Map name is required");
        return FALSE;
    }
    if (g_ed.docPath[0] == '\0')
    {
        /* Unsaved map: just update its title and save a copy under the new name */
        levelDocSetMapTitle(&g_ed.doc, clean);
        return editorSaveCopyByName(clean);
    }

    snprintf(oldPath, sizeof(oldPath), "%s", g_ed.docPath);
    if (g_ed.skirmishMode)
    {
        char oldDir[ED_PATH_MAX];
        char newDir[ED_PATH_MAX];
        char parentDir[ED_PATH_MAX];
        char movedOldLevel[ED_PATH_MAX];
        if (!editorValidateSkirmishName(clean, err, sizeof(err)))
        {
            editorSetStatus(err);
            return FALSE;
        }
        edGetParentDir(oldPath, oldDir, sizeof(oldDir));
        edGetParentDir(oldDir, parentDir, sizeof(parentDir));
        snprintf(newDir, sizeof(newDir), "%s/%s", parentDir[0] ? parentDir : "GameData/MultiPlayer", clean);
        snprintf(newPath, sizeof(newPath), "%s/%s.level", newDir, clean);

        if (strcmp(oldDir, newDir) != 0)
        {
            const char *slash = strrchr(oldPath, '/');
            const char *bslash = strrchr(oldPath, '\\');
            const char *oldBase = (bslash != NULL && (slash == NULL || bslash > slash))
                                      ? (bslash + 1)
                                      : (slash ? (slash + 1) : oldPath);
            if (rename(oldDir, newDir) != 0)
            {
                editorSetStatus("Failed to rename map folder");
                return FALSE;
            }
            snprintf(movedOldLevel, sizeof(movedOldLevel), "%s/%s", newDir, oldBase);
            if (strcmp(movedOldLevel, newPath) != 0 && rename(movedOldLevel, newPath) != 0)
            {
                rename(newDir, oldDir);
                editorSetStatus("Failed to rename .level file");
                return FALSE;
            }
        }
    }
    else
    {
        char parentDir[ED_PATH_MAX];
        size_t i;
        for (i = 0; clean[i] != '\0'; i++)
        {
            char c = clean[i];
            if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                  (c >= '0' && c <= '9') || c == '_' || c == '-'))
            {
                editorSetStatus("Use only A-Z, 0-9, _ or - in map name");
                return FALSE;
            }
        }
        edGetParentDir(oldPath, parentDir, sizeof(parentDir));
        snprintf(newPath, sizeof(newPath), "%s/%s.level", parentDir[0] ? parentDir : ".", clean);
        if (strcmp(oldPath, newPath) != 0 && rename(oldPath, newPath) != 0)
        {
            editorSetStatus("Failed to rename map file");
            return FALSE;
        }
    }

    snprintf(g_ed.docPath, sizeof(g_ed.docPath), "%s", newPath);
    levelDocSetMapTitle(&g_ed.doc, clean);
    editorSave();
    if (g_ed.skirmishMode)
    {
        editorScanSkirmishMaps();
        g_ed.skirmishIndex = edFindSkirmishIndexByName(clean);
    }
    snprintf(g_ed.status, sizeof(g_ed.status), "Renamed map to %s", clean);
    return TRUE;
}

bool32 editorSave(void)
{
    const char *savePath = g_ed.docPath;
    if (g_ed.skirmishMode && g_ed.skirmishIndex >= 0 && g_ed.skirmishIndex < editorGetSkirmishMapCount())
    {
        const char *skirmishPath = editorGetSkirmishMapPath(g_ed.skirmishIndex);
        if (skirmishPath != NULL && skirmishPath[0] != '\0')
        {
            savePath = skirmishPath;
        }
    }
    return editorSaveAs(savePath);
}

/* ---- selection / camera ------------------------------------------------- */

bool32 editorIsEntity(LevelEntryKind kind)
{
    switch (kind)
    {
        case LD_SHIPS:
        case LD_DERELICT:
        case LD_RESOURCES:
        case LD_AIPOINT:
        case LD_AIPATH:
        case LD_AIBOX:
        case LD_AISPHERE:
        case LD_MISSION_SPHERE:
        case LD_HAZARD:
            return TRUE;
        default:
            break;
    }
    return FALSE;
}

void editorSelect(sdword entryIndex)
{
    if (!g_ed.hasDoc)
    {
        g_ed.selected = -1;
        return;
    }
    if (entryIndex >= 0)
    {
        const LevelEntry *e = levelDocGetEntry(&g_ed.doc, entryIndex);
        if (e == NULL || !editorIsEntity(e->kind))
        {
            entryIndex = -1;
        }
    }
    g_ed.selected = entryIndex;
    if (entryIndex >= 0)
    {
        g_outlinerFollowSelected = TRUE;
    }
}

sdword editorGetSelected(void)
{
    return g_ed.selected;
}

void editorSelectRelative(sdword delta)
{
    sdword i;
    sdword step = (delta < 0) ? -1 : 1;
    if (!g_ed.hasDoc || g_ed.doc.count == 0)
    {
        return;
    }
    i = g_ed.selected;
    for (;;)
    {
        sdword next = i + step;
        if (i < 0 && step < 0)
        {
            next = g_ed.doc.count - 1;
        }
        if (next < 0 || next >= g_ed.doc.count)
        {
            if (g_ed.selected < 0)
            {
                return;
            }
            next = (step > 0) ? 0 : g_ed.doc.count - 1;
        }
        i = next;
        if (i == g_ed.selected)
        {
            return;
        }
        {
            const LevelEntry *e = levelDocGetEntry(&g_ed.doc, i);
            if (e != NULL && editorIsEntity(e->kind))
            {
                g_ed.selected = i;
                return;
            }
        }
    }
}

void editorOrbit(real32 dYaw, real32 dPitch)
{
    /* Match Camera.c CAMERA_MAX_DECLINATION / CAMERA_MIN_DECLINATION (±85 deg) */
    static const real32 maxPitch = (real32)(85.0 * 3.14159265358979 / 180.0);
    g_ed.camYaw += dYaw;
    g_ed.camPitch += dPitch;
    if (g_ed.camPitch > maxPitch) g_ed.camPitch = maxPitch;
    if (g_ed.camPitch < -maxPitch) g_ed.camPitch = -maxPitch;
}

void editorZoom(real32 factor)
{
    g_ed.camDist *= factor;
    if (g_ed.camDist < 500.0f) g_ed.camDist = 500.0f;
    if (g_ed.camDist > 2000000.0f) g_ed.camDist = 2000000.0f;
}

static void edCameraBasis(const EditorState *ed, real32 pos[3], real32 right[3], real32 up[3], real32 fwd[3])
{
    real32 cp = (real32)cos((double)ed->camPitch);
    real32 sp = (real32)sin((double)ed->camPitch);
    real32 cy = (real32)cos((double)ed->camYaw);
    real32 sy = (real32)sin((double)ed->camYaw);
    real32 len;

    pos[0] = ed->camTarget[0] + ed->camDist * cp * cy;
    pos[1] = ed->camTarget[1] + ed->camDist * cp * sy;
    pos[2] = ed->camTarget[2] + ed->camDist * sp;

    fwd[0] = -cp * cy;
    fwd[1] = -cp * sy;
    fwd[2] = -sp;
    /* right = fwd x worldUp(0,0,1) */
    right[0] = fwd[1];
    right[1] = -fwd[0];
    right[2] = 0.0f;
    len = (real32)sqrt((double)(right[0] * right[0] + right[1] * right[1]));
    if (len < 1e-6f)
    {
        right[0] = 1.0f;
        right[1] = 0.0f;
        len = 1.0f;
    }
    right[0] /= len;
    right[1] /= len;
    /* up = right x fwd */
    up[0] = right[1] * fwd[2] - right[2] * fwd[1];
    up[1] = right[2] * fwd[0] - right[0] * fwd[2];
    up[2] = right[0] * fwd[1] - right[1] * fwd[0];
}

void editorPan(real32 dx, real32 dy)
{
    real32 pos[3], right[3], up[3], fwd[3];
    real32 scale = g_ed.camDist * 0.001f;
    sdword k;
    edCameraBasis(&g_ed, pos, right, up, fwd);
    for (k = 0; k < 3; k++)
    {
        g_ed.camTarget[k] += (-dx * right[k] + dy * up[k]) * scale;
    }
}

bool32 editorProject(const EditorState *ed, const real32 world[3], sdword viewW, sdword viewH, real32 outScreen[2])
{
    real32 pos[3], right[3], up[3], fwd[3], v[3];
    real32 x, y, z, f;
    edCameraBasis(ed, pos, right, up, fwd);
    v[0] = world[0] - pos[0];
    v[1] = world[1] - pos[1];
    v[2] = world[2] - pos[2];
    x = v[0] * right[0] + v[1] * right[1] + v[2] * right[2];
    y = v[0] * up[0] + v[1] * up[1] + v[2] * up[2];
    z = v[0] * fwd[0] + v[1] * fwd[1] + v[2] * fwd[2];
    if (z <= 1.0f)
    {
        return FALSE;
    }
    real32 fovDeg = (ed->camFovDeg > 1.0f && ed->camFovDeg < 179.0f) ? ed->camFovDeg : 90.0f;
    f = 1.0f / (real32)tan((double)fovDeg * 0.5 * 3.14159265358979 / 180.0);
    outScreen[0] = (real32)viewW * 0.5f + (x / z) * f * (real32)viewH * 0.5f;
    outScreen[1] = (real32)viewH * 0.5f - (y / z) * f * (real32)viewH * 0.5f;
    return TRUE;
}

bool32 editorUnprojectToPlane(const EditorState *ed, sdword mouseX, sdword mouseY, sdword viewW, sdword viewH, real32 planeZ, real32 outWorld[3])
{
    real32 pos[3], right[3], up[3], fwd[3];
    real32 f, nx, ny, ray[3], t;
    if (ed == NULL || viewW <= 0 || viewH <= 0 || outWorld == NULL)
    {
        return FALSE;
    }
    edCameraBasis(ed, pos, right, up, fwd);
    {
        real32 fovDeg = (ed->camFovDeg > 1.0f && ed->camFovDeg < 179.0f) ? ed->camFovDeg : 90.0f;
        f = 1.0f / (real32)tan((double)fovDeg * 0.5 * 3.14159265358979 / 180.0);
    }
    nx = ((real32)mouseX - (real32)viewW * 0.5f) / (f * (real32)viewH * 0.5f);
    ny = ((real32)viewH * 0.5f - (real32)mouseY) / (f * (real32)viewH * 0.5f);
    ray[0] = fwd[0] + nx * right[0] + ny * up[0];
    ray[1] = fwd[1] + nx * right[1] + ny * up[1];
    ray[2] = fwd[2] + nx * right[2] + ny * up[2];
    if (fabsf(ray[2]) < 1e-5f)
    {
        return FALSE;
    }
    t = (planeZ - pos[2]) / ray[2];
    if (t <= 1.0f)
    {
        return FALSE;
    }
    outWorld[0] = pos[0] + t * ray[0];
    outWorld[1] = pos[1] + t * ray[1];
    outWorld[2] = planeZ;
    return TRUE;
}

sdword editorPickAt(const EditorState *ed, sdword mouseX, sdword mouseY, sdword viewW, sdword viewH)
{
    sdword i;
    sdword best = -1;
    real32 bestD2 = 14.0f * 14.0f;
    if (!ed->hasDoc)
    {
        return -1;
    }
    for (i = 0; i < ed->doc.count; i++)
    {
        const LevelEntry *e = levelDocGetEntry(&ed->doc, i);
        real32 p[3], s[2], dx, dy, d2;
        if (e == NULL || !editorIsEntity(e->kind) || !levelDocGetPosition(&ed->doc, i, p))
        {
            continue;
        }
        if (!editorProject(ed, p, viewW, viewH, s))
        {
            continue;
        }
        dx = s[0] - (real32)mouseX;
        dy = s[1] - (real32)mouseY;
        d2 = dx * dx + dy * dy;
        if (d2 <= bestD2)
        {
            bestD2 = d2;
            best = i;
        }
    }
    return best;
}

/* ---- undo --------------------------------------------------------------- */

void editorPushUndo(void)
{
    if (!g_ed.hasDoc)
    {
        return;
    }
    if (g_ed.undoCount >= ED_UNDO_DEPTH)
    {
        levelDocFree(&g_ed.undo[0]);
        memmove(&g_ed.undo[0], &g_ed.undo[1], sizeof(LevelDoc) * (size_t)(ED_UNDO_DEPTH - 1));
        g_ed.undoCount--;
    }
    if (levelDocClone(&g_ed.undo[g_ed.undoCount], &g_ed.doc))
    {
        g_ed.undoCount++;
    }
    g_ed.dirty = TRUE;
}

bool32 editorUndo(void)
{
    if (!g_ed.hasDoc || g_ed.undoCount <= 0)
    {
        return FALSE;
    }
    levelDocFree(&g_ed.doc);
    g_ed.doc = g_ed.undo[--g_ed.undoCount];
    memset(&g_ed.undo[g_ed.undoCount], 0, sizeof(LevelDoc));
    g_ed.selected = -1;
    g_ed.dirty = TRUE;
    editorSetStatus("Undo");
    return TRUE;
}

/* ---- editing ------------------------------------------------------------ */

bool32 editorMoveSelected(real32 dx, real32 dy, real32 dz)
{
    real32 p[3];
    if (!g_ed.hasDoc || g_ed.selected < 0 || !levelDocGetPosition(&g_ed.doc, g_ed.selected, p))
    {
        return FALSE;
    }
    editorPushUndo();
    p[0] += dx;
    p[1] += dy;
    p[2] += dz;
    return levelDocSetPosition(&g_ed.doc, g_ed.selected, p);
}

static LevelDoc *edGetOrLoadPendingSphere(const char *sphereFile);

bool32 editorDeleteSelected(void)
{
    const LevelEntry *e;
    if (!g_ed.hasDoc || g_ed.selected < 0)
    {
        return FALSE;
    }
    editorPushUndo();
    e = levelDocGetEntry(&g_ed.doc, g_ed.selected);
    if (e != NULL && e->transient && e->sphereFile != NULL && e->sphereEntryIdx >= 0)
    {
        LevelDoc *sphereDoc = edGetOrLoadPendingSphere(e->sphereFile);
        if (sphereDoc != NULL)
        {
            levelDocRemoveEntry(sphereDoc, e->sphereEntryIdx);
            g_ed.dirty = TRUE;
        }
    }
    if (!levelDocRemoveEntry(&g_ed.doc, g_ed.selected))
    {
        return FALSE;
    }
    g_ed.dirty = TRUE;
    g_ed.selected = -1;
    return TRUE;
}

sdword editorAddShipAtTarget(const char *race, const char *shipType, sdword count)
{
    sdword idx;
    if (!g_ed.hasDoc)
    {
        return -1;
    }
    editorPushUndo();
    idx = levelDocAddShip(&g_ed.doc, "", g_ed.camTarget, 0.0f, race, shipType, count);
    g_ed.selected = idx;
    return idx;
}

sdword editorAddAIPointAtTarget(const char *label)
{
    sdword idx;
    if (!g_ed.hasDoc)
    {
        return -1;
    }
    editorPushUndo();
    idx = levelDocAddAIPoint(&g_ed.doc, label, g_ed.camTarget);
    g_ed.selected = idx;
    return idx;
}

sdword editorAddResourceAtTarget(const char *objType, const char *layout, const char *distFile, sdword count, real32 radius)
{
    sdword idx;
    if (!g_ed.hasDoc)
    {
        return -1;
    }
    editorPushUndo();
    idx = levelDocAddResource(&g_ed.doc, objType, g_ed.camTarget, layout, distFile, count, radius);
    g_ed.selected = idx;
    editorSetStatus("Added resource volume");
    return idx;
}

sdword editorDuplicateResourceAt(sdword templateIndex, const real32 worldPos[3])
{
    LevelResourceInfo ri;
    sdword idx;
    if (!g_ed.hasDoc || worldPos == NULL || !levelDocGetResource(&g_ed.doc, templateIndex, &ri))
    {
        return -1;
    }
    editorPushUndo();
    idx = levelDocAddResource(&g_ed.doc, ri.objType, worldPos,
                              ri.layout[0] ? ri.layout : "Sphere",
                              ri.distFile[0] ? ri.distFile : "AsteroidCentre.dist",
                              ri.count > 0 ? ri.count : 12,
                              ri.radius > 0.0f ? ri.radius : 3000.0f);
    if (idx >= 0 && ri.resourceValue > 0)
    {
        levelDocSetResourceValue(&g_ed.doc, idx, ri.resourceValue);
    }
    g_ed.selected = idx;
    editorSetStatus("Placed resource at cursor");
    return idx;
}

sdword editorAddDerelictAtTarget(const char *derelictType)
{
    sdword idx;
    if (!g_ed.hasDoc)
    {
        return -1;
    }
    editorPushUndo();
    idx = levelDocAddDerelict(&g_ed.doc, derelictType, g_ed.camTarget, 0.0f, 0.0f);
    g_ed.selected = idx;
    editorSetStatus("Added derelict");
    return idx;
}

sdword editorAddHazardAtTarget(const char *label, real32 radius, real32 dps, real32 interval, bool32 shieldedByDust)
{
    sdword idx;
    if (!g_ed.hasDoc)
    {
        return -1;
    }
    editorPushUndo();
    idx = levelDocAddHazard(&g_ed.doc, label, g_ed.camTarget, radius, dps, interval, shieldedByDust);
    g_ed.selected = idx;
    editorSetStatus("Added hazard zone");
    return idx;
}

static sdword edWrap(sdword v, sdword n)
{
    if (n <= 0)
    {
        return 0;
    }
    v %= n;
    if (v < 0)
    {
        v += n;
    }
    return v;
}

static const char *kResourceTypes[] = { "Asteroid", "DustCloud", "GasCloud", "Nebula" };
static const char *kDistPresets[] = {
    "AsteroidCentre.dist", "AsteroidLong.dist", "DustCloud.dist", "big.dist",
    "small.dist", "pebble.dist", "tiny.dist", "nebula.dist", "rocky.dist", "scattered.dist"
};
static const real32 kHazardDpsPresets[] = { 5.0f, 15.0f, 30.0f, 60.0f, 100.0f };

typedef struct
{
    const char *key;
    bool32 isFloat;
    bool32 isEzEnv;
    real32 defaultVal;
    real32 step;
    real32 minVal;
} EditorMapParam;

static const EditorMapParam kMapParams[] = {
    { "smZoomMax",                   TRUE,  FALSE, 250000.0f, 25000.0f, 20000.0f },
    { "smZoomMin",                   TRUE,  FALSE,  30000.0f,  5000.0f,  5000.0f },
    { "smInitialDistance",           TRUE,  FALSE, 100000.0f, 10000.0f, 10000.0f },
    { "smCircleBorder",              FALSE, FALSE,  90000.0f, 10000.0f, 10000.0f },
    { "smUniverseSizeX",             TRUE,  FALSE,  55000.0f,  5000.0f, 10000.0f },
    { "smUniverseSizeY",             TRUE,  FALSE,  55000.0f,  5000.0f, 10000.0f },
    { "smUniverseSizeZ",             TRUE,  FALSE,  29000.0f,  5000.0f,  5000.0f },
    { "SongNumber",                  FALSE, FALSE,     10.0f,     1.0f,     1.0f },
    { "RUNeededForNextHyperSpaceJump", FALSE, FALSE, 1000.0f,   250.0f,     0.0f },
    { "Lighting",                    FALSE, TRUE,       1.0f,     1.0f,     1.0f },
    { "Background",                  FALSE, TRUE,       1.0f,     1.0f,     1.0f },
};

bool32 editorCycleMapParam(sdword dir)
{
    sdword n = (sdword)(sizeof(kMapParams) / sizeof(kMapParams[0]));
    g_ed.mapParamIndex = edWrap(g_ed.mapParamIndex + ((dir < 0) ? -1 : 1), n);
    return TRUE;
}

typedef struct
{
    const char *name;
    const char *label;
} EditorSkyboxEntry;

/* Preexisting BTG skyboxes packaged in Homeworld.big (note: ez03.btg does not exist). */
static const EditorSkyboxEntry kPreexistingSkyboxes[] = {
    { "default", "default (Deep Space)" },
    { "ez01",    "ez01" },
    { "ez02",    "ez02" },
    { "ez04",    "ez04" },
    { "ez05",    "ez05" },
    { "ez06",    "ez06" },
    { "ez07",    "ez07" },
    { "ez08",    "ez08" },
    { "ez09",    "ez09" },
    { "ez10",    "ez10" },
    { "ez11",    "ez11" },
    { "ez12",    "ez12" },
    { "ez13",    "ez13" },
    { "ez14",    "ez14" },
    { "ez15",    "ez15" },
    { "ez16",    "ez16" },
};

sdword editorGetSkyboxCount(void)
{
    return (sdword)(sizeof(kPreexistingSkyboxes) / sizeof(kPreexistingSkyboxes[0]));
}

const char *editorGetSkyboxName(sdword index)
{
    sdword n = editorGetSkyboxCount();
    if (index < 0 || index >= n) return NULL;
    return kPreexistingSkyboxes[index].name;
}

const char *editorGetSkyboxLabel(sdword index)
{
    sdword n = editorGetSkyboxCount();
    if (index < 0 || index >= n) return NULL;
    return kPreexistingSkyboxes[index].label;
}

static void edStripBtgExt(const char *in, char *out, size_t outMax)
{
    size_t len;
    if (out == NULL || outMax == 0) return;
    if (in == NULL)
    {
        out[0] = '\0';
        return;
    }
    if (in != out)
    {
        snprintf(out, outMax, "%s", in);
    }
    len = strlen(out);
    if (len > 4 && strcasecmp(out + len - 4, ".btg") == 0)
    {
        out[len - 4] = '\0';
    }
}

sdword editorFindSkyboxIndex(const char *name)
{
    char clean[64];
    sdword i, n;
    if (name == NULL || name[0] == '\0') return -1;
    edStripBtgExt(name, clean, sizeof(clean));
    n = editorGetSkyboxCount();
    for (i = 0; i < n; i++)
    {
        if (strcasecmp(clean, kPreexistingSkyboxes[i].name) == 0)
        {
            return i;
        }
    }
    return -1;
}

bool32 editorGetMapBackground(char *outName, size_t outMax, real32 *outTheta, real32 *outPhi)
{
    sdword entryIdx;
    char f0[64] = "";
    char f1[32] = "";
    char f2[32] = "";
    real32 theta = 180.0f;
    real32 phi = 0.0f;
    bool32 found = FALSE;

    if (outName != NULL && outMax > 0) outName[0] = '\0';
    if (g_ed.hasDoc)
    {
        entryIdx = levelDocFindProp(&g_ed.doc, "Background");
        if (entryIdx >= 0)
        {
            if (levelDocGetField(&g_ed.doc, entryIdx, 0, f0, sizeof(f0)) && f0[0] != '\0')
            {
                edStripBtgExt(f0, f0, sizeof(f0));
                found = TRUE;
            }
            if (levelDocGetField(&g_ed.doc, entryIdx, 1, f1, sizeof(f1)) && f1[0] != '\0')
            {
                theta = (real32)strtod(f1, NULL);
            }
            else
            {
                theta = 0.0f;
            }
            if (levelDocGetField(&g_ed.doc, entryIdx, 2, f2, sizeof(f2)) && f2[0] != '\0')
            {
                phi = (real32)strtod(f2, NULL);
            }
            else
            {
                phi = 0.0f;
            }
        }
    }
    if (!found)
    {
        snprintf(f0, sizeof(f0), "default");
        theta = 0.0f;
        phi = 0.0f;
    }
    if (outName != NULL && outMax > 0) snprintf(outName, outMax, "%s", f0);
    if (outTheta != NULL) *outTheta = theta;
    if (outPhi != NULL) *outPhi = phi;
    return found;
}

bool32 editorSetMapBackground(const char *name, real32 theta, real32 phi)
{
    char clean[64];
    char val[96];
    if (!g_ed.hasDoc || name == NULL || name[0] == '\0') return FALSE;
    edStripBtgExt(name, clean, sizeof(clean));
    if (clean[0] == '\0') return FALSE;
    editorPushUndo();
    snprintf(val, sizeof(val), "%s,%g,%g", clean, (double)theta, (double)phi);
    if (!levelDocSetProp(&g_ed.doc, "Background", val))
    {
        return FALSE;
    }
    g_ed.dirty = TRUE;
    snprintf(g_ed.status, sizeof(g_ed.status), "Skybox set to %s", clean);
    return TRUE;
}

bool32 editorCycleMapBackground(sdword dir)
{
    char curName[64];
    real32 theta = 180.0f;
    real32 phi = 0.0f;
    sdword idx, n;
    bool32 hadBg;
    if (!g_ed.hasDoc) return FALSE;
    n = editorGetSkyboxCount();
    if (n <= 0) return FALSE;
    hadBg = editorGetMapBackground(curName, sizeof(curName), &theta, &phi);
    if (!hadBg)
    {
        theta = 180.0f;
        phi = 0.0f;
    }
    idx = editorFindSkyboxIndex(curName);
    if (idx < 0)
    {
        idx = (dir < 0) ? (n - 1) : 0;
    }
    else
    {
        idx = edWrap(idx + ((dir < 0) ? -1 : 1), n);
    }
    return editorSetMapBackground(kPreexistingSkyboxes[idx].name, theta, phi);
}

bool32 editorAdjustMapParam(sdword dir)
{
    const EditorMapParam *mp;
    sdword idx = g_ed.mapParamIndex;
    sdword n = (sdword)(sizeof(kMapParams) / sizeof(kMapParams[0]));
    if (!g_ed.hasDoc) return FALSE;
    if (idx < 0 || idx >= n) idx = 0;
    mp = &kMapParams[idx];
    if (strcasecmp(mp->key, "Background") == 0)
    {
        return editorCycleMapBackground(dir);
    }
    editorPushUndo();
    if (mp->isEzEnv)
    {
        sdword entryIdx = levelDocFindProp(&g_ed.doc, mp->key);
        sdword curEz = 1;
        char val[32];
        if (entryIdx >= 0)
        {
            char f0[32];
            if (levelDocGetField(&g_ed.doc, entryIdx, 0, f0, sizeof(f0)) &&
                (f0[0] == 'e' || f0[0] == 'E') && (f0[1] == 'z' || f0[1] == 'Z'))
            {
                curEz = (sdword)strtol(f0 + 2, NULL, 10);
            }
        }
        curEz = 1 + edWrap((curEz - 1) + ((dir < 0) ? -1 : 1), 16);
        snprintf(val, sizeof(val), "ez%02d", (int)curEz);
        return levelDocSetProp(&g_ed.doc, mp->key, val);
    }
    if (mp->isFloat)
    {
        real32 v = levelDocGetPropFloat(&g_ed.doc, mp->key, mp->defaultVal);
        v += ((dir < 0) ? -mp->step : mp->step);
        if (v < mp->minVal) v = mp->minVal;
        return levelDocSetPropFloat(&g_ed.doc, mp->key, v);
    }
    else
    {
        sdword v = levelDocGetPropInt(&g_ed.doc, mp->key, (sdword)mp->defaultVal);
        v += (sdword)((dir < 0) ? -mp->step : mp->step);
        if (v < (sdword)mp->minVal) v = (sdword)mp->minVal;
        {
            char buf[32];
            snprintf(buf, sizeof(buf), "%d", (int)v);
            return levelDocSetProp(&g_ed.doc, mp->key, buf);
        }
    }
}

bool32 editorCycleSelectedRace(sdword dir)
{
    const LevelEntry *e;
    LevelShipInfo si;
    LevelResourceInfo ri;
    LevelHazardInfo hi;
    sdword cur, n;
    if (!g_ed.hasDoc || g_ed.selected < 0)
    {
        return FALSE;
    }
    e = levelDocGetEntry(&g_ed.doc, g_ed.selected);
    if (e == NULL) return FALSE;
    if (e->kind == LD_RESOURCES && levelDocGetResource(&g_ed.doc, g_ed.selected, &ri))
    {
        sdword i;
        n = (sdword)(sizeof(kDistPresets) / sizeof(kDistPresets[0]));
        cur = 0;
        for (i = 0; i < n; i++)
        {
            if (strcasecmp(ri.distFile, kDistPresets[i]) == 0) { cur = i; break; }
        }
        cur = edWrap(cur + ((dir < 0) ? -1 : 1), n);
        editorPushUndo();
        return levelDocSetResourceDist(&g_ed.doc, g_ed.selected, kDistPresets[cur]);
    }
    if (e->kind == LD_HAZARD && levelDocGetHazard(&g_ed.doc, g_ed.selected, &hi))
    {
        sdword i;
        n = (sdword)(sizeof(kHazardDpsPresets) / sizeof(kHazardDpsPresets[0]));
        cur = 0;
        for (i = 0; i < n; i++)
        {
            if (fabsf(hi.dps - kHazardDpsPresets[i]) < 0.5f) { cur = i; break; }
        }
        cur = edWrap(cur + ((dir < 0) ? -1 : 1), n);
        editorPushUndo();
        return levelDocSetHazardDps(&g_ed.doc, g_ed.selected, kHazardDpsPresets[cur]);
    }
    if (!levelDocGetShip(&g_ed.doc, g_ed.selected, &si))
    {
        return FALSE;
    }
    n = factionGetCount();
    cur = (sdword)StrToShipRace(si.race);
    if (cur < 0)
    {
        cur = 0;
    }
    cur = edWrap(cur + ((dir < 0) ? -1 : 1), n);
    editorPushUndo();
    if (!levelDocSetShipRace(&g_ed.doc, g_ed.selected, ShipRaceToStr((ShipRace)cur)))
    {
        return FALSE;
    }
    {
        ShipType curShip = StrToShipType(si.shipType);
        if ((sdword)curShip >= 0 && !factionCanUseShip((ShipRace)cur, curShip))
        {
            ShipType eq = factionResolveEquivalentShip(curShip, (ShipRace)cur);
            if ((sdword)eq >= 0 && factionCanUseShip((ShipRace)cur, eq))
            {
                levelDocSetShipType(&g_ed.doc, g_ed.selected, ShipTypeToStr(eq));
            }
            else
            {
                sdword s, sCount = shipRegistryGetCount();
                for (s = 0; s < sCount; s++)
                {
                    if (factionCanUseShip((ShipRace)cur, (ShipType)s))
                    {
                        levelDocSetShipType(&g_ed.doc, g_ed.selected, ShipTypeToStr((ShipType)s));
                        break;
                    }
                }
            }
        }
    }
    return TRUE;
}

bool32 editorCycleSelectedShipType(sdword dir)
{
    const LevelEntry *e;
    LevelShipInfo si;
    LevelResourceInfo ri;
    LevelDerelictInfo di;
    LevelHazardInfo hi;
    sdword cur, n;
    if (!g_ed.hasDoc || g_ed.selected < 0)
    {
        return FALSE;
    }
    e = levelDocGetEntry(&g_ed.doc, g_ed.selected);
    if (e == NULL) return FALSE;
    if (e->kind == LD_RESOURCES && levelDocGetResource(&g_ed.doc, g_ed.selected, &ri))
    {
        sdword i;
        n = (sdword)(sizeof(kResourceTypes) / sizeof(kResourceTypes[0]));
        cur = 0;
        for (i = 0; i < n; i++)
        {
            if (strcasecmp(ri.objType, kResourceTypes[i]) == 0) { cur = i; break; }
        }
        cur = edWrap(cur + ((dir < 0) ? -1 : 1), n);
        editorPushUndo();
        return levelDocSetResourceType(&g_ed.doc, g_ed.selected, kResourceTypes[cur]);
    }
    if (e->kind == LD_DERELICT && levelDocGetDerelict(&g_ed.doc, g_ed.selected, &di))
    {
        sdword step = (dir < 0) ? -1 : 1;
        sdword tries;
        n = NUM_DERELICTTYPES;
        cur = (sdword)StrToDerelictType(di.derelictType);
        if (cur < 0) cur = 0;
        for (tries = 0; tries < n; tries++)
        {
            const char *name;
            cur = edWrap(cur + step, n);
            name = DerelictTypeToStr((DerelictType)cur);
            if (!g_ed.skirmishMode || editorIsDerelictAllowedInSkirmish(name))
            {
                break;
            }
        }
        editorPushUndo();
        return levelDocSetDerelictType(&g_ed.doc, g_ed.selected, DerelictTypeToStr((DerelictType)cur));
    }
    if (e->kind == LD_HAZARD && levelDocGetHazard(&g_ed.doc, g_ed.selected, &hi))
    {
        editorPushUndo();
        return levelDocSetHazardShielded(&g_ed.doc, g_ed.selected, !hi.shieldedByDust);
    }
    if (!levelDocGetShip(&g_ed.doc, g_ed.selected, &si))
    {
        return FALSE;
    }
    n = shipRegistryGetCount();
    cur = (sdword)StrToShipType(si.shipType);
    if (cur < 0)
    {
        cur = 0;
    }
    {
        ShipRace race = StrToShipRace(si.race);
        sdword step = (dir < 0) ? -1 : 1;
        sdword tries;
        for (tries = 0; tries < n; tries++)
        {
            cur = edWrap(cur + step, n);
            if ((sdword)race < 0 || factionCanUseShip(race, (ShipType)cur))
            {
                break;
            }
        }
    }
    editorPushUndo();
    return levelDocSetShipType(&g_ed.doc, g_ed.selected, ShipTypeToStr((ShipType)cur));
}

bool32 editorAdjustSelectedCount(sdword delta)
{
    const LevelEntry *e;
    LevelShipInfo si;
    LevelResourceInfo ri;
    LevelDerelictInfo di;
    LevelHazardInfo hi;
    sdword c;
    if (!g_ed.hasDoc || g_ed.selected < 0)
    {
        return FALSE;
    }
    e = levelDocGetEntry(&g_ed.doc, g_ed.selected);
    if (e == NULL) return FALSE;
    if (e->kind == LD_RESOURCES && levelDocGetResource(&g_ed.doc, g_ed.selected, &ri))
    {
        c = ri.count + delta * 2;
        if (c < 1) c = 1;
        editorPushUndo();
        return levelDocSetResourceCount(&g_ed.doc, g_ed.selected, c);
    }
    if (e->kind == LD_DERELICT && levelDocGetDerelict(&g_ed.doc, g_ed.selected, &di) &&
        levelDocIsPlanetDerelict(di.derelictType))
    {
        real32 s = di.scale + (real32)delta * 0.10f;
        if (s < 0.10f) s = 0.10f;
        if (s > 10.0f) s = 10.0f;
        editorPushUndo();
        return levelDocSetDerelictScale(&g_ed.doc, g_ed.selected, s);
    }
    if (e->kind == LD_HAZARD && levelDocGetHazard(&g_ed.doc, g_ed.selected, &hi))
    {
        real32 r = hi.radius + (real32)delta * 1000.0f;
        if (r < 500.0f) r = 500.0f;
        editorPushUndo();
        return levelDocSetHazardRadius(&g_ed.doc, g_ed.selected, r);
    }
    if (!levelDocGetShip(&g_ed.doc, g_ed.selected, &si))
    {
        return FALSE;
    }
    c = si.count + delta;
    if (c < 1)
    {
        c = 1;
    }
    editorPushUndo();
    return levelDocSetShipCount(&g_ed.doc, g_ed.selected, c);
}

bool32 editorCycleSelectedResourceRender(sdword dir)
{
    static const char *kAstRenders[] = {
        "render:Asteroid3", "render:Asteroid4", "render:Asteroid1", "render:Asteroid2", "render:Asteroid0"
    };
    static const char *kDustRenders[] = {
        "render:DustCloud0", "render:DustCloud1", "render:DustCloud2", "render:DustCloud3"
    };
    static const char *kGasRenders[] = {
        "render:GasCloud0", "render:GasCloud1"
    };
    const LevelEntry *e;
    LevelResourceInfo ri;
    const char **list = kAstRenders;
    sdword n = (sdword)(sizeof(kAstRenders) / sizeof(kAstRenders[0]));
    sdword cur = -1, i;

    if (!g_ed.hasDoc || g_ed.selected < 0)
    {
        return FALSE;
    }
    e = levelDocGetEntry(&g_ed.doc, g_ed.selected);
    if (e == NULL || e->kind != LD_RESOURCES || !levelDocGetResource(&g_ed.doc, g_ed.selected, &ri))
    {
        return FALSE;
    }
    if (strcasecmp(ri.objType, "DustCloud") == 0)
    {
        list = kDustRenders;
        n = (sdword)(sizeof(kDustRenders) / sizeof(kDustRenders[0]));
    }
    else if (strcasecmp(ri.objType, "GasCloud") == 0)
    {
        list = kGasRenders;
        n = (sdword)(sizeof(kGasRenders) / sizeof(kGasRenders[0]));
    }
    for (i = 0; i < n; i++)
    {
        if (strcasecmp(ri.distFile, list[i]) == 0)
        {
            cur = i;
            break;
        }
    }
    cur = (cur < 0) ? 0 : edWrap(cur + ((dir < 0) ? -1 : 1), n);
    editorPushUndo();
    return levelDocSetResourceDist(&g_ed.doc, g_ed.selected, list[cur]);
}

bool32 editorAdjustSelectedResourceValue(sdword delta)
{
    const LevelEntry *e;
    LevelResourceInfo ri;
    sdword val;
    if (!g_ed.hasDoc || g_ed.selected < 0)
    {
        return FALSE;
    }
    e = levelDocGetEntry(&g_ed.doc, g_ed.selected);
    if (e == NULL || e->kind != LD_RESOURCES || !levelDocGetResource(&g_ed.doc, g_ed.selected, &ri))
    {
        return FALSE;
    }
    val = ri.resourceValue + delta * 100;
    if (val < 0) val = 0;
    editorPushUndo();
    return levelDocSetResourceValue(&g_ed.doc, g_ed.selected, val);
}

bool32 editorRotateSelectedDerelict(real32 deltaRotY, real32 deltaRotZ)
{
    const LevelEntry *e;
    LevelDerelictInfo di;
    if (!g_ed.hasDoc || g_ed.selected < 0)
    {
        return FALSE;
    }
    e = levelDocGetEntry(&g_ed.doc, g_ed.selected);
    if (e == NULL || e->kind != LD_DERELICT || !levelDocGetDerelict(&g_ed.doc, g_ed.selected, &di))
    {
        return FALSE;
    }
    editorPushUndo();
    return levelDocSetDerelictRotation(&g_ed.doc, g_ed.selected, di.roty + deltaRotY, di.rotz + deltaRotZ);
}

bool32 editorGetRenderStars(void)
{
    if (!g_ed.hasDoc)
    {
        return TRUE;
    }
    return (levelDocGetPropInt(&g_ed.doc, "RenderStars", 1) != 0) ? TRUE : FALSE;
}

bool32 editorSetRenderStars(bool32 renderStars)
{
    if (!g_ed.hasDoc)
    {
        return FALSE;
    }
    editorPushUndo();
    return levelDocSetProp(&g_ed.doc, "RenderStars", renderStars ? "1" : "0");
}

void editorGetMapSize(real32 *outX, real32 *outY, real32 *outZ)
{
    real32 sx = 55000.0f;
    real32 sy = 55000.0f;
    real32 sz = 29000.0f;
    if (g_ed.hasDoc)
    {
        sx = levelDocGetPropFloat(&g_ed.doc, "smUniverseSizeX", sx);
        sy = levelDocGetPropFloat(&g_ed.doc, "smUniverseSizeY", sy);
        sz = levelDocGetPropFloat(&g_ed.doc, "smUniverseSizeZ", sz);
    }
    if (outX) *outX = sx;
    if (outY) *outY = sy;
    if (outZ) *outZ = sz;
}

bool32 editorSetMapSize(real32 sizeX, real32 sizeY, real32 sizeZ)
{
    real32 curZoomMax, minZoomMax;
    if (!g_ed.hasDoc) return FALSE;
    if (sizeX < 5000.0f) sizeX = 5000.0f;
    if (sizeY < 5000.0f) sizeY = 5000.0f;
    if (sizeZ < 2000.0f) sizeZ = 2000.0f;
    editorPushUndo();
    levelDocSetPropFloat(&g_ed.doc, "smUniverseSizeX", sizeX);
    levelDocSetPropFloat(&g_ed.doc, "smUniverseSizeY", sizeY);
    levelDocSetPropFloat(&g_ed.doc, "smUniverseSizeZ", sizeZ);
    minZoomMax = ((sizeX > sizeY) ? sizeX : sizeY) * 2.5f;
    curZoomMax = levelDocGetPropFloat(&g_ed.doc, "smZoomMax", 250000.0f);
    if (curZoomMax < minZoomMax)
    {
        levelDocSetPropFloat(&g_ed.doc, "smZoomMax", minZoomMax);
    }
    g_ed.dirty = TRUE;
    g_ed.showPlayableArea = TRUE;
    snprintf(g_ed.status, sizeof(g_ed.status),
             "Map size set to %.0f x %.0f x %.0f",
             (double)sizeX, (double)sizeY, (double)sizeZ);
    return TRUE;
}

bool32 editorTogglePlayableArea(void)
{
    g_ed.showPlayableArea = !g_ed.showPlayableArea;
    snprintf(g_ed.status, sizeof(g_ed.status),
             "Playable area overlay: %s", g_ed.showPlayableArea ? "ON" : "OFF");
    return TRUE;
}

bool32 editorGetMapTitle(char *out, size_t outMax)
{
    if (!g_ed.hasDoc || out == NULL || outMax == 0)
    {
        if (out != NULL && outMax > 0) out[0] = '\0';
        return FALSE;
    }
    return levelDocGetMapTitle(&g_ed.doc, out, outMax);
}

bool32 editorSetMapTitle(const char *title)
{
    if (!g_ed.hasDoc || title == NULL || title[0] == '\0')
    {
        return FALSE;
    }
    editorPushUndo();
    if (!levelDocSetMapTitle(&g_ed.doc, title))
    {
        return FALSE;
    }
    g_ed.dirty = TRUE;
    snprintf(g_ed.status, sizeof(g_ed.status), "Map name: %s", title);
    return TRUE;
}

bool32 editorGetMapDescription(char *out, size_t outMax)
{
    if (!g_ed.hasDoc || out == NULL || outMax == 0)
    {
        if (out != NULL && outMax > 0) out[0] = '\0';
        return FALSE;
    }
    return levelDocGetMapDescription(&g_ed.doc, out, outMax);
}

bool32 editorSetMapDescription(const char *description)
{
    if (!g_ed.hasDoc || description == NULL)
    {
        return FALSE;
    }
    editorPushUndo();
    if (!levelDocSetMapDescription(&g_ed.doc, description))
    {
        return FALSE;
    }
    g_ed.dirty = TRUE;
    editorSetStatus("Updated field description");
    return TRUE;
}

bool32 editorHandleKey(EditorKey key)
{
    real32 s = g_ed.moveStep;
    LevelShipInfo si;
    switch (key)
    {
        case ED_KEY_DELETE:         return editorDeleteSelected();
        case ED_KEY_UNDO:           return editorUndo();
        case ED_KEY_SAVE:           return editorSave();
        case ED_KEY_PLAYTEST:
            return g_ed.playtesting ? editorEndPlaytest() : editorBeginPlaytest();
        case ED_KEY_ADD_SHIP:       return (editorAddShipAtTarget("R1", "LightInterceptor", 1) >= 0) ? TRUE : FALSE;
        case ED_KEY_ADD_AIPOINT:    return (editorAddAIPointAtTarget("NewPoint") >= 0) ? TRUE : FALSE;
        case ED_KEY_ADD_RESOURCE:   return (editorAddResourceAtTarget("Asteroid", "Sphere", "AsteroidCentre.dist", 12, 3000.0f) >= 0) ? TRUE : FALSE;
        case ED_KEY_ADD_DERELICT:   return (editorAddDerelictAtTarget("Scaffold") >= 0) ? TRUE : FALSE;
        case ED_KEY_ADD_HAZARD:     return (editorAddHazardAtTarget("RadiationZone", 5000.0f, 15.0f, 1.0f, TRUE) >= 0) ? TRUE : FALSE;
        case ED_KEY_CYCLE_RACE:     return editorCycleSelectedRace(1);
        case ED_KEY_CYCLE_SHIPTYPE: return editorCycleSelectedShipType(1);
        case ED_KEY_CYCLE_RESOURCE_RENDER: return editorCycleSelectedResourceRender(1);
        case ED_KEY_COUNT_UP:       return editorAdjustSelectedCount(1);
        case ED_KEY_COUNT_DOWN:     return editorAdjustSelectedCount(-1);
        case ED_KEY_RU_UP:          return editorAdjustSelectedResourceValue(1);
        case ED_KEY_RU_DOWN:        return editorAdjustSelectedResourceValue(-1);
        case ED_KEY_ROT_Y_UP:       return editorRotateSelectedDerelict(15.0f, 0.0f);
        case ED_KEY_ROT_Y_DOWN:     return editorRotateSelectedDerelict(-15.0f, 0.0f);
        case ED_KEY_ROT_Z_UP:       return editorRotateSelectedDerelict(0.0f, 15.0f);
        case ED_KEY_ROT_Z_DOWN:     return editorRotateSelectedDerelict(0.0f, -15.0f);
        case ED_KEY_CYCLE_MAP_PARAM: return editorCycleMapParam(1);
        case ED_KEY_MAP_PARAM_UP:   return editorAdjustMapParam(1);
        case ED_KEY_MAP_PARAM_DOWN: return editorAdjustMapParam(-1);
        case ED_KEY_MOVE_PX:        return editorMoveSelected(s, 0, 0);
        case ED_KEY_MOVE_NX:        return editorMoveSelected(-s, 0, 0);
        case ED_KEY_MOVE_PY:        return editorMoveSelected(0, s, 0);
        case ED_KEY_MOVE_NY:        return editorMoveSelected(0, -s, 0);
        case ED_KEY_MOVE_PZ:        return editorMoveSelected(0, 0, s);
        case ED_KEY_MOVE_NZ:        return editorMoveSelected(0, 0, -s);
        case ED_KEY_NEXT_CAMPAIGN:
            if (campaignCycleNextActive() != NULL)
            {
                editorLoadCurrentCampaignMission();
                return TRUE;
            }
            return FALSE;
        case ED_KEY_NEXT_MISSION:
            if (campaignAdvanceNext() != NULL)
            {
                editorLoadCurrentCampaignMission();
                return TRUE;
            }
            return FALSE;
        case ED_KEY_TOGGLE_RENDER_STARS:
            return editorSetRenderStars(!editorGetRenderStars());
        case ED_KEY_TOGGLE_PLAYABLE_AREA:
            return editorTogglePlayableArea();
        case ED_KEY_SELECT_NEXT:    editorSelectRelative(1);  return TRUE;
        case ED_KEY_SELECT_PREV:    editorSelectRelative(-1); return TRUE;
        case ED_KEY_NONE:
            break;
    }
    (void)si;
    return FALSE;
}

bool32 editorSaveActiveCampaign(const char *path)
{
    const CampaignDef *camp = campaignGetActive();
    if (camp == NULL)
    {
        return FALSE;
    }
    return campaignSaveToFile(camp, path);
}

/* ---- playtest ----------------------------------------------------------- */

bool32 editorBeginPlaytest(void)
{
    const CampaignMissionDef *cm;
    if (!g_ed.hasDoc || g_ed.playtesting)
    {
        return FALSE;
    }
    if (!hwEngineBeginPlaytestSnapshot(&g_ed.doc))
    {
        return FALSE;
    }
    g_ed.playtesting = TRUE;
    g_ed.playtestTime = 0.0f;
    missionScriptStopActive();
    cm = campaignGetCurrentMission();
    if (cm != NULL && cm->script_file[0] != '\0')
    {
        char path[512];
        snprintf(path, sizeof(path), "%s%s", cm->directory, cm->script_file);
        if (!missionScriptStartActiveFromFile(path, NULL))
        {
            missionScriptStartActiveFromFile(cm->script_file, NULL);
        }
    }
    hwEngineSetSimPaused(FALSE);
    editorSetStatus("Playtest running (F5 to stop)");
    return TRUE;
}

bool32 editorEndPlaytest(void)
{
    if (!g_ed.playtesting)
    {
        return FALSE;
    }
    if (!hwEngineEndPlaytestRestore(&g_ed.doc))
    {
        return FALSE;
    }
    g_ed.playtesting = FALSE;
    g_ed.selected = -1;
    hwEngineSetSimPaused(g_ed.active);
    editorSetStatus("Playtest stopped, level restored");
    return TRUE;
}

void editorTick(real32 dtSeconds)
{
    if (g_ed.playtesting)
    {
        g_ed.playtestTime += dtSeconds;
        missionScriptTickActive(dtSeconds);
    }
}

/* ---- panel rows --------------------------------------------------------- */

static EditorOutlinerFilter g_outlinerFilter = ED_FILTER_ALL;

static bool32 edMatchesOutlinerFilter(LevelEntryKind kind)
{
    if (!editorIsEntity(kind))
    {
        return FALSE;
    }
    switch (g_outlinerFilter)
    {
        case ED_FILTER_SHIPS:     return (kind == LD_SHIPS) ? TRUE : FALSE;
        case ED_FILTER_RESOURCES: return (kind == LD_RESOURCES) ? TRUE : FALSE;
        case ED_FILTER_DERELICTS: return (kind == LD_DERELICT) ? TRUE : FALSE;
        case ED_FILTER_ALL:
        default:                  return TRUE;
    }
}

void editorOutlinerSetFilter(EditorOutlinerFilter filter)
{
    if (g_outlinerFilter != filter)
    {
        g_outlinerFilter = filter;
        g_outlinerScroll = 0;
        g_outlinerFollowSelected = FALSE;
    }
}

EditorOutlinerFilter editorOutlinerGetFilter(void)
{
    return g_outlinerFilter;
}

sdword editorOutlinerEntityCount(void)
{
    sdword i, count = 0;
    if (!g_ed.hasDoc)
    {
        return 0;
    }
    for (i = 0; i < g_ed.doc.count; i++)
    {
        const LevelEntry *e = levelDocGetEntry(&g_ed.doc, i);
        if (e != NULL && edMatchesOutlinerFilter(e->kind))
        {
            count++;
        }
    }
    return count;
}

static sdword edClampOutlinerScroll(sdword scroll, sdword total, sdword visibleRows)
{
    sdword maxScroll = (visibleRows > 0 && total > visibleRows) ? (total - visibleRows) : 0;
    if (scroll < 0) return 0;
    if (scroll > maxScroll) return maxScroll;
    return scroll;
}

void editorOutlinerSetScroll(sdword scroll)
{
    g_outlinerScroll = (scroll < 0) ? 0 : scroll;
    g_outlinerFollowSelected = FALSE;
}

sdword editorOutlinerGetScroll(void)
{
    return g_outlinerScroll;
}

void editorOutlinerScrollBy(sdword delta, sdword visibleRows)
{
    sdword total = editorOutlinerEntityCount();
    g_outlinerScroll = edClampOutlinerScroll(g_outlinerScroll + delta, total, visibleRows);
    g_outlinerFollowSelected = FALSE;
}

sdword editorOutlinerRows(char rows[][ED_ROW_MAX], sdword maxRows, sdword *outEntryIndexPerRow)
{
    sdword i, n = 0;
    sdword entityPos = 0, selEntityPos = -1, totalEntities = 0, skip = 0;
    if (!g_ed.hasDoc || maxRows <= 0)
    {
        return 0;
    }
    for (i = 0; i < g_ed.doc.count; i++)
    {
        const LevelEntry *e = levelDocGetEntry(&g_ed.doc, i);
        if (e == NULL || !edMatchesOutlinerFilter(e->kind)) continue;
        if (i == g_ed.selected)
        {
            selEntityPos = totalEntities;
        }
        totalEntities++;
    }
    g_outlinerScroll = edClampOutlinerScroll(g_outlinerScroll, totalEntities, maxRows);
    if (g_outlinerFollowSelected && selEntityPos >= 0)
    {
        if (selEntityPos < g_outlinerScroll)
        {
            g_outlinerScroll = selEntityPos;
        }
        else if (selEntityPos >= g_outlinerScroll + maxRows)
        {
            g_outlinerScroll = edClampOutlinerScroll(selEntityPos - maxRows + 1, totalEntities, maxRows);
        }
        g_outlinerFollowSelected = FALSE;
    }
    skip = g_outlinerScroll;
    entityPos = 0;
    for (i = 0; i < g_ed.doc.count && n < maxRows; i++)
    {
        const LevelEntry *e = levelDocGetEntry(&g_ed.doc, i);
        if (e == NULL || !edMatchesOutlinerFilter(e->kind))
        {
            continue;
        }
        if (entityPos++ < skip)
        {
            continue;
        }
        if (e->kind == LD_SHIPS)
        {
            LevelShipInfo si;
            if (levelDocGetShip(&g_ed.doc, i, &si))
            {
                snprintf(rows[n], ED_ROW_MAX, "%c Ships %dx %s/%s %s", (i == g_ed.selected) ? '>' : ' ',
                         (int)si.count, si.race, si.shipType, si.label);
            }
            else
            {
                snprintf(rows[n], ED_ROW_MAX, "%c Ships (unparsed)", (i == g_ed.selected) ? '>' : ' ');
            }
        }
        else
        {
            char first[48] = "";
            levelDocGetField(&g_ed.doc, i, 0, first, sizeof(first));
            snprintf(rows[n], ED_ROW_MAX, "%c %s %s", (i == g_ed.selected) ? '>' : ' ',
                     levelDocKindName(e->kind), first);
        }
        if (outEntryIndexPerRow != NULL)
        {
            outEntryIndexPerRow[n] = i;
        }
        n++;
    }
    return n;
}

sdword editorInspectorRows(char rows[][ED_ROW_MAX], sdword maxRows)
{
    sdword n = 0;
    real32 p[3];
    LevelShipInfo si;
    if (maxRows < 6)
    {
        return 0;
    }
    {
        const char *docDisplay = "(unsaved)";
        if (g_ed.docPath[0] != '\0')
        {
            const char *slash = strrchr(g_ed.docPath, '/');
            const char *bslash = strrchr(g_ed.docPath, '\\');
            const char *sep = (bslash != NULL && (slash == NULL || bslash > slash)) ? bslash : slash;
            docDisplay = (sep != NULL && sep[1] != '\0') ? (sep + 1) : g_ed.docPath;
        }
        snprintf(rows[n++], ED_ROW_MAX, "Document: %s%s", docDisplay, g_ed.dirty ? " *" : "");
    }
    {
        char title[128] = "";
        char desc[160] = "";
        editorGetMapTitle(title, sizeof(title));
        editorGetMapDescription(desc, sizeof(desc));
        snprintf(rows[n++], ED_ROW_MAX, "Map Name: %s", title[0] ? title : "(untitled)");
        snprintf(rows[n++], ED_ROW_MAX, "Desc: %s", desc[0] ? desc : "(none)");
    }
    snprintf(rows[n++], ED_ROW_MAX, "SongNumber: %d   RenderStars: %d", (int)levelDocGetPropInt(&g_ed.doc, "SongNumber", -1), (int)editorGetRenderStars());
    {
        real32 sx, sy, sz;
        editorGetMapSize(&sx, &sy, &sz);
        snprintf(rows[n++], ED_ROW_MAX, "Map Size: %.0f x %.0f x %.0f", (double)sx, (double)sy, (double)sz);
        snprintf(rows[n++], ED_ROW_MAX, "Playable Area [B]: %s", g_ed.showPlayableArea ? "ON" : "OFF");
    }
    {
        sdword mpCount = (sdword)(sizeof(kMapParams) / sizeof(kMapParams[0]));
        sdword mpIdx = (g_ed.mapParamIndex >= 0 && g_ed.mapParamIndex < mpCount) ? g_ed.mapParamIndex : 0;
        const EditorMapParam *mp = &kMapParams[mpIdx];
        if (mp->isEzEnv)
        {
            sdword ei = levelDocFindProp(&g_ed.doc, mp->key);
            char val[48] = "(default)";
            if (ei >= 0) levelDocGetField(&g_ed.doc, ei, 0, val, sizeof(val));
            snprintf(rows[n++], ED_ROW_MAX, "Param [M]: %s = %s ([ / ])", mp->key, val);
        }
        else if (mp->isFloat)
        {
            snprintf(rows[n++], ED_ROW_MAX, "Param [M]: %s = %.0f ([ / ])", mp->key, (double)levelDocGetPropFloat(&g_ed.doc, mp->key, mp->defaultVal));
        }
        else
        {
            snprintf(rows[n++], ED_ROW_MAX, "Param [M]: %s = %d ([ / ])", mp->key, (int)levelDocGetPropInt(&g_ed.doc, mp->key, (sdword)mp->defaultVal));
        }
    }
    if (g_ed.selected < 0 || !g_ed.hasDoc)
    {
        snprintf(rows[n++], ED_ROW_MAX, "No selection");
        return n;
    }
    {
        const LevelEntry *e = levelDocGetEntry(&g_ed.doc, g_ed.selected);
        snprintf(rows[n++], ED_ROW_MAX, "Selected: #%d %s", (int)g_ed.selected, e ? levelDocKindName(e->kind) : "?");
    }
    if (levelDocGetPosition(&g_ed.doc, g_ed.selected, p))
    {
        snprintf(rows[n++], ED_ROW_MAX, "Position: %.1f, %.1f, %.1f", (double)p[0], (double)p[1], (double)p[2]);
    }
    if (levelDocGetShip(&g_ed.doc, g_ed.selected, &si))
    {
        const FactionDef *fd = factionFindBySlugOrName(si.race);
        snprintf(rows[n++], ED_ROW_MAX, "Faction: %s (%s)", si.race, fd ? fd->display_name : "unknown");
        snprintf(rows[n++], ED_ROW_MAX, "Ship: %s  Count: %d  Rot: %.0f", si.shipType, (int)si.count, (double)si.rotation);
    }
    else
    {
        LevelResourceInfo ri;
        LevelDerelictInfo di;
        LevelHazardInfo hi;
        if (levelDocGetResource(&g_ed.doc, g_ed.selected, &ri) && n + 2 <= maxRows)
        {
            snprintf(rows[n++], ED_ROW_MAX, "Resource [T]: %s  Render/Dist [V/R]: %s", ri.objType, ri.distFile);
            if (ri.resourceValue > 0)
            {
                snprintf(rows[n++], ED_ROW_MAX, "Count [+/-]: %d  RUs [,/.]: %d", (int)ri.count, (int)ri.resourceValue);
            }
            else
            {
                snprintf(rows[n++], ED_ROW_MAX, "Count [+/-]: %d  RUs [,/.]: default", (int)ri.count);
            }
        }
        else if (levelDocGetDerelict(&g_ed.doc, g_ed.selected, &di) && n + 1 <= maxRows)
        {
            snprintf(rows[n++], ED_ROW_MAX, "Derelict [T]: %s  Pitch [I/K]: %.0f  Yaw [J/L]: %.0f",
                     di.derelictType, (double)di.roty, (double)di.rotz);
            if (levelDocIsPlanetDerelict(di.derelictType) && n + 1 <= maxRows)
            {
                snprintf(rows[n++], ED_ROW_MAX, "Planet Scale [+/-]: %.2fx", (double)di.scale);
            }
        }
        else if (levelDocGetHazard(&g_ed.doc, g_ed.selected, &hi) && n + 2 <= maxRows)
        {
            snprintf(rows[n++], ED_ROW_MAX, "Hazard %s  Radius [+/-]: %.0f", hi.label, (double)hi.radius);
            snprintf(rows[n++], ED_ROW_MAX, "DPS [R]: %.1f  DustShield [T]: %s", (double)hi.dps, hi.shieldedByDust ? "ON" : "OFF");
        }
    }
    return n;
}

sdword editorCampaignRows(char rows[][ED_ROW_MAX], sdword maxRows)
{
    const CampaignDef *camp = campaignGetActive();
    const CampaignMissionDef *cur = campaignGetCurrentMission();
    sdword i, b, n = 0;
    if (camp == NULL || maxRows < 2)
    {
        return 0;
    }
    snprintf(rows[n++], ED_ROW_MAX, "Campaign: %s (%d missions)", camp->name, (int)camp->num_missions);
    for (i = 0; i < camp->num_missions && n < maxRows; i++)
    {
        const CampaignMissionDef *m = &camp->missions[i];
        snprintf(rows[n++], ED_ROW_MAX, "%c %s -> %s%s", (m == cur) ? '>' : ' ', m->id,
                 m->next_mission[0] ? m->next_mission : "(end)", m->script_file[0] ? " [script]" : "");
        for (b = 0; b < m->num_branches && n < maxRows; b++)
        {
            snprintf(rows[n++], ED_ROW_MAX, "      %s => %s", m->branches[b].trigger_name, m->branches[b].target_mission_id);
        }
    }
    return n;
}

sdword editorScriptDebugRows(char rows[][ED_ROW_MAX], sdword maxRows)
{
    MissionScriptVM *vm = missionScriptGetActiveVM();
    sdword i, n = 0;
    if (!missionScriptIsActiveRunning() || maxRows < 2)
    {
        snprintf(rows[n++], ED_ROW_MAX, "Script: (not running)");
        return n;
    }
    snprintf(rows[n++], ED_ROW_MAX, "Script: %s  t=%.1fs%s", vm->program.mission_name, (double)g_ed.playtestTime,
             vm->mission_completed ? "  COMPLETE" : (vm->mission_failed ? "  FAILED" : ""));
    for (i = 0; i < vm->num_active_fsms && n < maxRows; i++)
    {
        snprintf(rows[n++], ED_ROW_MAX, " FSM %s [%s]", vm->active_fsms[i].fsm_name, vm->active_fsms[i].current_state);
    }
    for (i = 0; i < vm->num_vars && n < maxRows; i++)
    {
        snprintf(rows[n++], ED_ROW_MAX, " var %s = %d", vm->vars[i].name, (int)vm->vars[i].value);
    }
    for (i = 0; i < vm->num_timers && n < maxRows; i++)
    {
        snprintf(rows[n++], ED_ROW_MAX, " timer %s %.1fs %s", vm->timers[i].name, (double)vm->timers[i].remaining_sec,
                 vm->timers[i].expired ? "expired" : "running");
    }
    return n;
}

/* ---- skirmish map discovery & templates --------------------------------- */

#define ED_MAX_SKIRMISH_MAPS 128

typedef struct
{
    char name[64];
    char title[96];
    char path[ED_PATH_MAX];
    char group[32];
    bool32 isCustom;
    sdword maxPlayers;
} SkirmishMapEntry;

static SkirmishMapEntry g_skirmishMaps[ED_MAX_SKIRMISH_MAPS];
static sdword g_skirmishMapCount = 0;

#define ED_MAX_MAP_META 128
typedef struct
{
    char mapName[64];
    char group[32];
    bool32 hidden;
} SkirmishMapMeta;

static SkirmishMapMeta g_skirmishMeta[ED_MAX_MAP_META];
static sdword g_skirmishMetaCount = 0;
static bool32 g_skirmishMetaLoaded = FALSE;
static char g_skirmishGroupFilter[32] = "ALL";

static const char *edGetMapMetaPath(void)
{
    return "GameData/MultiPlayer/editor_map_groups.txt";
}

static void edLoadSkirmishMeta(void)
{
    FILE *fp;
    char line[256];
    g_skirmishMetaCount = 0;
    g_skirmishMetaLoaded = TRUE;
    fp = fopen(edGetMapMetaPath(), "rb");
    if (fp == NULL) return;
    while (fgets(line, sizeof(line), fp) != NULL && g_skirmishMetaCount < ED_MAX_MAP_META)
    {
        char cmd[16], mname[64], grp[32];
        size_t len = strlen(line);
        while (len > 0 && (line[len - 1] == '\r' || line[len - 1] == '\n')) line[--len] = '\0';
        grp[0] = '\0';
        if (sscanf(line, "%15s %63s %31[^\n]", cmd, mname, grp) >= 2)
        {
            sdword i, slot = -1;
            for (i = 0; i < g_skirmishMetaCount; i++)
            {
                if (strcasecmp(g_skirmishMeta[i].mapName, mname) == 0) { slot = i; break; }
            }
            if (slot < 0)
            {
                slot = g_skirmishMetaCount++;
                memset(&g_skirmishMeta[slot], 0, sizeof(g_skirmishMeta[slot]));
                snprintf(g_skirmishMeta[slot].mapName, sizeof(g_skirmishMeta[slot].mapName), "%s", mname);
            }
            if (strcasecmp(cmd, "group") == 0)
            {
                snprintf(g_skirmishMeta[slot].group, sizeof(g_skirmishMeta[slot].group), "%s", grp);
            }
            else if (strcasecmp(cmd, "hide") == 0)
            {
                g_skirmishMeta[slot].hidden = TRUE;
            }
        }
    }
    fclose(fp);
}

static void edSaveSkirmishMeta(void)
{
    FILE *fp;
    sdword i;
    edEnsureParentDirs(edGetMapMetaPath());
    fp = fopen(edGetMapMetaPath(), "wb");
    if (fp == NULL) return;
    for (i = 0; i < g_skirmishMetaCount; i++)
    {
        if (g_skirmishMeta[i].group[0] != '\0')
        {
            fprintf(fp, "group %s %s\n", g_skirmishMeta[i].mapName, g_skirmishMeta[i].group);
        }
        if (g_skirmishMeta[i].hidden)
        {
            fprintf(fp, "hide %s\n", g_skirmishMeta[i].mapName);
        }
    }
    fclose(fp);
}

static SkirmishMapMeta *edFindSkirmishMeta(const char *mapName, bool32 createIfMissing)
{
    sdword i;
    if (mapName == NULL || mapName[0] == '\0') return NULL;
    if (!g_skirmishMetaLoaded) edLoadSkirmishMeta();
    for (i = 0; i < g_skirmishMetaCount; i++)
    {
        if (strcasecmp(g_skirmishMeta[i].mapName, mapName) == 0)
        {
            return &g_skirmishMeta[i];
        }
    }
    if (!createIfMissing || g_skirmishMetaCount >= ED_MAX_MAP_META) return NULL;
    i = g_skirmishMetaCount++;
    memset(&g_skirmishMeta[i], 0, sizeof(g_skirmishMeta[i]));
    snprintf(g_skirmishMeta[i].mapName, sizeof(g_skirmishMeta[i].mapName), "%s", mapName);
    return &g_skirmishMeta[i];
}

static bool32 edIsBaseMapDir(const char *dirPath)
{
    return (dirPath != NULL && edPathContainsCI(dirPath, "base_migrated_demo")) ? TRUE : FALSE;
}

static bool32 edMatchesSkirmishFilter(const SkirmishMapEntry *m)
{
    if (m == NULL) return FALSE;
    if (strcasecmp(g_skirmishGroupFilter, "ALL") == 0) return TRUE;
    if (strcasecmp(g_skirmishGroupFilter, "CUSTOM") == 0) return m->isCustom;
    if (strcasecmp(g_skirmishGroupFilter, "BASE") == 0) return !m->isCustom;
    return (strcasecmp(m->group, g_skirmishGroupFilter) == 0) ? TRUE : FALSE;
}

static void edReadSkirmishTitle(const char *levelPath, char *outTitle, size_t outMax)
{
    FILE *fp = fopen(levelPath, "rb");
    char line[256];
    outTitle[0] = '\0';
    if (fp == NULL) return;
    while (fgets(line, sizeof(line), fp) != NULL)
    {
        size_t len = strlen(line);
        while (len > 0 && (line[len - 1] == '\r' || line[len - 1] == '\n' || line[len - 1] == ' '))
        {
            line[--len] = '\0';
        }
        if (line[0] == '[')
        {
            char *close = strrchr(line, ']');
            if (close != NULL && close > line + 1)
            {
                *close = '\0';
                snprintf(outTitle, outMax, "%s", line + 1);
            }
            break;
        }
    }
    fclose(fp);
}

static void edTryAddSkirmishMap(const char *dirPath, const char *name)
{
    char levelPath[ED_PATH_MAX];
    FILE *fp;
    sdword i;
    size_t nlen;
    sdword players = 2;

    if (g_skirmishMapCount >= ED_MAX_SKIRMISH_MAPS || name == NULL || name[0] == '\0' || name[0] == '.')
    {
        return;
    }
    nlen = strlen(name);
    if (nlen > 6 && strcasecmp(name + nlen - 6, ".hwmap") == 0)
    {
        return;
    }
    for (i = 0; i < g_skirmishMapCount; i++)
    {
        if (strcasecmp(g_skirmishMaps[i].name, name) == 0)
        {
            return;
        }
    }
    snprintf(levelPath, sizeof(levelPath), "%s/%s/%s.level", dirPath, name, name);
    fp = fopen(levelPath, "rb");
    if (fp == NULL)
    {
        return;
    }
    fclose(fp);

    nlen = strlen(name);
    if (nlen > 0 && name[nlen - 1] >= '2' && name[nlen - 1] <= '8')
    {
        players = (sdword)(name[nlen - 1] - '0');
    }
    {
        SkirmishMapMeta *meta = edFindSkirmishMeta(name, FALSE);
        SkirmishMapEntry *m;
        if (meta != NULL && meta->hidden)
        {
            return;
        }
        m = &g_skirmishMaps[g_skirmishMapCount++];
        memset(m, 0, sizeof(*m));
        snprintf(m->name, sizeof(m->name), "%s", name);
        edReadSkirmishTitle(levelPath, m->title, sizeof(m->title));
        if (m->title[0] == '\0')
        {
            snprintf(m->title, sizeof(m->title), "%s", name);
        }
        snprintf(m->path, sizeof(m->path), "%s", levelPath);
        m->maxPlayers = players;
        m->isCustom = !edIsBaseMapDir(dirPath);
        if (meta != NULL && meta->group[0] != '\0')
        {
            snprintf(m->group, sizeof(m->group), "%s", meta->group);
        }
    }
}

static int edCompareSkirmishMaps(const void *a, const void *b)
{
    const SkirmishMapEntry *ma = (const SkirmishMapEntry *)a;
    const SkirmishMapEntry *mb = (const SkirmishMapEntry *)b;
    return strcasecmp(ma->name, mb->name);
}

static void edTryAddSkirmishFile(const char *dirPath, const char *fileName)
{
    char fullPath[ED_PATH_MAX];
    char mapName[MAP_BUNDLE_NAME_MAX] = "";
    char mapTitle[MAP_BUNDLE_TITLE_MAX] = "";
    sdword maxPlayers = 2;
    sdword i;
    size_t flen, nlen;

    if (g_skirmishMapCount >= ED_MAX_SKIRMISH_MAPS || dirPath == NULL || fileName == NULL || fileName[0] == '.')
    {
        return;
    }
    flen = strlen(fileName);
    if (flen < 7) return;
    if (!(strcasecmp(fileName + flen - 6, ".hwmap") == 0 || strcasecmp(fileName + flen - 6, ".level") == 0))
    {
        return;
    }
    snprintf(fullPath, sizeof(fullPath), "%s/%s", dirPath, fileName);
    if (mapBundleIsBundleFile(fullPath))
    {
        if (!mapBundleReadInfo(fullPath, mapName, sizeof(mapName), mapTitle, sizeof(mapTitle), &maxPlayers))
        {
            return;
        }
    }
    else
    {
        snprintf(mapName, sizeof(mapName), "%s", fileName);
        mapName[flen - 6] = '\0';
        edReadSkirmishTitle(fullPath, mapTitle, sizeof(mapTitle));
    }
    if (mapName[0] == '\0')
    {
        return;
    }
    for (i = 0; i < g_skirmishMapCount; i++)
    {
        if (strcasecmp(g_skirmishMaps[i].name, mapName) == 0)
        {
            return;
        }
    }
    nlen = strlen(mapName);
    if (nlen > 0 && mapName[nlen - 1] >= '2' && mapName[nlen - 1] <= '8')
    {
        maxPlayers = (sdword)(mapName[nlen - 1] - '0');
    }
    if (maxPlayers < 2 || maxPlayers > 8) maxPlayers = 2;
    {
        SkirmishMapMeta *meta = edFindSkirmishMeta(mapName, FALSE);
        SkirmishMapEntry *m;
        if (meta != NULL && meta->hidden)
        {
            return;
        }
        m = &g_skirmishMaps[g_skirmishMapCount++];
        memset(m, 0, sizeof(*m));
        snprintf(m->name, sizeof(m->name), "%s", mapName);
        snprintf(m->title, sizeof(m->title), "%s", mapTitle[0] ? mapTitle : mapName);
        snprintf(m->path, sizeof(m->path), "%s", fullPath);
        m->maxPlayers = maxPlayers;
        m->isCustom = TRUE;
        if (meta != NULL && meta->group[0] != '\0')
        {
            snprintf(m->group, sizeof(m->group), "%s", meta->group);
        }
    }
}

sdword editorScanSkirmishMaps(void)
{
    static const char *kRoots[] = {
        "GameData/MultiPlayer",
        "GameData/multiplayer",
        "Mods/base_migrated_demo/multiplayer",
        "GameData/Mods/base_migrated_demo/multiplayer",
        "MultiPlayer",
        "multiplayer"
    };
    size_t r;
    const char *home = getenv("HOME");
    edLoadSkirmishMeta();
    g_skirmishMapCount = 0;
    for (r = 0; r < sizeof(kRoots) / sizeof(kRoots[0]); r++)
    {
#ifndef _WIN32
        DIR *d = opendir(kRoots[r]);
        if (d != NULL)
        {
            struct dirent *ent;
            while ((ent = readdir(d)) != NULL)
            {
                edTryAddSkirmishMap(kRoots[r], ent->d_name);
            }
            closedir(d);
        }
#endif
    }
#ifndef _WIN32
    if (home != NULL && home[0] != '\0')
    {
        char mapsDir[ED_PATH_MAX];
        DIR *d;
        snprintf(mapsDir, sizeof(mapsDir), "%s/homeworld-maps", home);
        d = opendir(mapsDir);
        if (d != NULL)
        {
            struct dirent *ent;
            while ((ent = readdir(d)) != NULL)
            {
                edTryAddSkirmishMap(mapsDir, ent->d_name);
                edTryAddSkirmishFile(mapsDir, ent->d_name);
            }
            closedir(d);
        }
    }
#endif
    if (g_skirmishMapCount > 1)
    {
        qsort(g_skirmishMaps, (size_t)g_skirmishMapCount, sizeof(SkirmishMapEntry), edCompareSkirmishMaps);
    }
    return g_skirmishMapCount;
}

sdword editorGetSkirmishMapCount(void)
{
    return g_skirmishMapCount;
}

const char *editorGetSkirmishMapName(sdword idx)
{
    if (idx < 0 || idx >= g_skirmishMapCount) return "";
    return g_skirmishMaps[idx].name;
}

const char *editorGetSkirmishMapTitle(sdword idx)
{
    if (idx < 0 || idx >= g_skirmishMapCount) return "";
    return g_skirmishMaps[idx].title;
}

const char *editorGetSkirmishMapPath(sdword idx)
{
    if (idx < 0 || idx >= g_skirmishMapCount) return "";
    return g_skirmishMaps[idx].path;
}

sdword editorGetSkirmishMapPlayers(sdword idx)
{
    if (idx < 0 || idx >= g_skirmishMapCount) return 2;
    return g_skirmishMaps[idx].maxPlayers;
}

bool32 editorIsSkirmishMode(void)
{
    return g_ed.skirmishMode;
}

void editorSetSkirmishMode(bool32 enable)
{
    g_ed.skirmishMode = enable ? TRUE : FALSE;
}

bool32 editorIsDerelictAllowedInSkirmish(const char *derelictType)
{
    if (derelictType == NULL || derelictType[0] == '\0')
    {
        return FALSE;
    }
    /* HyperspaceGate is a single-player dummy derelict driven by HS/KAS scripts. */
    if (strcasecmp(derelictType, "HyperspaceGate") == 0)
    {
        return FALSE;
    }
    return TRUE;
}

bool32 editorOpenSkirmishMap(sdword idx)
{
    if (idx < 0 || idx >= g_skirmishMapCount)
    {
        return FALSE;
    }
    if (mapBundleIsBundleFile(g_skirmishMaps[idx].path) ||
        (!edPathContainsCI(g_skirmishMaps[idx].path, "/multiplayer/") &&
         !edPathContainsCI(g_skirmishMaps[idx].path, "\\multiplayer\\")))
    {
        char mapName[MAP_BUNDLE_NAME_MAX] = "";
        char mapTitle[MAP_BUNDLE_TITLE_MAX] = "";
        sdword maxPlayers = 2;
        const char *mpRoot = "GameData/MultiPlayer";
        edEnsureParentDirs(mpRoot);
        if (!mapBundleImportToDir(g_skirmishMaps[idx].path, mpRoot,
                                  mapName, sizeof(mapName),
                                  mapTitle, sizeof(mapTitle),
                                  &maxPlayers))
        {
            editorSetStatus("Failed to stage skirmish map in MultiPlayer/");
            return FALSE;
        }
        snprintf(g_skirmishMaps[idx].name, sizeof(g_skirmishMaps[idx].name), "%s", mapName);
        snprintf(g_skirmishMaps[idx].path, sizeof(g_skirmishMaps[idx].path),
                 "%s/%s/%s.level", mpRoot, mapName, mapName);
    }
    if (!editorOpenLevel(g_skirmishMaps[idx].path))
    {
        return FALSE;
    }
    g_ed.skirmishMode = TRUE;
    g_ed.skirmishIndex = idx;
    if (g_ed.camDist > 6000.0f)
    {
        g_ed.camDist = 6000.0f;
    }
    editorSetStatus("Opened skirmish map");
    return TRUE;
}

bool32 editorNewSkirmishFromTemplate(sdword templateIdx)
{
    sdword i;
    if (!editorOpenSkirmishMap(templateIdx))
    {
        return FALSE;
    }
    for (i = 0; i < g_ed.doc.count; i++)
    {
        const LevelEntry *e = levelDocGetEntry(&g_ed.doc, i);
        if (e != NULL && e->kind == LD_RAW && e->raw != NULL && e->raw[0] == '[')
        {
            char newTitle[160];
            snprintf(newTitle, sizeof(newTitle), "[Custom %s]", g_skirmishMaps[templateIdx].title);
            free(g_ed.doc.entries[i].raw);
            {
                size_t len = strlen(newTitle) + 1;
                g_ed.doc.entries[i].raw = (char *)malloc(len);
                if (g_ed.doc.entries[i].raw != NULL)
                {
                    memcpy(g_ed.doc.entries[i].raw, newTitle, len);
                }
            }
            break;
        }
    }
    g_ed.skirmishIndex = -1;
    g_ed.docPath[0] = '\0';
    g_ed.dirty = TRUE;
    editorSetStatus("New skirmish map from template");
    return TRUE;
}

bool32 editorNewSkirmishFromTemplateNamed(sdword templateIdx, const char *newName)
{
    const char *p, *end;
    char trimmed[160];
    size_t len;

    if (newName == NULL)
    {
        return FALSE;
    }
    p = newName;
    while (*p == ' ' || *p == '\t') p++;
    end = p + strlen(p);
    while (end > p && (end[-1] == ' ' || end[-1] == '\t' || end[-1] == '\r' || end[-1] == '\n')) end--;
    len = (size_t)(end - p);
    if (len == 0)
    {
        return FALSE;
    }
    if (len >= sizeof(trimmed)) len = sizeof(trimmed) - 1;
    memcpy(trimmed, p, len);
    trimmed[len] = '\0';

    {
        char err[160];
        if (!editorValidateSkirmishName(trimmed, err, sizeof(err)))
        {
            snprintf(g_ed.status, sizeof(g_ed.status), "%s", err);
            return FALSE;
        }
    }

    if (!editorNewSkirmishFromTemplate(templateIdx))
    {
        return FALSE;
    }
    if (!levelDocSetMapTitle(&g_ed.doc, trimmed))
    {
        return FALSE;
    }
    g_ed.skirmishIndex = -1;
    g_ed.docPath[0] = '\0';
    g_ed.dirty = TRUE;
    snprintf(g_ed.status, sizeof(g_ed.status), "New map: %s", trimmed);
    return TRUE;
}

static sdword g_skirmishScroll = 0;

const char *editorGetSkirmishMapGroup(sdword idx)
{
    if (idx < 0 || idx >= g_skirmishMapCount) return "";
    return g_skirmishMaps[idx].group;
}

bool32 editorIsSkirmishMapCustom(sdword idx)
{
    if (idx < 0 || idx >= g_skirmishMapCount) return FALSE;
    return g_skirmishMaps[idx].isCustom;
}

bool32 editorSetSkirmishMapGroup(sdword idx, const char *groupName)
{
    SkirmishMapMeta *meta;
    char clean[32] = "";
    if (idx < 0 || idx >= g_skirmishMapCount) return FALSE;
    if (groupName != NULL)
    {
        const char *p = groupName;
        size_t len;
        while (*p == ' ' || *p == '\t') p++;
        snprintf(clean, sizeof(clean), "%s", p);
        len = strlen(clean);
        while (len > 0 && (clean[len - 1] == ' ' || clean[len - 1] == '\t')) clean[--len] = '\0';
    }
    snprintf(g_skirmishMaps[idx].group, sizeof(g_skirmishMaps[idx].group), "%s", clean);
    meta = edFindSkirmishMeta(g_skirmishMaps[idx].name, TRUE);
    if (meta != NULL)
    {
        snprintf(meta->group, sizeof(meta->group), "%s", clean);
        edSaveSkirmishMeta();
    }
    snprintf(g_ed.status, sizeof(g_ed.status), "Map %s group: %s",
             g_skirmishMaps[idx].name, clean[0] ? clean : "(none)");
    return TRUE;
}

static bool32 edRemoveMapDirRecursive(const char *dirPath)
{
#ifndef _WIN32
    DIR *d = opendir(dirPath);
    struct dirent *ent;
    if (d == NULL) return FALSE;
    while ((ent = readdir(d)) != NULL)
    {
        char child[ED_PATH_MAX];
        if (strcmp(ent->d_name, ".") == 0 || strcmp(ent->d_name, "..") == 0) continue;
        snprintf(child, sizeof(child), "%s/%s", dirPath, ent->d_name);
        remove(child);
    }
    closedir(d);
    return (rmdir(dirPath) == 0) ? TRUE : FALSE;
#else
    (void)dirPath;
    return FALSE;
#endif
}

bool32 editorRemoveSkirmishMap(sdword idx, bool32 deleteFilesOnDisk)
{
    SkirmishMapEntry target;
    SkirmishMapMeta *meta;
    if (idx < 0 || idx >= g_skirmishMapCount) return FALSE;
    target = g_skirmishMaps[idx];

    if (deleteFilesOnDisk && target.isCustom)
    {
        const char *slash = strrchr(target.path, '/');
        if (slash != NULL && edPathContainsCI(target.path, "MultiPlayer"))
        {
            char dirPath[ED_PATH_MAX];
            size_t dlen = (size_t)(slash - target.path);
            if (dlen < sizeof(dirPath))
            {
                memcpy(dirPath, target.path, dlen);
                dirPath[dlen] = '\0';
                edRemoveMapDirRecursive(dirPath);
            }
        }
        else
        {
            remove(target.path);
        }
        meta = edFindSkirmishMeta(target.name, FALSE);
        if (meta != NULL)
        {
            meta->group[0] = '\0';
            meta->hidden = FALSE;
            edSaveSkirmishMeta();
        }
        snprintf(g_ed.status, sizeof(g_ed.status), "Deleted custom map: %s", target.name);
    }
    else
    {
        meta = edFindSkirmishMeta(target.name, TRUE);
        if (meta != NULL)
        {
            meta->hidden = TRUE;
            edSaveSkirmishMeta();
        }
        snprintf(g_ed.status, sizeof(g_ed.status), "Removed %s from editor list", target.name);
    }

    if (g_ed.skirmishIndex == idx)
    {
        g_ed.skirmishIndex = -1;
    }
    editorScanSkirmishMaps();
    return TRUE;
}

const char *editorSkirmishGetGroupFilter(void)
{
    return g_skirmishGroupFilter;
}

void editorSkirmishCycleGroupFilter(sdword dir)
{
    char options[ED_MAX_MAP_META + 4][32];
    sdword nOpts = 0, cur = 0, i, j;
    snprintf(options[nOpts++], 32, "ALL");
    snprintf(options[nOpts++], 32, "CUSTOM");
    snprintf(options[nOpts++], 32, "BASE");
    for (i = 0; i < g_skirmishMapCount; i++)
    {
        if (g_skirmishMaps[i].group[0] == '\0') continue;
        for (j = 0; j < nOpts; j++)
        {
            if (strcasecmp(options[j], g_skirmishMaps[i].group) == 0) break;
        }
        if (j == nOpts && nOpts < ED_MAX_MAP_META + 4)
        {
            snprintf(options[nOpts++], 32, "%s", g_skirmishMaps[i].group);
        }
    }
    for (i = 0; i < nOpts; i++)
    {
        if (strcasecmp(options[i], g_skirmishGroupFilter) == 0) { cur = i; break; }
    }
    cur = (cur + ((dir < 0) ? (nOpts - 1) : 1)) % nOpts;
    snprintf(g_skirmishGroupFilter, sizeof(g_skirmishGroupFilter), "%s", options[cur]);
    g_skirmishScroll = 0;
}

sdword editorSkirmishFilteredCount(void)
{
    sdword i, cnt = 0;
    for (i = 0; i < g_skirmishMapCount; i++)
    {
        if (edMatchesSkirmishFilter(&g_skirmishMaps[i])) cnt++;
    }
    return cnt;
}

sdword editorSkirmishGetScroll(void)
{
    return g_skirmishScroll;
}

void editorSkirmishScrollBy(sdword delta, sdword visibleRows)
{
    sdword total = editorSkirmishFilteredCount();
    sdword maxScroll = (visibleRows > 0 && total > visibleRows)
                           ? (total - visibleRows)
                           : 0;
    g_skirmishScroll += delta;
    if (g_skirmishScroll < 0) g_skirmishScroll = 0;
    if (g_skirmishScroll > maxScroll) g_skirmishScroll = maxScroll;
}

sdword editorSkirmishRows(char rows[][ED_ROW_MAX], sdword maxRows, sdword *outMapIndexPerRow)
{
    sdword i, n = 0, visRows, totalFiltered, maxScroll, seen = 0;
    if (maxRows < 2)
    {
        return 0;
    }
    visRows = maxRows - 1;
    totalFiltered = editorSkirmishFilteredCount();
    maxScroll = (totalFiltered > visRows) ? (totalFiltered - visRows) : 0;
    if (g_skirmishScroll < 0) g_skirmishScroll = 0;
    if (g_skirmishScroll > maxScroll) g_skirmishScroll = maxScroll;

    if (totalFiltered > visRows)
    {
        sdword endIdx = g_skirmishScroll + visRows;
        if (endIdx > totalFiltered) endIdx = totalFiltered;
        snprintf(rows[n], ED_ROW_MAX, "Maps [%s] (%d-%d/%d) [wheel]",
                 g_skirmishGroupFilter, (int)(g_skirmishScroll + 1), (int)endIdx, (int)totalFiltered);
    }
    else
    {
        snprintf(rows[n], ED_ROW_MAX, "Maps [%s] (%d)", g_skirmishGroupFilter, (int)totalFiltered);
    }
    if (outMapIndexPerRow != NULL) outMapIndexPerRow[n] = -1;
    n++;

    for (i = 0; i < g_skirmishMapCount && n < maxRows; i++)
    {
        if (!edMatchesSkirmishFilter(&g_skirmishMaps[i])) continue;
        if (seen++ < g_skirmishScroll) continue;
        if (g_skirmishMaps[i].group[0] != '\0')
        {
            snprintf(rows[n], ED_ROW_MAX, "%c [%s] %s (%dp)",
                     (g_ed.skirmishMode && i == g_ed.skirmishIndex) ? '>' : ' ',
                     g_skirmishMaps[i].group, g_skirmishMaps[i].name, (int)g_skirmishMaps[i].maxPlayers);
        }
        else
        {
            snprintf(rows[n], ED_ROW_MAX, "%c %s (%dp) - %s",
                     (g_ed.skirmishMode && i == g_ed.skirmishIndex) ? '>' : ' ',
                     g_skirmishMaps[i].name, (int)g_skirmishMaps[i].maxPlayers, g_skirmishMaps[i].title);
        }
        if (outMapIndexPerRow != NULL) outMapIndexPerRow[n] = i;
        n++;
    }
    return n;
}

/* ---- MissionSphere Mothership & military parade helpers ----------------- */

typedef struct
{
    const char *shipType;
    sdword count;
    real32 localOffset[3];
    real32 yawOffsetDeg;
} EditorParadeSlot;

static const EditorParadeSlot kDefaultParadeSlots[] = {
    { "LightInterceptor",  5, {  1200.0f,   800.0f, 0.0f },  3.0f },
    { "ResourceCollector", 2, {  1600.0f,  -900.0f, 0.0f }, -7.0f },
    { "ResearchShip",      1, { -1500.0f, -1200.0f, 0.0f },  1.0f }
};

void editorComputeParadeWorldPos(const real32 msPos[3], real32 msRotDeg,
                                 const real32 localOffset[3], real32 outWorld[3])
{
    real32 rad = msRotDeg * 0.017453292519943295f;
    real32 c = cosf(rad);
    real32 s = sinf(rad);
    outWorld[0] = msPos[0] + localOffset[0] * c - localOffset[1] * s;
    outWorld[1] = msPos[1] + localOffset[0] * s + localOffset[1] * c;
    outWorld[2] = msPos[2] + localOffset[2];
}

static void edWorldToSphereLocal(const real32 worldPos[3], const real32 sphereOrigin[3],
                                 real32 sphereRotDeg, real32 outLocal[3])
{
    real32 dx = worldPos[0] - sphereOrigin[0];
    real32 dy = worldPos[1] - sphereOrigin[1];
    real32 dz = worldPos[2] - sphereOrigin[2];
    real32 rad = -edSphereRotRad(sphereOrigin, sphereRotDeg);
    real32 c = cosf(rad);
    real32 s = sinf(rad);
    outLocal[0] = dx * c - dy * s;
    outLocal[1] = dx * s + dy * c;
    outLocal[2] = dz;
}

static sdword edFindPlayerMissionSphere(const LevelDoc *doc, sdword playerIndex,
                                        char *outSphereFile, size_t outFileMax,
                                        real32 outOrigin[3], real32 *outRotDeg)
{
    sdword i;
    if (doc == NULL) return -1;
    for (i = 0; i < doc->count; i++)
    {
        const LevelEntry *e = levelDocGetEntry(doc, i);
        char f0[32], fFile[128], tmp[64];
        sdword pIdx;
        sdword nf, f;
        if (e == NULL || e->keyword == NULL || strcasecmp(e->keyword, "MissionSphere") != 0)
        {
            continue;
        }
        if (!levelDocGetField(doc, i, 0, f0, sizeof(f0))) continue;
        pIdx = (sdword)strtol(f0, NULL, 10);
        if (pIdx != playerIndex) continue;

        {
            sdword posBase = edMissionSpherePosBase(doc, i);
            if (outOrigin != NULL)
            {
                outOrigin[0] = outOrigin[1] = outOrigin[2] = 0.0f;
                if (levelDocGetField(doc, i, posBase, tmp, sizeof(tmp))) outOrigin[0] = (real32)strtod(tmp, NULL);
                if (levelDocGetField(doc, i, posBase + 1, tmp, sizeof(tmp))) outOrigin[1] = (real32)strtod(tmp, NULL);
                if (levelDocGetField(doc, i, posBase + 2, tmp, sizeof(tmp))) outOrigin[2] = (real32)strtod(tmp, NULL);
            }
            if (outRotDeg != NULL)
            {
                *outRotDeg = 0.0f;
                if (levelDocGetField(doc, i, posBase + 4, tmp, sizeof(tmp))) *outRotDeg = (real32)strtod(tmp, NULL);
            }
        }
        if (outSphereFile != NULL && outFileMax > 0)
        {
            outSphereFile[0] = '\0';
            nf = levelDocFieldCount(doc, i);
            for (f = 0; f < nf; f++)
            {
                if (levelDocGetField(doc, i, f, fFile, sizeof(fFile)) &&
                    edEndsWithIgnoreCase(fFile, ".missphere"))
                {
                    snprintf(outSphereFile, outFileMax, "%s", fFile);
                    break;
                }
            }
        }
        return i;
    }
    return -1;
}

static bool32 edBuildMissionSphereWritePath(const char *levelPath, const char *sphereFile,
                                            char *outPath, size_t outMax)
{
    const char *slash, *bslash, *last;
    size_t dirLen;
    if (levelPath == NULL || levelPath[0] == '\0' || sphereFile == NULL || sphereFile[0] == '\0' ||
        outPath == NULL || outMax == 0)
    {
        return FALSE;
    }
    if (edResolveMissionSphereFile(levelPath, sphereFile, outPath, outMax))
    {
        return TRUE;
    }
    slash = strrchr(levelPath, '/');
    bslash = strrchr(levelPath, '\\');
    last = (slash > bslash) ? slash : bslash;
    if (last == NULL)
    {
        snprintf(outPath, outMax, "%s", sphereFile);
        return TRUE;
    }
    dirLen = (size_t)(last - levelPath + 1);
    if (dirLen + strlen(sphereFile) + 1 > outMax)
    {
        return FALSE;
    }
    memcpy(outPath, levelPath, dirLen);
    snprintf(outPath + dirLen, outMax - dirLen, "%s", sphereFile);
    return TRUE;
}

static void edFormatMissphereShipArgs(char *out, size_t outMax,
                                      const real32 pos[3], real32 rotDeg,
                                      const char *race, const char *shipType,
                                      sdword count, bool32 paradeFormation)
{
    snprintf(out, outMax, ",%.1f,%.1f,%.1f,%.1f,%s,%s,%d,%s|?|?,%s,?",
             (double)pos[0], (double)pos[1], (double)pos[2], (double)rotDeg,
             (race && race[0]) ? race : "R1",
             (shipType && shipType[0]) ? shipType : "Mothership",
             (int)(count > 0 ? count : 1),
             paradeFormation ? "PARADE_FORMATION" : "NULL_FORMATION",
             paradeFormation ? "0" : "?");
}

static LevelDoc *edGetOrLoadPendingSphere(const char *sphereFile)
{
    sdword i, freeSlot = -1;
    char spherePath[ED_PATH_MAX];
    if (sphereFile == NULL || sphereFile[0] == '\0')
    {
        return NULL;
    }
    for (i = 0; i < ED_MAX_PENDING_SPHERES; i++)
    {
        if (g_pendingSpheres[i].used)
        {
            if (strcasecmp(g_pendingSpheres[i].sphereFile, sphereFile) == 0)
            {
                return &g_pendingSpheres[i].doc;
            }
        }
        else if (freeSlot < 0)
        {
            freeSlot = i;
        }
    }
    if (freeSlot < 0)
    {
        return NULL;
    }
    g_pendingSpheres[freeSlot].used = TRUE;
    snprintf(g_pendingSpheres[freeSlot].sphereFile,
             sizeof(g_pendingSpheres[freeSlot].sphereFile), "%s", sphereFile);
    levelDocInit(&g_pendingSpheres[freeSlot].doc);
    if (g_ed.docPath[0] != '\0' &&
        edBuildMissionSphereWritePath(g_ed.docPath, sphereFile, spherePath, sizeof(spherePath)))
    {
        levelDocLoadFromFile(&g_pendingSpheres[freeSlot].doc, spherePath);
    }
    return &g_pendingSpheres[freeSlot].doc;
}

static bool32 edFlushPendingSpheres(const char *levelPath)
{
    sdword i;
    bool32 allOk = TRUE;
    if (levelPath == NULL || levelPath[0] == '\0')
    {
        return TRUE;
    }
    for (i = 0; i < ED_MAX_PENDING_SPHERES; i++)
    {
        if (!g_pendingSpheres[i].used) continue;
        {
            char spherePath[ED_PATH_MAX];
            if (!edBuildMissionSphereWritePath(levelPath, g_pendingSpheres[i].sphereFile,
                                               spherePath, sizeof(spherePath)) ||
                !levelDocSaveToFile(&g_pendingSpheres[i].doc, spherePath))
            {
                allOk = FALSE;
            }
        }
    }
    if (allOk)
    {
        edClearPendingSpheres();
    }
    return allOk;
}

bool32 editorSyncMothershipMissionSphere(sdword playerIndex, const char *race,
                                         const real32 worldPos[3], real32 rotDeg,
                                         bool32 populateDefaultParade)
{
    char sphereFile[128] = "";
    real32 sphereOrigin[3] = { 0.0f, 0.0f, 0.0f };
    real32 sphereRotDeg = 0.0f;
    real32 localPos[3];
    const char *useRace = (race != NULL && race[0] != '\0') ? race : "R1";
    sdword msIdx;
    LevelDoc *sphereDoc;
    sdword existingMs = -1;
    sdword otherShipCount = 0;
    sdword i;
    char args[256];

    if (!g_ed.hasDoc || worldPos == NULL || playerIndex < 0)
    {
        return FALSE;
    }

    msIdx = edFindPlayerMissionSphere(&g_ed.doc, playerIndex, sphereFile, sizeof(sphereFile),
                                      sphereOrigin, &sphereRotDeg);
    if (msIdx < 0)
    {
        /* No corresponding MissionSphere exists: create it at (0, 0, 0). */
        snprintf(sphereFile, sizeof(sphereFile), "Mothership_%d.missphere", (int)playerIndex);
        snprintf(args, sizeof(args), "%d,%s,Mothership,0.0,0.0,0.0,30000.0,0.0,%s,1000",
                 (int)playerIndex, useRace, sphereFile);
        if (levelDocAddEntry(&g_ed.doc, "MissionSphere", args) < 0)
        {
            return FALSE;
        }
    }
    else if (sphereFile[0] == '\0')
    {
        snprintf(sphereFile, sizeof(sphereFile), "Mothership_%d.missphere", (int)playerIndex);
    }

    if (edDocIsMissionMan(&g_ed.doc))
    {
        localPos[0] = worldPos[0];
        localPos[1] = worldPos[1];
        localPos[2] = worldPos[2];
        sphereRotDeg = 0.0f;
    }
    else
    {
        edWorldToSphereLocal(worldPos, sphereOrigin, sphereRotDeg, localPos);
    }

    sphereDoc = edGetOrLoadPendingSphere(sphereFile);
    if (sphereDoc == NULL)
    {
        return FALSE;
    }

    for (i = 0; i < sphereDoc->count; i++)
    {
        LevelShipInfo si;
        if (levelDocGetShip(sphereDoc, i, &si))
        {
            if (strcasecmp(si.shipType, "Mothership") == 0)
            {
                if (existingMs < 0) existingMs = i;
            }
            else
            {
                otherShipCount++;
            }
        }
    }

    if (existingMs >= 0)
    {
        levelDocSetPosition(sphereDoc, existingMs, localPos);
        levelDocSetShipRace(sphereDoc, existingMs, useRace);
    }
    else
    {
        edFormatMissphereShipArgs(args, sizeof(args), localPos, rotDeg - sphereRotDeg,
                                  useRace, "Mothership", 1, FALSE);
        levelDocAddEntry(sphereDoc, "Ships", args);
    }

    if (populateDefaultParade && otherShipCount == 0)
    {
        size_t s;
        for (s = 0; s < sizeof(kDefaultParadeSlots) / sizeof(kDefaultParadeSlots[0]); s++)
        {
            real32 pWorld[3], pLocal[3];
            editorComputeParadeWorldPos(worldPos, rotDeg, kDefaultParadeSlots[s].localOffset, pWorld);
            if (edDocIsMissionMan(&g_ed.doc))
            {
                pLocal[0] = pWorld[0];
                pLocal[1] = pWorld[1];
                pLocal[2] = pWorld[2];
            }
            else
            {
                edWorldToSphereLocal(pWorld, sphereOrigin, sphereRotDeg, pLocal);
            }
            edFormatMissphereShipArgs(args, sizeof(args), pLocal,
                                      (rotDeg - sphereRotDeg) + kDefaultParadeSlots[s].yawOffsetDeg,
                                      useRace, kDefaultParadeSlots[s].shipType,
                                      kDefaultParadeSlots[s].count, TRUE);
            levelDocAddEntry(sphereDoc, "Ships", args);
        }
    }

    g_ed.dirty = TRUE;
    snprintf(g_ed.status, sizeof(g_ed.status), "Staged %s (P%d Mothership; Ctrl+S to save)",
             sphereFile, (int)(playerIndex + 1));
    return TRUE;
}

bool32 editorAddShipToMissionSphere(sdword playerIndex, const char *race,
                                    const char *shipType, const real32 worldPos[3],
                                    real32 rotDeg, sdword count)
{
    char sphereFile[128] = "";
    real32 sphereOrigin[3] = { 0.0f, 0.0f, 0.0f };
    real32 sphereRotDeg = 0.0f;
    real32 localPos[3];
    const char *useRace = (race != NULL && race[0] != '\0') ? race : "R1";
    const char *useType = (shipType != NULL && shipType[0] != '\0') ? shipType : "LightInterceptor";
    LevelDoc *sphereDoc;
    char args[256];

    if (!g_ed.hasDoc || worldPos == NULL || playerIndex < 0)
    {
        return FALSE;
    }

    if (edFindPlayerMissionSphere(&g_ed.doc, playerIndex, sphereFile, sizeof(sphereFile),
                                  sphereOrigin, &sphereRotDeg) < 0 || sphereFile[0] == '\0')
    {
        snprintf(sphereFile, sizeof(sphereFile), "Mothership_%d.missphere", (int)playerIndex);
        snprintf(args, sizeof(args), "%d,%s,Mothership,0.0,0.0,0.0,30000.0,0.0,%s,1000",
                 (int)playerIndex, useRace, sphereFile);
        if (levelDocAddEntry(&g_ed.doc, "MissionSphere", args) < 0)
        {
            return FALSE;
        }
    }

    if (edDocIsMissionMan(&g_ed.doc))
    {
        localPos[0] = worldPos[0];
        localPos[1] = worldPos[1];
        localPos[2] = worldPos[2];
        sphereRotDeg = 0.0f;
    }
    else
    {
        edWorldToSphereLocal(worldPos, sphereOrigin, sphereRotDeg, localPos);
    }
    sphereDoc = edGetOrLoadPendingSphere(sphereFile);
    if (sphereDoc == NULL)
    {
        return FALSE;
    }

    edFormatMissphereShipArgs(args, sizeof(args), localPos, rotDeg - sphereRotDeg,
                              useRace, useType, count, TRUE);
    levelDocAddEntry(sphereDoc, "Ships", args);
    levelDocEnsureIncludeShip(&g_ed.doc, useRace, useType);
    g_ed.dirty = TRUE;
    snprintf(g_ed.status, sizeof(g_ed.status), "Staged %s/%s for %s (Ctrl+S to save)",
             useRace, useType, sphereFile);
    return TRUE;
}

bool32 editorAddShipToResourceSphere(const char *race, const char *shipType,
                                     const real32 worldPos[3], real32 rotDeg,
                                     sdword count)
{
    char sphereFile[128] = "";
    real32 sphereOrigin[3] = { 0.0f, 0.0f, 0.0f };
    real32 sphereRotDeg = 0.0f;
    real32 localPos[3];
    const char *useRace = (race != NULL && race[0] != '\0') ? race : "P3";
    const char *useType = (shipType != NULL && shipType[0] != '\0') ? shipType : "P3Megaship";
    LevelDoc *sphereDoc;
    char args[256];

    if (!g_ed.hasDoc || worldPos == NULL)
    {
        return FALSE;
    }

    if (edFindPlayerMissionSphere(&g_ed.doc, -1, sphereFile, sizeof(sphereFile),
                                  sphereOrigin, &sphereRotDeg) < 0 || sphereFile[0] == '\0')
    {
        snprintf(sphereFile, sizeof(sphereFile), "ResourceSphere_0.missphere");
        snprintf(args, sizeof(args), "-1,?,ResourceSphere,0.0,0.0,0.0,30000.0,0.0,%s,1000",
                 sphereFile);
        if (levelDocAddEntry(&g_ed.doc, "MissionSphere", args) < 0)
        {
            return FALSE;
        }
    }

    if (edDocIsMissionMan(&g_ed.doc))
    {
        localPos[0] = worldPos[0];
        localPos[1] = worldPos[1];
        localPos[2] = worldPos[2];
        sphereRotDeg = 0.0f;
    }
    else
    {
        edWorldToSphereLocal(worldPos, sphereOrigin, sphereRotDeg, localPos);
    }
    sphereDoc = edGetOrLoadPendingSphere(sphereFile);
    if (sphereDoc == NULL)
    {
        return FALSE;
    }

    edFormatMissphereShipArgs(args, sizeof(args), localPos, rotDeg - sphereRotDeg,
                              useRace, useType, count, FALSE);
    levelDocAddEntry(sphereDoc, "Ships", args);
    levelDocEnsureIncludeShip(&g_ed.doc, useRace, useType);
    g_ed.dirty = TRUE;
    snprintf(g_ed.status, sizeof(g_ed.status), "Staged %s/%s in %s (Ctrl+S to save)",
             useRace, useType, sphereFile);
    return TRUE;
}

static EditorLiveOps g_liveOps = { NULL, NULL, NULL, NULL, NULL };

void editorSetLiveOps(const EditorLiveOps *ops)
{
    if (ops != NULL)
    {
        g_liveOps = *ops;
    }
    else
    {
        memset(&g_liveOps, 0, sizeof(g_liveOps));
    }
}

void editorClearEntityLive(sdword entryIdx)
{
    if (entryIdx < 0)
    {
        return;
    }
    if (g_liveOps.clearEntity != NULL)
    {
        g_liveOps.clearEntity(entryIdx);
    }
}

bool32 editorSyncEntityLive(sdword entryIdx)
{
    const LevelEntry *e;

    if (!g_ed.hasDoc || entryIdx < 0 || entryIdx >= g_ed.doc.count)
    {
        return FALSE;
    }
    e = levelDocGetEntry(&g_ed.doc, entryIdx);
    if (e == NULL || e->deleted)
    {
        return FALSE;
    }

    switch (e->kind)
    {
        case LD_RESOURCES:
        {
            LevelResourceInfo ri;
            if (g_liveOps.spawnResource != NULL && levelDocGetResource(&g_ed.doc, entryIdx, &ri))
            {
                g_liveOps.spawnResource(entryIdx, &ri);
                return TRUE;
            }
            return FALSE;
        }

        case LD_SHIPS:
        {
            LevelShipInfo si;
            if (g_liveOps.spawnShip != NULL && levelDocGetShip(&g_ed.doc, entryIdx, &si))
            {
                g_liveOps.spawnShip(entryIdx, &si);
                return TRUE;
            }
            return FALSE;
        }

        case LD_DERELICT:
        {
            LevelDerelictInfo di;
            if (g_liveOps.spawnDerelict != NULL && levelDocGetDerelict(&g_ed.doc, entryIdx, &di))
            {
                g_liveOps.spawnDerelict(entryIdx, &di);
                return TRUE;
            }
            return FALSE;
        }

        case LD_HAZARD:
            if (g_liveOps.resyncHazards != NULL)
            {
                g_liveOps.resyncHazards(&g_ed.doc);
                return TRUE;
            }
            return FALSE;

        default:
            return FALSE;
    }
}

void editorResyncAllEntitiesLive(void)
{
    sdword i;
    bool32 hasHazard = FALSE;

    if (!g_ed.hasDoc)
    {
        return;
    }
    for (i = 0; i < g_ed.doc.count; i++)
    {
        const LevelEntry *e = levelDocGetEntry(&g_ed.doc, i);
        if (e == NULL || e->deleted)
        {
            continue;
        }
        if (e->kind == LD_HAZARD)
        {
            hasHazard = TRUE;
        }
        else if (e->kind == LD_RESOURCES || e->kind == LD_SHIPS || e->kind == LD_DERELICT)
        {
            editorSyncEntityLive(i);
        }
    }
    if (hasHazard && g_liveOps.resyncHazards != NULL)
    {
        g_liveOps.resyncHazards(&g_ed.doc);
    }
}
