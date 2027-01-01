#include "HWFileDialog.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

#ifdef _WIN32
#include <direct.h>
#include <io.h>
#else
#include <dirent.h>
#endif

#include "Color.h"
#include "FEColour.h"
#include "FEFlow.h"
#include "font.h"
#include "FontReg.h"
#include "mainrgn.h"
#include "MapBundle.h"
#include "prim2d.h"
#include "UIControls.h"
#include "utility.h"

/* ---- types & state ------------------------------------------------------ */

typedef struct
{
    char name[HWFD_NAME_MAX];
    bool32 isDir;
    bool32 isParent;
} HWFDEntry;

static HWFDEntry g_hwfdEntries[HWFD_MAX_ENTRIES];
static sdword g_hwfdEntryCount = 0;

static char g_hwfdCurrentDir[HWFD_PATH_MAX] = ".";
static char g_hwfdExtensions[128] = ".hwmap,.level";
static char g_hwfdStatus[128] = "";
static HWFileDialogSelectCB g_hwfdOnSelect = NULL;

static bool32 g_hwfdCallbacksRegistered = FALSE;
static bool32 g_hwfdOpen = FALSE;
static listwindowhandle g_hwfdListWindow = NULL;
static regionhandle g_hwfdPathRegion = NULL;
static regionhandle g_hwfdInfoRegion = NULL;
static fonthandle g_hwfdListFont = FONT_InvalidFontHandle;
static fonthandle g_hwfdSmallFont = FONT_InvalidFontHandle;

/* Cached preview info for selected item */
static char g_hwfdInfoPath[HWFD_PATH_MAX] = "";
static char g_hwfdInfoTitle[MAP_BUNDLE_TITLE_MAX] = "";
static char g_hwfdInfoMapName[MAP_BUNDLE_NAME_MAX] = "";
static sdword g_hwfdInfoMaxPlayers = 0;
static bool32 g_hwfdInfoIsBundle = FALSE;
static bool32 g_hwfdInfoValid = FALSE;

/* ---- path & filter helpers ---------------------------------------------- */

static bool32 hwfdDirExists(const char *path)
{
    struct stat st;
    if (path == NULL || path[0] == '\0') return FALSE;
    return (stat(path, &st) == 0 && S_ISDIR(st.st_mode));
}

static void hwfdNormalizeDir(char *path)
{
    size_t len;
    if (path == NULL) return;
    len = strlen(path);
    while (len > 1 && (path[len - 1] == '/' || path[len - 1] == '\\'))
    {
        path[--len] = '\0';
    }
}

static void hwfdJoinPath(const char *dir, const char *leaf, char *out, size_t outMax)
{
    size_t dlen;
    if (out == NULL || outMax == 0) return;
    out[0] = '\0';
    if (dir == NULL || dir[0] == '\0')
    {
        snprintf(out, outMax, "%s", leaf ? leaf : "");
        return;
    }
    dlen = strlen(dir);
    if (dlen > 0 && (dir[dlen - 1] == '/' || dir[dlen - 1] == '\\'))
    {
        snprintf(out, outMax, "%s%s", dir, leaf ? leaf : "");
    }
    else
    {
        snprintf(out, outMax, "%s/%s", dir, leaf ? leaf : "");
    }
}

static void hwfdParentDir(const char *dir, char *out, size_t outMax)
{
    const char *lastSlash = NULL;
    const char *p;
    if (out == NULL || outMax == 0) return;
    if (dir == NULL || dir[0] == '\0' || strcmp(dir, "/") == 0)
    {
        snprintf(out, outMax, "/");
        return;
    }
    for (p = dir; *p != '\0'; p++)
    {
        if (*p == '/' || *p == '\\') lastSlash = p;
    }
    if (lastSlash == NULL || lastSlash == dir)
    {
        snprintf(out, outMax, "/");
        return;
    }
    {
        size_t len = (size_t)(lastSlash - dir);
        if (len >= outMax) len = outMax - 1;
        memcpy(out, dir, len);
        out[len] = '\0';
    }
}

