/*=============================================================================
    Name    : ScenPick.c
    Purpose : Functionality to choose scenarios

    Created 10/21/1997 by lmoloney
    Copyright Relic Entertainment, Inc.  All rights reserved.
=============================================================================*/

#ifdef _WIN32
    #include <io.h>
    #include <direct.h>
#else
    #include <sys/stat.h>
    #include <dirent.h>
    #include <unistd.h>
#endif

#include <stdlib.h>
#include <string.h>

#if !defined _MSC_VER
#include <strings.h>
#endif

#include <ctype.h>
#include "Debug.h"
#include "File.h"
#include "Memory.h"
#include "utility.h"
#include "font.h"
#include "FontReg.h"
#include "prim2d.h"
#include "mouse.h"
#include "Scroller.h"
#include "ScenPick.h"
#include "texreg.h"
#include "render.h"
#include "BMP.h"
#include "MaxMultiplayer.h"
#include "MultiplayerGame.h"
#include "FEColour.h"
#include "StatScript.h"
#include "Subtitle.h"
#include "StringSupport.h"

#ifdef _MSC_VER
    #define strcasecmp _stricmp
#endif

/*=============================================================================
    Data:
=============================================================================*/

char DefaultScenario[100] = "Default";

void spScenarioWindowInit(char *name, featom *atom);
void spScenarioNameDraw(featom *atom, regionhandle region);
void spScenarioBitmap(featom *atom, regionhandle region);
void spScenarioFileDraw(featom *atom, regionhandle region);
void spRemoveMap(char *name, featom *atom);

//void spScenarioBitmap(char *name, featom *atom);

fecallback spCallbacks[] =
{
    {spScenarioWindowInit, "CS_ScenarioWindowInit"},
    {spRemoveMap,          "CS_RemoveMap"},
    //{spScenarioBitmap, "CS_ScenarioBitmap"},
    {NULL, NULL}
};

fedrawcallback spDrawCallbacks[] =
{
    {spScenarioNameDraw,   "CS_ScenarioName"},
    {spScenarioBitmap,     "CS_ScenarioBitmap"},
    {spScenarioFileDraw,   "CS_ScenarioFile"},
    {NULL, NULL}
};

listwindowhandle spScenarioListWindow = NULL;
//regionhandle     spScenarioBitmapWindow = NULL;

#ifdef _WIN32
char *scenarioRootPath = "MultiPlayer\\";
#else
char *scenarioRootPath = "MultiPlayer/";
#endif

lifheader *scenarioImage;
udword scenarioTexture = TR_InvalidInternalHandle;

sdword spTextureWidth, spTextureHeight;
ubyte* spTextureData = NULL;

bool32 spPickerStarted = FALSE;

#define SCP_TEXTURE_INSET 3


spscenario *spScenarios;                        //list of available scenarios
sdword spCurrentSelected = 0;                   //current scenario index, if OK is pressed
sdword spNumberScenarios = 0;                   //number of available scenarios
sdword spScenarioListLength = SCP_ScenarioListLength;//length of scenario list

fonthandle spListFont, spNameFont;              //fonts used for font printing

color spSelectedColor = SCP_SelectedColor;       //color to draw selected one at

uword spTopIndex = 0;                          //index of what is at the top of the list
uword spDisplayLength = SCP_DisplayListLength;  //number of scenarios displayed at one time

//text description stuff
sdword spNDescriptionLines = 0;                 //number of text description lines
char **spDescriptionLines = NULL;               //the actual lines
char *spDescription = NULL;                     //the actual description (may be chopped)
fonthandle spDescriptionFont = FONT_InvalidFontHandle;//font to print in
bool32 spDescriptionShadow = FALSE;                      //print with a dropshadow?
color spDescriptionColor = colWhite;            //print in what color?
GameType *gameTypeFromDescription = NULL;
static void spMissionDescriptionSet(char *directory,char *field,void *dataToFillIn);
static void spDescriptionFontSet(char *directory,char *field,void *dataToFillIn);
extern scriptStructEntry StaticMGInfoScriptTable[];
scriptEntry spDescriptionTweaks[] =
{
    {"Description", spMissionDescriptionSet, NULL},
    {"Font", spDescriptionFontSet, NULL},
    {"Color", scriptSetRGBCB, &spDescriptionColor},
    {"DropShadow", scriptSetBool8, &spDescriptionShadow},
    
    END_SCRIPT_ENTRY
};

scriptEntry spDescriptionTweaksFrench[] =
{
    {"DescriptionFrench", spMissionDescriptionSet, NULL},
    {"Font", spDescriptionFontSet, NULL},
    {"Color", scriptSetRGBCB, &spDescriptionColor},
    {"DropShadow", scriptSetBool8, &spDescriptionShadow},
    
    END_SCRIPT_ENTRY
};

scriptEntry spDescriptionTweaksGerman[] =
{
    {"DescriptionGerman", spMissionDescriptionSet, NULL},
    {"Font", spDescriptionFontSet, NULL},
    {"Color", scriptSetRGBCB, &spDescriptionColor},
    {"DropShadow", scriptSetBool8, &spDescriptionShadow},
    
    END_SCRIPT_ENTRY
};

scriptEntry spDescriptionTweaksSpanish[] =
{
    {"DescriptionSpanish", spMissionDescriptionSet, NULL},
    {"Font", spDescriptionFontSet, NULL},
    {"Color", scriptSetRGBCB, &spDescriptionColor},
    {"DropShadow", scriptSetBool8, &spDescriptionShadow},
    
    END_SCRIPT_ENTRY
};

scriptEntry spDescriptionTweaksItalian[] =
{
    {"DescriptionItalian", spMissionDescriptionSet, NULL},
    {"Font", spDescriptionFontSet, NULL},
    {"Color", scriptSetRGBCB, &spDescriptionColor},
    {"DropShadow", scriptSetBool8, &spDescriptionShadow},
    
    END_SCRIPT_ENTRY
};

/*=============================================================================
    Private functions:
=============================================================================*/
/*-----------------------------------------------------------------------------
    Name        : spScenarioItemDraw
    Description : Draw the list of available scenarios
    Inputs      :
    Outputs     :
    Return      :
----------------------------------------------------------------------------*/
void spScenarioItemDraw(rectangle *rect, listitemhandle data)
{
    char            temp[64];
    sdword          x, y;
    color           c;
    fonthandle      oldfont;
    spscenario     *spScenario = (spscenario *)data->data;

    oldfont = fontMakeCurrent(spListFont);

    if (data->flags&UICLI_Selected)
        c = FEC_ListItemSelected;
    else
        c = FEC_ListItemStandard;

    x = rect->x0;//+MG_HorzSpacing;
    y = rect->y0;//+MG_VertSpacing/2;

    sprintf(temp,"%s",spScenario->title);
    fontPrint(x,y,c,temp);

    fontMakeCurrent(oldfont);
}

