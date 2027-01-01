#include "editorui.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "BTG.h"
#include "Campaign.h"
#include "Camera.h"
#include "CameraCommand.h"
#include "Color.h"
#include "Editor.h"
#include "EngineAPI.h"
#include "Faction.h"
#include "FEFlow.h"
#include "HWFileDialog.h"
#include "FEReg.h"
#include "File.h"
#include "font.h"
#include "FontReg.h"
#include "HorseRace.h"
#include "LevelLoad.h"
#include "MapBundle.h"
#include "LinkedList.h"
#include "main.h"
#include "mainrgn.h"
#include "Memory.h"
#include "MissionSettings.h"
#include "mouse.h"
#include "MultiplayerGame.h"
#include "prim2d.h"
#include "ScenPick.h"
#include "Sensors.h"
#include "ShipEditor.h"
#include "ShipView.h"
#include "SinglePlayer.h"
#include "texreg.h"
#include "Universe.h"
#include "UnivUpdate.h"
#include "utility.h"

#define EDUI_PANEL_W        300
#define EDUI_SIDE_W         340
#define EDUI_GOTO_BTN_W     44
#define EDUI_MAX_ROWS       48
#define EDUI_BG             colRGB(0, 0, 0)
#define EDUI_HEADER_BG      colRGB(0, 35, 79)
#define EDUI_BORDER         colRGB(0, 50, 100)
#define EDUI_TEXT           colRGB(200, 225, 255)
#define EDUI_SELECTED       colRGB(255, 200, 0)

static fonthandle edFont = 0;
static fonthandle edHeaderFont = 0;
static bool32 edStarted = FALSE;
static bool32 edSessionAllowed = FALSE;
static sdword edRowEntry[EDUI_MAX_ROWS];
static sdword edOutlinerY0 = 0;
static sdword edOutlinerVisibleRows = 0;
static bool32 edDraggingOutlinerScroll = FALSE;

static void edOutlinerScrollbarSetFromY(sdword my)
{
    sdword totalEntities = editorOutlinerEntityCount();
    sdword vis = edOutlinerVisibleRows;
    sdword trackY0 = edOutlinerY0;
    sdword trackY1 = MAIN_WindowHeight / 2 - 4;
    sdword trackH = trackY1 - trackY0;
    sdword thumbH, maxScroll, travel, relY, newScroll;

    if (vis <= 0 || totalEntities <= vis || trackH <= 0)
    {
        return;
    }
    thumbH = (trackH * vis) / totalEntities;
    if (thumbH < 16) thumbH = 16;
    maxScroll = totalEntities - vis;
    travel = trackH - thumbH;
    if (travel <= 0)
    {
        editorOutlinerSetScroll(0);
        return;
    }
    relY = my - trackY0 - (thumbH / 2);
    if (relY < 0) relY = 0;
    if (relY > travel) relY = travel;
    newScroll = (relY * maxScroll + travel / 2) / travel;
    if (newScroll < 0) newScroll = 0;
    if (newScroll > maxScroll) newScroll = maxScroll;
    editorOutlinerSetScroll(newScroll);
}
static sdword edRowHeight = 12;

typedef enum
{
    ED_MENU_NONE = 0,
    ED_MENU_MAIN,
    ED_MENU_SAVE_PROMPT,
    ED_MENU_EXPORT_HWMAP,
    ED_MENU_RENAME_MAP,
    ED_MENU_LOAD_PROMPT,
    ED_MENU_EDIT_POS,
    ED_MENU_EDIT_RUS,
    ED_MENU_EDIT_MAP_NAME,
    ED_MENU_EDIT_MAP_DESC,
    ED_MENU_EDIT_MAP_SIZE,
    ED_MENU_TEMPLATE_NAME_PROMPT,
    ED_MENU_IMPORT_TYPE_PROMPT,
    ED_MENU_IMPORT_NAME_PROMPT,
    ED_MENU_GOTO_POS,
    ED_MENU_SHIP_IMPORT_LIST,
    ED_MENU_SHIP_IMPORT,
    ED_MENU_SHIP_EXPORT,
    ED_MENU_SHIP_EDIT_STAT,
    ED_MENU_MISSION_SETTINGS,
    ED_MENU_MISSION_EDIT_FIELD,
    ED_MENU_KEYBINDINGS,
    ED_MENU_SKIRMISH,
    ED_MENU_SET_MAP_GROUP,
    ED_MENU_CONFIRM_REMOVE_MAP
} EditorMenuMode;

static EditorMenuMode edMenuMode = ED_MENU_NONE;
static EditorMenuMode edPromptReturnMode = ED_MENU_NONE;
static sdword edMenuSel = 0;
static bool32 edMenuPausedSim = FALSE;
static char edPromptBuf[ED_PATH_MAX];
static sdword edPromptCursor = 0;
static sdword edLastOutlinerClickEntry = -1;
static Uint32 edLastOutlinerClickTick = 0;

static void edPromptBegin(EditorMenuMode mode)
{
    edPromptReturnMode = (mode == ED_MENU_MISSION_EDIT_FIELD && edMenuMode == ED_MENU_MISSION_SETTINGS)
                             ? ED_MENU_MISSION_SETTINGS
                             : ED_MENU_NONE;
    edPromptCursor = (sdword)strlen(edPromptBuf);
    edMenuMode = mode;
    SDL_StartTextInput();
}
static bool32 edDraggingEntity = FALSE;
static real32 edDragPlaneZ = 0.0f;
static real32 edDragStartPos[3] = { 0.0f, 0.0f, 0.0f };
static sdword edDragStartMouseX = 0;
static sdword edDragStartMouseY = 0;
static sdword edActiveDragAxis = 0;     /* 0=XY plane, 1=X (Shift), 2=Y (Ctrl), 3=Z (Alt) */
static sdword edBottomPanelTab = 0;     /* 0=Script Debugger, 1=Resources, 2=Derelicts, 3=Ships, 4=Skybox */
static sdword edSelectedResPreset = 3;  /* default: Ast 3 */
static sdword edResPage = 0;
static bool32 edDraggingFromPalette = FALSE;
static sdword edPaletteDragPreset = -1;
static sdword edSelectedDerelict = 0;
static sdword edDerelictPage = 0;
static bool32 edDraggingDerelictFromPalette = FALSE;
static sdword edPaletteDragDerelict = -1;
static sdword edSelectedShipRace = 0;
static sdword edSelectedShipType = 0;
static sdword edShipPage = 0;
static bool32 edShipToResourceSphere = TRUE;
static bool32 edDraggingShipFromPalette = FALSE;
static sdword edPaletteDragShip = -1;

static bool32 edIsMinorFactionSelected(void)
{
    const FactionDef *fd = factionGetById((ShipRace)edSelectedShipRace);
    return (fd != NULL && !fd->playable_in_skirmish) ? TRUE : FALSE;
}

typedef struct
{
    const char *label;
    const char *objType;
    const char *layout;
    const char *distFile;
    sdword count;
    real32 radius;
    color swatch;
} EdResourcePreset;

static const EdResourcePreset kEdResourcePresets[] = {
    { "Ast 0",  "Asteroid",  "Sphere", "render:Asteroid0",  10, 3000.0f, colRGB(190, 160, 110) },
    { "Ast 1",  "Asteroid",  "Sphere", "render:Asteroid1",  10, 3000.0f, colRGB(180, 150, 100) },
    { "Ast 2",  "Asteroid",  "Sphere", "render:Asteroid2",  10, 3000.0f, colRGB(170, 140,  90) },
    { "Ast 3",  "Asteroid",  "Sphere", "render:Asteroid3",  12, 3000.0f, colRGB(210, 175, 115) },
    { "Ast 4",  "Asteroid",  "Sphere", "render:Asteroid4",  12, 3000.0f, colRGB(220, 185, 125) },
    { "Dust 0", "DustCloud", "Sphere", "render:DustCloud0",  8, 3000.0f, colRGB(130, 145, 165) },
    { "Dust 1", "DustCloud", "Sphere", "render:DustCloud1",  8, 3000.0f, colRGB(120, 135, 155) },
    { "Dust 2", "DustCloud", "Sphere", "render:DustCloud2",  8, 3000.0f, colRGB(110, 125, 145) },
    { "Dust 3", "DustCloud", "Sphere", "render:DustCloud3",  8, 3000.0f, colRGB(100, 115, 135) },
    { "Gas 0",  "GasCloud",  "Sphere", "render:GasCloud0",   6, 3000.0f, colRGB( 90, 175, 150) },
    { "Gas 1",  "GasCloud",  "Sphere", "render:GasCloud1",   6, 3000.0f, colRGB( 80, 165, 140) },
    { "Nebula", "Nebula",    "Nebula", "",                   1, 5000.0f, colRGB(175,  95, 200) }
};

#define ED_RES_PRESET_COUNT ((sdword)(sizeof(kEdResourcePresets) / sizeof(kEdResourcePresets[0])))
#define ED_RES_GRID_COLS    3
#define ED_RES_GRID_ROWS    2
#define ED_RES_PER_PAGE     (ED_RES_GRID_COLS * ED_RES_GRID_ROWS)

static sdword edGetResPageCount(void)
{
    return (ED_RES_PRESET_COUNT + ED_RES_PER_PAGE - 1) / ED_RES_PER_PAGE;
}

static sdword edGetDerelictCount(void)
{
    sdword i, count = 0;
    bool32 skirmish = editorIsSkirmishMode();
    for (i = 0; i < (sdword)NUM_DERELICTTYPES; i++)
    {
        const char *name = DerelictTypeToStr((DerelictType)i);
        if (name == NULL) continue;
        if (skirmish && !editorIsDerelictAllowedInSkirmish(name)) continue;
        count++;
    }
    return count;
}

static const char *edGetDerelictNameAt(sdword slotIdx)
{
    sdword i, seen = 0;
    bool32 skirmish = editorIsSkirmishMode();
    if (slotIdx < 0) return NULL;
    for (i = 0; i < (sdword)NUM_DERELICTTYPES; i++)
    {
        const char *name = DerelictTypeToStr((DerelictType)i);
        if (name == NULL) continue;
        if (skirmish && !editorIsDerelictAllowedInSkirmish(name)) continue;
        if (seen == slotIdx) return name;
        seen++;
    }
    return NULL;
}

static void edGetInspectorRect(sdword w, sdword h, sdword *x0, sdword *y0, sdword *x1, sdword *y1)
{
    (void)w;
    (void)h;
    if (x0) *x0 = 4;
    if (y0) *y0 = 4;
    if (x1) *x1 = EDUI_SIDE_W;
    if (y1) *y1 = 4 + 15 * edRowHeight;
}

static void edGetOutlinerRect(sdword w, sdword h, sdword *x0, sdword *y0, sdword *x1, sdword *y1)
{
    if (x0) *x0 = w - EDUI_SIDE_W;
    if (y0) *y0 = 4;
    if (x1) *x1 = w - 4;
    if (y1) *y1 = h / 2;
}

static void edGetCampaignPanelRect(sdword w, sdword h, sdword *x0, sdword *y0, sdword *x1, sdword *y1)
{
    if (x0) *x0 = w - EDUI_SIDE_W;
    if (y0) *y0 = h / 2 + 4;
    if (x1) *x1 = w - 4;
    if (y1) *y1 = h - 32;
}

static void edGetOutlinerGotoRect(sdword ox1, sdword rowY, bool32 hasScrollbar, rectangle *outRect)
{
    sdword bx1 = hasScrollbar ? (ox1 - 18) : (ox1 - 6);
    outRect->x0 = bx1 - EDUI_GOTO_BTN_W;
    outRect->x1 = bx1;
    outRect->y0 = rowY;
    outRect->y1 = rowY + edRowHeight - 2;
}

static sdword edGetShipCount(void)
{
    sdword i, total = shipRegistryGetCount(), count = 0;
    ShipRace race = (ShipRace)edSelectedShipRace;
    for (i = 0; i < total; i++)
    {
        if (factionCanUseShip(race, (ShipType)i))
        {
            count++;
        }
    }
    return count;
}

static ShipType edGetShipTypeAt(sdword slotIdx)
{
    sdword i, total = shipRegistryGetCount(), seen = 0;
    ShipRace race = (ShipRace)edSelectedShipRace;
    if (slotIdx < 0) return (ShipType)-1;
    for (i = 0; i < total; i++)
    {
        if (factionCanUseShip(race, (ShipType)i))
        {
            if (seen == slotIdx) return (ShipType)i;
            seen++;
        }
    }
    return (ShipType)-1;
}

static sdword edGetShipPageCount(void)
{
    sdword cnt = edGetShipCount();
    return (cnt > 0) ? ((cnt + ED_RES_PER_PAGE - 1) / ED_RES_PER_PAGE) : 1;
}

static void edGetBottomPanelRect(sdword *outX0, sdword *outY0, sdword *outX1, sdword *outY1)
{
    if (outX0) *outX0 = 4;
    if (outY0) *outY0 = MAIN_WindowHeight - 12 * edRowHeight;
    if (outX1) *outX1 = EDUI_PANEL_W + 100;
    if (outY1) *outY1 = MAIN_WindowHeight - 4;
}

static void edGetShipResourceSphereBtnRect(rectangle *outRect)
{
    sdword px0, py0, px1, py1;
    sdword by0, by1;
    edGetBottomPanelRect(&px0, &py0, &px1, &py1);
    by1 = py1 - 4;
    by0 = by1 - edRowHeight - 2;
    outRect->x0 = px0 + 6;
    outRect->y0 = by0;
    outRect->x1 = px0 + 178;
    outRect->y1 = by1;
}

static void edGetShipRaceSelectorRects(rectangle *outPrev, rectangle *outNext, rectangle *outLabel)
{
    sdword px0, py0, px1, py1;
    sdword ry0, ry1;
    edGetBottomPanelRect(&px0, &py0, &px1, &py1);
    ry0 = py0 + edRowHeight + 4;
    ry1 = ry0 + edRowHeight;
    if (outPrev)
    {
        outPrev->x0 = px0 + 6;
        outPrev->y0 = ry0;
        outPrev->x1 = px0 + 30;
        outPrev->y1 = ry1;
    }
    if (outNext)
    {
        outNext->x0 = px1 - 30;
        outNext->y0 = ry0;
        outNext->x1 = px1 - 6;
        outNext->y1 = ry1;
    }
    if (outLabel)
    {
        outLabel->x0 = px0 + 34;
        outLabel->y0 = ry0;
        outLabel->x1 = px1 - 34;
        outLabel->y1 = ry1;
    }
}

static void edGetShipTileRect(sdword slot, rectangle *outRect)
{
    sdword px0, py0, px1, py1;
    sdword col = slot % ED_RES_GRID_COLS;
    sdword row = slot / ED_RES_GRID_COLS;
    sdword areaY0, areaY1, cellW, cellH;
    edGetBottomPanelRect(&px0, &py0, &px1, &py1);
    areaY0 = py0 + 2 * edRowHeight + 8;
    areaY1 = py1 - edRowHeight - 10;
    cellW = ((px1 - px0) - 12 - (ED_RES_GRID_COLS - 1) * 6) / ED_RES_GRID_COLS;
    cellH = ((areaY1 - areaY0) - (ED_RES_GRID_ROWS - 1) * 4) / ED_RES_GRID_ROWS;
    if (cellH < 18) cellH = 18;
    outRect->x0 = px0 + 6 + col * (cellW + 6);
    outRect->y0 = areaY0 + row * (cellH + 4);
    outRect->x1 = outRect->x0 + cellW;
    outRect->y1 = outRect->y0 + cellH;
}

static sdword edGetDerelictPageCount(void)
{
    sdword cnt = edGetDerelictCount();
    return (cnt > 0) ? ((cnt + ED_RES_PER_PAGE - 1) / ED_RES_PER_PAGE) : 1;
}

typedef struct
{
    rectangle winPrev, winVal, winNext;
    rectangle lossPrev, lossVal, lossNext;
    rectangle starsBtn, musicPrev, musicVal, musicNext;
    rectangle introBtn, outroBtn, nisBtn, nextMsnBtn;
    rectangle fullSettingsBtn;
} EdScriptMissionRects;

static void edGetScriptMissionCtrlRects(EdScriptMissionRects *r)
{
    sdword px0, py0, px1, py1, w, rowH, y;
    edGetBottomPanelRect(&px0, &py0, &px1, &py1);
    w = (px1 - px0) - 12;
    rowH = edRowHeight + 2;
    y = py0 + edRowHeight + 6;

    /* Row 0: Win condition (< [value] >) */
    r->winPrev = (rectangle){ px0 + 6, y, px0 + 30, y + rowH };
    r->winNext = (rectangle){ px1 - 30, y, px1 - 6, y + rowH };
    r->winVal  = (rectangle){ px0 + 34, y, px1 - 34, y + rowH };
    y += rowH + 3;

    /* Row 1: Loss condition (< [value] >) */
    r->lossPrev = (rectangle){ px0 + 6, y, px0 + 30, y + rowH };
    r->lossNext = (rectangle){ px1 - 30, y, px1 - 6, y + rowH };
    r->lossVal  = (rectangle){ px0 + 34, y, px1 - 34, y + rowH };
    y += rowH + 3;

    /* Row 2: Stars toggle + Music track -/+ */
    r->starsBtn  = (rectangle){ px0 + 6, y, px0 + 6 + w / 2 - 4, y + rowH };
    r->musicPrev = (rectangle){ px0 + 6 + w / 2 + 2, y, px0 + 6 + w / 2 + 26, y + rowH };
    r->musicNext = (rectangle){ px1 - 30, y, px1 - 6, y + rowH };
    r->musicVal  = (rectangle){ r->musicPrev.x1 + 3, y, r->musicNext.x0 - 3, y + rowH };
    y += rowH + 3;

    /* Row 3: Editable media/flow buttons (Intro Vid, Outro Vid, NIS, Next Msn) */
    {
        sdword bw4 = (w - 9) / 4;
        r->introBtn   = (rectangle){ px0 + 6, y, px0 + 6 + bw4, y + rowH };
        r->outroBtn   = (rectangle){ r->introBtn.x1 + 3, y, r->introBtn.x1 + 3 + bw4, y + rowH };
        r->nisBtn     = (rectangle){ r->outroBtn.x1 + 3, y, r->outroBtn.x1 + 3 + bw4, y + rowH };
        r->nextMsnBtn = (rectangle){ r->nisBtn.x1 + 3, y, px1 - 6, y + rowH };
    }
    y += rowH + 4;

    /* Row 4: Full Mission Settings [F8] button */
    r->fullSettingsBtn = (rectangle){ px0 + 6, y, px0 + 186, y + rowH + 2 };
}

typedef struct
{
    rectangle grpPrev, grpLbl, grpNext;
    rectangle setGrpBtn, delBtn;
} EdSkirmishToolbarRects;

static void edGetSkirmishToolbarRects(sdword cx0, sdword cy0, sdword cx1, EdSkirmishToolbarRects *r)
{
    sdword ty0 = cy0 + edRowHeight + 5;
    sdword ty1 = ty0 + edRowHeight + 2;
    r->grpPrev   = (rectangle){ cx0 + 4, ty0, cx0 + 24, ty1 };
    r->grpLbl    = (rectangle){ cx0 + 26, ty0, cx0 + 168, ty1 };
    r->grpNext   = (rectangle){ cx0 + 170, ty0, cx0 + 190, ty1 };
    r->setGrpBtn = (rectangle){ cx0 + 194, ty0, cx0 + 266, ty1 };
    r->delBtn    = (rectangle){ cx0 + 270, ty0, cx1 - 4, ty1 };
}

static bool32 edRectContains(rectangle r, sdword mx, sdword my)
{
    return (mx >= r.x0 && mx <= r.x1 && my >= r.y0 && my <= r.y1) ? TRUE : FALSE;
}

static void edGetResPagerRects(rectangle *outPrev, rectangle *outNext)
{
    sdword px0, py0, px1, py1;
    sdword by0, by1;
    edGetBottomPanelRect(&px0, &py0, &px1, &py1);
    by1 = py1 - 4;
    by0 = by1 - edRowHeight;
    outPrev->x0 = px1 - 84;
    outPrev->y0 = by0;
    outPrev->x1 = px1 - 58;
    outPrev->y1 = by1;
    outNext->x0 = px1 - 30;
    outNext->y0 = by0;
    outNext->x1 = px1 - 4;
    outNext->y1 = by1;
}

static void edGetResTileRect(sdword slotIdx, rectangle *outRect)
{
    sdword px0, py0, px1, py1;
    sdword gx0, gy0, gw, gh, gap, tw, th, col, row;
    edGetBottomPanelRect(&px0, &py0, &px1, &py1);
    gx0 = px0 + 6;
    gy0 = py0 + edRowHeight + 6;
    gap = 6;
    gw = (px1 - px0) - 12;
    gh = (py1 - gy0) - edRowHeight - 10;
    tw = (gw - gap * (ED_RES_GRID_COLS - 1)) / ED_RES_GRID_COLS;
    th = (gh - gap * (ED_RES_GRID_ROWS - 1)) / ED_RES_GRID_ROWS;
    col = slotIdx % ED_RES_GRID_COLS;
    row = slotIdx / ED_RES_GRID_COLS;
    outRect->x0 = gx0 + col * (tw + gap);
    outRect->y0 = gy0 + row * (th + gap);
    outRect->x1 = outRect->x0 + tw;
    outRect->y1 = outRect->y0 + th;
}

static sdword edGetDragAxisFromMod(SDL_Keymod mod)
{
    if (mod & KMOD_SHIFT) return 1;     /* X-axis */
    if (mod & KMOD_CTRL)  return 2;     /* Y-axis */
    if (mod & KMOD_ALT)   return 3;     /* Z-axis */
    return 0;                           /* free XY plane */
}

static sdword edInspectorPosRow = -1;
static sdword edInspectorRUsRow = -1;
static sdword edInspectorDocRow = -1;
static bool32 edShowFullDocPath = FALSE;
static sdword edInspectorMapNameRow = -1;
static sdword edInspectorMapDescRow = -1;
static sdword edInspectorMapSizeRow = -1;
static sdword edInspectorBoundsRow = -1;
static char edLastAppliedSkybox[96] = "";
static sdword edPlacedResourceIdx = -1;
static sdword edSkirmishRowMap[EDUI_MAX_ROWS];
static sdword edSkirmishVisibleRows = 16;
static sdword edSkirmishSel = 0;
static sdword edSkirmishScroll = 0;
static sdword seGunRowMap[EDUI_MAX_ROWS];
static sdword seTechRowMap[EDUI_MAX_ROWS];
static sdword seGunY0 = 0;
static sdword seTechY0 = 0;
static sdword seImportFaction = 0;      /* 0 = Kushan (R1), 1 = Taiidan (R2) */
static sdword seImportSel = 0;
static sdword seImportScroll = 0;
static sdword msEditFieldIdx = -1;
static sdword msMetaY0 = 0;
static sdword msWaveY0 = 0;
static sdword seEditStatRow = -1;
static sdword seInspectorY0 = 0;
static Ship *sePreviewShip = NULL;
static real32 sePreviewOrigin[3] = { 50000.0f, 0.0f, 0.0f };
static bool32 seDraggingGun = FALSE;
static real32 seDragGunPlaneZ = 0.0f;
static real32 seViewZoom = 1.25f;

static void edMenuClose(void);
static void edReloadLiveMission(void);
static bool32 edMenuIsTextPrompt(EditorMenuMode mode);
static void edSyncLiveCamera(EditorState *ed);
extern void utyMapEditorStart(char *name, featom *atom);

static void seClearPreviewShip(void)
{
    if (sePreviewShip != NULL && gameIsRunning)
    {
        Node *n;
        bool32 alive = FALSE;
        for (n = universe.ShipList.head; n != NULL; n = n->next)
        {
            if ((Ship *)listGetStructOfNode(n) == sePreviewShip)
            {
                alive = TRUE;
                break;
            }
        }
        if (alive)
        {
            univReallyDeleteThisShipRightNow(sePreviewShip);
        }
    }
    sePreviewShip = NULL;
    edLastAppliedSkybox[0] = '\0';
}

static void seEnsurePlaceholderLevelFile(void)
{
    const char *home = getenv("HOME");
    char path[SE_PATH_MAX];
    FILE *fp;
    if (home != NULL && home[0] != '\0')
    {
        snprintf(path, sizeof(path), "%s/homeworld-maps/_ship_preview.level", home);
    }
    else
    {
        snprintf(path, sizeof(path), "homeworld-maps/_ship_preview.level");
    }
    fp = fopen(path, "rb");
    if (fp != NULL)
    {
        fclose(fp);
        return;
    }
    fp = fopen(path, "wb");
    if (fp == NULL)
    {
        return;
    }
    fprintf(fp,
            "; Ship Editor placeholder showcase map\n"
            "[Ship Editor Preview]\n"
            "MissionSphere -1,?,PreviewSphere,50000.0,0.0,0.0,5000.0,0.0\n"
            "Lighting ez01\n"
            "Background ez01,180,0\n"
            "smDepthCueRadius 50000\n"
            "smDepthCueStartRadius 20000\n"
            "smCircleBorder 90000\n"
            "smZoomMax 250000\n"
            "smZoomMin 30\n"
            "smInitialDistance 400\n"
            "smUniverseSizeX 80000\n"
            "smUniverseSizeY 80000\n"
            "smUniverseSizeZ 80000\n"
            "SongNumber -1\n");
    fclose(fp);
}

static void seFocusCameraOnPreview(void)
{
    EditorState *ed = editorGet();
    real32 radius = 80.0f;
    if (sePreviewShip != NULL && sePreviewShip->staticinfo != NULL)
    {
        radius = sePreviewShip->staticinfo->common.staticCollInfo.collspheresize;
        if (radius < 15.0f) radius = 15.0f;
    }
    ed->camTarget[0] = sePreviewOrigin[0];
    ed->camTarget[1] = sePreviewOrigin[1];
    ed->camTarget[2] = sePreviewOrigin[2];
    ed->camYaw = 0.6f;
    ed->camPitch = 0.35f;
    ed->camDist = radius * 3.4f;
    if (ed->camDist < 60.0f) ed->camDist = 60.0f;
    edSyncLiveCamera(ed);
}

static void seSpawnPreviewShip(void)
{
    ShipEditorState *se = shipEditorGet();
    ShipType st;
    ShipRace sr;
    ShipStaticInfo *sinfo;
    vector pos;

    if (!gameIsRunning || !se->hasDoc)
    {
        return;
    }
    seEnsurePlaceholderLevelFile();
    seClearPreviewShip();

    st = StrToShipType(se->sourceShip);
    sr = StrToShipRace(se->sourceRace);
    if (st == (ShipType)-1)
    {
        return;
    }
    if (sr == (ShipRace)-1)
    {
        sr = R1;
    }
    sinfo = GetShipStaticInfo(st, sr);
    if (sinfo == NULL)
    {
        return;
    }
    if (!bitTest(sinfo->common.infoFlags, IF_InfoLoaded))
    {
        bitSet(sinfo->common.infoFlags, IF_InfoNeeded);
        InitStatShipInfo(sinfo, st, sr);
        bitSet(sinfo->common.infoFlags, IF_InfoLoaded);
        trRegistryRefresh();
    }
    pos.x = sePreviewOrigin[0];
    pos.y = sePreviewOrigin[1];
    pos.z = sePreviewOrigin[2];
    sePreviewShip = univAddShip(st, sr, &pos, &universe.players[0], 0);
    if (sePreviewShip != NULL)
    {
        sePreviewShip->header.flags |= SOF_DontApplyPhysics | SOF_Selectable;
        univAddObjToRenderList((SpaceObj *)sePreviewShip);
        universe.dontUpdateRenderList = FALSE;
        seFocusCameraOnPreview();
        snprintf(se->status, sizeof(se->status),
                 "Previewing %s/%s (%d guns) - RMB orbit, Wheel zoom, LMB select/drag guns",
                 se->sourceRace, se->sourceShip, (int)se->doc.gunCount);
    }
}

static void seGunWorldPos(const ShipEditorState *se, sdword gunIdx, real32 outWorld[3])
{
    real32 ox = shipDocGetGunFieldFloat(&se->doc, gunIdx, "OffsetX", 0.0f);
    real32 oy = shipDocGetGunFieldFloat(&se->doc, gunIdx, "OffsetY", 0.0f);
    real32 oz = shipDocGetGunFieldFloat(&se->doc, gunIdx, "OffsetZ", 0.0f);
    outWorld[0] = sePreviewOrigin[0] + ox;
    outWorld[1] = sePreviewOrigin[1] + oy;
    outWorld[2] = sePreviewOrigin[2] + oz;
    if (sePreviewShip != NULL)
    {
        vector local = { ox, oy, oz };
        vector rotated;
        matMultiplyMatByVec(&rotated, &sePreviewShip->rotatable.rotinfo.coordsys, &local);
        outWorld[0] = sePreviewShip->obj.posinfo.position.x + rotated.x;
        outWorld[1] = sePreviewShip->obj.posinfo.position.y + rotated.y;
        outWorld[2] = sePreviewShip->obj.posinfo.position.z + rotated.z;
    }
}

static sdword sePickGunAt(const EditorState *ed, const ShipEditorState *se, sdword mx, sdword my, sdword w, sdword h)
{
    sdword i, best = -1;
    real32 bestD2 = 16.0f * 16.0f;
    for (i = 0; i < se->doc.gunCount; i++)
    {
        real32 wp[3], sp[2];
        seGunWorldPos(se, i, wp);
        if (editorProject(ed, wp, w, h, sp))
        {
            real32 dx = sp[0] - (real32)mx;
            real32 dy = sp[1] - (real32)my;
            real32 d2 = dx * dx + dy * dy;
            if (d2 < bestD2)
            {
                bestD2 = d2;
                best = i;
            }
        }
    }
    return best;
}

