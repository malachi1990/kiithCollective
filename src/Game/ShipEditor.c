#include "ShipEditor.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <direct.h>
#define se_strcasecmp _stricmp
#else
#include <strings.h>
#include <sys/stat.h>
#define se_strcasecmp strcasecmp
#endif

static ShipEditorState g_se;

static void seSetStatus(const char *msg)
{
    snprintf(g_se.status, sizeof(g_se.status), "%s", msg ? msg : "");
}

static void seClearUndo(void)
{
    sdword i;
    for (i = 0; i < g_se.undoCount; i++)
    {
        shipDocFree(&g_se.undo[i]);
    }
    g_se.undoCount = 0;
}

static void seExpandHomePath(const char *path, char *out, size_t outMax)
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

static void seEnsureParentDirs(const char *path)
{
    char buf[SE_PATH_MAX];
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

ShipEditorState *shipEditorGet(void)
{
    return &g_se;
}

void shipEditorInit(void)
{
    memset(&g_se, 0, sizeof(g_se));
    g_se.selectedGun = -1;
    g_se.offsetStep = 5.0f;
    snprintf(g_se.researchContext, sizeof(g_se.researchContext), "MPR1");
    seSetStatus("Ship Editor ready (I: Import, A: Add Gun, C: Copy, Ctrl+S: Export)");
}

void shipEditorShutdown(void)
{
    seClearUndo();
    if (g_se.hasDoc)
    {
        shipDocFree(&g_se.doc);
    }
    memset(&g_se, 0, sizeof(g_se));
    g_se.selectedGun = -1;
}

void shipEditorSetActive(bool32 active)
{
    g_se.active = active ? TRUE : FALSE;
    if (g_se.active && !g_se.hasDoc)
    {
        shipEditorNewShip("r1", "CustomShip");
    }
}

bool32 shipEditorIsActive(void)
{
    return g_se.active;
}

static void seExtractNameFromPath(const char *path, char *outRace, size_t raceMax, char *outShip, size_t shipMax)
{
    const char *slash = strrchr(path, '/');
    const char *bslash = strrchr(path, '\\');
    const char *base = (slash > bslash) ? (slash + 1) : ((bslash != NULL) ? (bslash + 1) : path);
    const char *dot;
    size_t len;

    dot = strrchr(base, '.');
    len = (dot != NULL && dot > base) ? (size_t)(dot - base) : strlen(base);
    if (len >= shipMax) len = shipMax - 1;
    memcpy(outShip, base, len);
    outShip[len] = '\0';

    if (strstr(path, "/r2/") || strstr(path, "\\r2\\") || strstr(path, "R2/"))
        snprintf(outRace, raceMax, "r2");
    else if (strstr(path, "/p1/") || strstr(path, "\\p1\\"))
        snprintf(outRace, raceMax, "p1");
    else if (strstr(path, "/p2/") || strstr(path, "\\p2\\"))
        snprintf(outRace, raceMax, "p2");
    else if (strstr(path, "/p3/") || strstr(path, "\\p3\\"))
        snprintf(outRace, raceMax, "p3");
    else
        snprintf(outRace, raceMax, "r1");
}

bool32 shipEditorNewShip(const char *raceSlug, const char *shipName)
{
    static const char *kTemplate =
        "[CustomShip]\n"
        "\n"
        "shipclass                       CLASS_Corvette\n"
        "buildCost                       150\n"
        "buildTime                       20\n"
        "maxhealth                       300\n"
        "mass                            50\n"
        "maxvelocity                     400\n"
        "maxrot                          2.0\n"
        "maxFuel                         600\n"
        "NUMBER_OF_GUNS                  0\n";

    if (g_se.hasDoc)
    {
        shipDocFree(&g_se.doc);
    }
    seClearUndo();
    if (!shipDocLoadFromText(&g_se.doc, kTemplate, strlen(kTemplate)))
    {
        g_se.hasDoc = FALSE;
        seSetStatus("Failed to create ship template");
        return FALSE;
    }
    g_se.hasDoc = TRUE;
    g_se.dirty = FALSE;
    g_se.selectedGun = -1;
    snprintf(g_se.sourceRace, sizeof(g_se.sourceRace), "%s", (raceSlug && raceSlug[0]) ? raceSlug : "r1");
    snprintf(g_se.sourceShip, sizeof(g_se.sourceShip), "%s", (shipName && shipName[0]) ? shipName : "CustomShip");
    g_se.docPath[0] = '\0';
    shipDocAddGun(&g_se.doc, NULL);
    g_se.selectedGun = 0;
    seSetStatus("Created new ship template");
    return TRUE;
}

bool32 shipEditorImportFromBuffer(const char *raceSlug, const char *shipName, const char *sourceLabel, const char *data, size_t len)
{
    ShipDoc loaded;
    if (data == NULL || len == 0)
    {
        seSetStatus("Import failed: empty data");
        return FALSE;
    }
    if (!shipDocLoadFromText(&loaded, data, len))
    {
        seSetStatus("Import failed: parse error");
        return FALSE;
    }
    if (g_se.hasDoc)
    {
        shipDocFree(&g_se.doc);
    }
    seClearUndo();
    g_se.doc = loaded;
    g_se.hasDoc = TRUE;
    g_se.dirty = FALSE;
    g_se.selectedGun = (g_se.doc.gunCount > 0) ? 0 : -1;
    snprintf(g_se.sourceRace, sizeof(g_se.sourceRace), "%s", (raceSlug && raceSlug[0]) ? raceSlug : "r1");
    snprintf(g_se.sourceShip, sizeof(g_se.sourceShip), "%s", (shipName && shipName[0]) ? shipName : "ImportedShip");
    snprintf(g_se.docPath, sizeof(g_se.docPath), "%s", sourceLabel ? sourceLabel : "");
    {
        char msg[SE_ROW_MAX];
        snprintf(msg, sizeof(msg), "Imported %s/%s (%d guns)",
                 g_se.sourceRace, g_se.sourceShip, (int)g_se.doc.gunCount);
        seSetStatus(msg);
    }
    return TRUE;
}

bool32 shipEditorImportFromFile(const char *path)
{
    char expanded[SE_PATH_MAX];
    ShipDoc loaded;
    if (path == NULL || path[0] == '\0')
    {
        seSetStatus("Import failed: empty path");
        return FALSE;
    }
    seExpandHomePath(path, expanded, sizeof(expanded));
    if (!shipDocLoadFromFile(&loaded, expanded))
    {
        seSetStatus("Import failed: file not found");
        return FALSE;
    }
    if (g_se.hasDoc)
    {
        shipDocFree(&g_se.doc);
    }
    seClearUndo();
    g_se.doc = loaded;
    g_se.hasDoc = TRUE;
    g_se.dirty = FALSE;
    g_se.selectedGun = (g_se.doc.gunCount > 0) ? 0 : -1;
    seExtractNameFromPath(expanded, g_se.sourceRace, sizeof(g_se.sourceRace), g_se.sourceShip, sizeof(g_se.sourceShip));
    snprintf(g_se.docPath, sizeof(g_se.docPath), "%s", expanded);
    {
        char msg[SE_ROW_MAX];
        snprintf(msg, sizeof(msg), "Imported %s (%d guns)", g_se.sourceShip, (int)g_se.doc.gunCount);
        seSetStatus(msg);
    }
    return TRUE;
}

bool32 shipEditorExportToFile(const char *path)
{
    char expanded[SE_PATH_MAX];
    if (!g_se.hasDoc || path == NULL || path[0] == '\0')
    {
        seSetStatus("Export failed: no document");
        return FALSE;
    }
    seExpandHomePath(path, expanded, sizeof(expanded));
    seEnsureParentDirs(expanded);
    if (!shipDocSaveToFile(&g_se.doc, expanded))
    {
        seSetStatus("Export failed: could not write file");
        return FALSE;
    }
    snprintf(g_se.docPath, sizeof(g_se.docPath), "%s", expanded);
    g_se.dirty = FALSE;
    {
        char msg[SE_ROW_MAX];
        snprintf(msg, sizeof(msg), "Exported %s (%d guns)", expanded, (int)g_se.doc.gunCount);
        seSetStatus(msg);
    }
    return TRUE;
}

bool32 shipEditorExportResearchSnippet(const char *path)
{
    char expanded[SE_PATH_MAX];
    char line[512];
    char prefix[32];
    FILE *fp;
    if (path == NULL || path[0] == '\0')
    {
        return FALSE;
    }
    seExpandHomePath(path, expanded, sizeof(expanded));
    seEnsureParentDirs(expanded);
    snprintf(prefix, sizeof(prefix), "%sShipDepend", g_se.researchContext);
    shipDocFormatShipDependLine(prefix, g_se.sourceShip, g_se.researchUnlockMask, line, sizeof(line));
    fp = fopen(expanded, "wb");
    if (fp == NULL)
    {
        return FALSE;
    }
    fprintf(fp, "; Research unlock dependency generated by Ship Editor\n%s\n", line);
    fclose(fp);
    return TRUE;
}

void shipEditorPushUndo(void)
{
    sdword i;
    if (!g_se.hasDoc)
    {
        return;
    }
    if (g_se.undoCount >= SE_UNDO_DEPTH)
    {
        shipDocFree(&g_se.undo[0]);
        for (i = 1; i < g_se.undoCount; i++)
        {
            g_se.undo[i - 1] = g_se.undo[i];
        }
        g_se.undoCount--;
    }
    if (shipDocClone(&g_se.undo[g_se.undoCount], &g_se.doc))
    {
        g_se.undoCount++;
    }
}

bool32 shipEditorUndo(void)
{
    if (g_se.undoCount <= 0)
    {
        seSetStatus("Nothing to undo");
        return FALSE;
    }
    shipDocFree(&g_se.doc);
    g_se.undoCount--;
    g_se.doc = g_se.undo[g_se.undoCount];
    memset(&g_se.undo[g_se.undoCount], 0, sizeof(ShipDoc));
    if (g_se.selectedGun >= g_se.doc.gunCount)
    {
        g_se.selectedGun = g_se.doc.gunCount - 1;
    }
    g_se.dirty = TRUE;
    seSetStatus("Undo");
    return TRUE;
}

sdword shipEditorAddGun(void)
{
    sdword idx;
    if (!g_se.hasDoc) return -1;
    shipEditorPushUndo();
    idx = shipDocAddGun(&g_se.doc, NULL);
    if (idx >= 0)
    {
        g_se.selectedGun = idx;
        g_se.dirty = TRUE;
        seSetStatus("Added gun");
    }
    return idx;
}

sdword shipEditorDuplicateSelectedGun(void)
{
    sdword idx;
    if (!g_se.hasDoc || g_se.selectedGun < 0) return -1;
    shipEditorPushUndo();
    idx = shipDocDuplicateGun(&g_se.doc, g_se.selectedGun);
    if (idx >= 0)
    {
        g_se.selectedGun = idx;
        g_se.dirty = TRUE;
        seSetStatus("Copied turret/gun");
    }
    return idx;
}

sdword shipEditorDuplicateSelectedGunMirroredX(void)
{
    sdword idx;
    if (!g_se.hasDoc || g_se.selectedGun < 0) return -1;
    shipEditorPushUndo();
    idx = shipDocDuplicateGunMirroredX(&g_se.doc, g_se.selectedGun);
    if (idx >= 0)
    {
        g_se.selectedGun = idx;
        g_se.dirty = TRUE;
        seSetStatus("Mirror-copied turret/gun (X negated)");
    }
    return idx;
}

bool32 shipEditorRemoveSelectedGun(void)
{
    if (!g_se.hasDoc || g_se.selectedGun < 0) return FALSE;
    shipEditorPushUndo();
    if (!shipDocRemoveGun(&g_se.doc, g_se.selectedGun))
    {
        return FALSE;
    }
    if (g_se.selectedGun >= g_se.doc.gunCount)
    {
        g_se.selectedGun = g_se.doc.gunCount - 1;
    }
    g_se.dirty = TRUE;
    seSetStatus("Removed gun (remaining renumbered)");
    return TRUE;
}

void shipEditorSelectGun(sdword gunIndex)
{
    if (!g_se.hasDoc || gunIndex < -1 || gunIndex >= g_se.doc.gunCount)
    {
        return;
    }
    g_se.selectedGun = gunIndex;
}

bool32 shipEditorCycleSelectedGunType(sdword dir)
{
    static const char *kGunTypes[] = {
        "GUN_Fixed",
        "GUN_Gimble",
        "GUN_NewGimble",
        "GUN_MissileLauncher",
        "GUN_MineLauncher",
        "GUN_HiddenGimble",
        "GUN_Special"
    };
    const sdword nTypes = (sdword)(sizeof(kGunTypes) / sizeof(kGunTypes[0]));
    char cur[SD_VAL_MAX] = "";
    sdword i, curIdx = 0;

    if (!g_se.hasDoc || g_se.selectedGun < 0) return FALSE;
    shipDocGetGunField(&g_se.doc, g_se.selectedGun, "Type", cur, sizeof(cur));
    for (i = 0; i < nTypes; i++)
    {
        if (se_strcasecmp(cur, kGunTypes[i]) == 0)
        {
            curIdx = i;
            break;
        }
    }
    curIdx = (curIdx + (dir >= 0 ? 1 : (nTypes - 1))) % nTypes;
    shipEditorPushUndo();
    shipDocSetGunField(&g_se.doc, g_se.selectedGun, "Type", kGunTypes[curIdx]);
    g_se.dirty = TRUE;
    seSetStatus(kGunTypes[curIdx]);
    return TRUE;
}

bool32 shipEditorAdjustSelectedGunOffset(real32 dx, real32 dy, real32 dz)
{
    real32 ox, oy, oz;
    if (!g_se.hasDoc || g_se.selectedGun < 0) return FALSE;
    shipEditorPushUndo();
    ox = shipDocGetGunFieldFloat(&g_se.doc, g_se.selectedGun, "OffsetX", 0.0f) + dx;
    oy = shipDocGetGunFieldFloat(&g_se.doc, g_se.selectedGun, "OffsetY", 0.0f) + dy;
    oz = shipDocGetGunFieldFloat(&g_se.doc, g_se.selectedGun, "OffsetZ", 0.0f) + dz;
    shipDocSetGunFieldFloat(&g_se.doc, g_se.selectedGun, "OffsetX", ox);
    shipDocSetGunFieldFloat(&g_se.doc, g_se.selectedGun, "OffsetY", oy);
    shipDocSetGunFieldFloat(&g_se.doc, g_se.selectedGun, "OffsetZ", oz);
    g_se.dirty = TRUE;
    return TRUE;
}

bool32 shipEditorAdjustSelectedGunDamage(real32 delta)
{
    real32 lo, hi;
    if (!g_se.hasDoc || g_se.selectedGun < 0) return FALSE;
    shipEditorPushUndo();
    lo = shipDocGetGunFieldFloat(&g_se.doc, g_se.selectedGun, "DamageLo", 0.0f) + delta;
    hi = shipDocGetGunFieldFloat(&g_se.doc, g_se.selectedGun, "DamageHi", 0.0f) + delta;
    if (lo < 0.0f) lo = 0.0f;
    if (hi < lo) hi = lo;
    shipDocSetGunFieldFloat(&g_se.doc, g_se.selectedGun, "DamageLo", lo);
    shipDocSetGunFieldFloat(&g_se.doc, g_se.selectedGun, "DamageHi", hi);
    g_se.dirty = TRUE;
    return TRUE;
}

bool32 shipEditorAdjustSelectedGunRange(real32 delta)
{
    real32 r;
    if (!g_se.hasDoc || g_se.selectedGun < 0) return FALSE;
    shipEditorPushUndo();
    r = shipDocGetGunFieldFloat(&g_se.doc, g_se.selectedGun, "BulletRange", 1000.0f) + delta;
    if (r < 0.0f) r = 0.0f;
    shipDocSetGunFieldFloat(&g_se.doc, g_se.selectedGun, "BulletRange", r);
    g_se.dirty = TRUE;
    return TRUE;
}

bool32 shipEditorAdjustSelectedGunFireTime(real32 delta)
{
    real32 ft;
    if (!g_se.hasDoc || g_se.selectedGun < 0) return FALSE;
    shipEditorPushUndo();
    ft = shipDocGetGunFieldFloat(&g_se.doc, g_se.selectedGun, "FireTime", 0.5f) + delta;
    if (ft < 0.05f) ft = 0.05f;
    shipDocSetGunFieldFloat(&g_se.doc, g_se.selectedGun, "FireTime", ft);
    g_se.dirty = TRUE;
    return TRUE;
}

void shipEditorSetResearchMask(udword mask)
{
    g_se.researchUnlockMask = mask;
}

udword shipEditorGetResearchMask(void)
{
    return g_se.researchUnlockMask;
}

bool32 shipEditorToggleTech(sdword techIndex)
{
    if (techIndex < 0 || techIndex >= shipDocGetTechCount())
    {
        return FALSE;
    }
    g_se.researchUnlockMask ^= (1u << techIndex);
    g_se.selectedTech = techIndex;
    g_se.dirty = TRUE;
    return TRUE;
}

void shipEditorCycleResearchContext(void)
{
    static const char *kCtx[] = { "SPR1", "SPR2", "MPR1", "MPR2" };
    sdword i, cur = 0;
    for (i = 0; i < 4; i++)
    {
        if (strcmp(g_se.researchContext, kCtx[i]) == 0)
        {
            cur = i;
            break;
        }
    }
    snprintf(g_se.researchContext, sizeof(g_se.researchContext), "%s", kCtx[(cur + 1) % 4]);
}

sdword shipEditorGunRows(char rows[][SE_ROW_MAX], sdword maxRows, sdword *outGunIndexPerRow)
{
    sdword i, n = 0;
    if (!g_se.hasDoc || maxRows <= 0) return 0;
    for (i = 0; i < g_se.doc.gunCount && n < maxRows; i++)
    {
        char gtype[48] = "GUN";
        real32 dlo = shipDocGetGunFieldFloat(&g_se.doc, i, "DamageLo", 0.0f);
        real32 dhi = shipDocGetGunFieldFloat(&g_se.doc, i, "DamageHi", 0.0f);
        real32 ox = shipDocGetGunFieldFloat(&g_se.doc, i, "OffsetX", 0.0f);
        real32 oy = shipDocGetGunFieldFloat(&g_se.doc, i, "OffsetY", 0.0f);
        real32 oz = shipDocGetGunFieldFloat(&g_se.doc, i, "OffsetZ", 0.0f);
        shipDocGetGunField(&g_se.doc, i, "Type", gtype, sizeof(gtype));
        snprintf(rows[n], SE_ROW_MAX, "%c #%d %s  dmg %.0f-%.0f (%.0f,%.0f,%.0f)",
                 (i == g_se.selectedGun) ? '>' : ' ',
                 (int)i, gtype, (double)dlo, (double)dhi, (double)ox, (double)oy, (double)oz);
        if (outGunIndexPerRow != NULL) outGunIndexPerRow[n] = i;
        n++;
    }
    if (n == 0 && maxRows > 0)
    {
        snprintf(rows[0], SE_ROW_MAX, "  (no guns - press A to add)");
        if (outGunIndexPerRow != NULL) outGunIndexPerRow[0] = -1;
        n = 1;
    }
    return n;
}

sdword shipEditorInspectorRows(char rows[][SE_ROW_MAX], sdword maxRows)
{
    sdword n = 0;
    char sclass[48] = "unknown";
    char dependLine[160];
    if (!g_se.hasDoc || maxRows < 4) return 0;

    shipDocGetProp(&g_se.doc, "shipclass", sclass, sizeof(sclass));
    snprintf(rows[n++], SE_ROW_MAX, "Ship: %s/%s (%s)%s",
             g_se.sourceRace, g_se.sourceShip, sclass, g_se.dirty ? " *" : "");
    snprintf(rows[n++], SE_ROW_MAX, "HP: %.0f  Speed: %.0f  Mass: %.0f  [click]",
             (double)shipDocGetPropFloat(&g_se.doc, "maxhealth", 0.0f),
             (double)shipDocGetPropFloat(&g_se.doc, "maxvelocity", 0.0f),
             (double)shipDocGetPropFloat(&g_se.doc, "mass", 0.0f));
    snprintf(rows[n++], SE_ROW_MAX, "Cost: %d  BuildTime: %ds  Fuel: %.0f  [click]",
             (int)shipDocGetPropInt(&g_se.doc, "buildCost", 0),
             (int)shipDocGetPropInt(&g_se.doc, "buildTime", 0),
             (double)shipDocGetPropFloat(&g_se.doc, "maxFuel", 0.0f));

    if (g_se.selectedGun >= 0 && g_se.selectedGun < g_se.doc.gunCount && n + 4 <= maxRows)
    {
        char gtype[48] = "";
        char snd[48] = "";
        char blt[48] = "";
        shipDocGetGunField(&g_se.doc, g_se.selectedGun, "Type", gtype, sizeof(gtype));
        shipDocGetGunField(&g_se.doc, g_se.selectedGun, "SoundType", snd, sizeof(snd));
        shipDocGetGunField(&g_se.doc, g_se.selectedGun, "BulletType", blt, sizeof(blt));
        snprintf(rows[n++], SE_ROW_MAX, "--- GUN #%d --- (click any row to edit)", (int)g_se.selectedGun);
        snprintf(rows[n++], SE_ROW_MAX, "Type [T]: %s", gtype);
        snprintf(rows[n++], SE_ROW_MAX, "Dmg Lo/Hi [+/-]: %.1f, %.1f",
                 (double)shipDocGetGunFieldFloat(&g_se.doc, g_se.selectedGun, "DamageLo", 0.0f),
                 (double)shipDocGetGunFieldFloat(&g_se.doc, g_se.selectedGun, "DamageHi", 0.0f));
        snprintf(rows[n++], SE_ROW_MAX, "Range [,/.]: %.0f  Speed: %.0f",
                 (double)shipDocGetGunFieldFloat(&g_se.doc, g_se.selectedGun, "BulletRange", 0.0f),
                 (double)shipDocGetGunFieldFloat(&g_se.doc, g_se.selectedGun, "BulletSpeed", 0.0f));
        if (n < maxRows)
        {
            snprintf(rows[n++], SE_ROW_MAX, "FireTime: %.2fs  Offset: %.1f, %.1f, %.1f",
                     (double)shipDocGetGunFieldFloat(&g_se.doc, g_se.selectedGun, "FireTime", 0.0f),
                     (double)shipDocGetGunFieldFloat(&g_se.doc, g_se.selectedGun, "OffsetX", 0.0f),
                     (double)shipDocGetGunFieldFloat(&g_se.doc, g_se.selectedGun, "OffsetY", 0.0f),
                     (double)shipDocGetGunFieldFloat(&g_se.doc, g_se.selectedGun, "OffsetZ", 0.0f));
        }
        (void)snd;
        (void)blt;
    }
    if (n < maxRows)
    {
        char prefix[32];
        snprintf(prefix, sizeof(prefix), "%sShipDepend", g_se.researchContext);
        shipDocFormatShipDependLine(prefix, g_se.sourceShip, g_se.researchUnlockMask, dependLine, sizeof(dependLine));
        snprintf(rows[n++], SE_ROW_MAX, "%s", dependLine);
    }
    return n;
}

sdword shipEditorResearchRows(char rows[][SE_ROW_MAX], sdword maxRows, sdword *outTechIndexPerRow)
{
    sdword total = shipDocGetTechCount();
    sdword i, n = 0;
    sdword start = g_se.techScroll;
    if (start < 0) start = 0;
    if (start >= total) start = 0;

    for (i = start; i < total && n < maxRows; i++)
    {
        bool32 req = ((g_se.researchUnlockMask & (1u << i)) != 0) ? TRUE : FALSE;
        snprintf(rows[n], SE_ROW_MAX, "%c[%c] %s -> %s",
                 (i == g_se.selectedTech) ? '>' : ' ',
                 req ? 'X' : ' ',
                 shipDocGetTechName(i),
                 shipDocGetTechDefaultUnlocks(i));
        if (outTechIndexPerRow != NULL) outTechIndexPerRow[n] = i;
        n++;
    }
    return n;
}

/* ---- Default Kushan (R1) & Taiidan (R2) ship catalogs ------------------ */

static const char *kR1Ships[] = {
    "Mothership",
    "Carrier",
    "HeavyCruiser",
    "StandardDestroyer",
    "MissileDestroyer",
    "IonCannonFrigate",
    "StandardFrigate",
    "AdvanceSupportFrigate",
    "DDDFrigate",
    "Drone",
    "HeavyCorvette",
    "LightCorvette",
    "MultiGunCorvette",
    "MinelayerCorvette",
    "RepairCorvette",
    "SalCapCorvette",
    "HeavyInterceptor",
    "LightInterceptor",
    "AttackBomber",
    "CloakedFighter",
    "HeavyDefender",
    "LightDefender",
    "ResourceCollector",
    "ResourceController",
    "ResearchShip",
    "Probe",
    "ProximitySensor",
    "SensorArray",
    "GravWellGenerator",
    "CloakGenerator"
};

static const char *kR2Ships[] = {
    "Mothership",
    "Carrier",
    "HeavyCruiser",
    "StandardDestroyer",
    "MissileDestroyer",
    "IonCannonFrigate",
    "StandardFrigate",
    "AdvanceSupportFrigate",
    "DFGFrigate",
    "HeavyCorvette",
    "LightCorvette",
    "MultiGunCorvette",
    "MinelayerCorvette",
    "RepairCorvette",
    "SalCapCorvette",
    "HeavyInterceptor",
    "LightInterceptor",
    "AttackBomber",
    "DefenseFighter",
    "HeavyDefender",
    "LightDefender",
    "ResourceCollector",
    "ResourceController",
    "ResearchShip",
    "Probe",
    "ProximitySensor",
    "SensorArray",
    "GravWellGenerator",
    "CloakGenerator"
};

sdword shipEditorGetFactionCount(void)
{
    return 2;
}

const char *shipEditorGetFactionSlug(sdword factionIdx)
{
    return (factionIdx == 1) ? "r2" : "r1";
}

const char *shipEditorGetFactionName(sdword factionIdx)
{
    return (factionIdx == 1) ? "Taiidan (R2)" : "Kushan (R1)";
}

sdword shipEditorGetFactionShipCount(sdword factionIdx)
{
    if (factionIdx == 1)
    {
        return (sdword)(sizeof(kR2Ships) / sizeof(kR2Ships[0]));
    }
    return (sdword)(sizeof(kR1Ships) / sizeof(kR1Ships[0]));
}

const char *shipEditorGetFactionShipName(sdword factionIdx, sdword shipIdx)
{
    sdword cnt = shipEditorGetFactionShipCount(factionIdx);
    if (shipIdx < 0 || shipIdx >= cnt)
    {
        return "";
    }
    return (factionIdx == 1) ? kR2Ships[shipIdx] : kR1Ships[shipIdx];
}