/*-----------------------------------------------------------------------------
    Name        : spScenarioNameDraw
    Description : Draw the currently selected scenario name in screens other
                    than the scenario picker.
    Inputs      :
    Outputs     :
    Return      :
----------------------------------------------------------------------------*/
void spScenarioNameDraw(featom *atom, regionhandle region)
{
    fonthandle fhSave;
    char scenarioName[128];
    bool32 useDisplayName = FALSE;
    unsigned int i;

    rectangle *r = &region->rect;

    fhSave = fontMakeCurrent(spNameFont); //select the appropriate font

    if (multiPlayerGame && (!GameCreator))
    {
        if (LANGame)
        {
            if (currentScreen == MGS_Basic_Options_View)
            {
                useDisplayName = TRUE;
            }
        }
        else
        {
            if (WaitingForGame)
            {
                useDisplayName = TRUE;
            }
        }
    }

    if (useDisplayName)
        memStrncpy(scenarioName, tpGameCreated.DisplayMapName, 127);
    else if (spScenarios != NULL && spCurrentSelected >= 0 && spCurrentSelected < spNumberScenarios &&
             spScenarios[spCurrentSelected].title != NULL)
        memStrncpy(scenarioName, spScenarios[spCurrentSelected].title, 127);
    else
        memStrncpy(scenarioName, tpGameCreated.DisplayMapName, 127);
    for (i = 0; (scenarioName[i] = toupper(scenarioName[i])); i++) { }
    fontPrintf(r->x0, r->y0, FEC_ListItemSelected, scenarioName);
    fontMakeCurrent(fhSave);
}

/*-----------------------------------------------------------------------------
    Name        : spTitleFind
    Description : Finds the title of a mission file (on first line, in brackets)
    Inputs      : directory, fileName - combine to form path to the file.
    Outputs     : Allocated memory for and duplicates a string.
    Return      : Pointer to title string.
----------------------------------------------------------------------------*/
char *spTitleFind(char *directory, char *fileName)
{
    char string[256], fullName[PATH_MAX];
    char *ptr;
    filehandle handle;
    sdword status;

    // <directory>/<filename>/<filename>.level
    memStrncpy(fullName, directory, PATH_MAX - 1);
    
#ifdef _WIN32
    strcat(fullName,"\\");
#else
    strcat(fullName,"/");
#endif

    strcat(fullName, fileName);

#ifdef _WIN32
    strcat(fullName,"\\");
#else
    strcat(fullName,"/");
#endif

    strcat(fullName, fileName);
    strcat(fullName, ".level");

    handle = fileOpen(fullName, FF_TextMode|FF_ReturnNULLOnFail|FF_IgnorePrepend);
    if (!handle)
    {
        return NULL;
    }

    // go through the .level file and find the title which is expected to look
    // like ^[<title text>]$ but some editors leave trailing whitespace at the
    // end which we need to take account of 
    for (;;)
    {
        status = fileLineRead(handle,string,256);

        if (status == FR_EndOfFile)
        {
            break;
        }

        // blank lines, comments (;) etc
        if ((string[0] == '\n') || (string[0] == '/') || (string[0] == ';') || (string[0] == ' '))
        {
            continue;
        }

        if (string[0] == '[')
        {
            // could use strchr here to find the closing square bracket but there is
            // always the possibility someone has created a map with square brackets
            // in the name so for the sake of backwards compatibility...
            
            // look for ']' starting at end of string
            ptr = string + strlen(string) - 1; // last character
            while (*ptr != ']' && ptr > string)
            {
                ptr--;
            }
            
            // title must be at least one character so string must be at least three
            // with enclosing square brackets: "t" -> "[t]"
            if (strlen(string) >= 3 && *ptr == ']')
            {
                fileClose(handle);
                *ptr = '\0';
                return(memStringDupe(&string[1]));
            }
        }
    }

    fileClose(handle);

    return memStringDupe(fullName);
}

/*-----------------------------------------------------------------------------
    Name        : compareScenariosCB
    Description : compare's the scenarios alphabetically
    Inputs      :
    Outputs     :
    Return      :
----------------------------------------------------------------------------*/
int compareScenariosCB(const void *arg1,const void *arg2)
{
    int result;

    spscenario *scenario1 = (spscenario *)arg1;
    spscenario *scenario2 = (spscenario *)arg2;

    result = strcasecmp(scenario1->title,scenario2->title);
    return result;
}

/*-----------------------------------------------------------------------------
    Name        : spScenarioFind
    Description : Find a scenario by name
    Inputs      : scenarioName - name of scenario to find
    Outputs     :
    Return      : Index of specified scenario or 0 if not found
----------------------------------------------------------------------------*/
sdword spScenarioFind(char *scenarioName)
{
    sdword index;

    for (index = 0; index < spNumberScenarios; index++)
    {
        if (strstr(spScenarios[index].title, scenarioName) == spScenarios[index].title)
        {                                               //if this is the default level
            return(index);
            spCurrentSelected = index;                  //set default scenario
            break;
        }
    }
    return(0);
}