static void seDrawPreviewOverlay(const EditorState *ed, const ShipEditorState *se, sdword w, sdword h)
{
    sdword i;
    real32 s0[2], s1[2], axis[3];
    static const color axisColor[3] = { colRGB(220, 60, 60), colRGB(60, 220, 60), colRGB(70, 110, 240) };
    real32 axisLen = (ed->camDist * 0.16f > 20.0f) ? (ed->camDist * 0.16f) : 20.0f;

    /* Draw world axes through the preview ship origin */
    for (i = 0; i < 3; i++)
    {
        axis[0] = sePreviewOrigin[0];
        axis[1] = sePreviewOrigin[1];
        axis[2] = sePreviewOrigin[2];
        axis[i] += axisLen;
        if (editorProject(ed, sePreviewOrigin, w, h, s0) && editorProject(ed, axis, w, h, s1))
        {
            primLine2((sdword)s0[0], (sdword)s0[1], (sdword)s1[0], (sdword)s1[1], axisColor[i]);
        }
    }

    if (!se->hasDoc)
    {
        return;
    }

    /* Draw every gun/turret hardpoint directly over the 3D ship */
    for (i = 0; i < se->doc.gunCount; i++)
    {
        real32 wp[3], sp[2];
        seGunWorldPos(se, i, wp);
        if (!editorProject(ed, wp, w, h, sp))
        {
            continue;
        }
        if (i == se->selectedGun)
        {
            sdword k;
            real32 gLen = (ed->camDist * 0.06f > 8.0f) ? (ed->camDist * 0.06f) : 8.0f;
            for (k = 0; k < 3; k++)
            {
                real32 tip[3], st[2];
                tip[0] = wp[0]; tip[1] = wp[1]; tip[2] = wp[2];
                tip[k] += gLen;
                if (editorProject(ed, tip, w, h, st))
                {
                    primLine2((sdword)sp[0], (sdword)sp[1], (sdword)st[0], (sdword)st[1], axisColor[k]);
                }
            }
            primCircleSolid2((sdword)sp[0], (sdword)sp[1], 6, 10, EDUI_SELECTED);
            fontPrintf((sdword)sp[0] + 8, (sdword)sp[1] - 6, EDUI_SELECTED, "G%d", (int)i);
        }
        else
        {
            primCircleSolid2((sdword)sp[0], (sdword)sp[1], 4, 8, colRGB(255, 110, 80));
            fontPrintf((sdword)sp[0] + 6, (sdword)sp[1] - 5, colRGB(255, 180, 140), "G%d", (int)i);
        }
    }
}

static void seBuildDefaultExportPath(char *out, size_t outMax)
{
    const char *home = getenv("HOME");
    ShipEditorState *se = shipEditorGet();
    const char *name = (se->sourceShip[0] != '\0') ? se->sourceShip : "custom_ship";
    if (home != NULL && home[0] != '\0')
    {
        snprintf(out, outMax, "%s/homeworld-maps/%s.shp", home, name);
    }
    else
    {
        snprintf(out, outMax, "homeworld-maps/%s.shp", name);
    }
}

static bool32 seTryLoadBigShip(const char *race, const char *ship, const char *candidatePath)
{
    void *mem = NULL;
    sdword len;
    if (candidatePath == NULL || !fileExists((char *)candidatePath, 0))
    {
        return FALSE;
    }
    len = fileLoadAlloc((char *)candidatePath, &mem, NonVolatile);
    if (len > 0 && mem != NULL)
    {
        bool32 ok = shipEditorImportFromBuffer(race, ship, candidatePath, (const char *)mem, (size_t)len);
        memFree(mem);
        return ok;
    }
    if (mem != NULL)
    {
        memFree(mem);
    }
    return FALSE;
}

static void seImportShipByQuery(const char *query)
{
    char norm[SE_PATH_MAX];
    char bigPath[SE_PATH_MAX];
    char race[32] = "r1";
    char ship[64] = "CustomShip";
    const char *slash;

    if (query == NULL || query[0] == '\0')
    {
        return;
    }
    /* 1. Try direct filesystem path first */
    if (shipEditorImportFromFile(query))
    {
        return;
    }
    /* 2. Build game/BIG path (e.g. "r1/ioncannonfrigate" -> "r1/ioncannonfrigate.shp") */
    snprintf(norm, sizeof(norm), "%s", query);
    slash = strrchr(norm, '/');
    if (slash == NULL) slash = strrchr(norm, '\\');
    if (slash != NULL && slash > norm)
    {
        size_t rlen = (size_t)(slash - norm);
        if (rlen >= sizeof(race)) rlen = sizeof(race) - 1;
        memcpy(race, norm, rlen);
        race[rlen] = '\0';
        snprintf(ship, sizeof(ship), "%s", slash + 1);
    }
    else
    {
        snprintf(ship, sizeof(ship), "%s", norm);
    }
    {
        char *dot = strrchr(ship, '.');
        if (dot != NULL) *dot = '\0';
    }
    /* 3. Safely check fileExists() BEFORE fileLoadAlloc() so missing files never dbgFatal */
    snprintf(bigPath, sizeof(bigPath), "%s\\%s.shp", race, ship);
    if (seTryLoadBigShip(race, ship, bigPath)) return;
    snprintf(bigPath, sizeof(bigPath), "%s/%s.shp", race, ship);
    if (seTryLoadBigShip(race, ship, bigPath)) return;
    snprintf(bigPath, sizeof(bigPath), "%s\\%s\\%s.shp", race, ship, ship);
    if (seTryLoadBigShip(race, ship, bigPath)) return;
    snprintf(bigPath, sizeof(bigPath), "%s/%s/%s.shp", race, ship, ship);
    if (seTryLoadBigShip(race, ship, bigPath)) return;

    snprintf(shipEditorGet()->status, sizeof(shipEditorGet()->status),
             "Import failed: %s not found on disk or in BIG", query);
}

static void seOpenImportListMenu(void)
{
    sdword cnt = shipEditorGetFactionShipCount(seImportFaction);
    if (seImportSel < 0 || seImportSel >= cnt) seImportSel = 0;
    seImportScroll = 0;
    edMenuMode = ED_MENU_SHIP_IMPORT_LIST;
}

static void seImportFromCatalog(sdword factionIdx, sdword shipIdx)
{
    const char *race = shipEditorGetFactionSlug(factionIdx);
    const char *ship = shipEditorGetFactionShipName(factionIdx, shipIdx);
    char query[SE_PATH_MAX];
    if (ship == NULL || ship[0] == '\0') return;
    snprintf(query, sizeof(query), "%s/%s", race, ship);
    seImportShipByQuery(query);
    seSpawnPreviewShip();
}

static void edLiveClearEntity(sdword entryIdx)
{
    if (!gameIsRunning) return;
    levelClearLiveEntityTag(entryIdx);
}

static void edLiveSpawnResource(sdword entryIdx, const LevelResourceInfo *ri)
{
    if (!gameIsRunning || ri == NULL) return;
    levelSpawnResourceLive(entryIdx, ri->objType, ri->position, ri->layout, ri->distFile,
                           ri->count, ri->radius, ri->resourceValue);
}

static void edLiveSpawnShip(sdword entryIdx, const LevelShipInfo *si)
{
    if (!gameIsRunning || si == NULL) return;
    levelSpawnShipLive(entryIdx, si->race, si->shipType, si->position, si->rotation, si->count);
}

static void edLiveSpawnDerelict(sdword entryIdx, const LevelDerelictInfo *di)
{
    if (!gameIsRunning || di == NULL) return;
    levelSpawnDerelictLive(entryIdx, di->derelictType, di->position, di->roty, di->rotz, di->scale);
}

static void edResyncHazardZonesFromDoc(const LevelDoc *doc)
{
    sdword i;
    if (!gameIsRunning || doc == NULL) return;
    hazardZonesReset();
    for (i = 0; i < doc->count; i++)
    {
        const LevelEntry *e = levelDocGetEntry(doc, i);
        LevelHazardInfo hi;
        if (e != NULL && !e->deleted && e->kind == LD_HAZARD && levelDocGetHazard(doc, i, &hi))
        {
            vector pos;
            pos.x = hi.position[0];
            pos.y = hi.position[1];
            pos.z = hi.position[2];
            hazardZoneAdd(hi.label, &pos, hi.radius, hi.dps, hi.interval, hi.shieldedByDust);
        }
    }
}

static void edEnsureLiveOpsRegistered(void)
{
    static bool32 registered = FALSE;
    if (!registered)
    {
        EditorLiveOps ops;
        ops.clearEntity = edLiveClearEntity;
        ops.spawnResource = edLiveSpawnResource;
        ops.spawnShip = edLiveSpawnShip;
        ops.spawnDerelict = edLiveSpawnDerelict;
        ops.resyncHazards = edResyncHazardZonesFromDoc;
        editorSetLiveOps(&ops);
        registered = TRUE;
    }
}

static void edSyncSelectedEntityLive(void)
{
    EditorState *ed = editorGet();
    if (!gameIsRunning || ed->selected < 0)
    {
        return;
    }
    edEnsureLiveOpsRegistered();
    editorSyncEntityLive(ed->selected);
}

static sdword edPendingTemplateIdx = -1;
static sdword edLastTemplateIdx = -1;
static char edPendingImportPath[ED_PATH_MAX] = "";

static void edBeginTemplateNamePrompt(sdword templateIdx)
{
    if (templateIdx < 0 || templateIdx >= editorGetSkirmishMapCount())
    {
        return;
    }
    edPendingTemplateIdx = templateIdx;
    edPromptBuf[0] = '\0';
    edPromptBegin(ED_MENU_TEMPLATE_NAME_PROMPT);
}

static void edStartSkirmishImportWithCheck(const char *path)
{
    EditorState *ed = editorGet();
    const char *mpRoot = filePathPrepend("MultiPlayer", FF_HomeworldDataPath);
    char candidate[MAP_BUNDLE_NAME_MAX];
    char err[160];
    editorExtractSkirmishNameFromPath(path, candidate, sizeof(candidate));
    if (!editorValidateSkirmishName(candidate, err, sizeof(err)))
    {
        snprintf(edPendingImportPath, sizeof(edPendingImportPath), "%s", path);
        snprintf(edPromptBuf, sizeof(edPromptBuf), "%s", candidate);
        snprintf(ed->status, sizeof(ed->status), "%s", err);
        edPromptBegin(ED_MENU_IMPORT_NAME_PROMPT);
        return;
    }
    if (editorImportMapAs(path, mpRoot, ED_MAP_TYPE_SKIRMISH, NULL))
    {
        edLastTemplateIdx = -1;
        if (gameIsRunning) edReloadLiveMission();
    }
    edMenuClose();
}

static bool32 edMenuIsTextPrompt(EditorMenuMode mode)
{
    return (mode == ED_MENU_SAVE_PROMPT || mode == ED_MENU_EXPORT_HWMAP ||
            mode == ED_MENU_RENAME_MAP || mode == ED_MENU_LOAD_PROMPT ||
            mode == ED_MENU_EDIT_POS || mode == ED_MENU_EDIT_RUS ||
            mode == ED_MENU_EDIT_MAP_NAME || mode == ED_MENU_EDIT_MAP_DESC ||
            mode == ED_MENU_EDIT_MAP_SIZE ||
            mode == ED_MENU_TEMPLATE_NAME_PROMPT ||
            mode == ED_MENU_IMPORT_NAME_PROMPT ||
            mode == ED_MENU_GOTO_POS || mode == ED_MENU_SHIP_IMPORT ||
            mode == ED_MENU_SHIP_EXPORT || mode == ED_MENU_MISSION_EDIT_FIELD ||
            mode == ED_MENU_SHIP_EDIT_STAT || mode == ED_MENU_SET_MAP_GROUP) ? TRUE : FALSE;
}

static void edJumpCameraTo(EditorState *ed, real32 x, real32 y, real32 z)
{
    if (ed == NULL)
    {
        return;
    }
    ed->camTarget[0] = x;
    ed->camTarget[1] = y;
    ed->camTarget[2] = z;
    if (gameIsRunning)
    {
        Camera *cam = &universe.mainCameraCommand.actualcamera;
        if (smSensorsActive)
        {
            smSensorsClose(NULL, NULL);
        }
        universe.dontUpdateRenderList = FALSE;
        cam->lookatpoint.x = x;
        cam->lookatpoint.y = y;
        cam->lookatpoint.z = z;
        cam->oldlookatpoint = cam->lookatpoint;
        cameraSetEyePosition(cam);
        if (universe.mainCameraCommand.currentCameraStack != NULL)
        {
            universe.mainCameraCommand.currentCameraStack->focus.numShips = 0;
            universe.mainCameraCommand.currentCameraStack->remembercam = *cam;
        }
        univUpdateRenderList();
    }
    snprintf(ed->status, sizeof(ed->status), "Camera at %.0f, %.0f, %.0f", (double)x, (double)y, (double)z);
}

static void edPreviewSkybox(const char *name, real32 theta, real32 phi)
{
    char fullPath[ED_PATH_MAX];
    const char *skyName = (name != NULL && name[0] != '\0') ? name : "default";
    if (!gameIsRunning)
    {
        return;
    }
    btgSetTheta(theta);
    btgSetPhi(phi);
#ifdef _WIN32
    snprintf(fullPath, sizeof(fullPath), "BTG\\%s.btg", skyName);
#else
    snprintf(fullPath, sizeof(fullPath), "BTG/%s.btg", skyName);
#endif
    if (fileExists(fullPath, 0))
    {
        btgLoad(fullPath);
    }
    else
    {
#ifdef _WIN32
        btgLoad("BTG\\default.btg");
#else
        btgLoad("BTG/default.btg");
#endif
    }
    snprintf(edLastAppliedSkybox, sizeof(edLastAppliedSkybox), "%s,%g,%g",
             skyName, (double)theta, (double)phi);
}

static void edApplyLiveSkybox(const EditorState *ed, bool32 force)
{
    char name[64];
    char key[96];
    real32 theta = 0.0f, phi = 0.0f;
    if (!gameIsRunning || ed == NULL || !ed->hasDoc)
    {
        return;
    }
    editorGetMapBackground(name, sizeof(name), &theta, &phi);
    snprintf(key, sizeof(key), "%s,%g,%g", name, (double)theta, (double)phi);
    if (!force && strcmp(key, edLastAppliedSkybox) == 0)
    {
        return;
    }
    edPreviewSkybox(name, theta, phi);
}

static void edGetSkyboxTileRect(sdword index, rectangle *outRect)
{
    sdword px0, py0, px1, py1;
    sdword cols = 4;
    sdword rows = 4;
    sdword col = index % cols;
    sdword row = index / cols;
    sdword areaY0, areaY1, cellW, cellH;
    edGetBottomPanelRect(&px0, &py0, &px1, &py1);
    areaY0 = py0 + edRowHeight + 8;
    areaY1 = py1 - edRowHeight - 10;
    cellW = ((px1 - px0) - 12 - (cols - 1) * 6) / cols;
    cellH = ((areaY1 - areaY0) - (rows - 1) * 4) / rows;
    if (cellH < 18) cellH = 18;
    outRect->x0 = px0 + 6 + col * (cellW + 6);
    outRect->y0 = areaY0 + row * (cellH + 4);
    outRect->x1 = outRect->x0 + cellW;
    outRect->y1 = outRect->y0 + cellH;
}

static void edGetSkyboxAngleRects(rectangle *outThetaPrev, rectangle *outThetaLbl, rectangle *outThetaNext,
                                  rectangle *outPhiPrev, rectangle *outPhiLbl, rectangle *outPhiNext)
{
    sdword px0, py0, px1, py1;
    sdword by0, by1, halfW, x;
    edGetBottomPanelRect(&px0, &py0, &px1, &py1);
    by1 = py1 - 4;
    by0 = by1 - edRowHeight - 2;
    halfW = ((px1 - px0) - 18) / 2;
    x = px0 + 6;
    *outThetaPrev = (rectangle){ x, by0, x + 22, by1 };
    *outThetaNext = (rectangle){ x + halfW - 22, by0, x + halfW, by1 };
    *outThetaLbl  = (rectangle){ x + 24, by0, x + halfW - 24, by1 };
    x = px0 + 6 + halfW + 6;
    *outPhiPrev = (rectangle){ x, by0, x + 22, by1 };
    *outPhiNext = (rectangle){ x + halfW - 22, by0, x + halfW, by1 };
    *outPhiLbl  = (rectangle){ x + 24, by0, x + halfW - 24, by1 };
}

static real32 edWrapAngleDeg(real32 deg)
{
    while (deg < 0.0f) deg += 360.0f;
    while (deg >= 360.0f) deg -= 360.0f;
    return deg;
}

static void edSyncLiveMapSize(const EditorState *ed)
{
    real32 sx, sy, sz;
    if (ed == NULL || !ed->hasDoc)
    {
        return;
    }
    editorGetMapSize(&sx, &sy, &sz);
    smUniverseSizeX = sx;
    smUniverseSizeY = sy;
    smUniverseSizeZ = sz;
    smZoomMax = levelDocGetPropFloat(&ed->doc, "smZoomMax", smZoomMax);
}

static void edOpenGotoPrompt(EditorState *ed)
{
    if (ed == NULL)
    {
        return;
    }
    snprintf(edPromptBuf, sizeof(edPromptBuf), "%.0f, %.0f, %.0f",
             (double)ed->camTarget[0], (double)ed->camTarget[1], (double)ed->camTarget[2]);
    edPromptBegin(ED_MENU_GOTO_POS);
}

static void edMenuClose(void)
{
    EditorState *ed = editorGet();
    if (edMenuIsTextPrompt(edMenuMode))
    {
        SDL_StopTextInput();
    }
    edMenuMode = ED_MENU_NONE;
    if (edMenuPausedSim)
    {
        edMenuPausedSim = FALSE;
        if (ed != NULL && (!editorIsActive() || ed->playtesting))
        {
            hwEngineSetSimPaused(FALSE);
        }
    }
}

static void edSyncLiveCamera(EditorState *ed)
{
    Camera *cam;
    if (!gameIsRunning || ed == NULL)
    {
        return;
    }
    cam = &universe.mainCameraCommand.actualcamera;
    if (cam->fieldofview > 1.0f && cam->fieldofview < 179.0f)
    {
        ed->camFovDeg = cam->fieldofview;
    }
    if (ed->playtesting)
    {
        ed->camTarget[0] = cam->lookatpoint.x;
        ed->camTarget[1] = cam->lookatpoint.y;
        ed->camTarget[2] = cam->lookatpoint.z;
        ed->camDist = cam->distance;
        ed->camYaw = cam->angle;
        ed->camPitch = -cam->declination;
        return;
    }
    cam->lookatpoint.x = ed->camTarget[0];
    cam->lookatpoint.y = ed->camTarget[1];
    cam->lookatpoint.z = ed->camTarget[2];
    cam->distance = ed->camDist;
    cam->angle = ed->camYaw;
    cam->declination = -ed->camPitch;
    cameraSetEyePosition(cam);
    if (universe.mainCameraCommand.currentCameraStack != NULL)
    {
        Camera *stackCam = &universe.mainCameraCommand.currentCameraStack->remembercam;
        stackCam->lookatpoint = cam->lookatpoint;
        stackCam->distance = cam->distance;
        stackCam->angle = cam->angle;
        stackCam->declination = cam->declination;
        stackCam->eyeposition = cam->eyeposition;
    }
}

static void edReloadLiveMission(void)
{
    EditorState *ed = editorGet();
    const CampaignMissionDef *cm;
    sdword i;
    if (!gameIsRunning)
    {
        return;
    }
    if (editorIsSkirmishMode() && (ed->skirmishIndex >= 0 || edLastTemplateIdx >= 0))
    {
        sdword loadIdx = (ed->skirmishIndex >= 0) ? ed->skirmishIndex : edLastTemplateIdx;
        const char *mapName = editorGetSkirmishMapName(loadIdx);
        char checkPath[ED_PATH_MAX];
        snprintf(checkPath, sizeof(checkPath), "MultiPlayer/%s/%s.level", mapName, mapName);
        if (!fileExists(checkPath, 0))
        {
            snprintf(ed->status, sizeof(ed->status),
                     "Cannot load map: %s not found in MultiPlayer/", mapName);
            hwEngineSetSimPaused(TRUE);
            return;
        }
    }
    sePreviewShip = NULL;
    edLastAppliedSkybox[0] = '\0';
    edDraggingEntity = FALSE;
    seDraggingGun = FALSE;
    edPlacedResourceIdx = -1;
    hwEngineSetSimPaused(FALSE);
    gameEnd();
    if (editorIsSkirmishMode() && (ed->skirmishIndex >= 0 || edLastTemplateIdx >= 0))
    {
        sdword loadIdx = (ed->skirmishIndex >= 0) ? ed->skirmishIndex : edLastTemplateIdx;
        sdword np = editorGetSkirmishMapPlayers(loadIdx);
        for (i = 0; i < ed->doc.count; i++)
        {
            const LevelEntry *e = levelDocGetEntry(&ed->doc, i);
            char pbuf[32];
            if (e != NULL && !e->deleted && e->keyword != NULL &&
                strcasecmp(e->keyword, "MissionSphere") == 0 &&
                levelDocGetField(&ed->doc, i, 0, pbuf, sizeof(pbuf)))
            {
                sdword pnum = (sdword)strtol(pbuf, NULL, 10);
                if (pnum + 1 > np) np = pnum + 1;
            }
        }
        if (np < 2) np = 2;
        if (np > MAX_MULTIPLAYER_PLAYERS) np = MAX_MULTIPLAYER_PLAYERS;
        singlePlayerGame = FALSE;
        multiPlayerGame = FALSE;
        tutorial = 0;
        numPlayers = (uword)np;
        curPlayer = 0;
        tpGameCreated.numPlayers = 1;
        tpGameCreated.numComputers = (ubyte)(np - 1);
        tpGameCreated.flag = MG_LastMotherShip | MG_CaptureCapitalShip |
                             MG_ResearchEnabled | MG_HarvestinEnabled |
                             MG_ResourceLumpSum | MG_UnitCapsEnabled | MG_Hyperspace;
        tpGameCreated.startingResources = MG_Medium;
        tpGameCreated.aiplayerDifficultyLevel = 1;
        tpGameCreated.aiplayerBigotry = 0;
        tpGameCreated.bountySize = MG_BountiesOff;
        for (i = 0; i < MAX_MULTIPLAYER_PLAYERS; i++)
        {
            ComputerPlayerEnabled[i] = (i >= 1 && i < np) ? TRUE : FALSE;
        }
        strcpy(playerNames[0], "Player");
        snprintf(tpGameCreated.MapName, sizeof(tpGameCreated.MapName), "%s",
                 editorGetSkirmishMapName(loadIdx));
        /* Keep spCurrentSelected = -1 so gameStart() uses the exact map name in
           tpGameCreated.MapName instead of a title-matched ScenPick %d pattern
           (which breaks when two maps share a title or have a suffix like _custom). */
        spCurrentSelected = -1;
        singlePlayerInit();
        feAllScreensDelete();
        horseRaceInit();
        gameStart(NULL);
        horseRaceShutdown();
        hwEngineSetSimPaused(!ed->playtesting);
        dbgMessagef("Skirmish editor reload: map=%s SpaceObj=%d Resource=%d Mothership=%p",
                    tpGameCreated.MapName,
                    (int)universe.SpaceObjList.num,
                    (int)universe.ResourceList.num,
                    (void *)(universe.curPlayerPtr ? universe.curPlayerPtr->PlayerMothership : NULL));
        if (universe.curPlayerPtr != NULL && universe.curPlayerPtr->PlayerMothership != NULL)
        {
            ed->camTarget[0] = universe.curPlayerPtr->PlayerMothership->obj.posinfo.position.x;
            ed->camTarget[1] = universe.curPlayerPtr->PlayerMothership->obj.posinfo.position.y;
            ed->camTarget[2] = universe.curPlayerPtr->PlayerMothership->obj.posinfo.position.z;
            if (ed->camDist > 6000.0f) ed->camDist = 6000.0f;
            edSyncLiveCamera(ed);
        }
        return;
    }
    cm = campaignGetCurrentMission();
    singlePlayerGame = TRUE;
    multiPlayerGame = FALSE;
    tpGameCreated.flag = 0;
    tpGameCreated.MapName[0] = '\0';
    spCurrentSelected = 0;
    tutorial = TUTORIAL_SINGLEPLAYER;
    numPlayers = 2;
    curPlayer = 0;
    for (i = 0; i < MAX_MULTIPLAYER_PLAYERS; i++)
    {
        ComputerPlayerEnabled[i] = (i == 1) ? TRUE : FALSE;
    }
    strcpy(playerNames[0], "Player");
    if (campaignIsClassicActive() && cm != NULL)
    {
        spSetCurrentMission(cm->legacy_enum);
    }
    else
    {
        singlePlayerGameInfo.currentMission = (cm != NULL) ? cm->legacy_enum : MISSION_ENUM_NOT_INITIALISED;
    }
    singlePlayerInit();
    feAllScreensDelete();
    horseRaceInit();
    gameStart(NULL);
    horseRaceShutdown();
    hwEngineSetSimPaused(!ed->playtesting);
    edSyncLiveCamera(ed);
}

static void edBuildCurrentMapBaseName(char *out, size_t outMax)
{
    EditorState *ed = editorGet();
    const char *src = "custom_map2";
    size_t len;
    if (ed != NULL && ed->docPath[0] != '\0')
    {
        const char *slash = strrchr(ed->docPath, '/');
        const char *bslash = strrchr(ed->docPath, '\\');
        const char *last = (bslash != NULL && (slash == NULL || bslash > slash)) ? bslash : slash;
        src = (last != NULL && last[1] != '\0') ? (last + 1) : ed->docPath;
    }
    else if (editorIsSkirmishMode() && ed != NULL && ed->skirmishIndex >= 0)
    {
        src = editorGetSkirmishMapName(ed->skirmishIndex);
    }
    snprintf(out, outMax, "%s", src);
    len = strlen(out);
    if (len > 6 && strcasecmp(out + len - 6, ".level") == 0) out[len - 6] = '\0';
    else if (len > 6 && strcasecmp(out + len - 6, ".hwmap") == 0) out[len - 6] = '\0';
}

static void edBuildDefaultMapSavePath(char *out, size_t outMax)
{
    const char *home = getenv("HOME");
    EditorState *ed = editorGet();
    char baseBuf[128] = "custom_map.level";
    const char *baseName = baseBuf;
    if (editorIsSkirmishMode() && ed != NULL && ed->skirmishIndex >= 0)
    {
        snprintf(baseBuf, sizeof(baseBuf), "custom_%s.hwmap", editorGetSkirmishMapName(ed->skirmishIndex));
    }
    else if (ed != NULL && ed->docPath[0] != '\0')
    {
        const char *slash = strrchr(ed->docPath, '/');
        const char *bslash = strrchr(ed->docPath, '\\');
        const char *last = (slash > bslash) ? slash : bslash;
        if (last != NULL && last[1] != '\0')
        {
            baseName = last + 1;
        }
        else if (last == NULL)
        {
            baseName = ed->docPath;
        }
    }
    if (home != NULL && home[0] != '\0')
    {
        snprintf(out, outMax, "%s/homeworld-maps/%s", home, baseName);
    }
    else
    {
        snprintf(out, outMax, "homeworld-maps/%s", baseName);
    }
}

static void edBuildDefaultMapExportPath(char *out, size_t outMax)
{
    const char *home = getenv("HOME");
    EditorState *ed = editorGet();
    char baseBuf[128] = "custom_map";
    if (ed != NULL && ed->docPath[0] != '\0')
    {
        const char *slash = strrchr(ed->docPath, '/');
        const char *bslash = strrchr(ed->docPath, '\\');
        const char *last = (slash > bslash) ? slash : bslash;
        const char *fname = (last != NULL && last[1] != '\0') ? (last + 1) : ed->docPath;
        size_t len;
        snprintf(baseBuf, sizeof(baseBuf), "%s", fname);
        len = strlen(baseBuf);
        if (len > 6 && strcasecmp(baseBuf + len - 6, ".level") == 0)
        {
            baseBuf[len - 6] = '\0';
        }
        else if (len > 6 && strcasecmp(baseBuf + len - 6, ".hwmap") == 0)
        {
            baseBuf[len - 6] = '\0';
        }
    }
    else if (editorIsSkirmishMode() && ed != NULL && ed->skirmishIndex >= 0)
    {
        snprintf(baseBuf, sizeof(baseBuf), "custom_%s", editorGetSkirmishMapName(ed->skirmishIndex));
    }
    if (home != NULL && home[0] != '\0')
    {
        snprintf(out, outMax, "%s/homeworld-maps/%s.hwmap", home, baseBuf);
    }
    else
    {
        snprintf(out, outMax, "homeworld-maps/%s.hwmap", baseBuf);
    }
}

static void edOnMapFileSelected(const char *selectedPath)
{
    const char *mpRoot = filePathPrepend("MultiPlayer", FF_HomeworldDataPath);
    EditorMapType detected;
    if (selectedPath == NULL || selectedPath[0] == '\0')
    {
        return;
    }
    detected = editorDetectMapType(selectedPath);
    if (detected == ED_MAP_TYPE_UNKNOWN)
    {
        snprintf(edPendingImportPath, sizeof(edPendingImportPath), "%s", selectedPath);
        edMenuMode = ED_MENU_IMPORT_TYPE_PROMPT;
        return;
    }
    if (detected == ED_MAP_TYPE_SKIRMISH)
    {
        edStartSkirmishImportWithCheck(selectedPath);
        return;
    }
    if (editorImportMapAs(selectedPath, mpRoot, detected, NULL))
    {
        edLastTemplateIdx = -1;
        if (gameIsRunning)
        {
            edReloadLiveMission();
        }
    }
}