static bool32 hwfdMatchesExtensions(const char *fileName)
{
    const char *p = g_hwfdExtensions;
    size_t flen;
    if (fileName == NULL || fileName[0] == '\0') return FALSE;
    if (g_hwfdExtensions[0] == '\0') return TRUE;
    flen = strlen(fileName);

    while (*p != '\0')
    {
        char ext[32];
        size_t elen = 0;
        while (*p == ' ' || *p == ',') p++;
        while (*p != '\0' && *p != ',' && *p != ' ' && elen + 1 < sizeof(ext))
        {
            ext[elen++] = *p++;
        }
        ext[elen] = '\0';
        if (elen > 0 && flen >= elen && strcasecmp(fileName + flen - elen, ext) == 0)
        {
            return TRUE;
        }
    }
    return FALSE;
}

static int hwfdCompareEntries(const void *a, const void *b)
{
    const HWFDEntry *ea = (const HWFDEntry *)a;
    const HWFDEntry *eb = (const HWFDEntry *)b;
    if (ea->isParent != eb->isParent) return ea->isParent ? -1 : 1;
    if (ea->isDir != eb->isDir) return ea->isDir ? -1 : 1;
    return strcasecmp(ea->name, eb->name);
}

static void hwfdGetDefaultHomeDir(char *out, size_t outMax)
{
    const char *home = getenv("HOME");
    if (home != NULL && home[0] != '\0')
    {
        snprintf(out, outMax, "%s/homeworld-maps", home);
        if (hwfdDirExists(out)) return;
        snprintf(out, outMax, "%s", home);
        if (hwfdDirExists(out)) return;
    }
    snprintf(out, outMax, ".");
}

/* ---- directory scanning & list refresh ---------------------------------- */

static void hwfdDirtyInfoRegions(void)
{
    if (g_hwfdPathRegion != NULL)
    {
        g_hwfdPathRegion->status |= RSF_DrawThisFrame;
    }
    if (g_hwfdInfoRegion != NULL)
    {
        g_hwfdInfoRegion->status |= RSF_DrawThisFrame;
    }
}

static HWFDEntry *hwfdGetSelectedEntry(void)
{
    if (g_hwfdListWindow == NULL || g_hwfdListWindow->CurLineSelected == NULL)
    {
        return NULL;
    }
    return (HWFDEntry *)g_hwfdListWindow->CurLineSelected->data;
}

static void hwfdUpdatePreviewInfo(void)
{
    HWFDEntry *sel = hwfdGetSelectedEntry();
    g_hwfdInfoValid = FALSE;
    g_hwfdInfoIsBundle = FALSE;
    g_hwfdInfoPath[0] = '\0';
    g_hwfdInfoTitle[0] = '\0';
    g_hwfdInfoMapName[0] = '\0';
    g_hwfdInfoMaxPlayers = 0;

    if (sel != NULL && !sel->isDir)
    {
        hwfdJoinPath(g_hwfdCurrentDir, sel->name, g_hwfdInfoPath, sizeof(g_hwfdInfoPath));
        g_hwfdInfoValid = TRUE;
        if (mapBundleIsBundleFile(g_hwfdInfoPath))
        {
            g_hwfdInfoIsBundle = TRUE;
            mapBundleReadInfo(g_hwfdInfoPath,
                              g_hwfdInfoMapName, sizeof(g_hwfdInfoMapName),
                              g_hwfdInfoTitle, sizeof(g_hwfdInfoTitle),
                              &g_hwfdInfoMaxPlayers);
        }
        else
        {
            snprintf(g_hwfdInfoMapName, sizeof(g_hwfdInfoMapName), "%s", sel->name);
            snprintf(g_hwfdInfoTitle, sizeof(g_hwfdInfoTitle), "Plain .level file");
        }
    }
    hwfdDirtyInfoRegions();
}