/*-----------------------------------------------------------------------------
    Name        : spTitleListLoad
    Description : Scans the missions directory and loads in the titles of all
                    the mission files available.
    Inputs      : void
    Outputs     : Fills in spScenarios and spNumberScenarios
    Return      : void
----------------------------------------------------------------------------*/
void spTitleListLoad(void)
{
#if !(defined (HW_GAME_DEMO) || defined(HW_GAME_RAIDER_RETREAT))
#ifdef _WIN32
    struct _finddata_t find;
    intptr_t handle, startHandle;
#else
    DIR* dp;
    struct dirent* dir_entry;
#endif
#endif
    sdword index, numplayers;
    char fileName[PATH_MAX], nameBuffer[PATH_MAX];
    char bitmapfileName[PATH_MAX];
    char *pString;
    char *title;
    filehandle scriptFile;

#ifdef HW_GAME_DEMO
    scriptFile = fileOpen("DemoMissions.script", FF_TextMode);
#else
    // HW Raider Retreat has all missions!
    scriptFile = fileOpen("multiPlayerMissions.script", FF_TextMode);
#endif
    dbgAssertOrIgnore(scriptFile != 0);

    while (fileLineRead(scriptFile, nameBuffer, PATH_MAX) != FR_EndOfFile)
    {
        if (nameBuffer[0] == ';' || (nameBuffer[0] == '/' && nameBuffer[1] == '/'))
        {
            continue;
        }
        numplayers = 0;
        for (pString = nameBuffer; *pString != 0; pString++)
        {                                                   //search for a numeral character
            if (strchr("0123456789", *pString) != NULL)
            {                                               //if this is a numeral
				sscanf( pString, "%d", &numplayers );
                memset(fileName, 0, PATH_MAX);
                memStrncpy(fileName, nameBuffer, pString - nameBuffer + 1);//copy the start of the string
                memStrncpy(bitmapfileName, nameBuffer, pString - nameBuffer + 1);//copy the start of the string
                strcat(fileName, "%d");                     //make something like: 'StdGame%d'
            }
        }

        if (numplayers == 0)
        {
            goto alreadyLoaded;
        }

#ifdef _WIN32
        title = spTitleFind("MultiPlayer\\", nameBuffer);
#else
        title = spTitleFind("MultiPlayer/", nameBuffer);
#endif
        if (title == NULL)
        {
            goto alreadyLoaded;                             //break-continue
        }

        if (spNumberScenarios > 0 && (spCurrentSelected < 0 || spCurrentSelected >= spNumberScenarios))
        {
            spCurrentSelected = 0;
        }
        for (index = 0; index < spNumberScenarios; index++)
        {
            if (!strcasecmp(spScenarios[index].fileSpec, fileName))
            {                                               //if matching file specs,
                // matches, but we should update max number of player if necessary
                if (numplayers > spScenarios[index].maxplayers) spScenarios[index].maxplayers = numplayers;
                if (numplayers < spScenarios[index].minplayers) spScenarios[index].minplayers = numplayers;
                memFree(title);
                goto alreadyLoaded;                         //break-continue
            }
        }

        if (spNumberScenarios >= spScenarioListLength)
        {
            spScenarioListLength += SP_ScenarioListGrowth;
            spScenarios = memRealloc(spScenarios, spScenarioListLength * sizeof(spscenario), "spScenarios", NonVolatile);
        }
		
        dbgAssertOrIgnore(spNumberScenarios < spScenarioListLength);
        spScenarios[spNumberScenarios].fileSpec = memStringDupe(fileName);
        spScenarios[spNumberScenarios].bitmapfileSpec = memStringDupe(bitmapfileName);
        spScenarios[spNumberScenarios].title = title;
        spScenarios[spNumberScenarios].maxplayers = numplayers;
        spScenarios[spNumberScenarios].minplayers = numplayers;
        spNumberScenarios++;

alreadyLoaded:;
    }
    fileClose(scriptFile);

#if !(defined (HW_GAME_DEMO) || defined(HW_GAME_RAIDER_RETREAT))
#ifdef _WIN32
    startHandle = handle = _findfirst(filePathPrepend("MultiPlayer\\*.", FF_HomeworldDataPath), &find);

    while (handle != -1)
    {
        if (find.name[0] == '.')
        {
            goto alreadyLoadedFromFileSystem;
        }
        fileName[0] = 0;
        numplayers = 0;
        for (pString = find.name; *pString != 0; pString++)
        {                                                   //search for a numeral character
            if (strchr("0123456789", *pString) != NULL)
            {                                               //if this is a numeral
				sscanf( pString, "%d", &numplayers );
                memset(fileName, 0, PATH_MAX);
                if (pString[1] == '\0')
                {
                    strncpy(fileName, find.name, pString - find.name);//copy the start of the string
                    memStrncpy(bitmapfileName, find.name, pString - find.name + 1);//copy the start of the string
                    strcat(fileName, "%d");                     //make something like: 'StdGame%d'
                }
                else
                {
                    /* Preserve exact name when digits are followed by a suffix (e.g. coliseo2_custom) */
                    strncpy(fileName, find.name, PATH_MAX - 1);
                    strncpy(bitmapfileName, find.name, PATH_MAX - 1);
                }
            }
        }
        if (numplayers == 0)
        {
            goto alreadyLoadedFromFileSystem;
        }

        if (fileName[0] == 0)
        {
            goto alreadyLoadedFromFileSystem;
        }

        title = spTitleFind(filePathPrepend("MultiPlayer", FF_HomeworldDataPath), find.name);
        if (title == NULL)
        {
            goto alreadyLoadedFromFileSystem;
        }

        if (spNumberScenarios > 0 && (spCurrentSelected < 0 || spCurrentSelected >= spNumberScenarios))
        {
            spCurrentSelected = 0;
        }
        for (index = 0; index < spNumberScenarios; index++)
        {
            if (!strcasecmp(spScenarios[index].fileSpec, fileName))
            {                                               //if matching file specs,
                // matches, but we should update max number of player if necessary
                if (numplayers > spScenarios[index].maxplayers) spScenarios[index].maxplayers = numplayers;
                if (numplayers < spScenarios[index].minplayers) spScenarios[index].minplayers = numplayers;
                memFree(title);
                goto alreadyLoadedFromFileSystem;                         //break-continue
            }
        }

        if (spNumberScenarios >= spScenarioListLength)
        {
            spScenarioListLength += SP_ScenarioListGrowth;
            spScenarios = memRealloc(spScenarios, spScenarioListLength * sizeof(spscenario), "spScenarios", NonVolatile);
        }
        dbgAssertOrIgnore(spNumberScenarios < spScenarioListLength);
        spScenarios[spNumberScenarios].fileSpec = memStringDupe(fileName);
        spScenarios[spNumberScenarios].bitmapfileSpec = memStringDupe(bitmapfileName);
        spScenarios[spNumberScenarios].title = title;
        spScenarios[spNumberScenarios].maxplayers = numplayers;
        spScenarios[spNumberScenarios].minplayers = numplayers;
        spNumberScenarios++;

alreadyLoadedFromFileSystem:;
        handle = _findnext(startHandle, &find);
    }
#else   /* File search, not _WIN32... */

    dp = opendir(filePathPrepend("MultiPlayer", FF_HomeworldDataPath));

    if (dp)
    {
        while ((dir_entry = readdir(dp)))
        {
            if (dir_entry->d_name[0] == '.')
                continue;

            fileName[0] = 0;
            numplayers = 0;
			
            for (pString = dir_entry->d_name; *pString != 0; pString++)
            {                                                   //search for a numeral character
                if (strchr("0123456789", *pString) != NULL)
                {                                               //if this is a numeral
                    sscanf( pString, "%d", &numplayers );
                    memset(fileName, 0, PATH_MAX);
                    if (pString[1] == '\0')
                    {
                        memStrncpy(fileName, dir_entry->d_name, pString - dir_entry->d_name + 1);       //copy the start of the string
                        memStrncpy(bitmapfileName, dir_entry->d_name, pString - dir_entry->d_name + 1); //copy the start of the string
                        strcat(fileName, "%d");                     //make something like: 'StdGame%d'
                    }
                    else
                    {
                        /* Preserve exact name when digits are followed by a suffix (e.g. coliseo2_custom) */
                        memset(bitmapfileName, 0, PATH_MAX);
                        strncpy(fileName, dir_entry->d_name, PATH_MAX - 1);
                        strncpy(bitmapfileName, dir_entry->d_name, PATH_MAX - 1);
                    }
                }
            }

            if (numplayers == 0)
                continue;

            if (fileName[0] == '\0')
                continue;

            title = spTitleFind(filePathPrepend("MultiPlayer", FF_HomeworldDataPath), dir_entry->d_name);
            if (title == NULL)
            {
                continue;
            }
            
            if (spNumberScenarios > 0 && (spCurrentSelected < 0 || spCurrentSelected >= spNumberScenarios))
        {
            spCurrentSelected = 0;
        }
        for (index = 0; index < spNumberScenarios; index++)
            {
                if (strcasecmp(spScenarios[index].fileSpec, fileName))
                    continue;

                /* matches, but we should update max number of player if necessary */
                if (numplayers > spScenarios[index].maxplayers) spScenarios[index].maxplayers = numplayers;
                if (numplayers < spScenarios[index].minplayers) spScenarios[index].minplayers = numplayers;
                memFree(title);
                break;                         /*break-continue*/
            }
            if (index < spNumberScenarios)
                continue;

            if (spNumberScenarios >= spScenarioListLength)
            {
                spScenarioListLength += SP_ScenarioListGrowth;
                spScenarios = memRealloc(spScenarios, spScenarioListLength * sizeof(spscenario), "spScenarios", NonVolatile);
            }
			
            dbgAssertOrIgnore(spNumberScenarios < spScenarioListLength);
            spScenarios[spNumberScenarios].fileSpec = memStringDupe(fileName);
            spScenarios[spNumberScenarios].bitmapfileSpec = memStringDupe(bitmapfileName);
            spScenarios[spNumberScenarios].title = title;
            spScenarios[spNumberScenarios].maxplayers = numplayers;
            spScenarios[spNumberScenarios].minplayers = numplayers;
            spNumberScenarios++;
        }

        closedir(dp);
    }
#endif // _WIN32
#endif // defined(HW_GAME_DEMO)...

    dbgAssertOrIgnore(spNumberScenarios > 0);
    if (spNumberScenarios > 1)
    {
        //alphabetically sort the scenario list
        qsort(&spScenarios[0],spNumberScenarios,sizeof(spscenario),compareScenariosCB);
    }

    //find the default scenario's index
    if (spCurrentSelected == 0)
    {                                                       //if it's not already selected
        spCurrentSelected = spScenarioFind(DefaultScenario);
    }
}