static bool32 edIsFileDialogOpen(void)
{
    if (hwFileDialogIsOpen())
    {
        return TRUE;
    }
    if (feStackIndex >= 0 && feStackIndex < FE_StackDepth &&
        feStack[feStackIndex].screen != NULL &&
        feStack[feStackIndex].screen->name != NULL &&
        strcmp(feStack[feStackIndex].screen->name, HWFD_SCREEN_NAME) == 0)
    {
        return TRUE;
    }
    return FALSE;
}

typedef enum
{
    ED_MACT_SAVE = 0,
    ED_MACT_SAVE_AS,
    ED_MACT_RENAME_MAP,
    ED_MACT_EXPORT_HWMAP,
    ED_MACT_LOAD,
    ED_MACT_SKIRMISH,
    ED_MACT_MISSION_SETTINGS,
    ED_MACT_SHIP_EDITOR,
    ED_MACT_KEYBINDINGS,
    ED_MACT_SHOW_OVERLAY_OR_STOP_PLAYTEST,
    ED_MACT_RESUME,
    ED_MACT_QUIT
} EditorMainMenuAction;

#define ED_MAIN_MENU_MAX_ITEMS 12

static sdword edMainMenuGetItems(const char *outLabels[ED_MAIN_MENU_MAX_ITEMS],
                                 EditorMainMenuAction outActions[ED_MAIN_MENU_MAX_ITEMS])
{
    EditorState *ed = editorGet();
    bool32 inPlaytestOrHidden = (!editorIsActive() || (ed != NULL && ed->playtesting)) ? TRUE : FALSE;
    sdword n = 0;

    outLabels[n] = "SAVE MAP";            outActions[n] = ED_MACT_SAVE;             n++;
    outLabels[n] = "SAVE MAP AS";         outActions[n] = ED_MACT_SAVE_AS;          n++;
    outLabels[n] = "RENAME MAP";          outActions[n] = ED_MACT_RENAME_MAP;       n++;
    outLabels[n] = "EXPORT (.HWMAP)";     outActions[n] = ED_MACT_EXPORT_HWMAP;     n++;
    outLabels[n] = "LOAD / IMPORT MAP";   outActions[n] = ED_MACT_LOAD;             n++;
    outLabels[n] = "NEW SKIRMISH MAP";    outActions[n] = ED_MACT_SKIRMISH;         n++;
    outLabels[n] = "MISSION SETTINGS";    outActions[n] = ED_MACT_MISSION_SETTINGS; n++;
    outLabels[n] = "SHIP EDITOR";         outActions[n] = ED_MACT_SHIP_EDITOR;      n++;
    outLabels[n] = "KEYBINDINGS";         outActions[n] = ED_MACT_KEYBINDINGS;      n++;
    if (inPlaytestOrHidden)
    {
        outLabels[n] = !editorIsActive() ? "SHOW EDITOR OVERLAY (F9)" : "STOP PLAYTEST (F5)";
        outActions[n] = ED_MACT_SHOW_OVERLAY_OR_STOP_PLAYTEST;
        n++;
        outLabels[n] = "RESUME PLAYTEST"; outActions[n] = ED_MACT_RESUME;           n++;
    }
    else
    {
        outLabels[n] = "RETURN TO EDITOR"; outActions[n] = ED_MACT_RESUME;          n++;
    }
    outLabels[n] = "QUIT TO MAIN MENU";   outActions[n] = ED_MACT_QUIT;             n++;
    return n;
}

static void edMenuActivateItem(sdword item)
{
    EditorState *ed = editorGet();
    const char *labels[ED_MAIN_MENU_MAX_ITEMS];
    EditorMainMenuAction actions[ED_MAIN_MENU_MAX_ITEMS];
    sdword count = edMainMenuGetItems(labels, actions);
    if (item < 0 || item >= count)
    {
        return;
    }
    switch (actions[item])
    {
        case ED_MACT_SAVE: /* Save Map (directly overwrites the currently loaded/rendered map) */
            if (ed->docPath[0] != '\0')
            {
                editorSave();
                edMenuClose();
            }
            else
            {
                edBuildDefaultMapSavePath(edPromptBuf, sizeof(edPromptBuf));
                edPromptBegin(ED_MENU_SAVE_PROMPT);
            }
            break;
        case ED_MACT_SAVE_AS: /* Save Map As (copy by name inside editor) */
            edBuildCurrentMapBaseName(edPromptBuf, sizeof(edPromptBuf));
            edPromptBegin(ED_MENU_SAVE_PROMPT);
            break;
        case ED_MACT_RENAME_MAP: /* Rename current map folder/.level */
            edBuildCurrentMapBaseName(edPromptBuf, sizeof(edPromptBuf));
            edPromptBegin(ED_MENU_RENAME_MAP);
            break;
        case ED_MACT_EXPORT_HWMAP: /* Single-file .hwmap bundle export */
            edBuildDefaultMapExportPath(edPromptBuf, sizeof(edPromptBuf));
            edPromptBegin(ED_MENU_EXPORT_HWMAP);
            break;
        case ED_MACT_LOAD: /* Load / Import Map via shared HWFileDialog */
            edMenuClose();
            hwFileDialogOpen(NULL, ".hwmap,.level", edOnMapFileSelected);
            break;
        case ED_MACT_SKIRMISH: /* New Skirmish Map from Template */
            editorScanSkirmishMaps();
            if (edSkirmishSel >= editorGetSkirmishMapCount()) edSkirmishSel = 0;
            edSkirmishScroll = 0;
            edMenuMode = ED_MENU_SKIRMISH;
            break;
        case ED_MACT_MISSION_SETTINGS: /* Mission Settings */
            edMenuClose();
            missionSettingsLoadFromCurrentMission();
            edMenuMode = ED_MENU_MISSION_SETTINGS;
            break;
        case ED_MACT_SHIP_EDITOR: /* Ship Editor */
            edMenuPausedSim = FALSE;
            edMenuClose();
            if (!editorIsActive())
            {
                editorSetActive(TRUE);
            }
            shipEditorSetActive(!shipEditorIsActive());
            if (shipEditorIsActive())
            {
                hwEngineSetSimPaused(TRUE);
                seSpawnPreviewShip();
            }
            else
            {
                seClearPreviewShip();
            }
            break;
        case ED_MACT_KEYBINDINGS: /* Keybindings */
            edMenuMode = ED_MENU_KEYBINDINGS;
            break;
        case ED_MACT_SHOW_OVERLAY_OR_STOP_PLAYTEST:
            edMenuPausedSim = FALSE;
            edMenuClose();
            if (!editorIsActive())
            {
                editorSetActive(TRUE);
                hwEngineSetSimPaused(!ed->playtesting);
            }
            else if (ed->playtesting)
            {
                editorHandleKey(ED_KEY_PLAYTEST);
            }
            break;
        case ED_MACT_RESUME: /* Return to Editor / Resume Playtest */
            edMenuClose();
            break;
        case ED_MACT_QUIT: /* Quit to Main Menu */
            edMenuPausedSim = FALSE;
            edMenuClose();
            shipEditorSetActive(FALSE);
            editorSetActive(FALSE);
            edSessionAllowed = FALSE;
            if (gameIsRunning)
            {
                utyGameQuitToMain(NULL, NULL);
            }
            else
            {
                feScreenStart(ghMainRegion, "Main_game_screen");
            }
            break;
        default:
            break;
    }
}

bool32 editorUiIsSessionActive(void)
{
    return (edStarted && edSessionAllowed) ? TRUE : FALSE;
}

void editorUiOpenMainMenu(void)
{
    if (!edStarted || !edSessionAllowed)
    {
        return;
    }
    if (!hwEngineIsSimPaused())
    {
        hwEngineSetSimPaused(TRUE);
        edMenuPausedSim = TRUE;
    }
    edMenuMode = ED_MENU_MAIN;
    edMenuSel = 0;
    mouseDisabled = FALSE;
    mouseCursorShow();
}

void editorUiStartup(bool32 activateNow)
{
    if (!edStarted)
    {
        editorInit();
        editorScanSkirmishMaps();
        shipEditorInit();
        missionSettingsInit();
        edStarted = TRUE;
    }
    if (activateNow)
    {
        edSessionAllowed = TRUE;
        editorSetActive(TRUE);
        mouseDisabled = FALSE;
        mouseCursorShow();
    }
}

void editorUiOpenShipEditor(void)
{
    edSessionAllowed = TRUE;
    if (!gameIsRunning)
    {
        utyMapEditorStart(NULL, NULL);
    }
    editorUiStartup(TRUE);
    shipEditorSetActive(TRUE);
    hwEngineSetSimPaused(TRUE);
    seSpawnPreviewShip();
}

void editorUiToggle(void)
{
    if (!edStarted)
    {
        editorUiStartup(FALSE);
    }
    if (!editorIsActive() && !gameIsRunning)
    {
        shipEditorSetActive(FALSE);
        utyMapEditorStart(NULL, NULL);
        return;
    }
    editorSetActive(!editorIsActive());
    if (!editorIsActive() && !gameIsRunning && feStackIndex == 0)
    {
        feScreenStart(ghMainRegion, "Main_game_screen");
    }
}

static EditorKey edMapKey(const SDL_KeyboardEvent *k)
{
    SDL_Keymod mod = SDL_GetModState();
    bool32 ctrl = (mod & KMOD_CTRL) ? TRUE : FALSE;
    switch (k->keysym.sym)
    {
        case SDLK_DELETE:       return ED_KEY_DELETE;
        case SDLK_z:            return ctrl ? ED_KEY_UNDO : ED_KEY_NONE;
        case SDLK_s:            return ctrl ? ED_KEY_SAVE : ED_KEY_TOGGLE_RENDER_STARS;
        case SDLK_F5:           return ED_KEY_PLAYTEST;
        case SDLK_a:            return ED_KEY_ADD_SHIP;
        case SDLK_p:            return ED_KEY_ADD_AIPOINT;
        case SDLK_e:            return ED_KEY_ADD_RESOURCE;
        case SDLK_d:            return ED_KEY_ADD_DERELICT;
        case SDLK_h:            return ED_KEY_ADD_HAZARD;
        case SDLK_b:            return ED_KEY_TOGGLE_PLAYABLE_AREA;
        case SDLK_m:            return ED_KEY_CYCLE_MAP_PARAM;
        case SDLK_RIGHTBRACKET: return ED_KEY_MAP_PARAM_UP;
        case SDLK_LEFTBRACKET:  return ED_KEY_MAP_PARAM_DOWN;
        case SDLK_r:            return ED_KEY_CYCLE_RACE;
        case SDLK_t:            return ED_KEY_CYCLE_SHIPTYPE;
        case SDLK_v:            return ED_KEY_CYCLE_RESOURCE_RENDER;
        case SDLK_EQUALS:
        case SDLK_PLUS:         return ED_KEY_COUNT_UP;
        case SDLK_MINUS:        return ED_KEY_COUNT_DOWN;
        case SDLK_PERIOD:       return ED_KEY_RU_UP;
        case SDLK_COMMA:        return ED_KEY_RU_DOWN;
        case SDLK_i:            return ED_KEY_ROT_Y_UP;
        case SDLK_k:            return ED_KEY_ROT_Y_DOWN;
        case SDLK_l:            return ED_KEY_ROT_Z_UP;
        case SDLK_j:            return ED_KEY_ROT_Z_DOWN;
        case SDLK_RIGHT:        return ED_KEY_MOVE_PX;
        case SDLK_LEFT:         return ED_KEY_MOVE_NX;
        case SDLK_UP:           return ED_KEY_MOVE_PY;
        case SDLK_DOWN:         return ED_KEY_MOVE_NY;
        case SDLK_PAGEUP:       return ED_KEY_MOVE_PZ;
        case SDLK_PAGEDOWN:     return ED_KEY_MOVE_NZ;
        case SDLK_c:            return ED_KEY_NEXT_CAMPAIGN;
        case SDLK_n:            return ED_KEY_NEXT_MISSION;
        case SDLK_TAB:          return (mod & KMOD_SHIFT) ? ED_KEY_SELECT_PREV : ED_KEY_SELECT_NEXT;
        default:                break;
    }
    return ED_KEY_NONE;
}

static void edGetPromptButtonRects(sdword w, sdword h, rectangle *outOk, rectangle *outCancel)
{
    sdword bw = (w - 32 < 620) ? (w - 32) : 620;
    sdword bh = (edMenuMode == ED_MENU_SAVE_PROMPT) ? 140 : 118;
    sdword bx0 = (w - bw) / 2;
    sdword by0 = (h - bh) / 2;
    sdword btnY0 = by0 + bh - 34;
    sdword btnY1 = by0 + bh - 10;
    if (outOk)
    {
        outOk->x0 = bx0 + bw - 224;
        outOk->y0 = btnY0;
        outOk->x1 = bx0 + bw - 124;
        outOk->y1 = btnY1;
    }
    if (outCancel)
    {
        outCancel->x0 = bx0 + bw - 114;
        outCancel->y0 = btnY0;
        outCancel->x1 = bx0 + bw - 16;
        outCancel->y1 = btnY1;
    }
}

static void edPromptCancel(void)
{
    if (edMenuMode == ED_MENU_TEMPLATE_NAME_PROMPT || edMenuMode == ED_MENU_IMPORT_NAME_PROMPT)
    {
        SDL_StopTextInput();
        edMenuMode = (edMenuMode == ED_MENU_TEMPLATE_NAME_PROMPT) ? ED_MENU_SKIRMISH : ED_MENU_MAIN;
    }
    else if (edMenuMode == ED_MENU_MISSION_EDIT_FIELD)
    {
        SDL_StopTextInput();
        edMenuMode = edPromptReturnMode;
    }
    else if (edMenuMode == ED_MENU_SAVE_PROMPT || edMenuMode == ED_MENU_EXPORT_HWMAP ||
             edMenuMode == ED_MENU_RENAME_MAP || edMenuMode == ED_MENU_LOAD_PROMPT)
    {
        SDL_StopTextInput();
        edMenuMode = ED_MENU_MAIN;
    }
    else
    {
        edMenuClose();
    }
}

static void edPromptConfirm(EditorState *ed)
{
    if (edMenuMode == ED_MENU_SAVE_PROMPT)
    {
        if (!editorSaveCopyByName(edPromptBuf))
        {
            return;
        }
        edMenuClose();
        return;
    }
    else if (edMenuMode == ED_MENU_RENAME_MAP)
    {
        if (!editorRenameCurrentMap(edPromptBuf))
        {
            return;
        }
        edMenuClose();
        return;
    }
    else if (edMenuMode == ED_MENU_EXPORT_HWMAP)
    {
        editorSaveAs(edPromptBuf);
    }
    else if (edMenuMode == ED_MENU_LOAD_PROMPT)
    {
        const char *mpRoot = filePathPrepend("MultiPlayer", FF_HomeworldDataPath);
        EditorMapType detected = editorDetectMapType(edPromptBuf);
        if (detected == ED_MAP_TYPE_UNKNOWN)
        {
            snprintf(edPendingImportPath, sizeof(edPendingImportPath), "%s", edPromptBuf);
            SDL_StopTextInput();
            edMenuMode = ED_MENU_IMPORT_TYPE_PROMPT;
            return;
        }
        if (detected == ED_MAP_TYPE_SKIRMISH)
        {
            edStartSkirmishImportWithCheck(edPromptBuf);
            return;
        }
        if (editorImportMapAs(edPromptBuf, mpRoot, detected, NULL))
        {
            if (gameIsRunning)
            {
                edReloadLiveMission();
            }
        }
    }
    else if (edMenuMode == ED_MENU_IMPORT_NAME_PROMPT)
    {
        const char *mpRoot = filePathPrepend("MultiPlayer", FF_HomeworldDataPath);
        char err[160];
        if (!editorValidateSkirmishName(edPromptBuf, err, sizeof(err)))
        {
            snprintf(ed->status, sizeof(ed->status), "%s", err);
            return;
        }
        if (editorImportMapAs(edPendingImportPath, mpRoot, ED_MAP_TYPE_SKIRMISH, edPromptBuf))
        {
            edLastTemplateIdx = -1;
            if (gameIsRunning) edReloadLiveMission();
            edMenuClose();
        }
        return;
    }
    else if (edMenuMode == ED_MENU_EDIT_POS && ed->selected >= 0)
    {
        real32 px = 0.0f, py = 0.0f, pz = 0.0f;
        char norm[ED_PATH_MAX];
        size_t k;
        snprintf(norm, sizeof(norm), "%s", edPromptBuf);
        for (k = 0; norm[k] != '\0'; k++)
        {
            if (norm[k] == ',') norm[k] = ' ';
        }
        if (sscanf(norm, "%f %f %f", &px, &py, &pz) == 3)
        {
            real32 np[3] = { px, py, pz };
            editorPushUndo();
            levelDocSetPosition(&ed->doc, ed->selected, np);
            edSyncSelectedEntityLive();
        }
    }
    else if (edMenuMode == ED_MENU_EDIT_RUS && ed->selected >= 0)
    {
        sdword val = (sdword)strtol(edPromptBuf, NULL, 10);
        if (val < 0) val = 0;
        editorPushUndo();
        levelDocSetResourceValue(&ed->doc, ed->selected, val);
        edSyncSelectedEntityLive();
    }
    else if (edMenuMode == ED_MENU_TEMPLATE_NAME_PROMPT)
    {
        char err[160];
        if (!editorValidateSkirmishName(edPromptBuf, err, sizeof(err)))
        {
            snprintf(ed->status, sizeof(ed->status), "%s", err);
            return;
        }
        if (editorNewSkirmishFromTemplateNamed(edPendingTemplateIdx, edPromptBuf))
        {
            edLastTemplateIdx = edPendingTemplateIdx;
            edReloadLiveMission();
            edMenuClose();
        }
        return;
    }
    else if (edMenuMode == ED_MENU_EDIT_MAP_NAME)
    {
        editorSetMapTitle(edPromptBuf);
    }
    else if (edMenuMode == ED_MENU_EDIT_MAP_DESC)
    {
        editorSetMapDescription(edPromptBuf);
    }
    else if (edMenuMode == ED_MENU_EDIT_MAP_SIZE)
    {
        real32 sx = 0.0f, sy = 0.0f, sz = 0.0f;
        char norm[ED_PATH_MAX];
        size_t k;
        snprintf(norm, sizeof(norm), "%s", edPromptBuf);
        for (k = 0; norm[k] != '\0'; k++)
        {
            if (norm[k] == ',' || norm[k] == 'x' || norm[k] == 'X') norm[k] = ' ';
        }
        if (sscanf(norm, "%f %f %f", &sx, &sy, &sz) == 3)
        {
            if (editorSetMapSize(sx, sy, sz))
            {
                edSyncLiveMapSize(ed);
            }
        }
    }
    else if (edMenuMode == ED_MENU_GOTO_POS)
    {
        real32 px = 0.0f, py = 0.0f, pz = 0.0f;
        char norm[ED_PATH_MAX];
        size_t k;
        snprintf(norm, sizeof(norm), "%s", edPromptBuf);
        for (k = 0; norm[k] != '\0'; k++)
        {
            if (norm[k] == ',') norm[k] = ' ';
        }
        if (sscanf(norm, "%f %f %f", &px, &py, &pz) == 3)
        {
            edJumpCameraTo(ed, px, py, pz);
        }
    }
    else if (edMenuMode == ED_MENU_SHIP_IMPORT)
    {
        seImportShipByQuery(edPromptBuf);
    }
    else if (edMenuMode == ED_MENU_SHIP_EXPORT)
    {
        if (shipEditorExportToFile(edPromptBuf) && shipEditorGetResearchMask() != 0)
        {
            char resPath[SE_PATH_MAX];
            snprintf(resPath, sizeof(resPath), "%s.research.script", edPromptBuf);
            shipEditorExportResearchSnippet(resPath);
        }
    }
    else if (edMenuMode == ED_MENU_SHIP_EDIT_STAT)
    {
        ShipEditorState *se = shipEditorGet();
        char norm[ED_PATH_MAX];
        size_t k;
        real32 a = 0.0f, b = 0.0f, c = 0.0f, d = 0.0f;
        int parsed;
        snprintf(norm, sizeof(norm), "%s", edPromptBuf);
        for (k = 0; norm[k] != '\0'; k++)
        {
            if (norm[k] == ',') norm[k] = ' ';
        }
        shipEditorPushUndo();
        if (seEditStatRow == 1)
        {
            parsed = sscanf(norm, "%f %f %f", &a, &b, &c);
            if (parsed >= 1) shipDocSetPropFloat(&se->doc, "maxhealth", a < 1.0f ? 1.0f : a);
            if (parsed >= 2) shipDocSetPropFloat(&se->doc, "maxvelocity", b < 0.0f ? 0.0f : b);
            if (parsed >= 3) shipDocSetPropFloat(&se->doc, "mass", c < 0.1f ? 0.1f : c);
        }
        else if (seEditStatRow == 2)
        {
            parsed = sscanf(norm, "%f %f %f", &a, &b, &c);
            if (parsed >= 1) shipDocSetPropInt(&se->doc, "buildCost", (sdword)(a < 0.0f ? 0.0f : a));
            if (parsed >= 2) shipDocSetPropInt(&se->doc, "buildTime", (sdword)(b < 0.0f ? 0.0f : b));
            if (parsed >= 3) shipDocSetPropFloat(&se->doc, "maxFuel", c < 0.0f ? 0.0f : c);
        }
        else if (se->selectedGun >= 0 && seEditStatRow == 5)
        {
            parsed = sscanf(norm, "%f %f", &a, &b);
            if (parsed >= 1)
            {
                if (a < 0.0f) a = 0.0f;
                if (parsed < 2) b = a;
                if (b < a) b = a;
                shipDocSetGunFieldFloat(&se->doc, se->selectedGun, "DamageLo", a);
                shipDocSetGunFieldFloat(&se->doc, se->selectedGun, "DamageHi", b);
            }
        }
        else if (se->selectedGun >= 0 && seEditStatRow == 6)
        {
            parsed = sscanf(norm, "%f %f", &a, &b);
            if (parsed >= 1) shipDocSetGunFieldFloat(&se->doc, se->selectedGun, "BulletRange", a < 0.0f ? 0.0f : a);
            if (parsed >= 2) shipDocSetGunFieldFloat(&se->doc, se->selectedGun, "BulletSpeed", b < 0.0f ? 0.0f : b);
        }
        else if (se->selectedGun >= 0 && seEditStatRow == 7)
        {
            parsed = sscanf(norm, "%f %f %f %f", &a, &b, &c, &d);
            if (parsed >= 1) shipDocSetGunFieldFloat(&se->doc, se->selectedGun, "FireTime", a < 0.05f ? 0.05f : a);
            if (parsed >= 4)
            {
                shipDocSetGunFieldFloat(&se->doc, se->selectedGun, "OffsetX", b);
                shipDocSetGunFieldFloat(&se->doc, se->selectedGun, "OffsetY", c);
                shipDocSetGunFieldFloat(&se->doc, se->selectedGun, "OffsetZ", d);
            }
        }
        se->dirty = TRUE;
        edMenuClose();
        return;
    }
    else if (edMenuMode == ED_MENU_MISSION_EDIT_FIELD)
    {
        MissionSettingsState *ms = missionSettingsGet();
        switch (msEditFieldIdx)
        {
            case 1: snprintf(ms->openingVideo, sizeof(ms->openingVideo), "%s", edPromptBuf); break;
            case 2: snprintf(ms->endingVideo, sizeof(ms->endingVideo), "%s", edPromptBuf); break;
            case 3: snprintf(ms->introNis, sizeof(ms->introNis), "%s", edPromptBuf); break;
            case 4: ms->musicTrack = (sdword)strtol(edPromptBuf, NULL, 10); break;
            case 5: snprintf(ms->nextMission, sizeof(ms->nextMission), "%s", edPromptBuf); break;
            case 8: snprintf(ms->scriptFile, sizeof(ms->scriptFile), "%s", edPromptBuf); break;
            default: break;
        }
        ms->dirty = TRUE;
        missionSettingsApplyToCurrentMission();
        SDL_StopTextInput();
        edMenuMode = edPromptReturnMode;
        return;
    }
    else if (edMenuMode == ED_MENU_SET_MAP_GROUP)
    {
        if (ed->skirmishIndex >= 0)
        {
            editorSetSkirmishMapGroup(ed->skirmishIndex, edPromptBuf);
        }
    }
    edMenuClose();
}

