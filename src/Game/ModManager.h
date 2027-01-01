#ifndef ___MODMANAGER_H
#define ___MODMANAGER_H

#include <stddef.h>
#include "Types.h"
#include "FEFlow.h"

#define VFS_MAX_MOUNTS          32
#define MOD_MAX_LIST_ITEMS      16
#define MOD_MAX_ID_LEN          64
#define MOD_MAX_NAME_LEN        128
#define MOD_MAX_PATH_LEN        512
#define MOD_MAX_ACTIVE_MODS     32

typedef struct
{
    char id[MOD_MAX_ID_LEN];
    char name[MOD_MAX_NAME_LEN];
    char version[32];
    char author[MOD_MAX_NAME_LEN];
    char root_dir[MOD_MAX_PATH_LEN];

    sdword num_dependencies;
    char dependencies[MOD_MAX_LIST_ITEMS][MOD_MAX_ID_LEN];

    sdword num_campaigns;
    char campaigns[MOD_MAX_LIST_ITEMS][MOD_MAX_PATH_LEN];

    sdword num_factions;
    char factions[MOD_MAX_LIST_ITEMS][MOD_MAX_PATH_LEN];

    sdword num_ui_screens;
    char ui_screens[MOD_MAX_LIST_ITEMS][MOD_MAX_PATH_LEN];
} ModManifest;

/* Lightweight shared TOML-subset helpers used by ModManager, Faction, Campaign, and Text UI */
char *hwTomlTrim(char *s);
bool32 hwTomlParseSection(const char *line, char *outSection, size_t maxLen, bool32 *outIsArrayTable);
bool32 hwTomlParseKeyValue(const char *line, char *outKey, size_t keyMax, char *outVal, size_t valMax);
void hwTomlUnquoteString(const char *raw, char *outStr, size_t maxLen);
bool32 hwTomlParseBool(const char *raw, bool32 defaultVal);
sdword hwTomlParseInt(const char *raw, sdword defaultVal);
real32 hwTomlParseFloat(const char *raw, real32 defaultVal);
sdword hwTomlParseStringArray(const char *raw, char *outItems, size_t itemStride, sdword maxItems);

/* VFS ordered mount stack (top of stack = highest priority) */
void vfsInit(void);
void vfsClearMounts(void);
bool32 vfsMountDirectory(const char *dirPath);
sdword vfsMountCount(void);
const char *vfsGetMountPath(sdword index);
bool32 vfsResolveReadPath(const char *virtualPath, char *outResolvedPath, size_t outMaxLen);

/* Mod manifest loading and discovery */
void modManifestInit(ModManifest *manifest);
bool32 modLoadManifestFromText(const char *text, const char *rootDir, ModManifest *outManifest);
bool32 modLoadManifestFromFile(const char *manifestFilePath, ModManifest *outManifest);
bool32 modActivateDirectory(const char *modRootDir);
sdword modDiscoverInDirectory(const char *modsParentDir);
sdword modGetActiveCount(void);
const ModManifest *modGetActive(sdword index);
void modResetAll(void);

/* Text-based Front-End UI (.fescreen / .toml) parser returning a memAlloc'd fibfileheader arena */
fibfileheader *feParseTextScreens(const char *text);

#endif