/*=============================================================================
    Functions:
=============================================================================*/
/*-----------------------------------------------------------------------------
    Name        : spStartup
    Description :
    Inputs      :
    Outputs     : Registers some callbacks for buttons and user regions.
    Return      :
----------------------------------------------------------------------------*/
void spStartup(void)
{
    feDrawCallbackAddMultiple(spDrawCallbacks);
    spListFont = frFontRegister(SCP_ListFont);
    spNameFont = frFontRegister(SCP_NameFont);
    spScenarios = memAlloc(spScenarioListLength * sizeof(spscenario), "spScenarios", NonVolatile);
    spTitleListLoad();
    if (spCurrentSelected >= spNumberScenarios)
    {
        spCurrentSelected = spScenarioFind(DefaultScenario);
    }

}

/*-----------------------------------------------------------------------------
    Name        : spShutdown
    Description :
    Inputs      :
    Outputs     :
    Return      :
----------------------------------------------------------------------------*/
void spShutdown(void)
{
    sdword index;

    for (index = 0; index < spNumberScenarios; index++)
    {
        memFree(spScenarios[index].bitmapfileSpec);
        memFree(spScenarios[index].fileSpec);
        memFree(spScenarios[index].title);
    }
    memFree(spScenarios);
}

/*-----------------------------------------------------------------------------
    Name        : spReloadScenarios
    Description : Frees and reloads the skirmish/multiplayer scenario list so
                  newly imported maps become selectable without restarting.
----------------------------------------------------------------------------*/
void spReloadScenarios(const char *selectTitle)
{
    sdword index;

    if (spScenarios != NULL)
    {
        for (index = 0; index < spNumberScenarios; index++)
        {
            memFree(spScenarios[index].bitmapfileSpec);
            memFree(spScenarios[index].fileSpec);
            memFree(spScenarios[index].title);
        }
        memFree(spScenarios);
        spScenarios = NULL;
    }

    spNumberScenarios = 0;
    spScenarioListLength = SCP_ScenarioListLength;
    spCurrentSelected = 0;
    spScenarios = memAlloc(spScenarioListLength * sizeof(spscenario), "spScenarios", NonVolatile);
    spTitleListLoad();

    if (selectTitle != NULL && selectTitle[0] != '\0')
    {
        for (index = 0; index < spNumberScenarios; index++)
        {
            if (spScenarios[index].title != NULL && strcasecmp(spScenarios[index].title, selectTitle) == 0)
            {
                spCurrentSelected = index;
                break;
            }
        }
    }
    if (spCurrentSelected >= spNumberScenarios)
    {
        spCurrentSelected = 0;
    }
}

/*-----------------------------------------------------------------------------
    Name        : spGetScenarioDiskPath
    Description : Resolves the selected skirmish map's associated file on disk
                  (or notes that it is packed inside Homeworld.big).
----------------------------------------------------------------------------*/
static bool32 spGetScenarioDiskPath(const char *fileSpec, char *outPath, size_t outMax)
{
    static const char *kRoots[] = {
        "GameData/MultiPlayer",
        "GameData/multiplayer",
        "GameData/Mods/base_migrated_demo/multiplayer",
        "MultiPlayer",
        "multiplayer"
    };
    size_t i;
    struct stat st;

    if (outPath == NULL || outMax == 0)
    {
        return FALSE;
    }
    outPath[0] = '\0';
    if (fileSpec == NULL || fileSpec[0] == '\0')
    {
        return FALSE;
    }

    for (i = 0; i < sizeof(kRoots) / sizeof(kRoots[0]); i++)
    {
        snprintf(outPath, outMax, "%s/%s/%s.level", kRoots[i], fileSpec, fileSpec);
        if (stat(outPath, &st) == 0)
        {
            return TRUE;
        }
    }

    {
        char rel[256];
        char *full;
        snprintf(rel, sizeof(rel), "MultiPlayer/%s/%s.level", fileSpec, fileSpec);
        full = filePathPrepend(rel, FF_HomeworldDataPath);
        if (full != NULL && stat(full, &st) == 0)
        {
            snprintf(outPath, outMax, "%s", full);
            return TRUE;
        }
    }

    snprintf(outPath, outMax, "Homeworld.big: MultiPlayer/%s/%s.level", fileSpec, fileSpec);
    return FALSE;
}

static bool32 spRemoveDirRecursive(const char *dirPath)
{
#ifdef _WIN32
    return (_rmdir(dirPath) == 0) ? TRUE : FALSE;
#else
    DIR *d = opendir(dirPath);
    struct dirent *ent;
    char child[512];
    if (d == NULL)
    {
        return FALSE;
    }
    while ((ent = readdir(d)) != NULL)
    {
        struct stat st;
        if (strcmp(ent->d_name, ".") == 0 || strcmp(ent->d_name, "..") == 0)
        {
            continue;
        }
        snprintf(child, sizeof(child), "%s/%s", dirPath, ent->d_name);
        if (stat(child, &st) == 0 && S_ISDIR(st.st_mode))
        {
            spRemoveDirRecursive(child);
        }
        else
        {
            remove(child);
        }
    }
    closedir(d);
    return (rmdir(dirPath) == 0) ? TRUE : FALSE;
#endif
}

static sdword spGetActiveScenarioIndex(void)
{
    sdword index;
    if (spScenarioListWindow != NULL && spScenarioListWindow->CurLineSelected != NULL && spScenarios != NULL)
    {
        for (index = 0; index < spNumberScenarios; index++)
        {
            if (spScenarioListWindow->CurLineSelected->data == (ubyte *)&spScenarios[index])
            {
                return index;
            }
        }
    }
    if (spCurrentSelected >= 0 && spCurrentSelected < spNumberScenarios)
    {
        return spCurrentSelected;
    }
    return -1;
}

void spNewItem(void);