static void hwfdScanCurrentDir(void)
{
    g_hwfdEntryCount = 0;

    /* Add parent navigation entry unless already at filesystem root */
    if (strcmp(g_hwfdCurrentDir, "/") != 0)
    {
        HWFDEntry *e = &g_hwfdEntries[g_hwfdEntryCount++];
        snprintf(e->name, sizeof(e->name), "..");
        e->isDir = TRUE;
        e->isParent = TRUE;
    }

#ifndef _WIN32
    {
        DIR *dp = opendir(g_hwfdCurrentDir);
        if (dp == NULL)
        {
            snprintf(g_hwfdStatus, sizeof(g_hwfdStatus), "Cannot open directory");
            return;
        }
        struct dirent *ent;
        while ((ent = readdir(dp)) != NULL && g_hwfdEntryCount < HWFD_MAX_ENTRIES)
        {
            const char *name = ent->d_name;
            char full[HWFD_PATH_MAX];
            struct stat st;
            bool32 isDir;

            if (name[0] == '.') continue;
            hwfdJoinPath(g_hwfdCurrentDir, name, full, sizeof(full));
            if (stat(full, &st) != 0) continue;
            isDir = S_ISDIR(st.st_mode) ? TRUE : FALSE;
            if (!isDir && !hwfdMatchesExtensions(name)) continue;

            {
                HWFDEntry *e = &g_hwfdEntries[g_hwfdEntryCount++];
                snprintf(e->name, sizeof(e->name), "%s", name);
                e->isDir = isDir;
                e->isParent = FALSE;
            }
        }
        closedir(dp);
    }
#endif

    if (g_hwfdEntryCount > 1)
    {
        qsort(g_hwfdEntries, (size_t)g_hwfdEntryCount, sizeof(HWFDEntry), hwfdCompareEntries);
    }

    if (g_hwfdEntryCount <= 1)
    {
        snprintf(g_hwfdStatus, sizeof(g_hwfdStatus), "No .hwmap or .level files here");
    }
    else
    {
        g_hwfdStatus[0] = '\0';
    }
}

static void hwfdPopulateListWindow(void)
{
    sdword i;
    if (g_hwfdListWindow == NULL) return;
    uicListCleanUp(g_hwfdListWindow);
    for (i = 0; i < g_hwfdEntryCount; i++)
    {
        udword flags = UICLI_CanSelect;
        if (i == 0) flags |= UICLI_Selected;
        uicListAddItem(g_hwfdListWindow, (ubyte *)&g_hwfdEntries[i], flags, UICLW_AddToTail);
    }
    g_hwfdListWindow->reg.status |= RSF_DrawThisFrame;
    hwfdUpdatePreviewInfo();
}

static void hwfdNavigateTo(const char *newDir)
{
    char normalized[HWFD_PATH_MAX];
    if (newDir == NULL || newDir[0] == '\0') return;
    snprintf(normalized, sizeof(normalized), "%s", newDir);
    hwfdNormalizeDir(normalized);
    if (!hwfdDirExists(normalized))
    {
        snprintf(g_hwfdStatus, sizeof(g_hwfdStatus), "Directory not found");
        hwfdDirtyInfoRegions();
        return;
    }
    snprintf(g_hwfdCurrentDir, sizeof(g_hwfdCurrentDir), "%s", normalized);
    hwfdScanCurrentDir();
    hwfdPopulateListWindow();
}

/* ---- drawing callbacks -------------------------------------------------- */

static void hwfdItemDraw(rectangle *rect, listitemhandle data)
{
    HWFDEntry *e = (HWFDEntry *)data->data;
    char label[HWFD_NAME_MAX + 8];
    color c;
    fonthandle oldfont;

    if (e == NULL) return;
    oldfont = fontMakeCurrent(g_hwfdListFont);

    if (data->flags & UICLI_Selected)
    {
        c = FEC_ListItemSelected;
    }
    else if (e->isDir)
    {
        c = colRGB(255, 200, 0);
    }
    else
    {
        c = FEC_ListItemStandard;
    }

    if (e->isParent)
    {
        snprintf(label, sizeof(label), "[..]  (Parent)");
    }
    else if (e->isDir)
    {
        snprintf(label, sizeof(label), "[%s]/", e->name);
    }
    else
    {
        snprintf(label, sizeof(label), "%s", e->name);
    }

    fontPrint(rect->x0 + 2, rect->y0, c, label);
    fontMakeCurrent(oldfont);
}

static void hwfdPathDraw(featom *atom, regionhandle region)
{
    fonthandle oldfont;
    rectangle *r = &region->rect;
    char shown[HWFD_PATH_MAX];
    size_t len;

    g_hwfdPathRegion = region;
    oldfont = fontMakeCurrent(g_hwfdSmallFont);
    primRectSolid2(r, colBlack);

    len = strlen(g_hwfdCurrentDir);
    if (len > 62)
    {
        snprintf(shown, sizeof(shown), "...%s", g_hwfdCurrentDir + (len - 59));
    }
    else
    {
        snprintf(shown, sizeof(shown), "%s", g_hwfdCurrentDir);
    }
    fontPrint(r->x0 + 4, r->y0 + 2, colRGB(121, 232, 171), shown);
    fontMakeCurrent(oldfont);
}