bool32 editorUiHandleEvent(const SDL_Event *event)
{
    EditorState *ed = editorGet();

    /* Only allow editor hotkeys if launched from an editor entry point (or from the main menu) */
    if (gameIsRunning && !edSessionAllowed)
    {
        return FALSE;
    }

    /* Let the modal HWFileDialog own all input when open */
    if (edIsFileDialogOpen())
    {
        return FALSE;
    }

    /* Never open or toggle the editor overlay behind an active in-game modal FE screen */
    if (gameIsRunning && feStackIndex > 0)
    {
        return FALSE;
    }

    if (event->type == SDL_KEYDOWN && event->key.keysym.sym == SDLK_F9)
    {
        if (edMenuMode != ED_MENU_NONE)
        {
            edMenuPausedSim = FALSE;
            edMenuClose();
        }
        editorUiToggle();
        return TRUE;
    }
    if (event->type == SDL_KEYDOWN && event->key.keysym.sym == SDLK_F8)
    {
        if (!edStarted)
        {
            editorUiStartup(TRUE);
        }
        if (edMenuMode == ED_MENU_MISSION_SETTINGS)
        {
            edMenuClose();
        }
        else
        {
            missionSettingsLoadFromCurrentMission();
            edMenuMode = ED_MENU_MISSION_SETTINGS;
        }
        return TRUE;
    }
    if (event->type == SDL_KEYDOWN && event->key.keysym.sym == SDLK_F10)
    {
        if (!edStarted)
        {
            editorUiStartup(TRUE);
        }
        shipEditorSetActive(!shipEditorIsActive());
        if (shipEditorIsActive())
        {
            seSpawnPreviewShip();
        }
        else
        {
            seClearPreviewShip();
        }
        return TRUE;
    }
    if (!edStarted || (!editorIsActive() && edMenuMode == ED_MENU_NONE))
    {
        return FALSE;
    }
    if (ed->playtesting)
    {
        edSyncLiveCamera(ed);
        if (edMenuMode == ED_MENU_NONE)
        {
            if (event->type == SDL_KEYDOWN && event->key.keysym.sym == SDLK_F5)
            {
                editorHandleKey(ED_KEY_PLAYTEST);
                return TRUE;
            }
            if (event->type == SDL_KEYDOWN && event->key.keysym.sym == SDLK_F6)
            {
                edOpenGotoPrompt(ed);
                return TRUE;
            }
            /* Pass all gameplay input (ESC menu, Sensors, hotkeys, mouse clicks/wheel) to the game */
            return FALSE;
        }
    }

    switch (event->type)
    {
        case SDL_TEXTINPUT:
            if (edMenuIsTextPrompt(edMenuMode))
            {
                size_t curLen = strlen(edPromptBuf);
                size_t addLen = strlen(event->text.text);
                if (edPromptCursor < 0) edPromptCursor = 0;
                if ((size_t)edPromptCursor > curLen) edPromptCursor = (sdword)curLen;
                if (curLen + addLen + 1 < sizeof(edPromptBuf))
                {
                    memmove(edPromptBuf + edPromptCursor + addLen,
                            edPromptBuf + edPromptCursor,
                            curLen - (size_t)edPromptCursor + 1);
                    memcpy(edPromptBuf + edPromptCursor, event->text.text, addLen);
                    edPromptCursor += (sdword)addLen;
                }
                return TRUE;
            }
            return FALSE;

        case SDL_KEYDOWN:
        {
            SDL_Keycode sym = event->key.keysym.sym;
            if (sym == SDLK_ESCAPE)
            {
                if (edMenuMode == ED_MENU_NONE)
                {
                    edMenuMode = ED_MENU_MAIN;
                    edMenuSel = 0;
                }
                else if (edMenuMode == ED_MENU_MAIN)
                {
                    edMenuClose();
                }
                else if (edMenuMode == ED_MENU_TEMPLATE_NAME_PROMPT || edMenuMode == ED_MENU_IMPORT_NAME_PROMPT)
                {
                    SDL_StopTextInput();
                    edMenuMode = (edMenuMode == ED_MENU_TEMPLATE_NAME_PROMPT) ? ED_MENU_SKIRMISH : ED_MENU_MAIN;
                }
                else if (edMenuMode == ED_MENU_EDIT_POS || edMenuMode == ED_MENU_EDIT_RUS ||
                         edMenuMode == ED_MENU_EDIT_MAP_NAME || edMenuMode == ED_MENU_EDIT_MAP_DESC ||
                         edMenuMode == ED_MENU_EDIT_MAP_SIZE ||
                         edMenuMode == ED_MENU_GOTO_POS || edMenuMode == ED_MENU_SHIP_IMPORT ||
                         edMenuMode == ED_MENU_SHIP_EXPORT || edMenuMode == ED_MENU_SHIP_EDIT_STAT)
                {
                    edMenuClose();
                }
                else if (edMenuMode == ED_MENU_MISSION_EDIT_FIELD)
                {
                    edPromptCancel();
                }
                else if (edMenuMode == ED_MENU_KEYBINDINGS || edMenuMode == ED_MENU_SKIRMISH ||
                         edMenuMode == ED_MENU_SHIP_IMPORT_LIST || edMenuMode == ED_MENU_MISSION_SETTINGS)
                {
                    edMenuClose();
                }
                else
                {
                    SDL_StopTextInput();
                    edMenuMode = ED_MENU_MAIN;
                }
                return TRUE;
            }
            if (edMenuMode == ED_MENU_KEYBINDINGS)
            {
                if (sym == SDLK_RETURN || sym == SDLK_KP_ENTER || sym == SDLK_BACKSPACE)
                {
                    edMenuMode = ED_MENU_MAIN;
                }
                return TRUE;
            }
            if (edMenuIsTextPrompt(edMenuMode))
            {
                size_t len = strlen(edPromptBuf);
                if (edPromptCursor < 0) edPromptCursor = 0;
                if ((size_t)edPromptCursor > len) edPromptCursor = (sdword)len;

                if (sym == SDLK_LEFT)
                {
                    if (edPromptCursor > 0) edPromptCursor--;
                }
                else if (sym == SDLK_RIGHT)
                {
                    if ((size_t)edPromptCursor < len) edPromptCursor++;
                }
                else if (sym == SDLK_HOME)
                {
                    edPromptCursor = 0;
                }
                else if (sym == SDLK_END)
                {
                    edPromptCursor = (sdword)len;
                }
                else if (sym == SDLK_BACKSPACE)
                {
                    if (edPromptCursor > 0)
                    {
                        memmove(edPromptBuf + edPromptCursor - 1,
                                edPromptBuf + edPromptCursor,
                                len - (size_t)edPromptCursor + 1);
                        edPromptCursor--;
                    }
                }
                else if (sym == SDLK_DELETE)
                {
                    if ((size_t)edPromptCursor < len)
                    {
                        memmove(edPromptBuf + edPromptCursor,
                                edPromptBuf + edPromptCursor + 1,
                                len - (size_t)edPromptCursor);
                    }
                }
                else if (sym == SDLK_RETURN || sym == SDLK_KP_ENTER)
                {
                    edPromptConfirm(ed);
                }
                return TRUE;
            }
            if (edMenuMode == ED_MENU_MISSION_SETTINGS)
            {
                SDL_Keymod mod = SDL_GetModState();
                bool32 ctrl = (mod & KMOD_CTRL) ? TRUE : FALSE;
                MissionSettingsState *ms = missionSettingsGet();
                if (sym == SDLK_w) missionSettingsCycleWinKind(1);
                else if (sym == SDLK_l) missionSettingsCycleLossKind(1);
                else if (sym == SDLK_n) { ms->nisRelativeMothership = !ms->nisRelativeMothership; ms->dirty = TRUE; }
                else if (sym == SDLK_s && !ctrl) { ms->renderStars = !ms->renderStars; ms->dirty = TRUE; }
                else if (sym == SDLK_s && ctrl)
                {
                    const char *home = getenv("HOME");
                    char sPath[MS_ED_PATH_MAX];
                    char cPath[MS_ED_PATH_MAX];
                    snprintf(sPath, sizeof(sPath), "%s/homeworld-maps/%s.script", home ? home : ".", ms->missionId);
                    snprintf(cPath, sizeof(cPath), "%s/homeworld-maps/%s_campaign.toml", home ? home : ".", ms->missionId);
                    missionSettingsExportScript(sPath);
                    missionSettingsExportCampaignToml(cPath);
                }
                else if (sym == SDLK_a) missionSettingsAddWave(30.0f, "R2", "HeavyInterceptor", 3, "EnemySpawn1");
                else if (sym == SDLK_DELETE || sym == SDLK_BACKSPACE) missionSettingsRemoveWave(ms->selectedWave);
                else if (sym == SDLK_r) missionSettingsCycleWaveRace(ms->selectedWave, 1);
                else if (sym == SDLK_t) missionSettingsCycleWaveShip(ms->selectedWave, 1);
                else if (sym == SDLK_EQUALS || sym == SDLK_PLUS) missionSettingsAdjustWaveCount(ms->selectedWave, 1);
                else if (sym == SDLK_MINUS) missionSettingsAdjustWaveCount(ms->selectedWave, -1);
                else if (sym == SDLK_PERIOD) missionSettingsAdjustWaveDelay(ms->selectedWave, 10.0f);
                else if (sym == SDLK_COMMA) missionSettingsAdjustWaveDelay(ms->selectedWave, -10.0f);
                else if (sym == SDLK_UP && ms->waveCount > 0)
                    ms->selectedWave = (ms->selectedWave <= 0) ? (ms->waveCount - 1) : (ms->selectedWave - 1);
                else if (sym == SDLK_DOWN && ms->waveCount > 0)
                    ms->selectedWave = (ms->selectedWave + 1) % ms->waveCount;
                return TRUE;
            }
            if (edMenuMode == ED_MENU_SHIP_IMPORT_LIST)
            {
                sdword cnt = shipEditorGetFactionShipCount(seImportFaction);
                sdword visRows = 14;
                if (sym == SDLK_TAB || sym == SDLK_LEFT || sym == SDLK_RIGHT)
                {
                    seImportFaction = (seImportFaction == 0) ? 1 : 0;
                    seImportSel = 0;
                    seImportScroll = 0;
                }
                else if (cnt > 0 && sym == SDLK_UP)
                {
                    seImportSel = (seImportSel + cnt - 1) % cnt;
                }
                else if (cnt > 0 && sym == SDLK_DOWN)
                {
                    seImportSel = (seImportSel + 1) % cnt;
                }
                else if (cnt > 0 && sym == SDLK_PAGEUP)
                {
                    seImportSel -= visRows;
                    if (seImportSel < 0) seImportSel = 0;
                }
                else if (cnt > 0 && sym == SDLK_PAGEDOWN)
                {
                    seImportSel += visRows;
                    if (seImportSel >= cnt) seImportSel = cnt - 1;
                }
                else if (cnt > 0 && (sym == SDLK_RETURN || sym == SDLK_KP_ENTER))
                {
                    seImportFromCatalog(seImportFaction, seImportSel);
                    edMenuClose();
                }
                else if (sym == SDLK_c)
                {
                    snprintf(edPromptBuf, sizeof(edPromptBuf), "%s/%s",
                             shipEditorGetFactionSlug(seImportFaction),
                             shipEditorGetFactionShipName(seImportFaction, seImportSel));
                    edPromptBegin(ED_MENU_SHIP_IMPORT);
                }
                if (seImportSel < seImportScroll) seImportScroll = seImportSel;
                if (seImportSel >= seImportScroll + visRows) seImportScroll = seImportSel - visRows + 1;
                return TRUE;
            }
            if (edMenuMode == ED_MENU_IMPORT_TYPE_PROMPT)
            {
                const char *mpRoot = filePathPrepend("MultiPlayer", FF_HomeworldDataPath);
                if (sym == SDLK_1 || sym == SDLK_s)
                {
                    edStartSkirmishImportWithCheck(edPendingImportPath);
                    return TRUE;
                }
                else if (sym == SDLK_2 || sym == SDLK_c)
                {
                    if (editorImportMapAs(edPendingImportPath, mpRoot, ED_MAP_TYPE_CAMPAIGN, NULL))
                    {
                        edLastTemplateIdx = -1;
                        if (gameIsRunning) edReloadLiveMission();
                    }
                    edMenuClose();
                    return TRUE;
                }
                else if (sym == SDLK_ESCAPE)
                {
                    edMenuMode = ED_MENU_MAIN;
                    return TRUE;
                }
                return TRUE;
            }
            if (edMenuMode == ED_MENU_SKIRMISH)
            {
                sdword cnt = editorGetSkirmishMapCount();
                sdword visRows = 14;
                if (cnt > 0)
                {
                    if (sym == SDLK_UP)
                    {
                        edSkirmishSel = (edSkirmishSel + cnt - 1) % cnt;
                    }
                    else if (sym == SDLK_DOWN)
                    {
                        edSkirmishSel = (edSkirmishSel + 1) % cnt;
                    }
                    else if (sym == SDLK_PAGEUP)
                    {
                        edSkirmishSel -= visRows;
                        if (edSkirmishSel < 0) edSkirmishSel = 0;
                    }
                    else if (sym == SDLK_PAGEDOWN)
                    {
                        edSkirmishSel += visRows;
                        if (edSkirmishSel >= cnt) edSkirmishSel = cnt - 1;
                    }
                    else if (sym == SDLK_RETURN || sym == SDLK_KP_ENTER)
                    {
                        edBeginTemplateNamePrompt(edSkirmishSel);
                        return TRUE;
                    }
                    else if (sym == SDLK_o)
                    {
                        edLastTemplateIdx = -1;
                        if (editorOpenSkirmishMap(edSkirmishSel))
                        {
                            edReloadLiveMission();
                        }
                        edMenuClose();
                        return TRUE;
                    }
                    if (edSkirmishSel < edSkirmishScroll) edSkirmishScroll = edSkirmishSel;
                    if (edSkirmishSel >= edSkirmishScroll + visRows) edSkirmishScroll = edSkirmishSel - visRows + 1;
                }
                return TRUE;
            }
            if (edMenuMode == ED_MENU_MAIN)
            {
                const char *labels[ED_MAIN_MENU_MAX_ITEMS];
                EditorMainMenuAction actions[ED_MAIN_MENU_MAX_ITEMS];
                sdword count = edMainMenuGetItems(labels, actions);
                if (edMenuSel >= count) edMenuSel = count - 1;
                if (sym == SDLK_UP)
                {
                    edMenuSel = (edMenuSel + count - 1) % count;
                }
                else if (sym == SDLK_DOWN)
                {
                    edMenuSel = (edMenuSel + 1) % count;
                }
                else if (sym == SDLK_RETURN || sym == SDLK_KP_ENTER)
                {
                    edMenuActivateItem(edMenuSel);
                }
                else if (sym >= SDLK_1 && sym <= SDLK_9)
                {
                    sdword idx = (sdword)(sym - SDLK_1);
                    if (idx < count)
                    {
                        edMenuActivateItem(idx);
                    }
                }
                else if (sym == SDLK_0 && count >= 10)
                {
                    edMenuActivateItem(9);
                }
                return TRUE;
            }
            if (shipEditorIsActive())
            {
                SDL_Keymod mod = SDL_GetModState();
                bool32 ctrl = (mod & KMOD_CTRL) ? TRUE : FALSE;
                ShipEditorState *se = shipEditorGet();
                if (sym == SDLK_i)
                {
                    seOpenImportListMenu();
                }
                else if (sym == SDLK_s && ctrl)
                {
                    seBuildDefaultExportPath(edPromptBuf, sizeof(edPromptBuf));
                    edPromptBegin(ED_MENU_SHIP_EXPORT);
                }
                else if (sym == SDLK_z && ctrl)
                {
                    shipEditorUndo();
                }
                else if (sym == SDLK_a)
                {
                    shipEditorAddGun();
                }
                else if (sym == SDLK_c)
                {
                    shipEditorDuplicateSelectedGun();
                }
                else if (sym == SDLK_m)
                {
                    shipEditorDuplicateSelectedGunMirroredX();
                }
                else if (sym == SDLK_DELETE || sym == SDLK_BACKSPACE)
                {
                    shipEditorRemoveSelectedGun();
                }
                else if (sym == SDLK_t)
                {
                    shipEditorCycleSelectedGunType(1);
                }
                else if (sym == SDLK_r)
                {
                    shipEditorCycleResearchContext();
                }
                else if (sym == SDLK_EQUALS || sym == SDLK_PLUS)
                {
                    shipEditorAdjustSelectedGunDamage(5.0f);
                }
                else if (sym == SDLK_MINUS)
                {
                    shipEditorAdjustSelectedGunDamage(-5.0f);
                }
                else if (sym == SDLK_PERIOD)
                {
                    shipEditorAdjustSelectedGunRange(200.0f);
                }
                else if (sym == SDLK_COMMA)
                {
                    shipEditorAdjustSelectedGunRange(-200.0f);
                }
                else if (sym == SDLK_RIGHT)
                {
                    shipEditorAdjustSelectedGunOffset(se->offsetStep, 0.0f, 0.0f);
                }
                else if (sym == SDLK_LEFT)
                {
                    shipEditorAdjustSelectedGunOffset(-se->offsetStep, 0.0f, 0.0f);
                }
                else if (sym == SDLK_UP)
                {
                    shipEditorAdjustSelectedGunOffset(0.0f, se->offsetStep, 0.0f);
                }
                else if (sym == SDLK_DOWN)
                {
                    shipEditorAdjustSelectedGunOffset(0.0f, -se->offsetStep, 0.0f);
                }
                else if (sym == SDLK_PAGEUP)
                {
                    shipEditorAdjustSelectedGunOffset(0.0f, 0.0f, se->offsetStep);
                }
                else if (sym == SDLK_PAGEDOWN)
                {
                    shipEditorAdjustSelectedGunOffset(0.0f, 0.0f, -se->offsetStep);
                }
                else if (sym == SDLK_SPACE)
                {
                    shipEditorToggleTech(se->selectedTech);
                }
                else if (sym == SDLK_LEFTBRACKET)
                {
                    se->selectedTech = (se->selectedTech + shipDocGetTechCount() - 1) % shipDocGetTechCount();
                    if (se->selectedTech < se->techScroll) se->techScroll = se->selectedTech;
                }
                else if (sym == SDLK_RIGHTBRACKET)
                {
                    se->selectedTech = (se->selectedTech + 1) % shipDocGetTechCount();
                    if (se->selectedTech >= se->techScroll + 16) se->techScroll = se->selectedTech - 15;
                }
                return TRUE;
            }
            {
                EditorKey key = edMapKey(&event->key);
                if (sym == SDLK_F6)
                {
                    edOpenGotoPrompt(ed);
                    return TRUE;
                }
                if (key == ED_KEY_SAVE && ed->docPath[0] == '\0')
                {
                    snprintf(edPromptBuf, sizeof(edPromptBuf), "custom_map.level");
                    edPromptBegin(ED_MENU_SAVE_PROMPT);
                }
                else if (key != ED_KEY_NONE)
                {
                    sdword prevSel = ed->selected;
                    bool32 prevWasDerelict = FALSE;
                    LevelDerelictInfo prevDerelict;
                    if (key == ED_KEY_DELETE && prevSel >= 0)
                    {
                        memset(&prevDerelict, 0, sizeof(prevDerelict));
                        if (levelDocGetDerelict(&ed->doc, prevSel, &prevDerelict))
                        {
                            prevWasDerelict = TRUE;
                        }
                    }
                    if (editorHandleKey(key))
                    {
                        if (key == ED_KEY_NEXT_CAMPAIGN || key == ED_KEY_NEXT_MISSION)
                        {
                            edReloadLiveMission();
                        }
                        else if (key == ED_KEY_MAP_PARAM_UP || key == ED_KEY_MAP_PARAM_DOWN || key == ED_KEY_UNDO)
                        {
                            edSyncLiveMapSize(ed);
                            edApplyLiveSkybox(ed, FALSE);
                        }
                        else if (key == ED_KEY_PLAYTEST && ed->playtesting && gameIsRunning)
                        {
                            if (universe.curPlayerPtr != NULL && universe.curPlayerPtr->PlayerMothership != NULL)
                            {
                                Camera *cam = &universe.mainCameraCommand.actualcamera;
                                cam->lookatpoint = universe.curPlayerPtr->PlayerMothership->obj.posinfo.position;
                                if (cam->distance > 12000.0f) cam->distance = 6000.0f;
                                cameraSetEyePosition(cam);
                                ccFocusOnPlayersMothership(&universe.mainCameraCommand, curPlayer);
                                edSyncLiveCamera(ed);
                            }
                        }
                        else if (key == ED_KEY_DELETE && gameIsRunning && prevSel >= 0)
                        {
                            edEnsureLiveOpsRegistered();
                            editorClearEntityLive(prevSel);
                            if (prevWasDerelict)
                            {
                                levelDeleteLiveDerelictNear(prevDerelict.derelictType, prevDerelict.position);
                            }
                            edResyncHazardZonesFromDoc(&ed->doc);
                        }
                        else if (key == ED_KEY_ADD_RESOURCE ||
                                 key == ED_KEY_ADD_SHIP ||
                                 key == ED_KEY_ADD_DERELICT ||
                                 key == ED_KEY_ADD_HAZARD ||
                                 key == ED_KEY_CYCLE_RESOURCE_RENDER ||
                                 key == ED_KEY_CYCLE_SHIPTYPE ||
                                 key == ED_KEY_CYCLE_RACE ||
                                 key == ED_KEY_COUNT_UP ||
                                 key == ED_KEY_COUNT_DOWN ||
                                 key == ED_KEY_RU_UP ||
                                 key == ED_KEY_RU_DOWN ||
                                 key == ED_KEY_ROT_Y_UP ||
                                 key == ED_KEY_ROT_Y_DOWN ||
                                 key == ED_KEY_ROT_Z_UP ||
                                 key == ED_KEY_ROT_Z_DOWN ||
                                 key == ED_KEY_MOVE_PX || key == ED_KEY_MOVE_NX ||
                                 key == ED_KEY_MOVE_PY || key == ED_KEY_MOVE_NY ||
                                 key == ED_KEY_MOVE_PZ || key == ED_KEY_MOVE_NZ)
                        {
                            edSyncSelectedEntityLive();
                        }
                    }
                }
                if (ed->playtesting && key == ED_KEY_NONE)
                {
                    return FALSE;
                }
            }
            return TRUE;
        }
        case SDL_KEYUP:
            if (edMenuMode == ED_MENU_NONE && ed->playtesting && edMapKey(&event->key) == ED_KEY_NONE)
            {
                return FALSE;
            }
            return TRUE;

        case SDL_MOUSEWHEEL:
            if (edMenuMode != ED_MENU_NONE) return TRUE;
            if (shipEditorIsActive())
            {
                seViewZoom *= (event->wheel.y > 0 ? 0.88f : 1.14f);
                if (seViewZoom < 0.35f) seViewZoom = 0.35f;
                if (seViewZoom > 6.0f) seViewZoom = 6.0f;
                return TRUE;
            }
            if (!shipEditorIsActive())
            {
                sdword mx = mouseCursorX();
                sdword my = mouseCursorY();
                sdword ox0, oy0, ox1, oy1;
                sdword cx0, cy0, cx1, cy1;
                edGetOutlinerRect(MAIN_WindowWidth, MAIN_WindowHeight, &ox0, &oy0, &ox1, &oy1);
                edGetCampaignPanelRect(MAIN_WindowWidth, MAIN_WindowHeight, &cx0, &cy0, &cx1, &cy1);
                if (mx >= ox0 && mx <= ox1 && my >= oy0 && my <= oy1)
                {
                    editorOutlinerScrollBy(event->wheel.y > 0 ? -3 : 3, edOutlinerVisibleRows);
                    return TRUE;
                }
                if (editorIsSkirmishMode() && mx >= cx0 && mx <= cx1 && my >= cy0 && my <= cy1)
                {
                    editorSkirmishScrollBy(event->wheel.y > 0 ? -3 : 3, edSkirmishVisibleRows);
                    return TRUE;
                }
            }
            editorZoom(event->wheel.y > 0 ? 0.85f : 1.18f);
            return TRUE;

        case SDL_MOUSEMOTION:
            /* never consume motion: the engine cursor still has to track */
            if (edMenuMode != ED_MENU_NONE) return FALSE;
            if (edDraggingOutlinerScroll && (event->motion.state & SDL_BUTTON_LMASK))
            {
                edOutlinerScrollbarSetFromY(mouseCursorY());
                return FALSE;
            }
            if (shipEditorIsActive() && seDraggingGun && (event->motion.state & SDL_BUTTON_LMASK))
            {
                ShipEditorState *se = shipEditorGet();
                real32 wp[3];
                if (se->selectedGun >= 0 &&
                    editorUnprojectToPlane(ed, mouseCursorX(), mouseCursorY(), MAIN_WindowWidth, MAIN_WindowHeight, seDragGunPlaneZ, wp))
                {
                    shipDocSetGunFieldFloat(&se->doc, se->selectedGun, "OffsetX", wp[0] - sePreviewOrigin[0]);
                    shipDocSetGunFieldFloat(&se->doc, se->selectedGun, "OffsetY", wp[1] - sePreviewOrigin[1]);
                    shipDocSetGunFieldFloat(&se->doc, se->selectedGun, "OffsetZ", wp[2] - sePreviewOrigin[2]);
                    se->dirty = TRUE;
                }
                return FALSE;
            }
            if (edDraggingFromPalette && (event->motion.state & SDL_BUTTON_LMASK) &&
                edPaletteDragPreset >= 0 && edPaletteDragPreset < ED_RES_PRESET_COUNT)
            {
                sdword mx = mouseCursorX();
                sdword my = mouseCursorY();
                sdword px0, py0, px1, py1;
                edGetBottomPanelRect(&px0, &py0, &px1, &py1);
                if (mx < px0 || mx > px1 || my < py0 || my > py1)
                {
                    const EdResourcePreset *pr = &kEdResourcePresets[edPaletteDragPreset];
                    real32 planeZ = ed->camTarget[2];
                    real32 wp[3];
                    sdword placed;
                    if (!editorUnprojectToPlane(ed, mx, my, MAIN_WindowWidth, MAIN_WindowHeight, planeZ, wp))
                    {
                        wp[0] = ed->camTarget[0];
                        wp[1] = ed->camTarget[1];
                        wp[2] = planeZ;
                    }
                    editorPushUndo();
                    placed = levelDocAddResource(&ed->doc, pr->objType, wp,
                                                 pr->layout, pr->distFile,
                                                 pr->count, pr->radius);
                    if (placed >= 0)
                    {
                        editorSelect(placed);
                        edDraggingEntity = TRUE;
                        edDragPlaneZ = wp[2];
                        edDragStartPos[0] = wp[0];
                        edDragStartPos[1] = wp[1];
                        edDragStartPos[2] = wp[2];
                        edDragStartMouseX = mx;
                        edDragStartMouseY = my;
                        edActiveDragAxis = edGetDragAxisFromMod(SDL_GetModState());
                        edPlacedResourceIdx = placed;
                        snprintf(ed->status, sizeof(ed->status), "Placing %s", pr->label);
                    }
                    edDraggingFromPalette = FALSE;
                    edPaletteDragPreset = -1;
                }
                return FALSE;
            }
            if (edDraggingDerelictFromPalette && (event->motion.state & SDL_BUTTON_LMASK) &&
                edPaletteDragDerelict >= 0 && edPaletteDragDerelict < edGetDerelictCount())
            {
                sdword mx = mouseCursorX();
                sdword my = mouseCursorY();
                sdword px0, py0, px1, py1;
                edGetBottomPanelRect(&px0, &py0, &px1, &py1);
                if (mx < px0 || mx > px1 || my < py0 || my > py1)
                {
                    const char *dtype = edGetDerelictNameAt(edPaletteDragDerelict);
                    real32 planeZ = ed->camTarget[2];
                    real32 wp[3];
                    sdword placed;
                    if (dtype == NULL)
                    {
                        edDraggingDerelictFromPalette = FALSE;
                        edPaletteDragDerelict = -1;
                        return FALSE;
                    }
                    if (!editorUnprojectToPlane(ed, mx, my, MAIN_WindowWidth, MAIN_WindowHeight, planeZ, wp))
                    {
                        wp[0] = ed->camTarget[0];
                        wp[1] = ed->camTarget[1];
                        wp[2] = planeZ;
                    }
                    editorPushUndo();
                    placed = levelDocAddDerelict(&ed->doc, dtype, wp, 0.0f, 0.0f);
                    if (placed >= 0)
                    {
                        editorSelect(placed);
                        edDraggingEntity = TRUE;
                        edDragPlaneZ = wp[2];
                        edDragStartPos[0] = wp[0];
                        edDragStartPos[1] = wp[1];
                        edDragStartPos[2] = wp[2];
                        edDragStartMouseX = mx;
                        edDragStartMouseY = my;
                        edActiveDragAxis = edGetDragAxisFromMod(SDL_GetModState());
                        edPlacedResourceIdx = placed;
                        snprintf(ed->status, sizeof(ed->status), "Placing %s", dtype);
                    }
                    edDraggingDerelictFromPalette = FALSE;
                    edPaletteDragDerelict = -1;
                }
                return FALSE;
            }
            if (edDraggingShipFromPalette && (event->motion.state & SDL_BUTTON_LMASK) &&
                edPaletteDragShip >= 0 && edPaletteDragShip < edGetShipCount())
            {
                sdword mx = mouseCursorX();
                sdword my = mouseCursorY();
                sdword px0, py0, px1, py1;
                edGetBottomPanelRect(&px0, &py0, &px1, &py1);
                if (mx < px0 || mx > px1 || my < py0 || my > py1)
                {
                    ShipType dragSt = edGetShipTypeAt(edPaletteDragShip);
                    const char *stype = ((sdword)dragSt >= 0) ? ShipTypeToStr(dragSt) : NULL;
                    const char *race = ShipRaceToStr((ShipRace)edSelectedShipRace);
                    real32 planeZ = ed->camTarget[2];
                    real32 wp[3];
                    sdword placed;
                    if (stype == NULL || race == NULL)
                    {
                        edDraggingShipFromPalette = FALSE;
                        edPaletteDragShip = -1;
                        return FALSE;
                    }
                    if (!editorUnprojectToPlane(ed, mx, my, MAIN_WindowWidth, MAIN_WindowHeight, planeZ, wp))
                    {
                        wp[0] = ed->camTarget[0];
                        wp[1] = ed->camTarget[1];
                        wp[2] = planeZ;
                    }
                    editorPushUndo();
                    if (editorIsSkirmishMode())
                    {
                        if (edIsMinorFactionSelected() && edShipToResourceSphere)
                        {
                            editorAddShipToResourceSphere(race, stype, wp, 0.0f, 1);
                        }
                        else if (ed->docPath[0] != '\0')
                        {
                            sdword pSlot = (edSelectedShipRace >= 0 && edSelectedShipRace < 8) ? edSelectedShipRace : 0;
                            if (strcasecmp(stype, "Mothership") == 0)
                            {
                                editorSyncMothershipMissionSphere(pSlot, race, wp, 0.0f, TRUE);
                            }
                            else
                            {
                                editorAddShipToMissionSphere(pSlot, race, stype, wp, 0.0f, 1);
                            }
                        }
                        else
                        {
                            levelDocAddShip(&ed->doc, "", wp, 0.0f, race, stype, 1);
                        }
                        placed = levelDocAddTransientEntry(&ed->doc, "Ships", "");
                        if (placed >= 0)
                        {
                            char tmpArgs[256];
                            snprintf(tmpArgs, sizeof(tmpArgs), ",%.1f,%.1f,%.1f,0.0,%s,%s,1,NULL_FORMATION|?|?,0,?",
                                     (double)wp[0], (double)wp[1], (double)wp[2], race, stype);
                            levelDocSetArgs(&ed->doc, placed, tmpArgs);
                        }
                    }
                    else
                    {
                        placed = levelDocAddShip(&ed->doc, "", wp, 0.0f, race, stype, 1);
                    }
                    if (placed >= 0)
                    {
                        editorSelect(placed);
                        edDraggingEntity = TRUE;
                        edDragPlaneZ = wp[2];
                        edDragStartPos[0] = wp[0];
                        edDragStartPos[1] = wp[1];
                        edDragStartPos[2] = wp[2];
                        edDragStartMouseX = mx;
                        edDragStartMouseY = my;
                        edActiveDragAxis = edGetDragAxisFromMod(SDL_GetModState());
                        edPlacedResourceIdx = placed;
                        snprintf(ed->status, sizeof(ed->status), "Placing %s/%s", race, stype);
                    }
                    edDraggingShipFromPalette = FALSE;
                    edPaletteDragShip = -1;
                }
                return FALSE;
            }
            if (edDraggingEntity && (event->motion.state & SDL_BUTTON_LMASK) && ed->selected >= 0)
            {
                SDL_Keymod mod = SDL_GetModState();
                sdword axis = edGetDragAxisFromMod(mod);
                sdword mx = mouseCursorX();
                sdword my = mouseCursorY();
                real32 wp[3];
                edActiveDragAxis = axis;
                if (axis == 3)
                {
                    /* Z-axis: vertical mouse drag scaled by camera distance */
                    wp[0] = edDragStartPos[0];
                    wp[1] = edDragStartPos[1];
                    wp[2] = edDragStartPos[2] + (real32)(edDragStartMouseY - my) * (ed->camDist * 0.002f);
                    levelDocSetPosition(&ed->doc, ed->selected, wp);
                    snprintf(ed->status, sizeof(ed->status), "Dragging Z-axis: %.0f", (double)wp[2]);
                }
                else if (editorUnprojectToPlane(ed, mx, my, MAIN_WindowWidth, MAIN_WindowHeight, edDragPlaneZ, wp))
                {
                    if (axis == 1)
                    {
                        wp[1] = edDragStartPos[1];
                        wp[2] = edDragStartPos[2];
                        snprintf(ed->status, sizeof(ed->status), "Dragging X-axis: %.0f", (double)wp[0]);
                    }
                    else if (axis == 2)
                    {
                        wp[0] = edDragStartPos[0];
                        wp[2] = edDragStartPos[2];
                        snprintf(ed->status, sizeof(ed->status), "Dragging Y-axis: %.0f", (double)wp[1]);
                    }
                    levelDocSetPosition(&ed->doc, ed->selected, wp);
                }
            }
            else if (event->motion.state & SDL_BUTTON_RMASK)
            {
                editorOrbit(-(real32)event->motion.xrel * 0.008f, (real32)event->motion.yrel * 0.008f);
            }
            else if (event->motion.state & SDL_BUTTON_MMASK)
            {
                editorPan((real32)event->motion.xrel, (real32)event->motion.yrel);
            }
            return FALSE;

        case SDL_MOUSEBUTTONDOWN:
            if (event->button.button == SDL_BUTTON_LEFT)
            {
                sdword mx = mouseCursorX();
                sdword my = mouseCursorY();
                if (edMenuMode == ED_MENU_MAIN)
                {
                    const char *labels[ED_MAIN_MENU_MAX_ITEMS];
                    EditorMainMenuAction actions[ED_MAIN_MENU_MAX_ITEMS];
                    sdword count = edMainMenuGetItems(labels, actions);
                    sdword bw = 280;
                    sdword btnH = 28;
                    sdword btnStep = 36;
                    sdword bh = 56 + count * btnStep;
                    sdword bx0 = (MAIN_WindowWidth - bw) / 2;
                    sdword by0 = (MAIN_WindowHeight - bh) / 2;
                    sdword btnX0 = bx0 + 20;
                    sdword btnX1 = bx0 + bw - 20;
                    sdword btnY0 = by0 + 42;
                    sdword i;
                    for (i = 0; i < count; i++)
                    {
                        sdword y0 = btnY0 + i * btnStep;
                        if (mx >= btnX0 && mx <= btnX1 && my >= y0 && my <= y0 + btnH)
                        {
                            edMenuActivateItem(i);
                            break;
                        }
                    }
                    return TRUE;
                }
                if (edMenuMode == ED_MENU_MISSION_SETTINGS)
                {
                    MissionSettingsState *ms = missionSettingsGet();
                    sdword bw = (MAIN_WindowWidth - 32 < 680) ? (MAIN_WindowWidth - 32) : 680;
                    sdword bh = (MAIN_WindowHeight - 40 < 440) ? (MAIN_WindowHeight - 40) : 440;
                    sdword bx0 = (MAIN_WindowWidth - bw) / 2;
                    sdword by0 = (MAIN_WindowHeight - bh) / 2;
                    if (mx >= bx0 + 16 && mx <= bx0 + bw - 16 && my >= msMetaY0 && my < msMetaY0 + 9 * edRowHeight)
                    {
                        sdword row = (my - msMetaY0) / edRowHeight;
                        if (row == 1 || row == 2 || row == 3 || row == 4 || row == 5 || row == 8)
                        {
                            msEditFieldIdx = row;
                            switch (row)
                            {
                                case 1: snprintf(edPromptBuf, sizeof(edPromptBuf), "%s", ms->openingVideo); break;
                                case 2: snprintf(edPromptBuf, sizeof(edPromptBuf), "%s", ms->endingVideo); break;
                                case 3: snprintf(edPromptBuf, sizeof(edPromptBuf), "%s", ms->introNis); break;
                                case 4: snprintf(edPromptBuf, sizeof(edPromptBuf), "%d", (int)ms->musicTrack); break;
                                case 5: snprintf(edPromptBuf, sizeof(edPromptBuf), "%s", ms->nextMission); break;
                                case 8: snprintf(edPromptBuf, sizeof(edPromptBuf), "%s", ms->scriptFile); break;
                                default: edPromptBuf[0] = '\0'; break;
                            }
                            edPromptBegin(ED_MENU_MISSION_EDIT_FIELD);
                        }
                        else if (row == 6) missionSettingsCycleWinKind(1);
                        else if (row == 7) missionSettingsCycleLossKind(1);
                        return TRUE;
                    }
                    if (mx >= bx0 + 16 && mx <= bx0 + bw - 16 && my >= msWaveY0 && my < by0 + bh - 46)
                    {
                        sdword row = (my - msWaveY0) / edRowHeight;
                        if (row >= 0 && row < ms->waveCount)
                        {
                            ms->selectedWave = row;
                        }
                        return TRUE;
                    }
                    if (my >= by0 + bh - 40 && my <= by0 + bh - 8)
                    {
                        if (mx >= bx0 + 16 && mx < bx0 + 156)
                        {
                            missionSettingsAddWave(30.0f, "R2", "HeavyInterceptor", 3, "EnemySpawn1");
                        }
                        else if (mx >= bx0 + 168 && mx < bx0 + 348)
                        {
                            const char *home = getenv("HOME");
                            char sPath[MS_ED_PATH_MAX];
                            char cPath[MS_ED_PATH_MAX];
                            snprintf(sPath, sizeof(sPath), "%s/homeworld-maps/%s.script", home ? home : ".", ms->missionId);
                            snprintf(cPath, sizeof(cPath), "%s/homeworld-maps/%s_campaign.toml", home ? home : ".", ms->missionId);
                            missionSettingsExportScript(sPath);
                            missionSettingsExportCampaignToml(cPath);
                        }
                        else
                        {
                            missionSettingsApplyToCurrentMission();
                            edMenuClose();
                        }
                    }
                    return TRUE;
                }
                if (edMenuMode == ED_MENU_SHIP_IMPORT_LIST)
                {
                    sdword cnt = shipEditorGetFactionShipCount(seImportFaction);
                    sdword visRows = 14;
                    sdword bw = (MAIN_WindowWidth - 32 < 520) ? (MAIN_WindowWidth - 32) : 520;
                    sdword bh = 74 + visRows * (edRowHeight + 2) + 46;
                    sdword bx0 = (MAIN_WindowWidth - bw) / 2;
                    sdword by0 = (MAIN_WindowHeight - bh) / 2;
                    sdword tabY0 = by0 + 34;
                    sdword tabY1 = tabY0 + 24;
                    sdword listY0 = by0 + 66;
                    sdword listY1 = listY0 + visRows * (edRowHeight + 2);
                    if (my >= tabY0 && my <= tabY1)
                    {
                        if (mx >= bx0 + 16 && mx < bx0 + 180)
                        {
                            seImportFaction = 0;
                            seImportSel = 0;
                            seImportScroll = 0;
                        }
                        else if (mx >= bx0 + 190 && mx < bx0 + 354)
                        {
                            seImportFaction = 1;
                            seImportSel = 0;
                            seImportScroll = 0;
                        }
                        return TRUE;
                    }
                    if (mx >= bx0 + 12 && mx <= bx0 + bw - 12 && my >= listY0 && my < listY1 && cnt > 0)
                    {
                        sdword row = (my - listY0) / (edRowHeight + 2);
                        sdword idx = seImportScroll + row;
                        if (idx >= 0 && idx < cnt)
                        {
                            seImportSel = idx;
                            seImportFromCatalog(seImportFaction, seImportSel);
                            edMenuClose();
                        }
                        return TRUE;
                    }
                    if (my >= by0 + bh - 40 && my <= by0 + bh - 8)
                    {
                        if (mx >= bx0 + 16 && mx < bx0 + 156 && cnt > 0)
                        {
                            seImportFromCatalog(seImportFaction, seImportSel);
                            edMenuClose();
                        }
                        else if (mx >= bx0 + 168 && mx < bx0 + 328)
                        {
                            snprintf(edPromptBuf, sizeof(edPromptBuf), "%s/%s",
                                     shipEditorGetFactionSlug(seImportFaction),
                                     shipEditorGetFactionShipName(seImportFaction, seImportSel));
                            edPromptBegin(ED_MENU_SHIP_IMPORT);
                        }
                        else
                        {
                            edMenuClose();
                        }
                    }
                    return TRUE;
                }
                if (edMenuMode == ED_MENU_IMPORT_TYPE_PROMPT)
                {
                    sdword bw = 360, bh = 160;
                    sdword bx0 = (MAIN_WindowWidth - bw) / 2;
                    sdword by0 = (MAIN_WindowHeight - bh) / 2;
                    rectangle skBtn = { bx0 + 20, by0 + 82, bx0 + 174, by0 + 110 };
                    rectangle cpBtn = { bx0 + 186, by0 + 82, bx0 + 340, by0 + 110 };
                    rectangle cancelBtn = { bx0 + bw / 2 - 54, by0 + 122, bx0 + bw / 2 + 54, by0 + 148 };
                    const char *mpRoot = filePathPrepend("MultiPlayer", FF_HomeworldDataPath);
                    if (edRectContains(skBtn, mx, my))
                    {
                        edStartSkirmishImportWithCheck(edPendingImportPath);
                    }
                    else if (edRectContains(cpBtn, mx, my))
                    {
                        if (editorImportMapAs(edPendingImportPath, mpRoot, ED_MAP_TYPE_CAMPAIGN, NULL))
                        {
                            edLastTemplateIdx = -1;
                            if (gameIsRunning) edReloadLiveMission();
                        }
                        edMenuClose();
                    }
                    else if (edRectContains(cancelBtn, mx, my))
                    {
                        edMenuClose();
                    }
                    return TRUE;
                }
                if (edMenuMode == ED_MENU_SKIRMISH)
                {
                    sdword cnt = editorGetSkirmishMapCount();
                    sdword visRows = 14;
                    sdword bw = (MAIN_WindowWidth - 32 < 580) ? (MAIN_WindowWidth - 32) : 580;
                    sdword bh = 44 + visRows * (edRowHeight + 2) + 46;
                    sdword bx0 = (MAIN_WindowWidth - bw) / 2;
                    sdword by0 = (MAIN_WindowHeight - bh) / 2;
                    sdword listY0 = by0 + 36;
                    sdword listY1 = listY0 + visRows * (edRowHeight + 2);
                    if (mx >= bx0 + 12 && mx <= bx0 + bw - 12 && my >= listY0 && my < listY1 && cnt > 0)
                    {
                        sdword row = (my - listY0) / (edRowHeight + 2);
                        sdword idx = edSkirmishScroll + row;
                        if (idx >= 0 && idx < cnt)
                        {
                            edSkirmishSel = idx;
                            edBeginTemplateNamePrompt(edSkirmishSel);
                        }
                        return TRUE;
                    }
                    if (my >= by0 + bh - 40 && my <= by0 + bh - 8)
                    {
                        if (mx >= bx0 + 16 && mx < bx0 + 176 && cnt > 0)
                        {
                            edBeginTemplateNamePrompt(edSkirmishSel);
                        }
                        else if (mx >= bx0 + 188 && mx < bx0 + 348 && cnt > 0)
                        {
                            edLastTemplateIdx = -1;
                            if (editorOpenSkirmishMap(edSkirmishSel))
                            {
                                edReloadLiveMission();
                            }
                            edMenuClose();
                        }
                        else
                        {
                            edMenuMode = ED_MENU_MAIN;
                        }
                    }
                    return TRUE;
                }
                if (edMenuMode == ED_MENU_KEYBINDINGS)
                {
                    edMenuMode = ED_MENU_MAIN;
                    return TRUE;
                }
                if (edMenuMode == ED_MENU_CONFIRM_REMOVE_MAP)
                {
                    sdword bw = 420, bh = 156;
                    sdword bx0 = (MAIN_WindowWidth - bw) / 2;
                    sdword by0 = (MAIN_WindowHeight - bh) / 2;
                    bool32 isCust = editorIsSkirmishMapCustom(ed->skirmishIndex);
                    rectangle delBtn = { bx0 + 16, by0 + bh - 38, bx0 + 150, by0 + bh - 12 };
                    rectangle hideBtn = { bx0 + 160, by0 + bh - 38, bx0 + 294, by0 + bh - 12 };
                    rectangle cancelBtn = { bx0 + bw - 116, by0 + bh - 38, bx0 + bw - 16, by0 + bh - 12 };
                    if (isCust && edRectContains(delBtn, mx, my))
                    {
                        editorRemoveSkirmishMap(ed->skirmishIndex, TRUE);
                        edMenuClose();
                    }
                    else if (edRectContains(isCust ? hideBtn : delBtn, mx, my))
                    {
                        editorRemoveSkirmishMap(ed->skirmishIndex, FALSE);
                        edMenuClose();
                    }
                    else if (edRectContains(cancelBtn, mx, my))
                    {
                        edMenuClose();
                    }
                    return TRUE;
                }
                if (edMenuIsTextPrompt(edMenuMode))
                {
                    rectangle okBtn, cancelBtn;
                    edGetPromptButtonRects(MAIN_WindowWidth, MAIN_WindowHeight, &okBtn, &cancelBtn);
                    if (edRectContains(okBtn, mx, my))
                    {
                        edPromptConfirm(ed);
                    }
                    else if (edRectContains(cancelBtn, mx, my))
                    {
                        edPromptCancel();
                    }
                    return TRUE;
                }
                if (edMenuMode != ED_MENU_NONE)
                {
                    return TRUE;
                }
                if (shipEditorIsActive())
                {
                    ShipEditorState *se = shipEditorGet();
                    if (mx < 360 && my >= seGunY0 && my <= MAIN_WindowHeight - 40)
                    {
                        sdword row = (my - seGunY0) / edRowHeight;
                        if (row >= 0 && row < EDUI_MAX_ROWS && seGunRowMap[row] >= 0)
                        {
                            shipEditorSelectGun(seGunRowMap[row]);
                        }
                    }
                    else if (mx >= MAIN_WindowWidth - 460 && my >= seInspectorY0 && my < seInspectorY0 + 9 * edRowHeight && se->hasDoc)
                    {
                        sdword row = (my - seInspectorY0) / edRowHeight;
                        if (row == 1)
                        {
                            seEditStatRow = 1;
                            snprintf(edPromptBuf, sizeof(edPromptBuf), "%.0f, %.0f, %.0f",
                                     (double)shipDocGetPropFloat(&se->doc, "maxhealth", 0.0f),
                                     (double)shipDocGetPropFloat(&se->doc, "maxvelocity", 0.0f),
                                     (double)shipDocGetPropFloat(&se->doc, "mass", 0.0f));
                            edPromptBegin(ED_MENU_SHIP_EDIT_STAT);
                        }
                        else if (row == 2)
                        {
                            seEditStatRow = 2;
                            snprintf(edPromptBuf, sizeof(edPromptBuf), "%d, %d, %.0f",
                                     (int)shipDocGetPropInt(&se->doc, "buildCost", 0),
                                     (int)shipDocGetPropInt(&se->doc, "buildTime", 0),
                                     (double)shipDocGetPropFloat(&se->doc, "maxFuel", 0.0f));
                            edPromptBegin(ED_MENU_SHIP_EDIT_STAT);
                        }
                        else if (se->selectedGun >= 0 && row == 4)
                        {
                            shipEditorCycleSelectedGunType(1);
                        }
                        else if (se->selectedGun >= 0 && row == 5)
                        {
                            seEditStatRow = 5;
                            snprintf(edPromptBuf, sizeof(edPromptBuf), "%.1f, %.1f",
                                     (double)shipDocGetGunFieldFloat(&se->doc, se->selectedGun, "DamageLo", 0.0f),
                                     (double)shipDocGetGunFieldFloat(&se->doc, se->selectedGun, "DamageHi", 0.0f));
                            edPromptBegin(ED_MENU_SHIP_EDIT_STAT);
                        }
                        else if (se->selectedGun >= 0 && row == 6)
                        {
                            seEditStatRow = 6;
                            snprintf(edPromptBuf, sizeof(edPromptBuf), "%.0f, %.0f",
                                     (double)shipDocGetGunFieldFloat(&se->doc, se->selectedGun, "BulletRange", 0.0f),
                                     (double)shipDocGetGunFieldFloat(&se->doc, se->selectedGun, "BulletSpeed", 0.0f));
                            edPromptBegin(ED_MENU_SHIP_EDIT_STAT);
                        }
                        else if (se->selectedGun >= 0 && row == 7)
                        {
                            seEditStatRow = 7;
                            snprintf(edPromptBuf, sizeof(edPromptBuf), "%.2f, %.1f, %.1f, %.1f",
                                     (double)shipDocGetGunFieldFloat(&se->doc, se->selectedGun, "FireTime", 0.5f),
                                     (double)shipDocGetGunFieldFloat(&se->doc, se->selectedGun, "OffsetX", 0.0f),
                                     (double)shipDocGetGunFieldFloat(&se->doc, se->selectedGun, "OffsetY", 0.0f),
                                     (double)shipDocGetGunFieldFloat(&se->doc, se->selectedGun, "OffsetZ", 0.0f));
                            edPromptBegin(ED_MENU_SHIP_EDIT_STAT);
                        }
                    }
                    else if (mx >= MAIN_WindowWidth - 460 && my >= seTechY0 && my <= MAIN_WindowHeight - 40)
                    {
                        sdword row = (my - seTechY0) / edRowHeight;
                        if (row >= 0 && row < EDUI_MAX_ROWS && seTechRowMap[row] >= 0)
                        {
                            shipEditorToggleTech(seTechRowMap[row]);
                        }
                    }
                    else if (mx >= 360 && mx < MAIN_WindowWidth - 460)
                    {
                        sdword hit = sePickGunAt(ed, se, mx, my, MAIN_WindowWidth, MAIN_WindowHeight);
                        if (hit >= 0)
                        {
                            real32 wp[3];
                            shipEditorSelectGun(hit);
                            seGunWorldPos(se, hit, wp);
                            shipEditorPushUndo();
                            seDraggingGun = TRUE;
                            seDragGunPlaneZ = wp[2];
                        }
                    }
                    return TRUE;
                }
                {
                    sdword ox0, oy0, ox1, oy1;
                    sdword ix0, iy0, ix1, iy1;
                    sdword cx0, cy0, cx1, cy1;
                    sdword cTabY0, cTabY1, cRowsY0;
                    edGetOutlinerRect(MAIN_WindowWidth, MAIN_WindowHeight, &ox0, &oy0, &ox1, &oy1);
                    edGetInspectorRect(MAIN_WindowWidth, MAIN_WindowHeight, &ix0, &iy0, &ix1, &iy1);
                    edGetCampaignPanelRect(MAIN_WindowWidth, MAIN_WindowHeight, &cx0, &cy0, &cx1, &cy1);
                    cTabY0 = cy0 + 2;
                    cTabY1 = cy0 + edRowHeight + 2;
                    cRowsY0 = cy0 + edRowHeight + 4;
                if (mx >= ox0 && mx <= ox1 && my >= oy0 + edRowHeight + 2 && my < oy0 + 2 * edRowHeight + 4)
                {
                    sdword tabW = (ox1 - ox0 - 4) / 4;
                    sdword rel = (mx - (ox0 + 2)) / tabW;
                    if (rel < 0) rel = 0;
                    if (rel > 3) rel = 3;
                    editorOutlinerSetFilter((EditorOutlinerFilter)rel);
                    return TRUE;
                }
                if (mx >= ox0 && mx <= ox1 && my >= edOutlinerY0 && my <= oy1)
                {
                    sdword totalEntities = editorOutlinerEntityCount();
                    bool32 hasScrollbar = (totalEntities > edOutlinerVisibleRows) ? TRUE : FALSE;
                    if (hasScrollbar && mx >= ox1 - 16)
                    {
                        edDraggingOutlinerScroll = TRUE;
                        edOutlinerScrollbarSetFromY(my);
                        return TRUE;
                    }
                    sdword row = (my - edOutlinerY0) / edRowHeight;
                    if (row >= 0 && row < EDUI_MAX_ROWS && edRowEntry[row] >= 0)
                    {
                        sdword entryIdx = edRowEntry[row];
                        sdword rowY = edOutlinerY0 + row * edRowHeight;
                        rectangle gotoBtn;
                        bool32 clickedGoto;
                        Uint32 now = SDL_GetTicks();
                        bool32 isDouble;
                        edGetOutlinerGotoRect(ox1, rowY, hasScrollbar, &gotoBtn);
                        clickedGoto = (mx >= gotoBtn.x0 && mx <= gotoBtn.x1 &&
                                       my >= gotoBtn.y0 && my <= gotoBtn.y1) ? TRUE : FALSE;
                        isDouble = (event->button.clicks >= 2) ||
                                   (entryIdx == edLastOutlinerClickEntry && (now - edLastOutlinerClickTick) <= 400);
                        edLastOutlinerClickEntry = entryIdx;
                        edLastOutlinerClickTick = now;
                        editorSelect(entryIdx);
                        if (clickedGoto || isDouble)
                        {
                            real32 pos[3];
                            if (levelDocGetPosition(&ed->doc, entryIdx, pos))
                            {
                                edJumpCameraTo(ed, pos[0], pos[1], pos[2]);
                            }
                        }
                    }
                }
                else if (mx >= ix0 && mx <= ix1 && my >= 8 + edRowHeight && my <= iy1)
                {
                    sdword row = (my - (8 + edRowHeight)) / edRowHeight;
                    if (row == edInspectorDocRow)
                    {
                        edShowFullDocPath = !edShowFullDocPath;
                    }
                    else if (row == edInspectorMapNameRow)
                    {
                        if (!editorGetMapTitle(edPromptBuf, sizeof(edPromptBuf)))
                        {
                            edPromptBuf[0] = '\0';
                        }
                        edPromptBegin(ED_MENU_EDIT_MAP_NAME);
                    }
                    else if (row == edInspectorMapDescRow)
                    {
                        if (!editorGetMapDescription(edPromptBuf, sizeof(edPromptBuf)))
                        {
                            edPromptBuf[0] = '\0';
                        }
                        edPromptBegin(ED_MENU_EDIT_MAP_DESC);
                    }
                    else if (row == edInspectorMapSizeRow)
                    {
                        real32 sx, sy, sz;
                        editorGetMapSize(&sx, &sy, &sz);
                        snprintf(edPromptBuf, sizeof(edPromptBuf), "%.0f, %.0f, %.0f",
                                 (double)sx, (double)sy, (double)sz);
                        edPromptBegin(ED_MENU_EDIT_MAP_SIZE);
                    }
                    else if (row == edInspectorBoundsRow)
                    {
                        editorTogglePlayableArea();
                    }
                    else if (ed->selected >= 0 && row == edInspectorPosRow)
                    {
                        real32 p[3];
                        if (levelDocGetPosition(&ed->doc, ed->selected, p))
                        {
                            snprintf(edPromptBuf, sizeof(edPromptBuf), "%.1f, %.1f, %.1f", (double)p[0], (double)p[1], (double)p[2]);
                            edPromptBegin(ED_MENU_EDIT_POS);
                        }
                    }
                    else if (ed->selected >= 0 && row == edInspectorRUsRow)
                    {
                        LevelResourceInfo ri;
                        if (levelDocGetResource(&ed->doc, ed->selected, &ri))
                        {
                            snprintf(edPromptBuf, sizeof(edPromptBuf), "%d", (int)ri.resourceValue);
                            edPromptBegin(ED_MENU_EDIT_RUS);
                        }
                    }
                }
                else if (mx >= cx0 && mx <= cx1 && my >= cTabY0 && my < cRowsY0)
                {
                    sdword midX = cx0 + (cx1 - cx0) / 2;
                    if (mx < midX)
                    {
                        editorSetSkirmishMode(FALSE);
                    }
                    else
                    {
                        editorSetSkirmishMode(TRUE);
                        editorScanSkirmishMaps();
                    }
                }
                else if (mx >= cx0 && mx <= cx1 && my >= cRowsY0 && my <= cy1)
                {
                    if (editorIsSkirmishMode())
                    {
                        EdSkirmishToolbarRects tr;
                        sdword listY0;
                        edGetSkirmishToolbarRects(cx0, cy0, cx1, &tr);
                        listY0 = tr.grpPrev.y1 + 3;
                        if (my >= tr.grpPrev.y0 && my <= tr.grpPrev.y1)
                        {
                            if (edRectContains(tr.grpPrev, mx, my))
                            {
                                editorSkirmishCycleGroupFilter(-1);
                            }
                            else if (edRectContains(tr.grpNext, mx, my) || edRectContains(tr.grpLbl, mx, my))
                            {
                                editorSkirmishCycleGroupFilter(1);
                            }
                            else if (edRectContains(tr.setGrpBtn, mx, my))
                            {
                                if (ed->skirmishIndex >= 0)
                                {
                                    snprintf(edPromptBuf, sizeof(edPromptBuf), "%s",
                                             editorGetSkirmishMapGroup(ed->skirmishIndex));
                                    edPromptBegin(ED_MENU_SET_MAP_GROUP);
                                }
                                else
                                {
                                    snprintf(ed->status, sizeof(ed->status), "Select a skirmish map first");
                                }
                            }
                            else if (edRectContains(tr.delBtn, mx, my))
                            {
                                if (ed->skirmishIndex >= 0)
                                {
                                    edMenuMode = ED_MENU_CONFIRM_REMOVE_MAP;
                                }
                                else
                                {
                                    snprintf(ed->status, sizeof(ed->status), "Select a skirmish map first");
                                }
                            }
                        }
                        else if (my >= listY0)
                        {
                            sdword row = (my - listY0) / edRowHeight;
                            if (row >= 0 && row < EDUI_MAX_ROWS && edSkirmishRowMap[row] >= 0)
                            {
                                if (editorOpenSkirmishMap(edSkirmishRowMap[row]))
                                {
                                    edReloadLiveMission();
                                }
                            }
                        }
                    }
                    else
                    {
                        sdword row = (my - cRowsY0) / edRowHeight;
                        const CampaignDef *camp = campaignGetActive();
                        if (camp != NULL && row >= 0 && row < camp->num_missions)
                        {
                            campaignSetCurrentMissionById(camp->missions[row].id);
                            editorLoadCurrentCampaignMission();
                            edReloadLiveMission();
                        }
                    }
                }
                else if (mx >= 4 && mx <= EDUI_PANEL_W + 100 &&
                         my >= MAIN_WindowHeight - 12 * edRowHeight && my <= MAIN_WindowHeight - 4)
                {
                    sdword px0, py0, px1, py1, tabW, tabY0, tabY1;
                    edGetBottomPanelRect(&px0, &py0, &px1, &py1);
                    tabW = (px1 - px0) / 5;
                    tabY0 = py0 + 2;
                    tabY1 = py0 + edRowHeight + 2;
                    if (my >= tabY0 && my <= tabY1)
                    {
                        if (mx < px0 + tabW) edBottomPanelTab = 0;
                        else if (mx < px0 + tabW * 2) edBottomPanelTab = 1;
                        else if (mx < px0 + tabW * 3) edBottomPanelTab = 2;
                        else if (mx < px0 + tabW * 4) edBottomPanelTab = 3;
                        else edBottomPanelTab = 4;
                    }
                    else if (edBottomPanelTab == 0 && !editorIsSkirmishMode())
                    {
                        EdScriptMissionRects mr;
                        MissionSettingsState *ms = missionSettingsGet();
                        if (ms->missionId[0] == '\0')
                        {
                            missionSettingsLoadFromCurrentMission();
                        }
                        edGetScriptMissionCtrlRects(&mr);
                        if (edRectContains(mr.winPrev, mx, my))
                        {
                            missionSettingsCycleWinKind(-1);
                            missionSettingsApplyToCurrentMission();
                        }
                        else if (edRectContains(mr.winNext, mx, my) || edRectContains(mr.winVal, mx, my))
                        {
                            missionSettingsCycleWinKind(1);
                            missionSettingsApplyToCurrentMission();
                        }
                        else if (edRectContains(mr.lossPrev, mx, my))
                        {
                            missionSettingsCycleLossKind(-1);
                            missionSettingsApplyToCurrentMission();
                        }
                        else if (edRectContains(mr.lossNext, mx, my) || edRectContains(mr.lossVal, mx, my))
                        {
                            missionSettingsCycleLossKind(1);
                            missionSettingsApplyToCurrentMission();
                        }
                        else if (edRectContains(mr.starsBtn, mx, my))
                        {
                            ms->renderStars = !ms->renderStars;
                            ms->dirty = TRUE;
                            editorSetRenderStars(ms->renderStars);
                            missionSettingsApplyToCurrentMission();
                        }
                        else if (edRectContains(mr.musicPrev, mx, my))
                        {
                            if (ms->musicTrack > 0) ms->musicTrack--;
                            ms->dirty = TRUE;
                            missionSettingsApplyToCurrentMission();
                        }
                        else if (edRectContains(mr.musicNext, mx, my))
                        {
                            ms->musicTrack++;
                            ms->dirty = TRUE;
                            missionSettingsApplyToCurrentMission();
                        }
                        else if (edRectContains(mr.introBtn, mx, my))
                        {
                            msEditFieldIdx = 1;
                            snprintf(edPromptBuf, sizeof(edPromptBuf), "%s", ms->openingVideo);
                            edPromptBegin(ED_MENU_MISSION_EDIT_FIELD);
                        }
                        else if (edRectContains(mr.outroBtn, mx, my))
                        {
                            msEditFieldIdx = 2;
                            snprintf(edPromptBuf, sizeof(edPromptBuf), "%s", ms->endingVideo);
                            edPromptBegin(ED_MENU_MISSION_EDIT_FIELD);
                        }
                        else if (edRectContains(mr.nisBtn, mx, my))
                        {
                            msEditFieldIdx = 3;
                            snprintf(edPromptBuf, sizeof(edPromptBuf), "%s", ms->introNis);
                            edPromptBegin(ED_MENU_MISSION_EDIT_FIELD);
                        }
                        else if (edRectContains(mr.nextMsnBtn, mx, my))
                        {
                            msEditFieldIdx = 5;
                            snprintf(edPromptBuf, sizeof(edPromptBuf), "%s", ms->nextMission);
                            edPromptBegin(ED_MENU_MISSION_EDIT_FIELD);
                        }
                        else if (edRectContains(mr.fullSettingsBtn, mx, my))
                        {
                            missionSettingsLoadFromCurrentMission();
                            edMenuMode = ED_MENU_MISSION_SETTINGS;
                        }
                    }
                    else if (edBottomPanelTab == 1)
                    {
                        rectangle prevBtn, nextBtn;
                        sdword pageCount = edGetResPageCount();
                        edGetResPagerRects(&prevBtn, &nextBtn);
                        if (mx >= prevBtn.x0 && mx <= prevBtn.x1 && my >= prevBtn.y0 && my <= prevBtn.y1)
                        {
                            if (edResPage > 0) edResPage--;
                            else edResPage = pageCount - 1;
                        }
                        else if (mx >= nextBtn.x0 && mx <= nextBtn.x1 && my >= nextBtn.y0 && my <= nextBtn.y1)
                        {
                            edResPage = (edResPage + 1) % pageCount;
                        }
                        else
                        {
                            sdword slot;
                            sdword start = edResPage * ED_RES_PER_PAGE;
                            for (slot = 0; slot < ED_RES_PER_PAGE; slot++)
                            {
                                sdword idx = start + slot;
                                rectangle tr;
                                if (idx >= ED_RES_PRESET_COUNT) break;
                                edGetResTileRect(slot, &tr);
                                if (mx >= tr.x0 && mx <= tr.x1 && my >= tr.y0 && my <= tr.y1)
                                {
                                    edSelectedResPreset = idx;
                                    edDraggingFromPalette = TRUE;
                                    edPaletteDragPreset = idx;
                                    snprintf(ed->status, sizeof(ed->status),
                                             "Resource selected: %s (drag or click map)",
                                             kEdResourcePresets[idx].label);
                                    break;
                                }
                            }
                        }
                    }
                    else if (edBottomPanelTab == 2)
                    {
                        rectangle prevBtn, nextBtn;
                        sdword pageCount = edGetDerelictPageCount();
                        sdword dCount = edGetDerelictCount();
                        edGetResPagerRects(&prevBtn, &nextBtn);
                        if (mx >= prevBtn.x0 && mx <= prevBtn.x1 && my >= prevBtn.y0 && my <= prevBtn.y1)
                        {
                            if (edDerelictPage > 0) edDerelictPage--;
                            else edDerelictPage = pageCount - 1;
                        }
                        else if (mx >= nextBtn.x0 && mx <= nextBtn.x1 && my >= nextBtn.y0 && my <= nextBtn.y1)
                        {
                            edDerelictPage = (edDerelictPage + 1) % pageCount;
                        }
                        else
                        {
                            sdword slot;
                            sdword start = edDerelictPage * ED_RES_PER_PAGE;
                            for (slot = 0; slot < ED_RES_PER_PAGE; slot++)
                            {
                                sdword idx = start + slot;
                                rectangle tr;
                                if (idx >= dCount) break;
                                edGetResTileRect(slot, &tr);
                                if (mx >= tr.x0 && mx <= tr.x1 && my >= tr.y0 && my <= tr.y1)
                                {
                                    const char *dname = edGetDerelictNameAt(idx);
                                    edSelectedDerelict = idx;
                                    edDraggingDerelictFromPalette = TRUE;
                                    edPaletteDragDerelict = idx;
                                    snprintf(ed->status, sizeof(ed->status),
                                             "Derelict selected: %s (drag or click map)",
                                             dname ? dname : "");
                                    break;
                                }
                            }
                        }
                    }
                    else if (edBottomPanelTab == 3)
                    {
                        rectangle rPrev, rNext, prevBtn, nextBtn, rsBtn;
                        sdword fCount = factionGetCount();
                        sdword sCount = edGetShipCount();
                        sdword pageCount = edGetShipPageCount();
                        edGetShipRaceSelectorRects(&rPrev, &rNext, NULL);
                        edGetResPagerRects(&prevBtn, &nextBtn);
                        edGetShipResourceSphereBtnRect(&rsBtn);
                        if (edIsMinorFactionSelected() && edRectContains(rsBtn, mx, my))
                        {
                            edShipToResourceSphere = !edShipToResourceSphere;
                            snprintf(ed->status, sizeof(ed->status), "Minor faction target: %s",
                                     edShipToResourceSphere ? "ResourceSphere (neutral)" : "Player MissionSphere");
                        }
                        else if (fCount > 0 && mx >= rPrev.x0 && mx <= rPrev.x1 && my >= rPrev.y0 && my <= rPrev.y1)
                        {
                            edSelectedShipRace = (edSelectedShipRace + fCount - 1) % fCount;
                            edShipPage = 0;
                            edSelectedShipType = 0;
                            snprintf(ed->status, sizeof(ed->status), "Ship faction: %s",
                                     ShipRaceToStr((ShipRace)edSelectedShipRace));
                        }
                        else if (fCount > 0 && mx >= rNext.x0 && mx <= rNext.x1 && my >= rNext.y0 && my <= rNext.y1)
                        {
                            edSelectedShipRace = (edSelectedShipRace + 1) % fCount;
                            edShipPage = 0;
                            edSelectedShipType = 0;
                            snprintf(ed->status, sizeof(ed->status), "Ship faction: %s",
                                     ShipRaceToStr((ShipRace)edSelectedShipRace));
                        }
                        else if (mx >= prevBtn.x0 && mx <= prevBtn.x1 && my >= prevBtn.y0 && my <= prevBtn.y1)
                        {
                            if (edShipPage > 0) edShipPage--;
                            else edShipPage = pageCount - 1;
                        }
                        else if (mx >= nextBtn.x0 && mx <= nextBtn.x1 && my >= nextBtn.y0 && my <= nextBtn.y1)
                        {
                            edShipPage = (edShipPage + 1) % pageCount;
                        }
                        else
                        {
                            sdword slot;
                            sdword start = edShipPage * ED_RES_PER_PAGE;
                            for (slot = 0; slot < ED_RES_PER_PAGE; slot++)
                            {
                                sdword idx = start + slot;
                                rectangle tr;
                                if (idx >= sCount) break;
                                edGetShipTileRect(slot, &tr);
                                if (mx >= tr.x0 && mx <= tr.x1 && my >= tr.y0 && my <= tr.y1)
                                {
                                    ShipType selSt = edGetShipTypeAt(idx);
                                    const char *sname = ((sdword)selSt >= 0) ? ShipTypeToStr(selSt) : NULL;
                                    const char *rname = ShipRaceToStr((ShipRace)edSelectedShipRace);
                                    edSelectedShipType = idx;
                                    edDraggingShipFromPalette = TRUE;
                                    edPaletteDragShip = idx;
                                    snprintf(ed->status, sizeof(ed->status),
                                             "Ship selected: %s/%s (drag or click map)",
                                             rname ? rname : "?", sname ? sname : "?");
                                    break;
                                }
                            }
                        }
                    }
                    else if (edBottomPanelTab == 4)
                    {
                        sdword count = editorGetSkyboxCount();
                        sdword i;
                        rectangle tPrev, tLbl, tNext, pPrev, pLbl, pNext;
                        char curName[64];
                        real32 theta = 180.0f, phi = 0.0f;
                        bool32 hadBg = editorGetMapBackground(curName, sizeof(curName), &theta, &phi);
                        if (!hadBg)
                        {
                            theta = 180.0f;
                            phi = 0.0f;
                        }
                        edGetSkyboxAngleRects(&tPrev, &tLbl, &tNext, &pPrev, &pLbl, &pNext);
                        if (edRectContains(tPrev, mx, my))
                        {
                            editorSetMapBackground(curName, edWrapAngleDeg(theta - 15.0f), phi);
                            edApplyLiveSkybox(ed, TRUE);
                        }
                        else if (edRectContains(tNext, mx, my))
                        {
                            editorSetMapBackground(curName, edWrapAngleDeg(theta + 15.0f), phi);
                            edApplyLiveSkybox(ed, TRUE);
                        }
                        else if (edRectContains(pPrev, mx, my))
                        {
                            editorSetMapBackground(curName, theta, edWrapAngleDeg(phi - 15.0f));
                            edApplyLiveSkybox(ed, TRUE);
                        }
                        else if (edRectContains(pNext, mx, my))
                        {
                            editorSetMapBackground(curName, theta, edWrapAngleDeg(phi + 15.0f));
                            edApplyLiveSkybox(ed, TRUE);
                        }
                        else
                        {
                            for (i = 0; i < count; i++)
                            {
                                rectangle tr;
                                edGetSkyboxTileRect(i, &tr);
                                if (edRectContains(tr, mx, my))
                                {
                                    const char *name = editorGetSkyboxName(i);
                                    if (name != NULL)
                                    {
                                        editorSetMapBackground(name, theta, phi);
                                        edApplyLiveSkybox(ed, TRUE);
                                    }
                                    break;
                                }
                            }
                        }
                    }
                }
                else if (mx > ix1 && mx < ox0)
                {
                    sdword hit = editorPickAt(ed, mx, my, MAIN_WindowWidth, MAIN_WindowHeight);
                    if (hit >= 0)
                    {
                        real32 pos[3];
                        editorSelect(hit);
                        if (levelDocGetPosition(&ed->doc, hit, pos))
                        {
                            editorPushUndo();
                            edDraggingEntity = TRUE;
                            edDragPlaneZ = pos[2];
                            edDragStartPos[0] = pos[0];
                            edDragStartPos[1] = pos[1];
                            edDragStartPos[2] = pos[2];
                            edDragStartMouseX = mx;
                            edDragStartMouseY = my;
                            edActiveDragAxis = edGetDragAxisFromMod(SDL_GetModState());
                        }
                    }
                    else if (edBottomPanelTab == 1 && edSelectedResPreset >= 0 && edSelectedResPreset < ED_RES_PRESET_COUNT)
                    {
                        const EdResourcePreset *pr = &kEdResourcePresets[edSelectedResPreset];
                        real32 planeZ = ed->camTarget[2];
                        real32 wp[3];
                        if (!editorUnprojectToPlane(ed, mx, my, MAIN_WindowWidth, MAIN_WindowHeight, planeZ, wp))
                        {
                            wp[0] = ed->camTarget[0];
                            wp[1] = ed->camTarget[1];
                            wp[2] = planeZ;
                        }
                        {
                            sdword placed;
                            editorPushUndo();
                            placed = levelDocAddResource(&ed->doc, pr->objType, wp,
                                                         pr->layout, pr->distFile,
                                                         pr->count, pr->radius);
                            if (placed >= 0)
                            {
                                editorSelect(placed);
                                edDraggingEntity = TRUE;
                                edDragPlaneZ = wp[2];
                                edDragStartPos[0] = wp[0];
                                edDragStartPos[1] = wp[1];
                                edDragStartPos[2] = wp[2];
                                edDragStartMouseX = mx;
                                edDragStartMouseY = my;
                                edActiveDragAxis = edGetDragAxisFromMod(SDL_GetModState());
                                edPlacedResourceIdx = placed;
                                snprintf(ed->status, sizeof(ed->status), "Placed %s", pr->label);
                            }
                        }
                    }
                    else if (edBottomPanelTab == 2 && edSelectedDerelict >= 0 && edSelectedDerelict < edGetDerelictCount())
                    {
                        const char *dtype = edGetDerelictNameAt(edSelectedDerelict);
                        real32 planeZ = ed->camTarget[2];
                        real32 wp[3];
                        sdword placed;
                        if (dtype == NULL)
                        {
                            return TRUE;
                        }
                        if (!editorUnprojectToPlane(ed, mx, my, MAIN_WindowWidth, MAIN_WindowHeight, planeZ, wp))
                        {
                            wp[0] = ed->camTarget[0];
                            wp[1] = ed->camTarget[1];
                            wp[2] = planeZ;
                        }
                        editorPushUndo();
                        placed = levelDocAddDerelict(&ed->doc, dtype, wp, 0.0f, 0.0f);
                        if (placed >= 0)
                        {
                            editorSelect(placed);
                            edDraggingEntity = TRUE;
                            edDragPlaneZ = wp[2];
                            edDragStartPos[0] = wp[0];
                            edDragStartPos[1] = wp[1];
                            edDragStartPos[2] = wp[2];
                            edDragStartMouseX = mx;
                            edDragStartMouseY = my;
                            edActiveDragAxis = edGetDragAxisFromMod(SDL_GetModState());
                            edPlacedResourceIdx = placed;
                            snprintf(ed->status, sizeof(ed->status), "Placed %s", dtype);
                        }
                    }
                    else if (edBottomPanelTab == 3 && edSelectedShipType >= 0 && edSelectedShipType < edGetShipCount())
                    {
                        ShipType clickSt = edGetShipTypeAt(edSelectedShipType);
                        const char *stype = ((sdword)clickSt >= 0) ? ShipTypeToStr(clickSt) : NULL;
                        const char *race = ShipRaceToStr((ShipRace)edSelectedShipRace);
                        real32 planeZ = ed->camTarget[2];
                        real32 wp[3];
                        sdword placed;
                        if (stype == NULL || race == NULL)
                        {
                            return TRUE;
                        }
                        if (!editorUnprojectToPlane(ed, mx, my, MAIN_WindowWidth, MAIN_WindowHeight, planeZ, wp))
                        {
                            wp[0] = ed->camTarget[0];
                            wp[1] = ed->camTarget[1];
                            wp[2] = planeZ;
                        }
                        editorPushUndo();
                        if (editorIsSkirmishMode())
                        {
                            if (edIsMinorFactionSelected() && edShipToResourceSphere)
                            {
                                editorAddShipToResourceSphere(race, stype, wp, 0.0f, 1);
                            }
                            else if (ed->docPath[0] != '\0')
                            {
                                sdword pSlot = (edSelectedShipRace >= 0 && edSelectedShipRace < 8) ? edSelectedShipRace : 0;
                                if (strcasecmp(stype, "Mothership") == 0)
                                {
                                    editorSyncMothershipMissionSphere(pSlot, race, wp, 0.0f, TRUE);
                                }
                                else
                                {
                                    editorAddShipToMissionSphere(pSlot, race, stype, wp, 0.0f, 1);
                                }
                            }
                            else
                            {
                                levelDocAddShip(&ed->doc, "", wp, 0.0f, race, stype, 1);
                            }
                            placed = levelDocAddTransientEntry(&ed->doc, "Ships", "");
                            if (placed >= 0)
                            {
                                char tmpArgs[256];
                                snprintf(tmpArgs, sizeof(tmpArgs), ",%.1f,%.1f,%.1f,0.0,%s,%s,1,NULL_FORMATION|?|?,0,?",
                                         (double)wp[0], (double)wp[1], (double)wp[2], race, stype);
                                levelDocSetArgs(&ed->doc, placed, tmpArgs);
                            }
                        }
                        else
                        {
                            placed = levelDocAddShip(&ed->doc, "", wp, 0.0f, race, stype, 1);
                        }
                        if (placed >= 0)
                        {
                            editorSelect(placed);
                            edDraggingEntity = TRUE;
                            edDragPlaneZ = wp[2];
                            edDragStartPos[0] = wp[0];
                            edDragStartPos[1] = wp[1];
                            edDragStartPos[2] = wp[2];
                            edDragStartMouseX = mx;
                            edDragStartMouseY = my;
                            edActiveDragAxis = edGetDragAxisFromMod(SDL_GetModState());
                            edPlacedResourceIdx = placed;
                            snprintf(ed->status, sizeof(ed->status), "Placed %s/%s", race, stype);
                        }
                    }
                    else if (ed->selected >= 0)
                    {
                        const LevelEntry *sel = levelDocGetEntry(&ed->doc, ed->selected);
                        if (sel != NULL && sel->kind == LD_RESOURCES)
                        {
                            real32 planeZ = ed->camTarget[2];
                            real32 curPos[3], wp[3];
                            if (levelDocGetPosition(&ed->doc, ed->selected, curPos))
                            {
                                planeZ = curPos[2];
                            }
                            if (!editorUnprojectToPlane(ed, mx, my, MAIN_WindowWidth, MAIN_WindowHeight, planeZ, wp))
                            {
                                wp[0] = ed->camTarget[0];
                                wp[1] = ed->camTarget[1];
                                wp[2] = planeZ;
                            }
                            {
                                sdword placed = editorDuplicateResourceAt(ed->selected, wp);
                                if (placed >= 0)
                                {
                                    edDraggingEntity = TRUE;
                                    edDragPlaneZ = wp[2];
                                    edDragStartPos[0] = wp[0];
                                    edDragStartPos[1] = wp[1];
                                    edDragStartPos[2] = wp[2];
                                    edDragStartMouseX = mx;
                                    edDragStartMouseY = my;
                                    edActiveDragAxis = edGetDragAxisFromMod(SDL_GetModState());
                                    edPlacedResourceIdx = placed;
                                }
                            }
                        }
                        else
                        {
                            editorSelect(-1);
                        }
                    }
                }
                }
            }
            return TRUE;

        case SDL_MOUSEBUTTONUP:
            if (event->button.button == SDL_BUTTON_LEFT)
            {
                bool32 wasDragging = edDraggingEntity;
                edDraggingEntity = FALSE;
                edDraggingFromPalette = FALSE;
                edPaletteDragPreset = -1;
                edDraggingDerelictFromPalette = FALSE;
                edPaletteDragDerelict = -1;
                edDraggingShipFromPalette = FALSE;
                edPaletteDragShip = -1;
                edActiveDragAxis = 0;
                edDraggingOutlinerScroll = FALSE;
                seDraggingGun = FALSE;
                if (edPlacedResourceIdx >= 0 || (wasDragging && ed->selected >= 0))
                {
                    if (wasDragging && ed->selected >= 0 && editorIsSkirmishMode() && ed->docPath[0] != '\0')
                    {
                        LevelShipInfo si;
                        if (levelDocGetShip(&ed->doc, ed->selected, &si) &&
                            strcasecmp(si.shipType, "Mothership") == 0)
                        {
                            sdword pSlot = (edSelectedShipRace >= 0 && edSelectedShipRace < 8) ? edSelectedShipRace : 0;
                            editorSyncMothershipMissionSphere(pSlot, si.race, si.position, si.rotation, FALSE);
                        }
                    }
                    edSyncSelectedEntityLive();
                    edPlacedResourceIdx = -1;
                }
            }
            return TRUE;

        default:
            break;
    }
    return FALSE;
}