static void spRefreshScenarioListWindow(void)
{
    sdword index;
    fonthandle oldfont;
    if (spScenarioListWindow == NULL)
    {
        return;
    }
    oldfont = fontMakeCurrent(spListFont);
    uicListRemoveAllItems(spScenarioListWindow);
    for (index = 0; index < spNumberScenarios; index++)
    {
        if (index == spCurrentSelected)
        {
            uicListAddItem(spScenarioListWindow, (ubyte *)&spScenarios[index],
                           UICLI_CanSelect | UICLI_Selected, UICLW_AddToTail);
        }
        else
        {
            uicListAddItem(spScenarioListWindow, (ubyte *)&spScenarios[index],
                           UICLI_CanSelect, UICLW_AddToTail);
        }
    }
    fontMakeCurrent(oldfont);
    if (spScenarioListWindow->CurLineSelected != NULL)
    {
        spNewItem();
    }
}

void spRemoveMap(char *name, featom *atom)
{
    sdword idx;
    const char *fileSpec;
    char *mpRoot;
    char dirPath[512];
    char resolvedName[PATH_MAX];
    struct stat st;
    bool32 removedAny = FALSE;
    bool32 existsInBig = FALSE;
    (void)name;

    if (FEFIRSTCALL(atom))
    {
        return;
    }
    idx = spGetActiveScenarioIndex();
    if (idx < 0 || spScenarios == NULL || spScenarios[idx].fileSpec == NULL)
    {
        return;
    }
    fileSpec = spScenarios[idx].fileSpec;
    if (fileSpec[0] == '\0' || strstr(fileSpec, "..") != NULL ||
        strchr(fileSpec, '/') != NULL || strchr(fileSpec, '\\') != NULL)
    {
        dbgMessagef("spRemoveMap: refusing unsafe map name '%s'", fileSpec);
        return;
    }

    mpRoot = filePathPrepend("MultiPlayer", FF_HomeworldDataPath);
    if (mpRoot == NULL)
    {
        return;
    }

    if (strstr(fileSpec, "%d") != NULL)
    {
        sdword p;
        for (p = spScenarios[idx].minplayers; p <= spScenarios[idx].maxplayers; p++)
        {
            char relLevel[PATH_MAX];
            snprintf(resolvedName, sizeof(resolvedName), fileSpec, (int)p);
            if (strstr(resolvedName, "..") != NULL ||
                strchr(resolvedName, '/') != NULL || strchr(resolvedName, '\\') != NULL)
            {
                continue;
            }
            snprintf(dirPath, sizeof(dirPath), "%s/%s", mpRoot, resolvedName);
            if (stat(dirPath, &st) == 0 && S_ISDIR(st.st_mode))
            {
                if (spRemoveDirRecursive(dirPath))
                {
                    dbgMessagef("spRemoveMap: removed '%s'", dirPath);
                    removedAny = TRUE;
                }
                else
                {
                    dbgMessagef("spRemoveMap: failed to remove '%s'", dirPath);
                }
            }
            snprintf(relLevel, sizeof(relLevel), "MultiPlayer/%s/%s.level", resolvedName, resolvedName);
            if (fileExists(relLevel, 0))
            {
                existsInBig = TRUE;
            }
        }
    }
    else
    {
        char relLevel[PATH_MAX];
        snprintf(dirPath, sizeof(dirPath), "%s/%s", mpRoot, fileSpec);
        if (stat(dirPath, &st) == 0 && S_ISDIR(st.st_mode))
        {
            if (spRemoveDirRecursive(dirPath))
            {
                dbgMessagef("spRemoveMap: removed '%s'", dirPath);
                removedAny = TRUE;
            }
            else
            {
                dbgMessagef("spRemoveMap: failed to remove '%s'", dirPath);
            }
        }
        snprintf(relLevel, sizeof(relLevel), "MultiPlayer/%s/%s.level", fileSpec, fileSpec);
        if (fileExists(relLevel, 0))
        {
            existsInBig = TRUE;
        }
    }

    if (!removedAny)
    {
        if (!existsInBig)
        {
            dbgMessagef("spRemoveMap: '%s' is missing on disk and in Homeworld.big; pruning from selector", fileSpec);
            memFree(spScenarios[idx].bitmapfileSpec);
            memFree(spScenarios[idx].fileSpec);
            memFree(spScenarios[idx].title);
            for (; idx < spNumberScenarios - 1; idx++)
            {
                spScenarios[idx] = spScenarios[idx + 1];
            }
            spNumberScenarios--;
            if (spCurrentSelected >= spNumberScenarios)
            {
                spCurrentSelected = (spNumberScenarios > 0) ? (spNumberScenarios - 1) : 0;
            }
            spRefreshScenarioListWindow();
            feRenderEverything = TRUE;
            return;
        }
        dbgMessagef("spRemoveMap: '%s' is not a removable disk map in %s", fileSpec, mpRoot);
        return;
    }

    spReloadScenarios(NULL);
    spRefreshScenarioListWindow();
    feRenderEverything = TRUE;
}

void spScenarioFileDraw(featom *atom, regionhandle region)
{
    sdword idx;
    char pathBuf[512];
    char displayBuf[512];
    const char *label;
    fonthandle oldFont;
    rectangle r;
    sdword availW;
    (void)atom;

    r = region->rect;
    primRectSolid2(&r, colRGB(0, 12, 26));
    primRectOutline2(&r, 1, colRGB(0, 50, 100));

    idx = spGetActiveScenarioIndex();
    if (idx < 0 || spScenarios == NULL || spScenarios[idx].fileSpec == NULL)
    {
        return;
    }

    spGetScenarioDiskPath(spScenarios[idx].fileSpec, pathBuf, sizeof(pathBuf));
    oldFont = fontMakeCurrent(spListFont);
    availW = (r.x1 - r.x0) - 8;
    label = pathBuf;
    if (availW > 20 && fontWidth((char *)label) > availW)
    {
        size_t len = strlen(pathBuf);
        size_t off = 0;
        while (off < len)
        {
            snprintf(displayBuf, sizeof(displayBuf), "...%s", pathBuf + off);
            if (fontWidth(displayBuf) <= availW)
            {
                break;
            }
            off++;
        }
        label = displayBuf;
    }
    fontPrint(r.x0 + 4, r.y0 + ((r.y1 - r.y0) - fontHeight(" ")) / 2,
              colRGB(170, 210, 240), (char *)label);
    fontMakeCurrent(oldFont);
}


void spNewItem(void);