static void hwfdInfoDraw(featom *atom, regionhandle region)
{
    fonthandle oldfont;
    rectangle *r = &region->rect;
    sdword y;
    sdword lh;

    g_hwfdInfoRegion = region;
    oldfont = fontMakeCurrent(g_hwfdSmallFont);
    primRectSolid2(r, colBlack);

    y = r->y0 + 6;
    lh = fontHeight(" ") + 4;

    if (!g_hwfdInfoValid)
    {
        HWFDEntry *sel = hwfdGetSelectedEntry();
        if (sel != NULL && sel->isDir)
        {
            fontPrint(r->x0 + 6, y, colRGB(255, 200, 0), "FOLDER");
            y += lh;
            fontPrint(r->x0 + 6, y, FEC_ListItemStandard, sel->isParent ? "Parent directory" : sel->name);
            y += lh * 2;
            fontPrint(r->x0 + 6, y, colRGB(121, 232, 171), "Double-click or press");
            y += lh;
            fontPrint(r->x0 + 6, y, colRGB(121, 232, 171), "IMPORT to open folder.");
        }
        else
        {
            fontPrint(r->x0 + 6, y, FEC_ListItemStandard, "Select a .hwmap or");
            y += lh;
            fontPrint(r->x0 + 6, y, FEC_ListItemStandard, ".level file to import.");
        }
    }
    else if (g_hwfdInfoIsBundle)
    {
        char line[192];
        fontPrint(r->x0 + 6, y, colRGB(255, 200, 0), "SKIRMISH BUNDLE (.hwmap)");
        y += lh + 2;
        snprintf(line, sizeof(line), "Title: %s", g_hwfdInfoTitle[0] ? g_hwfdInfoTitle : "?");
        fontPrint(r->x0 + 6, y, colWhite, line);
        y += lh;
        snprintf(line, sizeof(line), "Map: %s", g_hwfdInfoMapName[0] ? g_hwfdInfoMapName : "?");
        fontPrint(r->x0 + 6, y, FEC_ListItemStandard, line);
        y += lh;
        snprintf(line, sizeof(line), "Max Players: %d", (int)g_hwfdInfoMaxPlayers);
        fontPrint(r->x0 + 6, y, colRGB(121, 232, 171), line);
        y += lh * 2;
        fontPrint(r->x0 + 6, y, colRGB(160, 190, 210), "Includes level, spheres,");
        y += lh;
        fontPrint(r->x0 + 6, y, colRGB(160, 190, 210), "resources & preview.");
    }
    else
    {
        fontPrint(r->x0 + 6, y, colRGB(255, 200, 0), "LEVEL FILE (.level)");
        y += lh + 2;
        fontPrint(r->x0 + 6, y, colWhite, g_hwfdInfoMapName);
        y += lh * 2;
        fontPrint(r->x0 + 6, y, colRGB(160, 190, 210), "Imports level and any");
        y += lh;
        fontPrint(r->x0 + 6, y, colRGB(160, 190, 210), "sibling .missphere /");
        y += lh;
        fontPrint(r->x0 + 6, y, colRGB(160, 190, 210), ".dist assets.");
    }

    if (g_hwfdStatus[0] != '\0')
    {
        fontPrint(r->x0 + 6, r->y1 - lh - 4, colRGB(255, 160, 60), g_hwfdStatus);
    }

    fontMakeCurrent(oldfont);
}

/* ---- interaction callbacks ---------------------------------------------- */

static void hwfdActivateSelected(void)
{
    HWFDEntry *sel = hwfdGetSelectedEntry();
    char target[HWFD_PATH_MAX];
    if (sel == NULL) return;

    if (sel->isParent)
    {
        hwfdParentDir(g_hwfdCurrentDir, target, sizeof(target));
        hwfdNavigateTo(target);
        return;
    }
    if (sel->isDir)
    {
        hwfdJoinPath(g_hwfdCurrentDir, sel->name, target, sizeof(target));
        hwfdNavigateTo(target);
        return;
    }

    hwfdJoinPath(g_hwfdCurrentDir, sel->name, target, sizeof(target));
    {
        HWFileDialogSelectCB cb = g_hwfdOnSelect;
        hwFileDialogClose();
        if (cb != NULL)
        {
            cb(target);
        }
    }
}