static void edPanel(sdword x0, sdword y0, sdword x1, sdword y1)
{
    rectangle r;
    LinkedList emptyCutouts;
    r.x0 = x0; r.y0 = y0; r.x1 = x1; r.y1 = y1;
    primBeveledRectSolid(&r, EDUI_BG, 2, 2);
    listInit(&emptyCutouts);
    ferDrawBoxRegion(r, (drawtype)1, (drawtype)4, &emptyCutouts, FALSE);
}

static void edDrawButtonImpl(rectangle r, const char *label, bool32 active, bool32 allowHover, sdword mx, sdword my)
{
    bool32 hovered = (allowHover &&
                      mx >= r.x0 && mx <= r.x1 && my >= r.y0 && my <= r.y1) ? TRUE : FALSE;
    color fillCol = active ? colRGB(0, 68, 132)
                  : (hovered ? colRGB(24, 54, 88) : colRGB(18, 28, 42));
    color borderCol = active ? EDUI_SELECTED
                    : (hovered ? colRGB(115, 175, 235) : colRGB(60, 95, 135));
    color textCol = active ? EDUI_SELECTED
                  : (hovered ? colRGB(240, 250, 255) : EDUI_TEXT);
    sdword tw = fontWidth((char *)label);
    sdword tx = r.x0 + ((r.x1 - r.x0) - tw) / 2;
    sdword ty = r.y0 + ((r.y1 - r.y0) - fontHeight(NULL)) / 2;

    primBeveledRectSolid(&r, fillCol, 1, 1);
    primRectOutline2(&r, active ? 2 : 1, borderCol);
    if (!active)
    {
        primLine2(r.x0 + 2, r.y0 + 1, r.x1 - 2, r.y0 + 1, colRGB(55, 85, 120));
    }
    fontPrintf(tx, ty, textCol, "%s", label);
}