/*-----------------------------------------------------------------------------
    Name        : spScenarioWindowInit
    Description :
    Inputs      :
    Outputs     :
    Return      :
----------------------------------------------------------------------------*/
void spScenarioWindowInit(char *name, featom *atom)
{
    fonthandle  oldfont;
    sdword      index;

    if (FEFIRSTCALL(atom))
    {
        oldfont = fontMakeCurrent(spListFont);

        spScenarioListWindow = (listwindowhandle)atom->pData;

        uicListWindowInit(spScenarioListWindow,
                          NULL,                             // title draw, no title
                          NULL,                             // title click process, no title
                          0/*fontHeight(" ")*2*/,                // title height, no title
                          spScenarioItemDraw,               // item draw function
                          fontHeight(" ")+SCP_VertSpacing,   // item height
                          UICLW_CanSelect|UICLW_CanHaveFocus);


        //spScenarioListWindow->reg.flags |=

        if (spNumberScenarios > 0 && (spCurrentSelected < 0 || spCurrentSelected >= spNumberScenarios))
        {
            spCurrentSelected = 0;
        }
        for (index = 0; index < spNumberScenarios; index++)
        {
            if (index==spCurrentSelected)
                uicListAddItem(spScenarioListWindow, (ubyte *)&spScenarios[index], UICLI_CanSelect|UICLI_Selected, UICLW_AddToTail);
            else
                uicListAddItem(spScenarioListWindow, (ubyte *)&spScenarios[index], UICLI_CanSelect, UICLW_AddToTail);
        }

        fontMakeCurrent(oldfont);
        return;
    }
    else
    {
        switch (spScenarioListWindow->message)
        {
            case CM_AcceptText:
                spDonePicking(NULL,NULL);
                break;
            case CM_DoubleClick:

                spDonePicking(NULL,NULL);
                break;
            case CM_NewItemSelected:
                spNewItem();

        }
    }
}

/*-----------------------------------------------------------------------------
    Name        : spScenarioPick
    Description : Starts the scenario picker
    Inputs      : dest - where to store file name of destiation file.
                    Will be "" if nothing (yet) chosen.
    Outputs     : Starts the scenario picker screen.  When chosen, the name
                    will be stored in dest.
    Return      : void
----------------------------------------------------------------------------*/
void spScenarioPick(char *dest)
{
    feCallbackAddMultiple(spCallbacks);

    feScreenStart(ghMainRegion, SCP_ScreenName);

    spNewItem();

    spPickerStarted = TRUE;
}

bool32 spSelectionValid(sdword candidate)
{
    if (tpGameCreated.numPlayers + tpGameCreated.numComputers > spScenarios[candidate].maxplayers)
    {
        if (tpGameCreated.numPlayers > spScenarios[candidate].maxplayers)
        {
            return FALSE; // too many people for this map
        }
        else
        {
            // let's bump computers out for humans to join
            tpGameCreated.numComputers = spScenarios[candidate].maxplayers - tpGameCreated.numPlayers;
            // this line caused a warning in release build, numComputers is always >= 0 it is unsigned!
            //dbgAssertOrIgnore(tpGameCreated.numComputers >= 0);
            dbgAssertOrIgnore(tpGameCreated.numPlayers + tpGameCreated.numComputers <= spScenarios[candidate].maxplayers);
        }
    }

    return TRUE;
}

/*-----------------------------------------------------------------------------
    Name        : spDescriptionDefaultsAndFreeText
    Description : Set text description defaults.
    Inputs      : void
    Outputs     :
    Return      : void
----------------------------------------------------------------------------*/
void spDescriptionDefaultsAndFreeText(void)
{
    if (spDescription != NULL)
    {                                                       //if there was a description
        memFree(spDescription);                             //kill it
        spDescription = NULL;
        memFree(spDescriptionLines);
        spNDescriptionLines = 0;
    }
    spDescriptionFont = FONT_InvalidFontHandle;             //set printing defaults
    spDescriptionShadow = FALSE;
    spDescriptionColor = colWhite;
    if (gameTypeFromDescription != NULL)
    {
        memFree(gameTypeFromDescription);
        gameTypeFromDescription = NULL;
    }
}

/*-----------------------------------------------------------------------------
    Name        : spDonePicking/spBackPicking
    // if the region is the scenario picker
    Description : Close the color picker and optionally specify the file path
                    of the chosen file.
    Inputs      : standard FE callback
    Outputs     : DonePicking stores chosen file name in parameter to spScenarioPick
    Return      : void
----------------------------------------------------------------------------*/
void spDonePicking(char *name, featom *atom)
{
    sdword index;
    sdword spCurrentSelectedCandidate = spCurrentSelected;

    if (spScenarioListWindow->CurLineSelected!=NULL)
    {
        if (spNumberScenarios > 0 && (spCurrentSelected < 0 || spCurrentSelected >= spNumberScenarios))
        {
            spCurrentSelected = 0;
        }
        for (index = 0; index < spNumberScenarios; index++)
        {
            if (spScenarioListWindow->CurLineSelected->data == (ubyte *)&spScenarios[index])
            {
                spCurrentSelectedCandidate = index;
                break;
            }
        }
    }

    if (gameTypeFromDescription != NULL)
    {                                                       //if there is a game type from description file
        mgSetGameTypeByStruct(gameTypeFromDescription);     //set that game type
        feAllCallOnCreate(feStack[feStackIndex - 1].screen);//update buttons to reflect changes
        mgGameTypesOtherButtonPressed();
    }
    spDescriptionDefaultsAndFreeText();

    if (scenarioTexture != TR_InvalidInternalHandle)
    {                                                       //delete the preview image, if there was one
        trRGBTextureDelete(scenarioTexture);
        scenarioTexture = TR_InvalidInternalHandle;
        if (spTextureData != NULL)
        {
            memFree(spTextureData);
            spTextureData = NULL;
        }
    }

    if (spSelectionValid(spCurrentSelectedCandidate))
    {
        spCurrentSelected = spCurrentSelectedCandidate;
    }

    feScreenDisappear(NULL, NULL);
    spPickerStarted = FALSE;
}

void spBackPicking(char *name, featom *atom)
{
    spDescriptionDefaultsAndFreeText();

    if (scenarioTexture != TR_InvalidInternalHandle)
    {                                                       //delete the preview image, if there was one
        trRGBTextureDelete(scenarioTexture);
        scenarioTexture = TR_InvalidInternalHandle;
        if (spTextureData != NULL)
        {
            memFree(spTextureData);
            spTextureData = NULL;
        }
    }

    feScreenDisappear(NULL, NULL);
    spPickerStarted = FALSE;
}

/*-----------------------------------------------------------------------------
    Name        : spFindMap
    Description : Sets the current selected scenario to the mapname specified
    Inputs      :
    Outputs     : DonePicking stores chosen file name in parameter to spScenarioPick
    Return      : void
----------------------------------------------------------------------------*/
void spFindMap(char *MapName)
{
    sdword index;

    for (index = 0; index < spNumberScenarios; index++)
    {
        if (strcasecmp(spScenarios[index].title,MapName)==0)
        {
            spCurrentSelected = index;
            break;
        }
    }
}




/*-----------------------------------------------------------------------------
    Name        : spGetScenarioDetails
    Description : retrieve the preview image and text description for a given scenario
    Inputs      : scenarioFile - name of scenario
    Outputs     : bitmapFile - path of preview.bmp file if found
                  textFile - path of description.txt file if found
    Return      : void
----------------------------------------------------------------------------*/
void spGetScenarioDetails(char* bitmapFile, char *textFile, char *scenarioFile)
{
    sdword i;
    bool32 foundBitmap = FALSE, foundText = FALSE;

    for (i = 2; i<=MAX_MULTIPLAYER_PLAYERS; i++)
    {
        if (!foundText)
        {
#ifdef _WIN32
            sprintf(textFile, "%s%s%c\\description.txt", scenarioRootPath, scenarioFile, '0' + i);
#else
            sprintf(textFile, "%s%s%c/description.txt", scenarioRootPath, scenarioFile, '0' + i);
#endif
            if (fileExists(textFile, 0))
            {                                               //see if there is a description text file in this directory
                foundText = TRUE;
            }
        }
    }
    if (!foundBitmap)
    {
        *bitmapFile = 0;
    }
    if (!foundText)
    {
        *textFile = 0;
    }
}