static void hwfdFileListCB(char *name, featom *atom)
{
    fonthandle oldfont;
    if (FEFIRSTCALL(atom))
    {
        oldfont = fontMakeCurrent(g_hwfdListFont);
        g_hwfdListWindow = (listwindowhandle)atom->pData;
        uicListWindowInit(g_hwfdListWindow,
                          NULL,
                          NULL,
                          0,
                          hwfdItemDraw,
                          fontHeight(" ") + 3,
                          UICLW_CanSelect | UICLW_CanHaveFocus);
        hwfdPopulateListWindow();
        fontMakeCurrent(oldfont);
        return;
    }

    if (g_hwfdListWindow == NULL) return;
    switch (g_hwfdListWindow->message)
    {
        case CM_NewItemSelected:
            hwfdUpdatePreviewInfo();
            break;
        case CM_DoubleClick:
        case CM_AcceptText:
            hwfdActivateSelected();
            break;
    }
}

static void hwfdSelectCB(char *name, featom *atom)
{
    if (FEFIRSTCALL(atom)) return;
    hwfdActivateSelected();
}

static void hwfdCancelCB(char *name, featom *atom)
{
    if (FEFIRSTCALL(atom)) return;
    hwFileDialogClose();
}

static void hwfdUpCB(char *name, featom *atom)
{
    char parent[HWFD_PATH_MAX];
    if (FEFIRSTCALL(atom)) return;
    hwfdParentDir(g_hwfdCurrentDir, parent, sizeof(parent));
    hwfdNavigateTo(parent);
}

static void hwfdHomeCB(char *name, featom *atom)
{
    char homeDir[HWFD_PATH_MAX];
    if (FEFIRSTCALL(atom)) return;
    hwfdGetDefaultHomeDir(homeDir, sizeof(homeDir));
    hwfdNavigateTo(homeDir);
}

static fecallback g_hwfdCallbacks[] =
{
    { hwfdFileListCB, "HWFD_FileList" },
    { hwfdSelectCB,   "HWFD_Select"   },
    { hwfdCancelCB,   "HWFD_Cancel"   },
    { hwfdUpCB,       "HWFD_Up"       },
    { hwfdHomeCB,     "HWFD_Home"     },
    { NULL,           NULL            }
};

static fedrawcallback g_hwfdDrawCallbacks[] =
{
    { hwfdPathDraw,   "HWFD_PathDraw" },
    { hwfdInfoDraw,   "HWFD_InfoDraw" },
    { NULL,           NULL            }
};

/* ---- public API --------------------------------------------------------- */

void hwFileDialogOpen(const char *startDir,
                      const char *extensions,
                      HWFileDialogSelectCB onSelect)
{
    if (!g_hwfdCallbacksRegistered)
    {
        feCallbackAddMultiple(g_hwfdCallbacks);
        feDrawCallbackAddMultiple(g_hwfdDrawCallbacks);
        g_hwfdListFont = frFontRegister("Arial_12.hff");
        g_hwfdSmallFont = frFontRegister("HW_EuroseCond_11.hff");
        g_hwfdCallbacksRegistered = TRUE;
    }

    g_hwfdOnSelect = onSelect;
    g_hwfdStatus[0] = '\0';

    if (extensions != NULL && extensions[0] != '\0')
    {
        snprintf(g_hwfdExtensions, sizeof(g_hwfdExtensions), "%s", extensions);
    }
    else
    {
        snprintf(g_hwfdExtensions, sizeof(g_hwfdExtensions), ".hwmap,.level");
    }

    if (startDir != NULL && startDir[0] != '\0' && hwfdDirExists(startDir))
    {
        snprintf(g_hwfdCurrentDir, sizeof(g_hwfdCurrentDir), "%s", startDir);
    }
    else
    {
        hwfdGetDefaultHomeDir(g_hwfdCurrentDir, sizeof(g_hwfdCurrentDir));
    }
    hwfdNormalizeDir(g_hwfdCurrentDir);

    hwfdScanCurrentDir();
    g_hwfdOpen = TRUE;
    feScreenStart(ghMainRegion, HWFD_SCREEN_NAME);
}

void hwFileDialogClose(void)
{
    if (!g_hwfdOpen) return;
    g_hwfdOpen = FALSE;
    g_hwfdListWindow = NULL;
    g_hwfdPathRegion = NULL;
    g_hwfdInfoRegion = NULL;
    g_hwfdOnSelect = NULL;
    feScreenDisappear(NULL, NULL);
}

bool32 hwFileDialogIsOpen(void)
{
    return g_hwfdOpen;
}