static void edDrawTabButton(rectangle r, const char *label, bool32 active, sdword mx, sdword my)
{
    edDrawButtonImpl(r, label, active, (edMenuMode == ED_MENU_NONE) ? TRUE : FALSE, mx, my);
}

static void edDrawModalButton(rectangle r, const char *label, bool32 primary, sdword mx, sdword my)
{
    edDrawButtonImpl(r, label, primary, TRUE, mx, my);
}

static void edDialogHeader(sdword x0, sdword y0, sdword x1, const char *title)
{
    rectangle hdr = { x0 + 3, y0 + 3, x1 - 3, y0 + 26 };
    fonthandle prev = fontMakeCurrent(edHeaderFont ? edHeaderFont : edFont);
    primRectSolid2(&hdr, EDUI_HEADER_BG);
    fontPrintf(x0 + 12, y0 + 8, EDUI_SELECTED, "%s", title);
    fontMakeCurrent(prev);
}

static void edDrawRows(sdword x, sdword y, char rows[][ED_ROW_MAX], sdword n, sdword selectedMarkerCol)
{
    sdword i;
    for (i = 0; i < n; i++)
    {
        color c = (rows[i][0] == '>' && selectedMarkerCol) ? EDUI_SELECTED : EDUI_TEXT;
        fontPrintf(x, y + i * edRowHeight, c, "%s", rows[i]);
    }
}

static void edDrawWorld(const EditorState *ed)
{
    sdword i;
    real32 origin[3], axis[3], s0[2], s1[2];
    sdword w = MAIN_WindowWidth;
    sdword h = MAIN_WindowHeight;

    /* world axes through the camera target */
    origin[0] = ed->camTarget[0]; origin[1] = ed->camTarget[1]; origin[2] = ed->camTarget[2];
    for (i = 0; i < 3; i++)
    {
        static const color axisColor[3] = { colRGB(220, 60, 60), colRGB(60, 220, 60), colRGB(70, 110, 240) };
        axis[0] = origin[0]; axis[1] = origin[1]; axis[2] = origin[2];
        axis[i] += ed->camDist * 0.2f;
        if (editorProject(ed, origin, w, h, s0) && editorProject(ed, axis, w, h, s1))
        {
            primLine2((sdword)s0[0], (sdword)s0[1], (sdword)s1[0], (sdword)s1[1], axisColor[i]);
        }
    }

    if (!ed->hasDoc)
    {
        return;
    }

    if (ed->showPlayableArea)
    {
        real32 sx, sy, sz;
        const sdword segs = 64;
        const color eqCol = colRGB(60, 210, 240);
        const color capCol = colRGB(35, 130, 165);
        const color pillarCol = colRGB(30, 105, 135);
        const color crossCol = colRGB(35, 75, 100);
        real32 zPlanes[3];
        color zCols[3];
        sdword zi, k;

        editorGetMapSize(&sx, &sy, &sz);
        zPlanes[0] = 0.0f;  zCols[0] = eqCol;
        zPlanes[1] = sz;    zCols[1] = capCol;
        zPlanes[2] = -sz;   zCols[2] = capCol;

        const real32 twoPi = 6.2831853f;
        for (zi = 0; zi < 3; zi++)
        {
            for (k = 0; k < segs; k++)
            {
                real32 a0 = (real32)k * (twoPi / (real32)segs);
                real32 a1 = (real32)(k + 1) * (twoPi / (real32)segs);
                real32 p0[3] = { sx * (real32)cos(a0), sy * (real32)sin(a0), zPlanes[zi] };
                real32 p1[3] = { sx * (real32)cos(a1), sy * (real32)sin(a1), zPlanes[zi] };
                if (editorProject(ed, p0, w, h, s0) && editorProject(ed, p1, w, h, s1))
                {
                    primLine2((sdword)s0[0], (sdword)s0[1], (sdword)s1[0], (sdword)s1[1], zCols[zi]);
                }
            }
        }
        /* 8 vertical pillars around the elliptical cylinder */
        for (k = 0; k < 8; k++)
        {
            real32 a = (real32)k * (twoPi / 8.0f);
            real32 px = sx * (real32)cos(a);
            real32 py = sy * (real32)sin(a);
            real32 bot[3] = { px, py, -sz };
            real32 top[3] = { px, py,  sz };
            if (editorProject(ed, bot, w, h, s0) && editorProject(ed, top, w, h, s1))
            {
                primLine2((sdword)s0[0], (sdword)s0[1], (sdword)s1[0], (sdword)s1[1], pillarCol);
            }
        }
        /* cardinal X/Y crosshairs on z = 0 */
        {
            real32 x0[3] = { -sx, 0.0f, 0.0f }, x1[3] = { sx, 0.0f, 0.0f };
            real32 y0[3] = { 0.0f, -sy, 0.0f }, y1[3] = { 0.0f, sy, 0.0f };
            if (editorProject(ed, x0, w, h, s0) && editorProject(ed, x1, w, h, s1))
            {
                primLine2((sdword)s0[0], (sdword)s0[1], (sdword)s1[0], (sdword)s1[1], crossCol);
            }
            if (editorProject(ed, y0, w, h, s0) && editorProject(ed, y1, w, h, s1))
            {
                primLine2((sdword)s0[0], (sdword)s0[1], (sdword)s1[0], (sdword)s1[1], crossCol);
            }
        }
    }
    for (i = 0; i < ed->doc.count; i++)
    {
        const LevelEntry *e = levelDocGetEntry(&ed->doc, i);
        real32 p[3], s[2];
        color c;
        sdword rad = 3;
        if (e == NULL || !editorIsEntity(e->kind) || !levelDocGetPosition(&ed->doc, i, p) ||
            !editorProject(ed, p, w, h, s))
        {
            continue;
        }
        switch (e->kind)
        {
            case LD_SHIPS:          c = colRGB(80, 230, 120); break;
            case LD_AIPOINT:
            case LD_AIPATH:         c = colRGB(80, 220, 230); break;
            case LD_AIBOX:
            case LD_AISPHERE:       c = colRGB(230, 150, 60); break;
            case LD_RESOURCES:      c = colRGB(220, 210, 70); break;
            case LD_DERELICT:       c = colRGB(220, 100, 220); break;
            case LD_HAZARD:         c = colRGB(255, 70, 50); rad = 5; break;
            default:                c = colRGB(200, 200, 200); break;
        }
        if (i == ed->selected)
        {
            c = EDUI_SELECTED;
            rad = 6;
            /* 3D gizmo handles on the selection */
            {
                sdword k;
                for (k = 0; k < 3; k++)
                {
                    static const color gc[3] = { colRGB(255, 70, 70), colRGB(70, 255, 70), colRGB(90, 130, 255) };
                    real32 tip[3], st[2];
                    tip[0] = p[0]; tip[1] = p[1]; tip[2] = p[2];
                    tip[k] += ed->camDist * 0.05f;
                    if (editorProject(ed, tip, w, h, st))
                    {
                        primLine2((sdword)s[0], (sdword)s[1], (sdword)st[0], (sdword)st[1], gc[k]);
                    }
                }
            }
        }
        primCircleSolid2((sdword)s[0], (sdword)s[1], rad, 8, c);
    }
}