/*-----------------------------------------------------------------------------
    Name        : spMissionDescriptionSet
    Description : Script-parse callback for setting description text
    Inputs      :
    Outputs     :
    Return      :
----------------------------------------------------------------------------*/
static void spMissionDescriptionSet(char *directory,char *field,void *dataToFillIn)
{
    if (spDescription == NULL)
    {
        spDescription = memStringDupe(field);
    }
    else
    {
        spDescription = memRealloc(spDescription, strlen(spDescription) + strlen(field) + 3, "DescriptionString", 0);
        strcat(spDescription, "\\n");                       //auto-newline
        strcat(spDescription, field);
    }
}

/*-----------------------------------------------------------------------------
    Name        : spDescriptionFontSet
    Description : Script-parsing callback to set the font for the description text.
    Inputs      :
    Outputs     :
    Return      :
----------------------------------------------------------------------------*/
static void spDescriptionFontSet(char *directory,char *field,void *dataToFillIn)
{
    spDescriptionFont = frFontRegister(field);
}

/*-----------------------------------------------------------------------------
    Name        : spNewItem
    Description : Called when a new item in the color picker list is selected.
    Inputs      :
    Outputs     :
    Return      :
----------------------------------------------------------------------------*/
static char *spInfoFindFromLevel(const char *fileSpec, sdword minP, sdword maxP)
{
    char resolved[PATH_MAX];
    char levelPath[PATH_MAX];
    char line[512];
    sdword p;

    if (fileSpec == NULL || fileSpec[0] == '\0')
    {
        return NULL;
    }

    for (p = minP; p <= maxP; p++)
    {
        filehandle handle;
        if (strstr(fileSpec, "%d") != NULL)
        {
            snprintf(resolved, sizeof(resolved), fileSpec, (int)p);
        }
        else
        {
            snprintf(resolved, sizeof(resolved), "%s", fileSpec);
        }
        snprintf(levelPath, sizeof(levelPath), "%s%s/%s.level", scenarioRootPath, resolved, resolved);
        handle = fileOpen(levelPath, FF_TextMode | FF_ReturnNULLOnFail);
        if (!handle)
        {
            continue;
        }
        while (fileLineRead(handle, line, sizeof(line)) != FR_EndOfFile)
        {
            if (strncasecmp(line, "; Info:", 7) == 0)
            {
                char *text = line + 7;
                size_t len;
                while (*text == ' ' || *text == '\t') text++;
                len = strlen(text);
                while (len > 0 && (text[len - 1] == '\r' || text[len - 1] == '\n' ||
                                   text[len - 1] == ' ' || text[len - 1] == '\t'))
                {
                    text[--len] = '\0';
                }
                fileClose(handle);
                if (len > 0)
                {
                    return memStringDupe(text);
                }
                return NULL;
            }
        }
        fileClose(handle);
        if (strstr(fileSpec, "%d") == NULL)
        {
            break;
        }
    }
    return NULL;
}

void spNewItem(void)
{
    char bitmapFile[PATH_MAX];
    char descriptionFile[PATH_MAX];
    char *chopBuffer;
    sdword scen;
    rectangle textureRect;
//    rectangle rect = spScenarioBitmapWindow->rect;
    color *bmpBuffer;
    filehandle handle;
    bmpheader header;
    featom *atom;

    if (spScenarioListWindow == NULL || spScenarioListWindow->CurLineSelected == NULL || spScenarios == NULL)
    {
        return;
    }
    scen = spScenarioListWindow->CurLineSelected->position;
    if (scen < 0 || scen >= spNumberScenarios)
    {
        return;
    }
    atom = feAtomFindInScreen(feStack[feStackIndex].screen, "CS_ScenarioBitmap");
    if (atom == NULL)
    {
        return;
    }

    if (scenarioTexture != TR_InvalidInternalHandle)
    {                                                       //delete the old texture before creating a new one
        trRGBTextureDelete(scenarioTexture);
        scenarioTexture = TR_InvalidInternalHandle;
        if (spTextureData != NULL)
        {
            memFree(spTextureData);
            spTextureData = NULL;
        }
    }

    //free the previous text and set defaults
    spDescriptionDefaultsAndFreeText();

    spGetScenarioDetails(bitmapFile, descriptionFile, spScenarios[scen].bitmapfileSpec);
    if (strlen(bitmapFile) > 0)
    {
        handle = bmpFileOpen(&header, bitmapFile);         //open the file
        if (handle != 0)
        {                                                   //if opened properly
            if (header.biWidth < SCP_PreviewWidthMin || header.biHeight > SCP_PreviewWidthMax)
            {
#if SCP_VERBOSE_LEVEL >= 1
                dbgMessagef("'%s': width of %d bad.", bitmapFile, header.biWidth);
#endif
                bmpClose(handle);
                return;
            }
            else if (header.biHeight < SCP_PreviewHeightMin || header.biHeight > SCP_PreviewHeightMax)
            {
#if SCP_VERBOSE_LEVEL >= 1
                dbgMessagef("'%s': height of %d bad.", bitmapFile, header.biHeight);
#endif
                bmpClose(handle);
                return;
            }
            //allocate the image buffer
            bmpBuffer = memAlloc(header.biWidth * header.biHeight * sizeof(color), "TempBMPbuffer", Pyrophoric);
            bmpBodyRead(bmpBuffer, handle, &header);        //read in the body of the file
            if (header.biWidth != SCP_PreviewWidth || header.biHeight != SCP_PreviewHeight)
            {                                               //if the image is the wrong size
                //rescale the image to the proper size
                bmpBuffer = trImageScale(bmpBuffer, header.biWidth, header.biHeight, SCP_PreviewWidth, SCP_PreviewHeight, TRUE);
                header.biWidth = SCP_PreviewWidth;           //make it think we're the right size
                header.biHeight = SCP_PreviewHeight;
            }
            scenarioTexture = trRGBTextureCreate(bmpBuffer, header.biWidth, header.biHeight, FALSE);
            spTextureWidth  = header.biWidth;
            spTextureHeight = header.biHeight;
            if (spTextureData != NULL)
            {
                memFree(spTextureData);
            }
            spTextureData = (ubyte*)memAlloc(4*spTextureWidth*spTextureHeight, "scenpick data", NonVolatile);
            memcpy(spTextureData, bmpBuffer, 4*spTextureWidth*spTextureHeight);
            memFree(bmpBuffer);                             //free the image
        }
        else
        {
            return;
        }
    }
    else
    {
#if SCP_VERBOSE_LEVEL >= 1
        dbgMessage("No preview image found!");
#endif
        textureRect.x0 = atom->x + SCP_TEXTURE_INSET;
        textureRect.y0 = atom->y + SCP_TEXTURE_INSET;
        textureRect.x1 = atom->x + atom->width - SCP_TEXTURE_INSET;
        textureRect.y1 = atom->y + atom->height - SCP_TEXTURE_INSET;
        primRectSolid2(&textureRect, colBlack);
    }

    if (strlen(descriptionFile) > 0)
    {                                                       //if there is a description file
        // load in the proper description based on the language
        if (strCurLanguage==languageEnglish)
        {
            scriptSet(NULL, descriptionFile, spDescriptionTweaks);//load in the description text
        }
        else if (strCurLanguage==languageFrench)
        {
            scriptSet(NULL, descriptionFile, spDescriptionTweaksFrench);//load in the description text
            if (spDescription==NULL)
            {
                // if french isn't found load in english
                scriptSet(NULL, descriptionFile, spDescriptionTweaks);//load in the description text
            }
        }
        else if (strCurLanguage==languageGerman)
        {
            scriptSet(NULL, descriptionFile, spDescriptionTweaksGerman);//load in the description text
            if (spDescription==NULL)
            {
                // if german isn't found load in english
                scriptSet(NULL, descriptionFile, spDescriptionTweaks);//load in the description text
            }
        }
        else if (strCurLanguage==languageSpanish)
        {
            scriptSet(NULL, descriptionFile, spDescriptionTweaksSpanish);//load in the description text
            if (spDescription==NULL)
            {
                // if german isn't found load in english
                scriptSet(NULL, descriptionFile, spDescriptionTweaks);//load in the description text
            }
        }
        else if (strCurLanguage==languageItalian)
        {
            scriptSet(NULL, descriptionFile, spDescriptionTweaksItalian);//load in the description text
            if (spDescription==NULL)
            {
                // if german isn't found load in english
                scriptSet(NULL, descriptionFile, spDescriptionTweaks);//load in the description text
            }
        }

        if (spDescription == NULL)
        {
            spDescription = spInfoFindFromLevel(spScenarios[scen].fileSpec,
                                                spScenarios[scen].minplayers,
                                                spScenarios[scen].maxplayers);
        }

        if (spDescription != NULL)
        {                                                   //if there was real text in that file
            if (spDescriptionFont == FONT_InvalidFontHandle)
            {                                               //make sure we have a font
                spDescriptionFont = frFontRegister("default.hff");
            }
            textureRect.x0 = atom->x + SCP_TEXTURE_INSET;   //and a region to print into
            textureRect.y0 = atom->y + SCP_TEXTURE_INSET;
            textureRect.x1 = atom->x + atom->width - SCP_TEXTURE_INSET;
            textureRect.y1 = atom->y + atom->height - SCP_TEXTURE_INSET;

            spDescriptionLines = memAlloc(sizeof(char *) * (textureRect.y1 - textureRect.y0), "DescLines", NonVolatile);//allocate the chopping pointers
            chopBuffer = memAlloc(strlen(spDescription) + textureRect.y1 - textureRect.y0, "DescChopped", NonVolatile);//allocate chop buffer
            spNDescriptionLines = subStringsChop(&textureRect, spDescriptionFont, strlen(spDescription), spDescription, chopBuffer, spDescriptionLines);
            memFree(spDescription);                         //free unchopped description
            spDescription = chopBuffer;                     //keep pointer to chopped description
        }
        gameTypeFromDescription = memAlloc(sizeof(GameType), "DescGameType", 0);
        memset(gameTypeFromDescription, 0xff, sizeof(GameType));       //flag all members as unused
        gameTypeFromDescription->flag = gameTypeFromDescription->flagNeeded = 0;    //flag none of the flags needed

        scriptSetStruct(NULL, descriptionFile, StaticMGInfoScriptTable, (ubyte *)gameTypeFromDescription);
    }
    else
    {
        spDescription = spInfoFindFromLevel(spScenarios[scen].fileSpec,
                                            spScenarios[scen].minplayers,
                                            spScenarios[scen].maxplayers);
        if (spDescription != NULL)
        {
            if (spDescriptionFont == FONT_InvalidFontHandle)
            {
                spDescriptionFont = frFontRegister("default.hff");
            }
            textureRect.x0 = atom->x + SCP_TEXTURE_INSET;
            textureRect.y0 = atom->y + SCP_TEXTURE_INSET;
            textureRect.x1 = atom->x + atom->width - SCP_TEXTURE_INSET;
            textureRect.y1 = atom->y + atom->height - SCP_TEXTURE_INSET;

            spDescriptionLines = memAlloc(sizeof(char *) * (textureRect.y1 - textureRect.y0), "DescLines", NonVolatile);
            chopBuffer = memAlloc(strlen(spDescription) + textureRect.y1 - textureRect.y0, "DescChopped", NonVolatile);
            spNDescriptionLines = subStringsChop(&textureRect, spDescriptionFont, strlen(spDescription), spDescription, chopBuffer, spDescriptionLines);
            memFree(spDescription);
            spDescription = chopBuffer;
        }
    }

    if (spDescription != NULL || strlen(descriptionFile) > 0 || strlen(bitmapFile) > 0)
    {                                                       //if there is a description file or a bitmap
        if (spPickerStarted)
        {
            spScenarioBitmap(atom, (regionhandle)atom->region);//draw it/them
        }
    }
}

/*-----------------------------------------------------------------------------
    Name        : spScenarioBitmap
    Description :
    Inputs      :
    Outputs     :
    Return      :
----------------------------------------------------------------------------*/
void spScenarioBitmap(featom *atom, regionhandle region)
{
    rectangle textureRect;
    sdword index, y;
    fonthandle oldFont;

    textureRect.x0 = region->rect.x0 + SCP_TEXTURE_INSET;
    textureRect.y0 = region->rect.y0 + SCP_TEXTURE_INSET;
    textureRect.x1 = region->rect.x1 - SCP_TEXTURE_INSET;
    textureRect.y1 = region->rect.y1 - SCP_TEXTURE_INSET;

    //draw the bitmap...
    if (scenarioTexture != TR_InvalidInternalHandle)
    {
        trRGBTextureMakeCurrent(scenarioTexture);
        primRectSolidTextured2(&textureRect);               //draw the bitmap
        feStaticRectangleDraw(region);                      //draw a border
    }
    //draw the description text...
    if (spDescription != NULL)
    {                                                       //if there is description text
        dbgAssertOrIgnore(spDescriptionFont != FONT_InvalidFontHandle);
        oldFont = fontMakeCurrent(spDescriptionFont);       //set the font
        if (spDescriptionShadow)
        {                                                   //optionally enable dropshadow
            fontShadowSet(FS_SE, colBlack);
        }
        for (index = 0, y = textureRect.y0; index < spNDescriptionLines; index++)
        {                                                   //draw each line
            dbgAssertOrIgnore(spDescriptionLines[index] != NULL);
            if (y + fontHeight(" ") >= textureRect.y1)
            {                                               //if this line will extend off bottom of region
                break;
            }
            fontPrint(textureRect.x0, y, spDescriptionColor, spDescriptionLines[index]);
            y += fontHeight(" ") + 1;
        }
        fontShadowSet(FS_NONE, colBlack);
        fontMakeCurrent(oldFont);
    }
}