void editorUiRender(void)
{
    static char rows[EDUI_MAX_ROWS][ED_ROW_MAX];
    EditorState *ed = editorGet();
    sdword n, w, h;
    fonthandle old;

    if (!edStarted || (!editorIsActive() && edMenuMode == ED_MENU_NONE) || edIsFileDialogOpen())
    {
        return;
    }
    if (edFont == 0)
    {
        edFont = frFontRegister("default.hff");
    }
    if (edHeaderFont == 0)
    {
        edHeaderFont = frFontRegister("HW_EuroseCond_11.hff");
    }
    w = MAIN_WindowWidth;
    h = MAIN_WindowHeight;
    old = fontMakeCurrent(edFont);
    edRowHeight = fontHeight(NULL) + 2;

    primModeSet2();
    if (editorIsActive())
    {
        edSyncLiveCamera(ed);
        if (ed->playtesting && edMenuMode == ED_MENU_NONE)
        {
            rectangle badge = { 8, 8, 390, 8 + edRowHeight + 6 };
            edPanel(badge.x0, badge.y0, badge.x1, badge.y1);
            fontPrintf(badge.x0 + 10, badge.y0 + 4, EDUI_SELECTED, "PLAYTEST ON  [F5: Editor]  [F6: Goto XYZ]  [F9: Hide]");
            fontMakeCurrent(old);
            return;
        }
    }
    if (editorIsActive() && !ed->playtesting)
    {
    if (shipEditorIsActive())
    {
        ShipEditorState *se = shipEditorGet();
        sdword i, maxGunRows, maxTechRows;
        rectangle viewRect = { 366, 4, w - 466, h - 36 };
        ShipType previewType = StrToShipType(se->sourceShip);
        ShipRace previewRace = StrToShipRace(se->sourceRace);

        edPanel(viewRect.x0, viewRect.y0, viewRect.x1, viewRect.y1);
        if (previewType != (ShipType)-1)
        {
            if (previewRace == (ShipRace)-1) previewRace = R1;
            svRenderShipInRect(previewType, previewRace, &viewRect, ed->camYaw, ed->camPitch, seViewZoom);
        }
        fontPrintf(viewRect.x0 + 10, viewRect.y0 + 8, EDUI_SELECTED,
                   "SHIP VIEW: %s/%s  (RMB orbit, Wheel zoom)", se->sourceRace, se->sourceShip);
        edPanel(4, 4, 360, h - 36);
        fontPrintf(10, 8, EDUI_SELECTED, "SHIP GUNS/TURRETS (A add, C copy, M mirrorX, Del)");
        seGunY0 = 8 + edRowHeight + 2;
        maxGunRows = (h - 44 - seGunY0) / edRowHeight;
        if (maxGunRows > EDUI_MAX_ROWS) maxGunRows = EDUI_MAX_ROWS;
        for (i = 0; i < EDUI_MAX_ROWS; i++) seGunRowMap[i] = -1;
        n = shipEditorGunRows(rows, maxGunRows, seGunRowMap);
        edDrawRows(10, seGunY0, rows, n, 1);

        edPanel(w - 460, 4, w - 4, 11 * edRowHeight);
        fontPrintf(w - 454, 8, EDUI_SELECTED, "SHIP & GUN INSPECTOR (click row to edit)");
        seInspectorY0 = 8 + edRowHeight;
        n = shipEditorInspectorRows(rows, 9);
        edDrawRows(w - 454, seInspectorY0, rows, n, 0);

        edPanel(w - 460, 11 * edRowHeight + 6, w - 4, h - 36);
        fontPrintf(w - 454, 11 * edRowHeight + 10, EDUI_SELECTED,
                   "RESEARCH UNLOCKS [%s] (click/Space toggle, R ctx)", se->researchContext);
        seTechY0 = 11 * edRowHeight + 12 + edRowHeight;
        maxTechRows = (h - 44 - seTechY0) / edRowHeight;
        if (maxTechRows > EDUI_MAX_ROWS) maxTechRows = EDUI_MAX_ROWS;
        for (i = 0; i < EDUI_MAX_ROWS; i++) seTechRowMap[i] = -1;
        n = shipEditorResearchRows(rows, maxTechRows, seTechRowMap);
        edDrawRows(w - 454, seTechY0, rows, n, 1);

        edPanel(4, h - 32, w - 4, h - 4);
        fontPrintf(10, h - 24, EDUI_TEXT,
                   "%s   [I: Import] [Ctrl+S: Export] [Ctrl+Z: Undo] [F10: Map Editor] [ESC: Menu]",
                   se->status);
    }
    else
    {
    edDrawWorld(ed);

    /* Inspector (top-left, flipped with Outliner) */
    {
        sdword ix0, iy0, ix1, iy1;
        sdword ox0, oy0, ox1, oy1;
        sdword cx0, cy0, cx1, cy1;
        sdword mx = mouseCursorX();
        sdword my = mouseCursorY();
        edGetInspectorRect(w, h, &ix0, &iy0, &ix1, &iy1);
        edGetOutlinerRect(w, h, &ox0, &oy0, &ox1, &oy1);
        edGetCampaignPanelRect(w, h, &cx0, &cy0, &cx1, &cy1);

        edPanel(ix0, iy0, ix1, iy1);
        fontPrintf(ix0 + 6, iy0 + 4, EDUI_SELECTED, "INSPECTOR (click Name/Size/Bounds/Pos)");
        n = editorInspectorRows(rows, 14);
        edInspectorDocRow = -1;
        edInspectorPosRow = -1;
        edInspectorRUsRow = -1;
        edInspectorMapNameRow = -1;
        edInspectorMapDescRow = -1;
        edInspectorMapSizeRow = -1;
        edInspectorBoundsRow = -1;
        {
            sdword i;
            bool32 hoveringDocRow = FALSE;
            for (i = 0; i < n; i++)
            {
                sdword ry = 8 + edRowHeight + i * edRowHeight;
                bool32 clickable = FALSE;
                if (strncmp(rows[i], "Document:", 9) == 0)
                {
                    edInspectorDocRow = i;
                    clickable = TRUE;
                    if (edMenuMode == ED_MENU_NONE &&
                        mx >= ix0 && mx <= ix1 && my >= ry && my < ry + edRowHeight)
                    {
                        hoveringDocRow = TRUE;
                    }
                }
                else if (strncmp(rows[i], "Map Name:", 9) == 0)
                {
                    edInspectorMapNameRow = i;
                    clickable = TRUE;
                }
                else if (strncmp(rows[i], "Desc:", 5) == 0)
                {
                    edInspectorMapDescRow = i;
                    clickable = TRUE;
                }
                else if (strncmp(rows[i], "Map Size:", 9) == 0)
                {
                    edInspectorMapSizeRow = i;
                    clickable = TRUE;
                }
                else if (strncmp(rows[i], "Playable Area", 13) == 0)
                {
                    edInspectorBoundsRow = i;
                    clickable = TRUE;
                }
                else if (strncmp(rows[i], "Position:", 9) == 0)
                {
                    edInspectorPosRow = i;
                    clickable = TRUE;
                }
                else if (strstr(rows[i], "RUs ") != NULL)
                {
                    edInspectorRUsRow = i;
                    clickable = TRUE;
                }
                if (clickable && edMenuMode == ED_MENU_NONE &&
                    mx >= ix0 && mx <= ix1 && my >= ry && my < ry + edRowHeight)
                {
                    rectangle hr = { ix0 + 4, ry - 1, ix1 - 4, ry + edRowHeight - 1 };
                    primRectSolid2(&hr, colRGB(0, 50, 100));
                }
            }
            edDrawRows(ix0 + 6, 8 + edRowHeight, rows, n, 0);

            /* Full path tooltip on hover or manually toggled box on click */
            if (edMenuMode == ED_MENU_NONE && edInspectorDocRow >= 0 &&
                (hoveringDocRow || edShowFullDocPath))
            {
                const char *fullPath = ed->docPath[0] ? ed->docPath : "(unsaved)";
                sdword tw = fontWidth((char *)fullPath) + 16;
                sdword boxX0 = ix0 + 6;
                sdword boxY0 = 8 + (edInspectorDocRow + 2) * edRowHeight;
                sdword boxX1 = boxX0 + tw;
                sdword boxY1 = boxY0 + edRowHeight + 6;
                rectangle tip;
                if (boxX1 > w - 8) boxX1 = w - 8;
                if (boxX1 < boxX0 + 180) boxX1 = boxX0 + 180;
                tip.x0 = boxX0; tip.y0 = boxY0; tip.x1 = boxX1; tip.y1 = boxY1;
                primRectSolid2(&tip, colRGB(12, 20, 32));
                primRectOutline2(&tip, 1, EDUI_SELECTED);
                fontPrintf(tip.x0 + 8, tip.y0 + 3, EDUI_SELECTED, "%s", fullPath);
            }
        }

        /* Outliner (top-right, flipped with Inspector) */
        edPanel(ox0, oy0, ox1, oy1);
        {
            static const char *kFilterLabels[4] = { "ALL", "SHIPS", "RES", "DER" };
            EditorOutlinerFilter activeFilter = editorOutlinerGetFilter();
            sdword fTabW = (ox1 - ox0 - 4) / 4;
            sdword fTabY0 = oy0 + edRowHeight + 2;
            sdword fTabY1 = fTabY0 + edRowHeight;
            sdword fi;
            for (fi = 0; fi < 4; fi++)
            {
                rectangle fr = { ox0 + 3 + fi * fTabW, fTabY0, ox0 + (fi + 1) * fTabW - 2, fTabY1 };
                bool32 active = ((sdword)activeFilter == fi) ? TRUE : FALSE;
                edDrawTabButton(fr, kFilterLabels[fi], active, mx, my);
            }
        }
        edOutlinerY0 = oy0 + 2 * edRowHeight + 6;
        {
            sdword maxRows = (oy1 - edOutlinerY0) / edRowHeight;
            sdword totalEntities = editorOutlinerEntityCount();
            bool32 hasScrollbar = (totalEntities > maxRows) ? TRUE : FALSE;
            sdword scroll, i;
            sdword textMaxLen;
            if (maxRows < 1) maxRows = 1;
            if (maxRows > EDUI_MAX_ROWS) maxRows = EDUI_MAX_ROWS;
            edOutlinerVisibleRows = maxRows;
            for (i = 0; i < EDUI_MAX_ROWS; i++) edRowEntry[i] = -1;
            n = editorOutlinerRows(rows, maxRows, edRowEntry);
            scroll = editorOutlinerGetScroll();
            if (hasScrollbar)
            {
                sdword trackX0 = ox1 - 14;
                sdword trackX1 = ox1 - 4;
                sdword trackY0 = edOutlinerY0;
                sdword trackY1 = oy1 - 4;
                sdword trackH = trackY1 - trackY0;
                sdword thumbH = (trackH * maxRows) / totalEntities;
                sdword maxScroll = totalEntities - maxRows;
                sdword thumbY0;
                rectangle tr, th;
                if (thumbH < 16) thumbH = 16;
                thumbY0 = trackY0 + ((trackH - thumbH) * scroll) / maxScroll;
                tr.x0 = trackX0; tr.y0 = trackY0; tr.x1 = trackX1; tr.y1 = trackY1;
                th.x0 = trackX0; th.y0 = thumbY0; th.x1 = trackX1; th.y1 = thumbY0 + thumbH;
                primRectSolid2(&tr, colRGB(35, 45, 55));
                primRectSolid2(&th, EDUI_SELECTED);
                fontPrintf(ox0 + 6, 8, EDUI_SELECTED, "OUTLINER (%d-%d/%d) [wheel]",
                           (int)(scroll + 1), (int)(scroll + n), (int)totalEntities);
            }
            else
            {
                fontPrintf(ox0 + 6, 8, EDUI_SELECTED, "OUTLINER (%d) (A ship, E res, D der, H haz, P pt, Del)",
                           (int)totalEntities);
            }
            textMaxLen = hasScrollbar ? 32 : 34;
            for (i = 0; i < n; i++)
            {
                if ((sdword)strlen(rows[i]) > textMaxLen)
                {
                    rows[i][textMaxLen] = '\0';
                }
            }
            edDrawRows(ox0 + 6, edOutlinerY0, rows, n, 1);
            for (i = 0; i < n; i++)
            {
                if (edRowEntry[i] >= 0)
                {
                    sdword rowY = edOutlinerY0 + i * edRowHeight;
                    rectangle gotoBtn;
                    bool32 hovered;
                    edGetOutlinerGotoRect(ox1, rowY, hasScrollbar, &gotoBtn);
                    hovered = (edMenuMode == ED_MENU_NONE &&
                               mx >= gotoBtn.x0 && mx <= gotoBtn.x1 &&
                               my >= gotoBtn.y0 && my <= gotoBtn.y1) ? TRUE : FALSE;
                    primRectSolid2(&gotoBtn, hovered ? colRGB(0, 82, 150) : colRGB(20, 34, 52));
                    primRectOutline2(&gotoBtn, 1, hovered ? EDUI_SELECTED : colRGB(65, 100, 140));
                    fontPrintf(gotoBtn.x0 + 5, gotoBtn.y0, hovered ? EDUI_SELECTED : EDUI_TEXT, "Go to");
                }
            }
        }

        /* Campaign / Skirmish Maps panel with separate tabs (below Outliner on right) */
        edPanel(cx0, cy0, cx1, cy1);
        {
            bool32 isSkirm = editorIsSkirmishMode();
            sdword tabY0 = cy0 + 2;
            sdword tabY1 = cy0 + edRowHeight + 2;
            sdword midX = cx0 + (cx1 - cx0) / 2;
            sdword maxListRows = (cy1 - (cy0 + edRowHeight + 6)) / edRowHeight;
            rectangle campTab = { cx0 + 4, tabY0, midX - 2, tabY1 };
            rectangle skirTab = { midX + 2, tabY0, cx1 - 4, tabY1 };
            if (maxListRows < 2) maxListRows = 2;
            if (maxListRows > EDUI_MAX_ROWS) maxListRows = EDUI_MAX_ROWS;
            edDrawTabButton(campTab, "CAMPAIGN", !isSkirm, mx, my);
            edDrawTabButton(skirTab, "SKIRMISH", isSkirm, mx, my);
            if (isSkirm)
            {
                EdSkirmishToolbarRects tr;
                sdword listY0, k, totalSkirm;
                char grpLbl[48];
                edGetSkirmishToolbarRects(cx0, cy0, cx1, &tr);
                listY0 = tr.grpPrev.y1 + 3;
                maxListRows = (cy1 - listY0 - 4) / edRowHeight;
                if (maxListRows < 2) maxListRows = 2;
                if (maxListRows > EDUI_MAX_ROWS) maxListRows = EDUI_MAX_ROWS;

                edDrawTabButton(tr.grpPrev, "<", FALSE, mx, my);
                snprintf(grpLbl, sizeof(grpLbl), "Grp: %s", editorSkirmishGetGroupFilter());
                edDrawTabButton(tr.grpLbl, grpLbl, FALSE, mx, my);
                edDrawTabButton(tr.grpNext, ">", FALSE, mx, my);
                edDrawTabButton(tr.setGrpBtn, "SET GRP", FALSE, mx, my);
                edDrawTabButton(tr.delBtn, "DEL", FALSE, mx, my);

                totalSkirm = editorSkirmishFilteredCount();
                edSkirmishVisibleRows = maxListRows - 1;
                for (k = 0; k < EDUI_MAX_ROWS; k++) edSkirmishRowMap[k] = -1;
                n = editorSkirmishRows(rows, maxListRows, edSkirmishRowMap);
                if (totalSkirm > edSkirmishVisibleRows)
                {
                    sdword trackX0 = cx1 - 12;
                    sdword trackX1 = cx1 - 4;
                    sdword trackY0 = listY0 + edRowHeight;
                    sdword trackY1 = cy1 - 4;
                    sdword trackH = trackY1 - trackY0;
                    sdword thumbH = (trackH * edSkirmishVisibleRows) / totalSkirm;
                    sdword maxScroll = totalSkirm - edSkirmishVisibleRows;
                    sdword scroll = editorSkirmishGetScroll();
                    sdword thumbY0;
                    rectangle str, sth;
                    if (thumbH < 16) thumbH = 16;
                    thumbY0 = trackY0 + ((trackH - thumbH) * scroll) / (maxScroll > 0 ? maxScroll : 1);
                    str.x0 = trackX0; str.y0 = trackY0; str.x1 = trackX1; str.y1 = trackY1;
                    sth.x0 = trackX0; sth.y0 = thumbY0; sth.x1 = trackX1; sth.y1 = thumbY0 + thumbH;
                    primRectSolid2(&str, colRGB(35, 45, 55));
                    primRectSolid2(&sth, EDUI_SELECTED);
                }
                edDrawRows(cx0 + 6, listY0, rows, n, 1);
            }
            else
            {
                n = editorCampaignRows(rows, maxListRows);
                edDrawRows(cx0 + 6, cy0 + edRowHeight + 4, rows, n, 1);
            }
        }
    }

    /* Bottom-left swappable panel: Script Debugger / Resources / Derelicts / Ships */
    {
        sdword px0, py0, px1, py1, tabW, tabY0, tabY1;
        sdword mx = mouseCursorX();
        sdword my = mouseCursorY();
        edGetBottomPanelRect(&px0, &py0, &px1, &py1);
        edPanel(px0, py0, px1, py1);
        tabW = (px1 - px0) / 5;
        tabY0 = py0 + 2;
        tabY1 = py0 + edRowHeight + 2;
        {
            rectangle scriptTab = { px0 + 4, tabY0, px0 + tabW - 2, tabY1 };
            rectangle resTab = { px0 + tabW + 2, tabY0, px0 + tabW * 2 - 2, tabY1 };
            rectangle derTab = { px0 + tabW * 2 + 2, tabY0, px0 + tabW * 3 - 2, tabY1 };
            rectangle shipTab = { px0 + tabW * 3 + 2, tabY0, px0 + tabW * 4 - 2, tabY1 };
            rectangle skyTab = { px0 + tabW * 4 + 2, tabY0, px1 - 4, tabY1 };
            edDrawTabButton(scriptTab, "SCRIPT", edBottomPanelTab == 0, mx, my);
            edDrawTabButton(resTab, "RESOURCES", edBottomPanelTab == 1, mx, my);
            edDrawTabButton(derTab, "DERELICTS", edBottomPanelTab == 2, mx, my);
            edDrawTabButton(shipTab, "SHIPS", edBottomPanelTab == 3, mx, my);
            edDrawTabButton(skyTab, "SKYBOX", edBottomPanelTab == 4, mx, my);
        }
        if (edBottomPanelTab == 0)
        {
            if (!editorIsSkirmishMode())
            {
                EdScriptMissionRects mr;
                MissionSettingsState *ms = missionSettingsGet();
                char lbl[80];
                if (ms->missionId[0] == '\0')
                {
                    missionSettingsLoadFromCurrentMission();
                }
                edGetScriptMissionCtrlRects(&mr);

                edDrawTabButton(mr.winPrev, "<", FALSE, mx, my);
                snprintf(lbl, sizeof(lbl), "Win: %s", missionSettingsWinKindName(ms->winKind));
                edDrawTabButton(mr.winVal, lbl, FALSE, mx, my);
                edDrawTabButton(mr.winNext, ">", FALSE, mx, my);

                edDrawTabButton(mr.lossPrev, "<", FALSE, mx, my);
                snprintf(lbl, sizeof(lbl), "Loss: %s", missionSettingsLossKindName(ms->lossKind));
                edDrawTabButton(mr.lossVal, lbl, FALSE, mx, my);
                edDrawTabButton(mr.lossNext, ">", FALSE, mx, my);

                edDrawTabButton(mr.starsBtn, ms->renderStars ? "Stars: ON" : "Stars: OFF", ms->renderStars, mx, my);
                edDrawTabButton(mr.musicPrev, "-", FALSE, mx, my);
                snprintf(lbl, sizeof(lbl), "Music: %d", (int)ms->musicTrack);
                primRectSolid2(&mr.musicVal, colRGB(14, 22, 34));
                primRectOutline2(&mr.musicVal, 1, colRGB(55, 85, 115));
                fontPrintf(mr.musicVal.x0 + 6, mr.musicVal.y0 + 2, EDUI_TEXT, "%s", lbl);
                edDrawTabButton(mr.musicNext, "+", FALSE, mx, my);

                edDrawTabButton(mr.introBtn, "Intro Vid", FALSE, mx, my);
                edDrawTabButton(mr.outroBtn, "Outro Vid", FALSE, mx, my);
                edDrawTabButton(mr.nisBtn, "NIS", FALSE, mx, my);
                edDrawTabButton(mr.nextMsnBtn, "Next Msn", FALSE, mx, my);

                edDrawTabButton(mr.fullSettingsBtn, "FULL SETTINGS [F8]", FALSE, mx, my);
                fontPrintf(mr.fullSettingsBtn.x1 + 10, mr.fullSettingsBtn.y0 + 3, EDUI_TEXT,
                           "Waves: %d | Script: %s", (int)ms->waveCount, ed->playtesting ? "ON" : "off");
            }
            else
            {
                n = editorScriptDebugRows(rows, 9);
                edDrawRows(px0 + 6, py0 + edRowHeight + 4, rows, n, 0);
            }
        }
        else if (edBottomPanelTab == 1)
        {
            sdword pageCount = edGetResPageCount();
            sdword start, slot;
            rectangle prevBtn, nextBtn;
            if (edResPage < 0) edResPage = 0;
            if (edResPage >= pageCount) edResPage = pageCount - 1;
            start = edResPage * ED_RES_PER_PAGE;
            for (slot = 0; slot < ED_RES_PER_PAGE; slot++)
            {
                sdword idx = start + slot;
                const EdResourcePreset *pr;
                rectangle tr;
                rectangle swatch;
                bool32 selected;
                bool32 hovered;
                if (idx >= ED_RES_PRESET_COUNT) break;
                pr = &kEdResourcePresets[idx];
                selected = (idx == edSelectedResPreset) ? TRUE : FALSE;
                edGetResTileRect(slot, &tr);
                hovered = (edMenuMode == ED_MENU_NONE &&
                           mx >= tr.x0 && mx <= tr.x1 && my >= tr.y0 && my <= tr.y1) ? TRUE : FALSE;
                primRectSolid2(&tr, selected ? colRGB(0, 62, 120) : (hovered ? colRGB(24, 48, 76) : colRGB(14, 20, 28)));
                primRectOutline2(&tr, selected ? 2 : 1, selected ? EDUI_SELECTED : colRGB(55, 85, 115));
                swatch.x0 = tr.x0 + 5;
                swatch.y0 = tr.y0 + 6;
                swatch.x1 = tr.x0 + 17;
                swatch.y1 = tr.y1 - 6;
                primRectSolid2(&swatch, pr->swatch);
                fontPrintf(tr.x0 + 22, tr.y0 + ((tr.y1 - tr.y0) - fontHeight(NULL)) / 2,
                           selected ? EDUI_SELECTED : EDUI_TEXT, "%s", pr->label);
            }
            edGetResPagerRects(&prevBtn, &nextBtn);
            primRectSolid2(&prevBtn, colRGB(24, 38, 56));
            primRectOutline2(&prevBtn, 1, colRGB(70, 105, 140));
            fontPrintf(prevBtn.x0 + 9, prevBtn.y0 + 2, EDUI_SELECTED, "<");
            primRectSolid2(&nextBtn, colRGB(24, 38, 56));
            primRectOutline2(&nextBtn, 1, colRGB(70, 105, 140));
            fontPrintf(nextBtn.x0 + 9, nextBtn.y0 + 2, EDUI_SELECTED, ">");
            fontPrintf(prevBtn.x1 + 5, prevBtn.y0 + 2, EDUI_TEXT, "%d/%d", (int)(edResPage + 1), (int)pageCount);
            fontPrintf(px0 + 8, py1 - edRowHeight - 2, colRGB(165, 190, 215),
                       "Drag or click map | Shift:X Ctrl:Y Alt:Z");
        }
        else if (edBottomPanelTab == 2)
        {
            sdword pageCount = edGetDerelictPageCount();
            sdword dCount = edGetDerelictCount();
            sdword start, slot;
            rectangle prevBtn, nextBtn;
            if (edDerelictPage < 0) edDerelictPage = 0;
            if (edDerelictPage >= pageCount) edDerelictPage = pageCount - 1;
            start = edDerelictPage * ED_RES_PER_PAGE;
            for (slot = 0; slot < ED_RES_PER_PAGE; slot++)
            {
                sdword idx = start + slot;
                const char *dname;
                char shortLabel[20];
                rectangle tr;
                rectangle swatch;
                bool32 selected;
                bool32 hovered;
                if (idx >= dCount) break;
                dname = edGetDerelictNameAt(idx);
                if (dname == NULL) continue;
                snprintf(shortLabel, sizeof(shortLabel), "%.15s", dname);
                selected = (idx == edSelectedDerelict) ? TRUE : FALSE;
                edGetResTileRect(slot, &tr);
                hovered = (edMenuMode == ED_MENU_NONE &&
                           mx >= tr.x0 && mx <= tr.x1 && my >= tr.y0 && my <= tr.y1) ? TRUE : FALSE;
                primRectSolid2(&tr, selected ? colRGB(0, 62, 120) : (hovered ? colRGB(24, 48, 76) : colRGB(14, 20, 28)));
                primRectOutline2(&tr, selected ? 2 : 1, selected ? EDUI_SELECTED : colRGB(55, 85, 115));
                swatch.x0 = tr.x0 + 5;
                swatch.y0 = tr.y0 + 6;
                swatch.x1 = tr.x0 + 13;
                swatch.y1 = tr.y1 - 6;
                primRectSolid2(&swatch, colRGB(185, 145, 95));
                fontPrintf(tr.x0 + 17, tr.y0 + ((tr.y1 - tr.y0) - fontHeight(NULL)) / 2,
                           selected ? EDUI_SELECTED : EDUI_TEXT, "%s", shortLabel);
            }
            edGetResPagerRects(&prevBtn, &nextBtn);
            primRectSolid2(&prevBtn, colRGB(24, 38, 56));
            primRectOutline2(&prevBtn, 1, colRGB(70, 105, 140));
            fontPrintf(prevBtn.x0 + 9, prevBtn.y0 + 2, EDUI_SELECTED, "<");
            primRectSolid2(&nextBtn, colRGB(24, 38, 56));
            primRectOutline2(&nextBtn, 1, colRGB(70, 105, 140));
            fontPrintf(nextBtn.x0 + 9, nextBtn.y0 + 2, EDUI_SELECTED, ">");
            fontPrintf(prevBtn.x1 + 5, prevBtn.y0 + 2, EDUI_TEXT, "%d/%d", (int)(edDerelictPage + 1), (int)pageCount);
            fontPrintf(px0 + 8, py1 - edRowHeight - 2, colRGB(165, 190, 215),
                       "Drag or click map | I/K:Pitch J/L:Yaw");
        }
        else if (edBottomPanelTab == 4)
        {
            sdword count = editorGetSkyboxCount();
            sdword curIdx, i;
            char curName[64];
            real32 theta = 0.0f, phi = 0.0f;
            rectangle tPrev, tLbl, tNext, pPrev, pLbl, pNext;
            char lbl[48];
            editorGetMapBackground(curName, sizeof(curName), &theta, &phi);
            curIdx = editorFindSkyboxIndex(curName);
            for (i = 0; i < count; i++)
            {
                rectangle tr;
                const char *name = editorGetSkyboxName(i);
                bool32 selected = (i == curIdx) ? TRUE : FALSE;
                bool32 hovered;
                edGetSkyboxTileRect(i, &tr);
                hovered = (edMenuMode == ED_MENU_NONE && edRectContains(tr, mx, my)) ? TRUE : FALSE;
                primRectSolid2(&tr, selected ? colRGB(0, 62, 120) : (hovered ? colRGB(24, 48, 76) : colRGB(14, 20, 28)));
                primRectOutline2(&tr, selected ? 2 : 1, selected ? EDUI_SELECTED : colRGB(55, 85, 115));
                fontPrintf(tr.x0 + 8, tr.y0 + ((tr.y1 - tr.y0) - fontHeight(NULL)) / 2,
                           selected ? EDUI_SELECTED : EDUI_TEXT, "%s", name ? name : "?");
            }
            edGetSkyboxAngleRects(&tPrev, &tLbl, &tNext, &pPrev, &pLbl, &pNext);
            edDrawTabButton(tPrev, "-", FALSE, mx, my);
            snprintf(lbl, sizeof(lbl), "Theta: %.0f", (double)theta);
            primRectSolid2(&tLbl, colRGB(14, 22, 34));
            primRectOutline2(&tLbl, 1, colRGB(55, 85, 115));
            fontPrintf(tLbl.x0 + 8, tLbl.y0 + 2, EDUI_TEXT, "%s", lbl);
            edDrawTabButton(tNext, "+", FALSE, mx, my);

            edDrawTabButton(pPrev, "-", FALSE, mx, my);
            snprintf(lbl, sizeof(lbl), "Phi: %.0f", (double)phi);
            primRectSolid2(&pLbl, colRGB(14, 22, 34));
            primRectOutline2(&pLbl, 1, colRGB(55, 85, 115));
            fontPrintf(pLbl.x0 + 8, pLbl.y0 + 2, EDUI_TEXT, "%s", lbl);
            edDrawTabButton(pNext, "+", FALSE, mx, my);
        }
        else
        {
            rectangle rPrev, rNext, rLbl, prevBtn, nextBtn;
            sdword fCount = factionGetCount();
            sdword pageCount = edGetShipPageCount();
            sdword sCount = edGetShipCount();
            sdword start, slot;
            const char *raceSlug;
            const FactionDef *fd;
            if (fCount > 0 && (edSelectedShipRace < 0 || edSelectedShipRace >= fCount)) edSelectedShipRace = 0;
            raceSlug = (fCount > 0) ? ShipRaceToStr((ShipRace)edSelectedShipRace) : "R1";
            fd = factionFindBySlugOrName(raceSlug);
            edGetShipRaceSelectorRects(&rPrev, &rNext, &rLbl);
            primRectSolid2(&rPrev, colRGB(24, 38, 56));
            primRectOutline2(&rPrev, 1, colRGB(70, 105, 140));
            fontPrintf(rPrev.x0 + 8, rPrev.y0 + 1, EDUI_SELECTED, "<");
            primRectSolid2(&rNext, colRGB(24, 38, 56));
            primRectOutline2(&rNext, 1, colRGB(70, 105, 140));
            fontPrintf(rNext.x0 + 8, rNext.y0 + 1, EDUI_SELECTED, ">");
            primRectSolid2(&rLbl, colRGB(14, 22, 34));
            primRectOutline2(&rLbl, 1, colRGB(55, 85, 115));
            fontPrintf(rLbl.x0 + 8, rLbl.y0 + 1, EDUI_SELECTED, "Player/Race: %s (%s)",
                       raceSlug ? raceSlug : "?", fd ? fd->display_name : "unknown");

            if (edShipPage < 0) edShipPage = 0;
            if (edShipPage >= pageCount) edShipPage = pageCount - 1;
            start = edShipPage * ED_RES_PER_PAGE;
            for (slot = 0; slot < ED_RES_PER_PAGE; slot++)
            {
                sdword idx = start + slot;
                const char *sname;
                char shortLabel[20];
                rectangle tr, swatch;
                bool32 selected, hovered;
                if (idx >= sCount) break;
                {
                    ShipType st = edGetShipTypeAt(idx);
                    sname = ((sdword)st >= 0) ? ShipTypeToStr(st) : NULL;
                }
                if (sname == NULL) continue;
                snprintf(shortLabel, sizeof(shortLabel), "%.15s", sname);
                selected = (idx == edSelectedShipType) ? TRUE : FALSE;
                edGetShipTileRect(slot, &tr);
                hovered = (edMenuMode == ED_MENU_NONE &&
                           mx >= tr.x0 && mx <= tr.x1 && my >= tr.y0 && my <= tr.y1) ? TRUE : FALSE;
                primRectSolid2(&tr, selected ? colRGB(0, 62, 120) : (hovered ? colRGB(24, 48, 76) : colRGB(14, 20, 28)));
                primRectOutline2(&tr, selected ? 2 : 1, selected ? EDUI_SELECTED : colRGB(55, 85, 115));
                swatch.x0 = tr.x0 + 5;
                swatch.y0 = tr.y0 + 5;
                swatch.x1 = tr.x0 + 13;
                swatch.y1 = tr.y1 - 5;
                primRectSolid2(&swatch, colRGB(80, 220, 120));
                fontPrintf(tr.x0 + 17, tr.y0 + ((tr.y1 - tr.y0) - fontHeight(NULL)) / 2,
                           selected ? EDUI_SELECTED : EDUI_TEXT, "%s", shortLabel);
            }
            edGetResPagerRects(&prevBtn, &nextBtn);
            primRectSolid2(&prevBtn, colRGB(24, 38, 56));
            primRectOutline2(&prevBtn, 1, colRGB(70, 105, 140));
            fontPrintf(prevBtn.x0 + 9, prevBtn.y0 + 2, EDUI_SELECTED, "<");
            primRectSolid2(&nextBtn, colRGB(24, 38, 56));
            primRectOutline2(&nextBtn, 1, colRGB(70, 105, 140));
            fontPrintf(nextBtn.x0 + 9, nextBtn.y0 + 2, EDUI_SELECTED, ">");
            fontPrintf(prevBtn.x1 + 5, prevBtn.y0 + 2, EDUI_TEXT, "%d/%d", (int)(edShipPage + 1), (int)pageCount);
            if (edIsMinorFactionSelected())
            {
                rectangle rsBtn;
                edGetShipResourceSphereBtnRect(&rsBtn);
                edDrawTabButton(rsBtn,
                                edShipToResourceSphere ? "ResourceSphere: ON" : "ResourceSphere: OFF",
                                edShipToResourceSphere, mx, my);
            }
            else
            {
                fontPrintf(px0 + 8, py1 - edRowHeight - 2, colRGB(165, 190, 215),
                           "Drag or click map | Race: %s", raceSlug ? raceSlug : "?");
            }
        }
        if (edDraggingFromPalette && edPaletteDragPreset >= 0 && edPaletteDragPreset < ED_RES_PRESET_COUNT)
        {
            const EdResourcePreset *pr = &kEdResourcePresets[edPaletteDragPreset];
            rectangle ghost = { mx + 10, my - 10, mx + 110, my + 12 };
            primRectSolid2(&ghost, colRGB(0, 50, 100));
            primRectOutline2(&ghost, 1, pr->swatch);
            fontPrintf(ghost.x0 + 6, ghost.y0 + 4, EDUI_SELECTED, "%s", pr->label);
        }
        else if (edDraggingDerelictFromPalette && edPaletteDragDerelict >= 0 && edPaletteDragDerelict < edGetDerelictCount())
        {
            const char *dname = edGetDerelictNameAt(edPaletteDragDerelict);
            rectangle ghost = { mx + 10, my - 10, mx + 150, my + 12 };
            primRectSolid2(&ghost, colRGB(0, 50, 100));
            primRectOutline2(&ghost, 1, colRGB(185, 145, 95));
            fontPrintf(ghost.x0 + 6, ghost.y0 + 4, EDUI_SELECTED, "%.18s", dname ? dname : "");
        }
        else if (edDraggingShipFromPalette && edPaletteDragShip >= 0 && edPaletteDragShip < edGetShipCount())
        {
            ShipType ghostSt = edGetShipTypeAt(edPaletteDragShip);
            const char *sname = ((sdword)ghostSt >= 0) ? ShipTypeToStr(ghostSt) : NULL;
            rectangle ghost = { mx + 10, my - 10, mx + 150, my + 12 };
            primRectSolid2(&ghost, colRGB(0, 50, 100));
            primRectOutline2(&ghost, 1, colRGB(80, 220, 120));
            fontPrintf(ghost.x0 + 6, ghost.y0 + 4, EDUI_SELECTED, "%.18s", sname ? sname : "");
        }
    }
    if (edActiveDragAxis > 0)
    {
        const char *axisLabel = (edActiveDragAxis == 1) ? "LOCK: X-AXIS (Shift)"
                              : (edActiveDragAxis == 2) ? "LOCK: Y-AXIS (Ctrl)"
                              : "LOCK: Z-AXIS (Alt)";
        color axisCol = (edActiveDragAxis == 1) ? colRGB(255, 90, 90)
                      : (edActiveDragAxis == 2) ? colRGB(90, 255, 110)
                      : colRGB(90, 170, 255);
        rectangle badge = { EDUI_PANEL_W + 116, 8, EDUI_PANEL_W + 290, 8 + edRowHeight + 4 };
        primRectSolid2(&badge, colRGB(12, 18, 28));
        primRectOutline2(&badge, 1, axisCol);
        fontPrintf(badge.x0 + 8, badge.y0 + 3, axisCol, "%s", axisLabel);
    }
    fontPrintf(EDUI_PANEL_W + 120, h - 2 * edRowHeight, EDUI_TEXT, "%s  [F8: Mission]  [F10: Ship]  [ESC: Menu]", ed->status);
    }
    }

    if (edMenuMode == ED_MENU_MAIN)
    {
        const char *menuItems[ED_MAIN_MENU_MAX_ITEMS];
        EditorMainMenuAction menuActions[ED_MAIN_MENU_MAX_ITEMS];
        sdword count = edMainMenuGetItems(menuItems, menuActions);
        sdword bw = 280;
        sdword btnH = 28;
        sdword btnStep = 36;
        sdword bh = 56 + count * btnStep;
        sdword bx0 = (w - bw) / 2;
        sdword by0 = (h - bh) / 2;
        sdword btnX0 = bx0 + 20;
        sdword btnX1 = bx0 + bw - 20;
        sdword btnY0 = by0 + 42;
        sdword mx = mouseCursorX();
        sdword my = mouseCursorY();
        sdword i;
        fonthandle hfont = edHeaderFont ? edHeaderFont : edFont;

        if (edMenuSel >= count) edMenuSel = count - 1;
        edPanel(bx0, by0, bx0 + bw, by0 + bh);
        edDialogHeader(bx0, by0, bx0 + bw, "MAP EDITOR MENU");
        fontMakeCurrent(hfont);
        for (i = 0; i < count; i++)
        {
            rectangle br = { btnX0, btnY0 + i * btnStep, btnX1, btnY0 + i * btnStep + btnH };
            bool32 hovered = (mx >= br.x0 && mx <= br.x1 && my >= br.y0 && my <= br.y1) ? TRUE : FALSE;
            ferbuttonstate st = (i == edMenuSel)
                ? (hovered ? b_off_focus_mouse : b_off_focus)
                : (hovered ? b_off_mouse : b_off);
            sdword tw = fontWidth((char *)menuItems[i]);
            sdword tx = br.x0 + ((br.x1 - br.x0) - tw) / 2;
            sdword ty = br.y0 + ((br.y1 - br.y0) - fontHeight(NULL)) / 2;
            primRectSolid2(&br, colRGB(0, 0, 0));
            ferDrawButton(br, st);
            fontPrintf(tx, ty, EDUI_SELECTED, "%s", menuItems[i]);
        }
        fontMakeCurrent(edFont);
    }
    else if (edMenuMode == ED_MENU_MISSION_SETTINGS)
    {
        static char mRows[12][MS_ED_ROW_MAX];
        static char wRows[20][MS_ED_ROW_MAX];
        MissionSettingsState *ms = missionSettingsGet();
        sdword bw = (w - 32 < 680) ? (w - 32) : 680;
        sdword bh = (h - 40 < 440) ? (h - 40) : 440;
        sdword bx0 = (w - bw) / 2;
        sdword by0 = (h - bh) / 2;
        sdword mn, wn, i;
        rectangle addBtn = { bx0 + 16, by0 + bh - 36, bx0 + 156, by0 + bh - 10 };
        rectangle expBtn = { bx0 + 168, by0 + bh - 36, bx0 + 348, by0 + bh - 10 };
        rectangle doneBtn = { bx0 + bw - 136, by0 + bh - 36, bx0 + bw - 16, by0 + bh - 10 };
        fonthandle hfont = edHeaderFont ? edHeaderFont : edFont;

        edPanel(bx0, by0, bx0 + bw, by0 + bh);
        edDialogHeader(bx0, by0, bx0 + bw, "SINGLE-PLAYER MISSION SETTINGS (Videos, Cutscenes, Win/Loss, Spawns)");
        msMetaY0 = by0 + 34;
        mn = missionSettingsMetaRows(mRows, 10);
        for (i = 0; i < mn; i++)
        {
            fontPrintf(bx0 + 16, msMetaY0 + i * edRowHeight, EDUI_TEXT, "%s", mRows[i]);
        }

        fontPrintf(bx0 + 16, msMetaY0 + mn * edRowHeight + 6, EDUI_SELECTED,
                   "ENEMY SPAWN WAVES (A add, Del rm, R race, T ship, +/- cnt, ,/. delay)");
        msWaveY0 = msMetaY0 + (mn + 1) * edRowHeight + 10;
        wn = missionSettingsWaveRows(wRows, 12);
        for (i = 0; i < wn; i++)
        {
            fontPrintf(bx0 + 16, msWaveY0 + i * edRowHeight,
                       (wRows[i][0] == '>') ? EDUI_SELECTED : EDUI_TEXT, "%s", wRows[i]);
        }

        primRectSolid2(&addBtn, colRGB(0, 0, 0));
        ferDrawButton(addBtn, b_off);
        primRectSolid2(&expBtn, colRGB(0, 0, 0));
        ferDrawButton(expBtn, b_off_focus);
        primRectSolid2(&doneBtn, colRGB(0, 0, 0));
        ferDrawButton(doneBtn, b_off);
        fontMakeCurrent(hfont);
        fontPrintf(addBtn.x0 + 20, addBtn.y0 + 6, EDUI_SELECTED, "ADD WAVE");
        fontPrintf(expBtn.x0 + 14, expBtn.y0 + 6, EDUI_SELECTED, "EXPORT SCRIPT/TOML");
        fontPrintf(doneBtn.x0 + 36, doneBtn.y0 + 6, EDUI_SELECTED, "DONE");
        fontMakeCurrent(edFont);
        fontPrintf(bx0 + 16, by0 + bh - 54, EDUI_SELECTED, "%s", ms->status);
    }
    else if (edMenuMode == ED_MENU_SHIP_IMPORT_LIST)
    {
        sdword cnt = shipEditorGetFactionShipCount(seImportFaction);
        sdword visRows = 14;
        sdword bw = (w - 32 < 520) ? (w - 32) : 520;
        sdword bh = 74 + visRows * (edRowHeight + 2) + 46;
        sdword bx0 = (w - bw) / 2;
        sdword by0 = (h - bh) / 2;
        sdword tabY0 = by0 + 34;
        sdword listY0 = by0 + 66;
        sdword mx = mouseCursorX();
        sdword my = mouseCursorY();
        sdword i;
        rectangle r1Tab = { bx0 + 16, tabY0, bx0 + 180, tabY0 + 24 };
        rectangle r2Tab = { bx0 + 190, tabY0, bx0 + 354, tabY0 + 24 };
        rectangle impBtn = { bx0 + 16, by0 + bh - 36, bx0 + 156, by0 + bh - 10 };
        rectangle cstBtn = { bx0 + 168, by0 + bh - 36, bx0 + 328, by0 + bh - 10 };
        rectangle backBtn = { bx0 + bw - 136, by0 + bh - 36, bx0 + bw - 16, by0 + bh - 10 };
        fonthandle hfont = edHeaderFont ? edHeaderFont : edFont;

        edPanel(bx0, by0, bx0 + bw, by0 + bh);
        edDialogHeader(bx0, by0, bx0 + bw, "IMPORT EXISTING SHIP  (Tab: Switch Faction)");
        primRectSolid2(&r1Tab, colRGB(0, 0, 0));
        ferDrawButton(r1Tab, (seImportFaction == 0) ? b_off_focus : b_off);
        primRectSolid2(&r2Tab, colRGB(0, 0, 0));
        ferDrawButton(r2Tab, (seImportFaction == 1) ? b_off_focus : b_off);
        fontMakeCurrent(hfont);
        fontPrintf(r1Tab.x0 + 22, r1Tab.y0 + 5, (seImportFaction == 0) ? EDUI_SELECTED : EDUI_TEXT, "KUSHAN (R1)");
        fontPrintf(r2Tab.x0 + 22, r2Tab.y0 + 5, (seImportFaction == 1) ? EDUI_SELECTED : EDUI_TEXT, "TAIIDAN (R2)");
        fontMakeCurrent(edFont);

        for (i = 0; i < visRows && (seImportScroll + i) < cnt; i++)
        {
            sdword idx = seImportScroll + i;
            sdword ry = listY0 + i * (edRowHeight + 2);
            bool32 sel = (idx == seImportSel) ? TRUE : FALSE;
            bool32 hov = (mx >= bx0 + 12 && mx <= bx0 + bw - 12 && my >= ry && my < ry + edRowHeight + 2) ? TRUE : FALSE;
            if (sel || hov)
            {
                rectangle hr = { bx0 + 12, ry - 1, bx0 + bw - 12, ry + edRowHeight };
                primRectSolid2(&hr, sel ? colRGB(0, 50, 100) : colRGB(0, 30, 65));
            }
            fontPrintf(bx0 + 20, ry, sel ? EDUI_SELECTED : EDUI_TEXT, "%s/%s",
                       shipEditorGetFactionSlug(seImportFaction),
                       shipEditorGetFactionShipName(seImportFaction, idx));
        }

        {
            bool32 hov1 = (mx >= impBtn.x0 && mx <= impBtn.x1 && my >= impBtn.y0 && my <= impBtn.y1) ? TRUE : FALSE;
            bool32 hov2 = (mx >= cstBtn.x0 && mx <= cstBtn.x1 && my >= cstBtn.y0 && my <= cstBtn.y1) ? TRUE : FALSE;
            bool32 hov3 = (mx >= backBtn.x0 && mx <= backBtn.x1 && my >= backBtn.y0 && my <= backBtn.y1) ? TRUE : FALSE;
            primRectSolid2(&impBtn, colRGB(0, 0, 0));
            ferDrawButton(impBtn, hov1 ? b_off_focus_mouse : b_off_focus);
            primRectSolid2(&cstBtn, colRGB(0, 0, 0));
            ferDrawButton(cstBtn, hov2 ? b_off_mouse : b_off);
            primRectSolid2(&backBtn, colRGB(0, 0, 0));
            ferDrawButton(backBtn, hov3 ? b_off_mouse : b_off);
            fontMakeCurrent(hfont);
            fontPrintf(impBtn.x0 + 34, impBtn.y0 + 6, EDUI_SELECTED, "IMPORT");
            fontPrintf(cstBtn.x0 + 18, cstBtn.y0 + 6, EDUI_SELECTED, "CUSTOM PATH");
            fontPrintf(backBtn.x0 + 38, backBtn.y0 + 6, EDUI_SELECTED, "BACK");
            fontMakeCurrent(edFont);
        }
    }
    else if (edMenuMode == ED_MENU_IMPORT_TYPE_PROMPT)
    {
        sdword bw = 360, bh = 160;
        sdword bx0 = (w - bw) / 2;
        sdword by0 = (h - bh) / 2;
        sdword mx = mouseCursorX();
        sdword my = mouseCursorY();
        rectangle skBtn = { bx0 + 20, by0 + 82, bx0 + 174, by0 + 110 };
        rectangle cpBtn = { bx0 + 186, by0 + 82, bx0 + 340, by0 + 110 };
        rectangle cancelBtn = { bx0 + bw / 2 - 54, by0 + 122, bx0 + bw / 2 + 54, by0 + 148 };
        edPanel(bx0, by0, bx0 + bw, by0 + bh);
        edDialogHeader(bx0, by0, bx0 + bw, "SELECT IMPORT MAP TYPE");
        fontPrintf(bx0 + 20, by0 + 42, EDUI_TEXT, "Could not determine map type automatically.");
        fontPrintf(bx0 + 20, by0 + 60, EDUI_TEXT, "Import as Skirmish or Campaign?");
        edDrawModalButton(skBtn, "[1] SKIRMISH", TRUE, mx, my);
        edDrawModalButton(cpBtn, "[2] CAMPAIGN", FALSE, mx, my);
        edDrawModalButton(cancelBtn, "CANCEL", FALSE, mx, my);
    }
    else if (edMenuMode == ED_MENU_SKIRMISH)
    {
        sdword cnt = editorGetSkirmishMapCount();
        sdword visRows = 14;
        sdword bw = (w - 32 < 580) ? (w - 32) : 580;
        sdword bh = 44 + visRows * (edRowHeight + 2) + 46;
        sdword bx0 = (w - bw) / 2;
        sdword by0 = (h - bh) / 2;
        sdword listY0 = by0 + 36;
        sdword mx = mouseCursorX();
        sdword my = mouseCursorY();
        sdword i;
        rectangle tmplBtn = { bx0 + 16, by0 + bh - 36, bx0 + 176, by0 + bh - 10 };
        rectangle openBtn = { bx0 + 188, by0 + bh - 36, bx0 + 348, by0 + bh - 10 };
        rectangle backBtn = { bx0 + bw - 136, by0 + bh - 36, bx0 + bw - 16, by0 + bh - 10 };
        fonthandle hfont = edHeaderFont ? edHeaderFont : edFont;

        edPanel(bx0, by0, bx0 + bw, by0 + bh);
        edDialogHeader(bx0, by0, bx0 + bw, "NEW SKIRMISH MAP FROM TEMPLATE");
        if (cnt == 0)
        {
            fontPrintf(bx0 + 16, listY0, EDUI_TEXT, "No skirmish maps found in multiplayer/ directory.");
        }
        else
        {
            for (i = 0; i < visRows && (edSkirmishScroll + i) < cnt; i++)
            {
                sdword idx = edSkirmishScroll + i;
                sdword ry = listY0 + i * (edRowHeight + 2);
                bool32 sel = (idx == edSkirmishSel) ? TRUE : FALSE;
                bool32 hov = (mx >= bx0 + 12 && mx <= bx0 + bw - 12 && my >= ry && my < ry + edRowHeight + 2) ? TRUE : FALSE;
                if (sel || hov)
                {
                    rectangle hr = { bx0 + 12, ry - 1, bx0 + bw - 12, ry + edRowHeight };
                    primRectSolid2(&hr, sel ? colRGB(0, 50, 100) : colRGB(0, 30, 65));
                }
                fontPrintf(bx0 + 18, ry, sel ? EDUI_SELECTED : EDUI_TEXT, "%s (%dp) - %s",
                           editorGetSkirmishMapName(idx), (int)editorGetSkirmishMapPlayers(idx), editorGetSkirmishMapTitle(idx));
            }
        }
        {
            bool32 hov1 = (mx >= tmplBtn.x0 && mx <= tmplBtn.x1 && my >= tmplBtn.y0 && my <= tmplBtn.y1) ? TRUE : FALSE;
            bool32 hov2 = (mx >= openBtn.x0 && mx <= openBtn.x1 && my >= openBtn.y0 && my <= openBtn.y1) ? TRUE : FALSE;
            bool32 hov3 = (mx >= backBtn.x0 && mx <= backBtn.x1 && my >= backBtn.y0 && my <= backBtn.y1) ? TRUE : FALSE;
            primRectSolid2(&tmplBtn, colRGB(0, 0, 0));
            ferDrawButton(tmplBtn, hov1 ? b_off_focus_mouse : b_off_focus);
            primRectSolid2(&openBtn, colRGB(0, 0, 0));
            ferDrawButton(openBtn, hov2 ? b_off_mouse : b_off);
            primRectSolid2(&backBtn, colRGB(0, 0, 0));
            ferDrawButton(backBtn, hov3 ? b_off_mouse : b_off);
            fontMakeCurrent(hfont);
            fontPrintf(tmplBtn.x0 + 14, tmplBtn.y0 + 6, EDUI_SELECTED, "USE TEMPLATE");
            fontPrintf(openBtn.x0 + 16, openBtn.y0 + 6, EDUI_SELECTED, "EDIT ORIGINAL");
            fontPrintf(backBtn.x0 + 38, backBtn.y0 + 6, EDUI_SELECTED, "BACK");
            fontMakeCurrent(edFont);
        }
    }
    else if (edMenuMode == ED_MENU_KEYBINDINGS)
    {
        static const char *kBinds[][2] = {
            { "A / E / D / H / P", "Add Ship / Resource / Derelict / Hazard / AI Point" },
            { "Del",               "Delete selected entity" },
            { "Ctrl+Z / Ctrl+S",   "Undo / Save map" },
            { "T / R / V",         "Cycle type / race or dist / resource render" },
            { "+ / -",             "Increase / decrease count" },
            { ". / ,",             "Increase / decrease resource units (RUs)" },
            { "M / [ / ] / S",     "Cycle map param / adjust / toggle RenderStars" },
            { "B",                 "Toggle playable area bounds overlay" },
            { "Arrows / PgUp/Dn",  "Move selected entity X / Y / Z" },
            { "Tab / Shift+Tab",   "Select next / previous entity" },
            { "C / N",             "Next campaign / next mission" },
            { "F5 / F6 / F8 / F9", "Playtest / Goto XYZ / Mission / toggle" },
            { "F10",               "Ship / Faction Editor (3D preview)" },
            { "Mouse",             "LMB select/place/drag, RMB orbit, MMB pan, Wheel zoom" }
        };
        sdword nb = (sdword)(sizeof(kBinds) / sizeof(kBinds[0]));
        sdword bw = (w - 32 < 600) ? (w - 32) : 600;
        sdword bh = 44 + nb * (edRowHeight + 2) + 42;
        sdword bx0 = (w - bw) / 2;
        sdword by0 = (h - bh) / 2;
        sdword mx = mouseCursorX();
        sdword my = mouseCursorY();
        sdword i;
        rectangle closeBtn = { bx0 + bw / 2 - 70, by0 + bh - 36, bx0 + bw / 2 + 70, by0 + bh - 10 };
        bool32 closeHov = (mx >= closeBtn.x0 && mx <= closeBtn.x1 && my >= closeBtn.y0 && my <= closeBtn.y1) ? TRUE : FALSE;

        edPanel(bx0, by0, bx0 + bw, by0 + bh);
        edDialogHeader(bx0, by0, bx0 + bw, "MAP EDITOR KEYBINDINGS");
        for (i = 0; i < nb; i++)
        {
            sdword ry = by0 + 36 + i * (edRowHeight + 2);
            fontPrintf(bx0 + 16, ry, EDUI_SELECTED, "%s", kBinds[i][0]);
            fontPrintf(bx0 + 170, ry, EDUI_TEXT, "%s", kBinds[i][1]);
        }
        primRectSolid2(&closeBtn, colRGB(0, 0, 0));
        ferDrawButton(closeBtn, closeHov ? b_off_focus_mouse : b_off_focus);
        {
            fonthandle hfont = edHeaderFont ? edHeaderFont : edFont;
            sdword tw, tx, ty;
            fontMakeCurrent(hfont);
            tw = fontWidth("BACK");
            tx = closeBtn.x0 + ((closeBtn.x1 - closeBtn.x0) - tw) / 2;
            ty = closeBtn.y0 + ((closeBtn.y1 - closeBtn.y0) - fontHeight(NULL)) / 2;
            fontPrintf(tx, ty, EDUI_SELECTED, "BACK");
            fontMakeCurrent(edFont);
        }
    }
    else if (edMenuMode == ED_MENU_CONFIRM_REMOVE_MAP)
    {
        sdword bw = 420, bh = 156;
        sdword bx0 = (w - bw) / 2;
        sdword by0 = (h - bh) / 2;
        sdword mx = mouseCursorX();
        sdword my = mouseCursorY();
        bool32 isCust = editorIsSkirmishMapCustom(ed->skirmishIndex);
        const char *mname = editorGetSkirmishMapName(ed->skirmishIndex);
        rectangle delBtn = { bx0 + 16, by0 + bh - 38, bx0 + 150, by0 + bh - 12 };
        rectangle hideBtn = { bx0 + 160, by0 + bh - 38, bx0 + 294, by0 + bh - 12 };
        rectangle cancelBtn = { bx0 + bw - 116, by0 + bh - 38, bx0 + bw - 16, by0 + bh - 12 };
        edPanel(bx0, by0, bx0 + bw, by0 + bh);
        edDialogHeader(bx0, by0, bx0 + bw, "REMOVE MAP FROM EDITOR");
        fontPrintf(bx0 + 18, by0 + 44, EDUI_SELECTED, "Map: %s (%s)", mname ? mname : "?",
                   isCust ? "Custom" : "Base");
        if (isCust)
        {
            fontPrintf(bx0 + 18, by0 + 66, EDUI_TEXT, "Delete files from disk, or hide from editor list?");
            edDrawModalButton(delBtn, "DELETE FILES", TRUE, mx, my);
            edDrawModalButton(hideBtn, "HIDE ONLY", FALSE, mx, my);
        }
        else
        {
            fontPrintf(bx0 + 18, by0 + 66, EDUI_TEXT, "Base map files are preserved; hide from editor list?");
            edDrawModalButton(delBtn, "HIDE MAP", TRUE, mx, my);
        }
        edDrawModalButton(cancelBtn, "CANCEL", FALSE, mx, my);
    }
    else if (edMenuIsTextPrompt(edMenuMode))
    {
        sdword bw = (w - 32 < 620) ? (w - 32) : 620;
        sdword bh = (edMenuMode == ED_MENU_SAVE_PROMPT) ? 140 : 118;
        sdword bx0 = (w - bw) / 2;
        sdword by0 = (h - bh) / 2;
        sdword mx = mouseCursorX();
        sdword my = mouseCursorY();
        rectangle ir = { bx0 + 16, by0 + 40, bx0 + bw - 16, by0 + 68 };
        rectangle okBtn, cancelBtn;
        const char *title = "EDIT VALUE";
        if (edMenuMode == ED_MENU_SAVE_PROMPT) title = "SAVE MAP AS (MAP NAME)";
        else if (edMenuMode == ED_MENU_RENAME_MAP) title = "RENAME MAP (NEW NAME)";
        else if (edMenuMode == ED_MENU_EXPORT_HWMAP) title = "EXPORT SKIRMISH BUNDLE (.hwmap)";
        else if (edMenuMode == ED_MENU_LOAD_PROMPT) title = "LOAD / IMPORT MAP (.hwmap / .level)";
        else if (edMenuMode == ED_MENU_EDIT_POS) title = "EDIT POSITION (X, Y, Z)";
        else if (edMenuMode == ED_MENU_EDIT_RUS) title = "EDIT RESOURCE UNITS (RUs)";
        else if (edMenuMode == ED_MENU_EDIT_MAP_NAME) title = "EDIT MAP NAME";
        else if (edMenuMode == ED_MENU_EDIT_MAP_DESC) title = "EDIT FIELD DESCRIPTION";
        else if (edMenuMode == ED_MENU_EDIT_MAP_SIZE) title = "EDIT MAP SIZE (X, Y, Z)";
        else if (edMenuMode == ED_MENU_TEMPLATE_NAME_PROMPT) title = "NEW SKIRMISH MAP NAME (e.g. MyMap4)";
        else if (edMenuMode == ED_MENU_IMPORT_NAME_PROMPT) title = "RENAME IMPORTED MAP (e.g. MyMap4)";
        else if (edMenuMode == ED_MENU_GOTO_POS) title = "GO TO MAP POINT (X, Y, Z)";
        else if (edMenuMode == ED_MENU_SHIP_IMPORT) title = "IMPORT SHIP (.shp path or r1/ioncannonfrigate)";
        else if (edMenuMode == ED_MENU_SHIP_EXPORT) title = "EXPORT SHIP FILE (.shp)";
        else if (edMenuMode == ED_MENU_SHIP_EDIT_STAT)
        {
            if (seEditStatRow == 1) title = "EDIT SHIP: HP, SPEED, MASS";
            else if (seEditStatRow == 2) title = "EDIT SHIP: COST, BUILDTIME, FUEL";
            else if (seEditStatRow == 5) title = "EDIT GUN: DAMAGE LO, DAMAGE HI";
            else if (seEditStatRow == 6) title = "EDIT GUN: RANGE, BULLET SPEED";
            else if (seEditStatRow == 7) title = "EDIT GUN: FIRETIME, OFFSET X, Y, Z";
            else title = "EDIT SHIP / GUN STAT";
        }
        else if (edMenuMode == ED_MENU_MISSION_EDIT_FIELD) title = "EDIT MISSION SETTING";
        else if (edMenuMode == ED_MENU_SET_MAP_GROUP) title = "SET MAP GROUP (blank to clear)";
        edPanel(bx0, by0, bx0 + bw, by0 + bh);
        edDialogHeader(bx0, by0, bx0 + bw, title);
        primRectSolid2(&ir, colRGB(0, 0, 0));
        ferDrawButton(ir, te_off_focus);
        {
            sdword ty = ir.y0 + ((ir.y1 - ir.y0) - fontHeight(NULL)) / 2;
            char prefix[ED_PATH_MAX];
            sdword cpos = edPromptCursor;
            sdword slen = (sdword)strlen(edPromptBuf);
            sdword caretX;
            if (cpos < 0) cpos = 0;
            if (cpos > slen) cpos = slen;
            memcpy(prefix, edPromptBuf, (size_t)cpos);
            prefix[cpos] = '\0';
            fontPrintf(ir.x0 + 8, ty, EDUI_TEXT, "%s", edPromptBuf);
            caretX = ir.x0 + 8 + fontWidth(prefix);
            primLine2(caretX, ir.y0 + 5, caretX, ir.y1 - 5, EDUI_SELECTED);
        }
        edGetPromptButtonRects(w, h, &okBtn, &cancelBtn);
        if (edMenuMode == ED_MENU_SAVE_PROMPT)
        {
            fontPrintf(bx0 + 16, ir.y1 + 8, colRGB(210, 210, 140),
                       "Note: Saves a copy in the map editor only. To share, use Export (.hwmap).");
        }
        fontPrintf(bx0 + 16, okBtn.y0 + 5, EDUI_TEXT, "Enter: OK   Esc: Cancel");
        edDrawModalButton(okBtn, "OK", TRUE, mx, my);
        edDrawModalButton(cancelBtn, "CANCEL", FALSE, mx, my);
    }

    mouseDisabled = FALSE;
    mouseIsVisible = TRUE;
    mouseDraw();
    fontMakeCurrent(old);
}
