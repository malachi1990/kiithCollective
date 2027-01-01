#include "ModManager.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#ifndef _WIN32
#include <dirent.h>
#include <strings.h>
#else
#define strcasecmp _stricmp
#define strncasecmp _strnicmp
#endif

#include "Debug.h"
#include "Memory.h"

static char g_vfsMounts[VFS_MAX_MOUNTS][MOD_MAX_PATH_LEN];
static sdword g_vfsMountCount = 0;

static ModManifest g_activeMods[MOD_MAX_ACTIVE_MODS];
static sdword g_activeModCount = 0;

/*=============================================================================
    TOML-subset Parser Utilities
=============================================================================*/

char *hwTomlTrim(char *s)
{
    char *end;
    while (*s && isspace((unsigned char)*s))
    {
        s++;
    }
    if (*s == '\0')
    {
        return s;
    }
    end = s + strlen(s) - 1;
    while (end > s && isspace((unsigned char)*end))
    {
        *end = '\0';
        end--;
    }
    return s;
}

static void stripInlineComment(char *line)
{
    bool32 inQuotes = FALSE;
    char *p;
    for (p = line; *p != '\0'; p++)
    {
        if (*p == '"' && (p == line || *(p - 1) != '\\'))
        {
            inQuotes = !inQuotes;
        }
        else if (!inQuotes && *p == '#')
        {
            *p = '\0';
            break;
        }
    }
}

bool32 hwTomlParseSection(const char *line, char *outSection, size_t maxLen, bool32 *outIsArrayTable)
{
    char buf[512];
    char *s;
    size_t len;

    strncpy(buf, line, sizeof(buf) - 1);
    buf[sizeof(buf) - 1] = '\0';
    stripInlineComment(buf);
    s = hwTomlTrim(buf);
    len = strlen(s);

    if (len >= 5 && s[0] == '[' && s[1] == '[' && s[len - 1] == ']' && s[len - 2] == ']')
    {
        s[len - 2] = '\0';
        s = hwTomlTrim(s + 2);
        strncpy(outSection, s, maxLen - 1);
        outSection[maxLen - 1] = '\0';
        if (outIsArrayTable)
        {
            *outIsArrayTable = TRUE;
        }
        return TRUE;
    }
    if (len >= 3 && s[0] == '[' && s[len - 1] == ']')
    {
        s[len - 1] = '\0';
        s = hwTomlTrim(s + 1);
        strncpy(outSection, s, maxLen - 1);
        outSection[maxLen - 1] = '\0';
        if (outIsArrayTable)
        {
            *outIsArrayTable = FALSE;
        }
        return TRUE;
    }
    return FALSE;
}

bool32 hwTomlParseKeyValue(const char *line, char *outKey, size_t keyMax, char *outVal, size_t valMax)
{
    char buf[1024];
    char *s;
    char *eq;
    char *k;
    char *v;

    strncpy(buf, line, sizeof(buf) - 1);
    buf[sizeof(buf) - 1] = '\0';
    stripInlineComment(buf);
    s = hwTomlTrim(buf);
    if (*s == '\0' || *s == '[')
    {
        return FALSE;
    }

    eq = strchr(s, '=');
    if (eq == NULL)
    {
        return FALSE;
    }
    *eq = '\0';
    k = hwTomlTrim(s);
    v = hwTomlTrim(eq + 1);
    if (*k == '\0')
    {
        return FALSE;
    }

    strncpy(outKey, k, keyMax - 1);
    outKey[keyMax - 1] = '\0';
    strncpy(outVal, v, valMax - 1);
    outVal[valMax - 1] = '\0';
    return TRUE;
}

void hwTomlUnquoteString(const char *raw, char *outStr, size_t maxLen)
{
    char buf[1024];
    char *s;
    size_t len;
    size_t outIdx = 0;
    size_t i;

    strncpy(buf, raw, sizeof(buf) - 1);
    buf[sizeof(buf) - 1] = '\0';
    s = hwTomlTrim(buf);
    len = strlen(s);

    if (len >= 2 && ((s[0] == '"' && s[len - 1] == '"') || (s[0] == '\'' && s[len - 1] == '\'')))
    {
        s[len - 1] = '\0';
        s++;
        len -= 2;
    }

    for (i = 0; i < len && outIdx + 1 < maxLen; i++)
    {
        if (s[i] == '\\' && i + 1 < len)
        {
            i++;
            if (s[i] == 'n')
            {
                outStr[outIdx++] = '\n';
            }
            else if (s[i] == 't')
            {
                outStr[outIdx++] = '\t';
            }
            else
            {
                outStr[outIdx++] = s[i];
            }
        }
        else
        {
            outStr[outIdx++] = s[i];
        }
    }
    outStr[outIdx] = '\0';
}

bool32 hwTomlParseBool(const char *raw, bool32 defaultVal)
{
    char tmp[32];
    hwTomlUnquoteString(raw, tmp, sizeof(tmp));
    if (strcasecmp(tmp, "true") == 0 || strcasecmp(tmp, "yes") == 0 || strcmp(tmp, "1") == 0)
    {
        return TRUE;
    }
    if (strcasecmp(tmp, "false") == 0 || strcasecmp(tmp, "no") == 0 || strcmp(tmp, "0") == 0)
    {
        return FALSE;
    }
    return defaultVal;
}

sdword hwTomlParseInt(const char *raw, sdword defaultVal)
{
    char tmp[64];
    char *endptr = NULL;
    long val;
    hwTomlUnquoteString(raw, tmp, sizeof(tmp));
    if (tmp[0] == '\0')
    {
        return defaultVal;
    }
    val = strtol(tmp, &endptr, 0);
    if (endptr == tmp)
    {
        return defaultVal;
    }
    return (sdword)val;
}

real32 hwTomlParseFloat(const char *raw, real32 defaultVal)
{
    char tmp[64];
    char *endptr = NULL;
    float val;
    hwTomlUnquoteString(raw, tmp, sizeof(tmp));
    if (tmp[0] == '\0')
    {
        return defaultVal;
    }
    val = strtof(tmp, &endptr);
    if (endptr == tmp)
    {
        return defaultVal;
    }
    return (real32)val;
}

sdword hwTomlParseStringArray(const char *raw, char *outItems, size_t itemStride, sdword maxItems)
{
    char buf[1024];
    char *s;
    size_t len;
    sdword count = 0;
    char *p;

    strncpy(buf, raw, sizeof(buf) - 1);
    buf[sizeof(buf) - 1] = '\0';
    s = hwTomlTrim(buf);
    len = strlen(s);
    if (len < 2 || s[0] != '[' || s[len - 1] != ']')
    {
        return 0;
    }
    s[len - 1] = '\0';
    p = s + 1;

    while (*p != '\0' && count < maxItems)
    {
        bool32 inQuotes = FALSE;
        char *start = p;
        char *comma = NULL;
        char *q;
        for (q = p; *q != '\0'; q++)
        {
            if (*q == '"' && (q == p || *(q - 1) != '\\'))
            {
                inQuotes = !inQuotes;
            }
            else if (!inQuotes && *q == ',')
            {
                comma = q;
                break;
            }
        }
        if (comma != NULL)
        {
            *comma = '\0';
            p = comma + 1;
        }
        else
        {
            p = start + strlen(start);
        }

        start = hwTomlTrim(start);
        if (*start != '\0')
        {
            hwTomlUnquoteString(start, outItems + (size_t)count * itemStride, itemStride);
            count++;
        }
    }
    return count;
}

/*=============================================================================
    VFS Ordered Mount Stack
=============================================================================*/

void vfsInit(void)
{
    g_vfsMountCount = 0;
}

void vfsClearMounts(void)
{
    g_vfsMountCount = 0;
}

bool32 vfsMountDirectory(const char *dirPath)
{
    struct stat st;
    size_t len;
    sdword i;

    if (dirPath == NULL || dirPath[0] == '\0' || g_vfsMountCount >= VFS_MAX_MOUNTS)
    {
        return FALSE;
    }
    if (stat(dirPath, &st) != 0 || !S_ISDIR(st.st_mode))
    {
        return FALSE;
    }

    for (i = 0; i < g_vfsMountCount; i++)
    {
        if (strcmp(g_vfsMounts[i], dirPath) == 0)
        {
            return TRUE;
        }
    }

    strncpy(g_vfsMounts[g_vfsMountCount], dirPath, MOD_MAX_PATH_LEN - 1);
    g_vfsMounts[g_vfsMountCount][MOD_MAX_PATH_LEN - 1] = '\0';
    len = strlen(g_vfsMounts[g_vfsMountCount]);
    while (len > 1 && (g_vfsMounts[g_vfsMountCount][len - 1] == '/' || g_vfsMounts[g_vfsMountCount][len - 1] == '\\'))
    {
        g_vfsMounts[g_vfsMountCount][len - 1] = '\0';
        len--;
    }
    g_vfsMountCount++;
    return TRUE;
}

sdword vfsMountCount(void)
{
    return g_vfsMountCount;
}

const char *vfsGetMountPath(sdword index)
{
    if (index < 0 || index >= g_vfsMountCount)
    {
        return NULL;
    }
    return g_vfsMounts[index];
}

#ifndef _WIN32
/* Case-insensitive component lookup inside a mounted directory on POSIX */
static bool32 resolveCaseInsensitiveOnPosix(const char *rootDir, const char *relPath, char *outFull, size_t outMax)
{
    char current[MOD_MAX_PATH_LEN];
    char relCopy[MOD_MAX_PATH_LEN];
    char *saveptr = NULL;
    char *token;
    struct stat st;

    strncpy(current, rootDir, sizeof(current) - 1);
    current[sizeof(current) - 1] = '\0';

    strncpy(relCopy, relPath, sizeof(relCopy) - 1);
    relCopy[sizeof(relCopy) - 1] = '\0';

    for (token = strtok_r(relCopy, "/\\", &saveptr); token != NULL; token = strtok_r(NULL, "/\\", &saveptr))
    {
        char candidate[MOD_MAX_PATH_LEN];
        int written;
        if (strcmp(token, ".") == 0)
        {
            continue;
        }
        written = snprintf(candidate, sizeof(candidate), "%s/%s", current, token);
        if (written < 0 || (size_t)written >= sizeof(candidate))
        {
            return FALSE;
        }
        if (stat(candidate, &st) == 0)
        {
            strcpy(current, candidate);
            continue;
        }

        /* Scan directory case-insensitively */
        DIR *dir = opendir(current);
        struct dirent *de;
        bool32 matched = FALSE;
        if (dir == NULL)
        {
            return FALSE;
        }
        while ((de = readdir(dir)) != NULL)
        {
            if (strcasecmp(de->d_name, token) == 0)
            {
                written = snprintf(candidate, sizeof(candidate), "%s/%s", current, de->d_name);
                if (written > 0 && (size_t)written < sizeof(candidate))
                {
                    strcpy(current, candidate);
                    matched = TRUE;
                }
                break;
            }
        }
        closedir(dir);
        if (!matched)
        {
            return FALSE;
        }
    }

    if (stat(current, &st) == 0 && S_ISREG(st.st_mode))
    {
        strncpy(outFull, current, outMax - 1);
        outFull[outMax - 1] = '\0';
        return TRUE;
    }
    return FALSE;
}
#endif

bool32 vfsResolveReadPath(const char *virtualPath, char *outResolvedPath, size_t outMaxLen)
{
    sdword i;
    const char *rel;

    if (virtualPath == NULL || virtualPath[0] == '\0' || g_vfsMountCount <= 0)
    {
        return FALSE;
    }

    rel = virtualPath;
    while (*rel == '/' || *rel == '\\')
    {
        rel++;
    }

    /* Search highest-priority mount first (top of stack -> bottom) */
    for (i = g_vfsMountCount - 1; i >= 0; i--)
    {
#ifdef _WIN32
        char candidate[MOD_MAX_PATH_LEN];
        struct stat st;
        size_t j;
        snprintf(candidate, sizeof(candidate), "%s\\%s", g_vfsMounts[i], rel);
        for (j = 0; candidate[j] != '\0'; j++)
        {
            if (candidate[j] == '/')
            {
                candidate[j] = '\\';
            }
        }
        if (stat(candidate, &st) == 0 && S_ISREG(st.st_mode))
        {
            strncpy(outResolvedPath, candidate, outMaxLen - 1);
            outResolvedPath[outMaxLen - 1] = '\0';
            return TRUE;
        }
#else
        if (resolveCaseInsensitiveOnPosix(g_vfsMounts[i], rel, outResolvedPath, outMaxLen))
        {
            return TRUE;
        }
#endif
    }
    return FALSE;
}

/*=============================================================================
    Mod Manifest Loading & Discovery
=============================================================================*/

void modManifestInit(ModManifest *manifest)
{
    memset(manifest, 0, sizeof(*manifest));
    strcpy(manifest->version, "1.0.0");
}

bool32 modLoadManifestFromText(const char *text, const char *rootDir, ModManifest *outManifest)
{
    const char *lineStart;
    char section[64] = "";

    if (text == NULL || outManifest == NULL)
    {
        return FALSE;
    }
    modManifestInit(outManifest);
    if (rootDir != NULL)
    {
        strncpy(outManifest->root_dir, rootDir, sizeof(outManifest->root_dir) - 1);
    }

    lineStart = text;
    while (*lineStart != '\0')
    {
        char line[1024];
        const char *nl = strchr(lineStart, '\n');
        size_t len = (nl != NULL) ? (size_t)(nl - lineStart) : strlen(lineStart);
        bool32 isArr = FALSE;
        char key[128];
        char val[768];

        if (len >= sizeof(line))
        {
            len = sizeof(line) - 1;
        }
        memcpy(line, lineStart, len);
        line[len] = '\0';
        lineStart = (nl != NULL) ? (nl + 1) : (lineStart + strlen(lineStart));

        if (hwTomlParseSection(line, section, sizeof(section), &isArr))
        {
            (void)isArr;
            continue;
        }
        if (!hwTomlParseKeyValue(line, key, sizeof(key), val, sizeof(val)))
        {
            continue;
        }

        if (section[0] == '\0' || strcasecmp(section, "mod") == 0)
        {
            if (strcasecmp(key, "id") == 0)
            {
                hwTomlUnquoteString(val, outManifest->id, sizeof(outManifest->id));
            }
            else if (strcasecmp(key, "name") == 0)
            {
                hwTomlUnquoteString(val, outManifest->name, sizeof(outManifest->name));
            }
            else if (strcasecmp(key, "version") == 0)
            {
                hwTomlUnquoteString(val, outManifest->version, sizeof(outManifest->version));
            }
            else if (strcasecmp(key, "author") == 0)
            {
                hwTomlUnquoteString(val, outManifest->author, sizeof(outManifest->author));
            }
            else if (strcasecmp(key, "dependencies") == 0)
            {
                outManifest->num_dependencies = hwTomlParseStringArray(
                    val, &outManifest->dependencies[0][0], MOD_MAX_ID_LEN, MOD_MAX_LIST_ITEMS);
            }
            else if (strcasecmp(key, "campaigns") == 0)
            {
                outManifest->num_campaigns = hwTomlParseStringArray(
                    val, &outManifest->campaigns[0][0], MOD_MAX_PATH_LEN, MOD_MAX_LIST_ITEMS);
            }
            else if (strcasecmp(key, "factions") == 0)
            {
                outManifest->num_factions = hwTomlParseStringArray(
                    val, &outManifest->factions[0][0], MOD_MAX_PATH_LEN, MOD_MAX_LIST_ITEMS);
            }
            else if (strcasecmp(key, "ui_screens") == 0)
            {
                outManifest->num_ui_screens = hwTomlParseStringArray(
                    val, &outManifest->ui_screens[0][0], MOD_MAX_PATH_LEN, MOD_MAX_LIST_ITEMS);
            }
        }
    }

    if (outManifest->id[0] == '\0')
    {
        return FALSE;
    }
    if (outManifest->name[0] == '\0')
    {
        strncpy(outManifest->name, outManifest->id, sizeof(outManifest->name) - 1);
    }
    return TRUE;
}

bool32 modLoadManifestFromFile(const char *manifestFilePath, ModManifest *outManifest)
{
    FILE *fp;
    long sz;
    char *buf;
    size_t nread;
    char rootDir[MOD_MAX_PATH_LEN];
    const char *slash;
    bool32 ok;

    if (manifestFilePath == NULL || outManifest == NULL)
    {
        return FALSE;
    }
    fp = fopen(manifestFilePath, "rb");
    if (fp == NULL)
    {
        return FALSE;
    }
    fseek(fp, 0, SEEK_END);
    sz = ftell(fp);
    fseek(fp, 0, SEEK_SET);
    if (sz <= 0 || sz > 1024 * 1024)
    {
        fclose(fp);
        return FALSE;
    }
    buf = (char *)malloc((size_t)sz + 1);
    if (buf == NULL)
    {
        fclose(fp);
        return FALSE;
    }
    nread = fread(buf, 1, (size_t)sz, fp);
    buf[nread] = '\0';
    fclose(fp);

    slash = strrchr(manifestFilePath, '/');
#ifdef _WIN32
    {
        const char *bslash = strrchr(manifestFilePath, '\\');
        if (bslash != NULL && (slash == NULL || bslash > slash))
        {
            slash = bslash;
        }
    }
#endif
    if (slash != NULL)
    {
        size_t dlen = (size_t)(slash - manifestFilePath);
        if (dlen >= sizeof(rootDir))
        {
            dlen = sizeof(rootDir) - 1;
        }
        memcpy(rootDir, manifestFilePath, dlen);
        rootDir[dlen] = '\0';
    }
    else
    {
        strcpy(rootDir, ".");
    }

    ok = modLoadManifestFromText(buf, rootDir, outManifest);
    free(buf);
    return ok;
}

bool32 modActivateDirectory(const char *modRootDir)
{
    char manifestPath[MOD_MAX_PATH_LEN];
    ModManifest manifest;
    int written;

    if (modRootDir == NULL || g_activeModCount >= MOD_MAX_ACTIVE_MODS)
    {
        return FALSE;
    }
    written = snprintf(manifestPath, sizeof(manifestPath), "%s/mod.toml", modRootDir);
    if (written < 0 || (size_t)written >= sizeof(manifestPath))
    {
        return FALSE;
    }
    if (!modLoadManifestFromFile(manifestPath, &manifest))
    {
        /* Fallback: mount raw directory even if mod.toml is absent */
        return vfsMountDirectory(modRootDir);
    }

    if (!vfsMountDirectory(modRootDir))
    {
        return FALSE;
    }
    g_activeMods[g_activeModCount++] = manifest;
    return TRUE;
}

sdword modDiscoverInDirectory(const char *modsParentDir)
{
#ifdef _WIN32
    (void)modsParentDir;
    return 0;
#else
    DIR *dir;
    struct dirent *de;
    sdword loaded = 0;

    if (modsParentDir == NULL)
    {
        return 0;
    }
    dir = opendir(modsParentDir);
    if (dir == NULL)
    {
        return 0;
    }
    while ((de = readdir(dir)) != NULL)
    {
        char subdir[MOD_MAX_PATH_LEN];
        char mpath[MOD_MAX_PATH_LEN];
        struct stat st;
        int written;
        if (de->d_name[0] == '.')
        {
            continue;
        }
        written = snprintf(subdir, sizeof(subdir), "%s/%s", modsParentDir, de->d_name);
        if (written < 0 || (size_t)written >= sizeof(subdir))
        {
            continue;
        }
        if (stat(subdir, &st) == 0 && S_ISDIR(st.st_mode))
        {
            written = snprintf(mpath, sizeof(mpath), "%s/mod.toml", subdir);
            if (written > 0 && (size_t)written < sizeof(mpath) && stat(mpath, &st) == 0)
            {
                if (modActivateDirectory(subdir))
                {
                    loaded++;
                }
            }
        }
    }
    closedir(dir);
    return loaded;
#endif
}

sdword modGetActiveCount(void)
{
    return g_activeModCount;
}

const ModManifest *modGetActive(sdword index)
{
    if (index < 0 || index >= g_activeModCount)
    {
        return NULL;
    }
    return &g_activeMods[index];
}

void modResetAll(void)
{
    g_activeModCount = 0;
    vfsClearMounts();
}

/*=============================================================================
    Text-based Front-End UI (.fescreen / .toml) Parser
=============================================================================*/

#define MAX_PARSED_SCREENS 128
#define MAX_PARSED_LINKS   128
#define MAX_PARSED_ATOMS   256

typedef struct
{
    char name[64];
    udword flags;
    char linkToName[64];
} TempLink;

typedef struct
{
    char name[64];
    udword flags;
    udword status;
    ubyte type;
    ubyte borderWidth;
    uword tabstop;
    color borderColor;
    color contentColor;
    sword x, y, width, height;
    bool32 hasMultiLangText;
    char texts[FE_NumberLanguages][256];
    char textData[256];
    bool32 hasRadioIndex;
    udword radioIndex;
    char attribStr[128];
    char hotKeyModifiers;
    char hotKey[FE_NumberLanguages];
    udword drawstyle[2];
} TempAtom;

typedef struct
{
    char name[64];
    udword flags;
    sdword nLinks;
    TempLink links[MAX_PARSED_LINKS];
    sdword nAtoms;
    TempAtom atoms[MAX_PARSED_ATOMS];
} TempScreen;

static ubyte parseAtomType(const char *typeStr)
{
    if (strcasecmp(typeStr, "UserRegion") == 0) return FA_UserRegion;
    if (strcasecmp(typeStr, "StaticText") == 0) return FA_StaticText;
    if (strcasecmp(typeStr, "Button") == 0) return FA_Button;
    if (strcasecmp(typeStr, "CheckBox") == 0) return FA_CheckBox;
    if (strcasecmp(typeStr, "ToggleButton") == 0) return FA_ToggleButton;
    if (strcasecmp(typeStr, "ScrollBar") == 0) return FA_ScrollBar;
    if (strcasecmp(typeStr, "StatusBar") == 0) return FA_StatusBar;
    if (strcasecmp(typeStr, "TextEntry") == 0) return FA_TextEntry;
    if (strcasecmp(typeStr, "ListViewExpandButton") == 0) return FA_ListViewExpandButton;
    if (strcasecmp(typeStr, "TitleBar") == 0) return FA_TitleBar;
    if (strcasecmp(typeStr, "MenuItem") == 0) return FA_MenuItem;
    if (strcasecmp(typeStr, "RadioButton") == 0) return FA_RadioButton;
    if (strcasecmp(typeStr, "CutoutRegion") == 0) return FA_CutoutRegion;
    if (strcasecmp(typeStr, "DecorativeRegion") == 0) return FA_DecorativeRegion;
    if (strcasecmp(typeStr, "Divider") == 0) return FA_Divider;
    if (strcasecmp(typeStr, "ListWindow") == 0) return FA_ListWindow;
    if (strcasecmp(typeStr, "BitmapButton") == 0) return FA_BitmapButton;
    if (strcasecmp(typeStr, "HorizSlider") == 0) return FA_HorizSlider;
    if (strcasecmp(typeStr, "VertSlider") == 0) return FA_VertSlider;
    if (strcasecmp(typeStr, "DragButton") == 0) return FA_DragButton;
    if (strcasecmp(typeStr, "OpaqueDecorativeRegion") == 0) return FA_OpaqueDecorativeRegion;
    return (ubyte)hwTomlParseInt(typeStr, 0);
}

static color parseRgbaOrIntColor(const char *raw, color defaultCol)
{
    char parts[4][32];
    sdword n;
    if (raw == NULL)
    {
        return defaultCol;
    }
    if (strchr(raw, '[') != NULL)
    {
        n = hwTomlParseStringArray(raw, &parts[0][0], sizeof(parts[0]), 4);
        if (n >= 4)
        {
            return colRGBA((ubyte)hwTomlParseInt(parts[0], 255),
                           (ubyte)hwTomlParseInt(parts[1], 255),
                           (ubyte)hwTomlParseInt(parts[2], 255),
                           (ubyte)hwTomlParseInt(parts[3], 255));
        }
        if (n == 3)
        {
            return colRGB((ubyte)hwTomlParseInt(parts[0], 255),
                          (ubyte)hwTomlParseInt(parts[1], 255),
                          (ubyte)hwTomlParseInt(parts[2], 255));
        }
    }
    return (color)strtoul(raw, NULL, 0);
}

static udword parseAtomFlags(const char *rawArray)
{
    char flagNames[16][32];
    sdword n;
    udword mask = 0;
    sdword i;

    if (rawArray != NULL && strchr(rawArray, '[') == NULL)
    {
        return (udword)strtoul(rawArray, NULL, 0);
    }
    n = hwTomlParseStringArray(rawArray, &flagNames[0][0], 32, 16);
    for (i = 0; i < n; i++)
    {
        if (strcasecmp(flagNames[i], "Link") == 0) mask |= FAF_Link;
        else if (strcasecmp(flagNames[i], "Function") == 0) mask |= FAF_Function;
        else if (strcasecmp(flagNames[i], "Bitmap") == 0) mask |= FAF_Bitmap;
        else if (strcasecmp(flagNames[i], "Modal") == 0) mask |= FAF_Modal;
        else if (strcasecmp(flagNames[i], "Popup") == 0) mask |= FAF_Popup;
        else if (strcasecmp(flagNames[i], "CallOnCreate") == 0) mask |= FAF_CallOnCreate;
        else if (strcasecmp(flagNames[i], "ContentsVisible") == 0) mask |= FAF_ContentsVisible;
        else if (strcasecmp(flagNames[i], "DefaultOK") == 0) mask |= FAF_DefaultOK;
        else if (strcasecmp(flagNames[i], "DefaultBack") == 0) mask |= FAF_DefaultBack;
        else if (strcasecmp(flagNames[i], "Draggable") == 0) mask |= FAF_Draggable;
        else if (strcasecmp(flagNames[i], "BorderVisible") == 0) mask |= FAF_BorderVisible;
        else if (strcasecmp(flagNames[i], "Disabled") == 0) mask |= FAF_Disabled;
        else if (strcasecmp(flagNames[i], "CallOnDelete") == 0) mask |= FAF_CallOnDelete;
        else if (strcasecmp(flagNames[i], "Hidden") == 0) mask |= FAF_Hidden;
        else if (strcasecmp(flagNames[i], "JustLeft") == 0) mask |= FAM_JustLeft;
        else if (strcasecmp(flagNames[i], "JustRight") == 0) mask |= FAM_JustRight;
        else if (strcasecmp(flagNames[i], "JustCentre") == 0) mask |= FAM_JustCentre;
        else if (strcasecmp(flagNames[i], "Background") == 0) mask |= FAF_Background;
    }
    return mask;
}

fibfileheader *feParseTextScreens(const char *text)
{
    TempScreen *screens;
    sdword nScreens = 0;
    sdword curScreen = -1;
    enum { SEC_NONE, SEC_SCREEN, SEC_LINK, SEC_ATOM } curMode = SEC_NONE;
    const char *lineStart;
    size_t totalBytes = sizeof(fibfileheader);
    sdword s, i;
    ubyte *arena;
    ubyte *cursor;
    fibfileheader *hdr;
    fescreen *outScreens;

    if (text == NULL)
    {
        return NULL;
    }

    screens = (TempScreen *)calloc(MAX_PARSED_SCREENS, sizeof(TempScreen));
    if (screens == NULL)
    {
        return NULL;
    }

    lineStart = text;
    while (*lineStart != '\0')
    {
        char line[2048];
        const char *nl = strchr(lineStart, '\n');
        size_t len = (nl != NULL) ? (size_t)(nl - lineStart) : strlen(lineStart);
        char section[64];
        bool32 isArr = FALSE;
        char key[128];
        char val[1536];

        if (len >= sizeof(line))
        {
            len = sizeof(line) - 1;
        }
        memcpy(line, lineStart, len);
        line[len] = '\0';
        lineStart = (nl != NULL) ? (nl + 1) : (lineStart + strlen(lineStart));

        if (hwTomlParseSection(line, section, sizeof(section), &isArr))
        {
            if (strcasecmp(section, "screen") == 0)
            {
                if (nScreens < MAX_PARSED_SCREENS)
                {
                    curScreen = nScreens++;
                    curMode = SEC_SCREEN;
                }
            }
            else if (strcasecmp(section, "link") == 0 && curScreen >= 0)
            {
                if (screens[curScreen].nLinks < MAX_PARSED_LINKS)
                {
                    screens[curScreen].links[screens[curScreen].nLinks].flags = FL_Enabled;
                    screens[curScreen].nLinks++;
                    curMode = SEC_LINK;
                }
            }
            else if (strcasecmp(section, "atom") == 0 && curScreen >= 0)
            {
                if (screens[curScreen].nAtoms < MAX_PARSED_ATOMS)
                {
                    TempAtom *a = &screens[curScreen].atoms[screens[curScreen].nAtoms++];
                    a->contentColor = colWhite;
                    a->borderColor = colWhite;
                    curMode = SEC_ATOM;
                }
            }
            else
            {
                curMode = SEC_NONE;
            }
            continue;
        }

        if (!hwTomlParseKeyValue(line, key, sizeof(key), val, sizeof(val)) || curScreen < 0)
        {
            continue;
        }

        if (curMode == SEC_SCREEN)
        {
            if (strcasecmp(key, "name") == 0)
            {
                hwTomlUnquoteString(val, screens[curScreen].name, sizeof(screens[curScreen].name));
            }
            else if (strcasecmp(key, "flags") == 0)
            {
                screens[curScreen].flags = (udword)strtoul(val, NULL, 0);
            }
        }
        else if (curMode == SEC_LINK && screens[curScreen].nLinks > 0)
        {
            TempLink *lnk = &screens[curScreen].links[screens[curScreen].nLinks - 1];
            if (strcasecmp(key, "name") == 0)
            {
                hwTomlUnquoteString(val, lnk->name, sizeof(lnk->name));
            }
            else if (strcasecmp(key, "target") == 0 || strcasecmp(key, "link_to") == 0)
            {
                hwTomlUnquoteString(val, lnk->linkToName, sizeof(lnk->linkToName));
            }
            else if (strcasecmp(key, "flags") == 0)
            {
                lnk->flags = (udword)strtoul(val, NULL, 0);
            }
        }
        else if (curMode == SEC_ATOM && screens[curScreen].nAtoms > 0)
        {
            TempAtom *a = &screens[curScreen].atoms[screens[curScreen].nAtoms - 1];
            if (strcasecmp(key, "name") == 0)
            {
                hwTomlUnquoteString(val, a->name, sizeof(a->name));
            }
            else if (strcasecmp(key, "type") == 0)
            {
                char tstr[64];
                hwTomlUnquoteString(val, tstr, sizeof(tstr));
                a->type = parseAtomType(tstr);
            }
            else if (strcasecmp(key, "flags") == 0)
            {
                a->flags |= parseAtomFlags(val);
            }
            else if (strcasecmp(key, "flags_raw") == 0)
            {
                a->flags |= (udword)strtoul(val, NULL, 0);
            }
            else if (strcasecmp(key, "status") == 0)
            {
                a->status = (udword)strtoul(val, NULL, 0);
            }
            else if (strcasecmp(key, "x") == 0) a->x = (sword)hwTomlParseInt(val, 0);
            else if (strcasecmp(key, "y") == 0) a->y = (sword)hwTomlParseInt(val, 0);
            else if (strcasecmp(key, "width") == 0) a->width = (sword)hwTomlParseInt(val, 0);
            else if (strcasecmp(key, "height") == 0) a->height = (sword)hwTomlParseInt(val, 0);
            else if (strcasecmp(key, "tabstop") == 0) a->tabstop = (uword)hwTomlParseInt(val, 0);
            else if (strcasecmp(key, "border_width") == 0) a->borderWidth = (ubyte)hwTomlParseInt(val, 0);
            else if (strcasecmp(key, "border_color") == 0) a->borderColor = parseRgbaOrIntColor(val, a->borderColor);
            else if (strcasecmp(key, "content_color") == 0) a->contentColor = parseRgbaOrIntColor(val, a->contentColor);
            else if (strcasecmp(key, "drawstyle0") == 0) a->drawstyle[0] = (udword)strtoul(val, NULL, 0);
            else if (strcasecmp(key, "drawstyle1") == 0) a->drawstyle[1] = (udword)strtoul(val, NULL, 0);
            else if (strcasecmp(key, "radio_index") == 0)
            {
                a->hasRadioIndex = TRUE;
                a->radioIndex = (udword)strtoul(val, NULL, 0);
            }
            else if (strcasecmp(key, "hotkey_mod") == 0)
            {
                a->hotKeyModifiers = (char)hwTomlParseInt(val, 0);
            }
            else if (strcasecmp(key, "hotkeys") == 0)
            {
                char hks[FE_NumberLanguages][16];
                sdword hn = hwTomlParseStringArray(val, &hks[0][0], sizeof(hks[0]), FE_NumberLanguages);
                sdword hi;
                for (hi = 0; hi < hn; hi++)
                {
                    a->hotKey[hi] = (char)hwTomlParseInt(hks[hi], 0);
                }
            }
            else if (strcasecmp(key, "text") == 0)
            {
                hwTomlUnquoteString(val, a->textData, sizeof(a->textData));
            }
            else if (strcasecmp(key, "texts") == 0)
            {
                sdword tn = hwTomlParseStringArray(val, &a->texts[0][0], sizeof(a->texts[0]), FE_NumberLanguages);
                if (tn > 0)
                {
                    a->hasMultiLangText = TRUE;
                }
            }
            else if (strcasecmp(key, "attrib") == 0 || strcasecmp(key, "font") == 0)
            {
                hwTomlUnquoteString(val, a->attribStr, sizeof(a->attribStr));
            }
        }
    }

    if (nScreens <= 0)
    {
        free(screens);
        return NULL;
    }

    /* Compute single contiguous arena size so feScreensDelete(memFree) frees everything cleanly */
    totalBytes += (size_t)nScreens * sizeof(fescreen);
    for (s = 0; s < nScreens; s++)
    {
        /* Ensure every screen has at least 1 base atom */
        if (screens[s].nAtoms == 0)
        {
            screens[s].nAtoms = 1;
            screens[s].atoms[0].width = 640;
            screens[s].atoms[0].height = 480;
        }
        totalBytes += strlen(screens[s].name) + 1 + 8;
        totalBytes += (size_t)screens[s].nLinks * sizeof(felink) + 8;
        for (i = 0; i < screens[s].nLinks; i++)
        {
            totalBytes += strlen(screens[s].links[i].name) + 1;
            totalBytes += strlen(screens[s].links[i].linkToName) + 1;
        }
        totalBytes += (size_t)screens[s].nAtoms * sizeof(featom) + 8;
        for (i = 0; i < screens[s].nAtoms; i++)
        {
            sdword lang;
            totalBytes += strlen(screens[s].atoms[i].name) + 1;
            if (screens[s].atoms[i].hasMultiLangText)
            {
                for (lang = 0; lang < FE_NumberLanguages; lang++)
                {
                    totalBytes += strlen(screens[s].atoms[i].texts[lang]) + 1;
                }
            }
            else
            {
                totalBytes += (strlen(screens[s].atoms[i].textData) + 1) * FE_NumberLanguages;
            }
            totalBytes += strlen(screens[s].atoms[i].attribStr) + 1;
        }
    }

    arena = (ubyte *)memAlloc((sdword)totalBytes, "text fescreens", NonVolatile);
    memset(arena, 0, totalBytes);

    hdr = (fibfileheader *)arena;
    memcpy(hdr->identify, FIB_Identify, strlen(FIB_Identify));
    hdr->version = FIB_Version;
    hdr->nScreens = (uword)nScreens;

    outScreens = (fescreen *)(arena + sizeof(fibfileheader));
    cursor = arena + sizeof(fibfileheader) + (size_t)nScreens * sizeof(fescreen);

    for (s = 0; s < nScreens; s++)
    {
        fescreen *dst = &outScreens[s];
        size_t slen;

        /* Align struct pointers to 8 bytes */
        cursor = (ubyte *)(((size_t)cursor + 7u) & ~(size_t)7u);
        dst->links = (screens[s].nLinks > 0) ? (felink *)cursor : NULL;
        cursor += (size_t)screens[s].nLinks * sizeof(felink);

        cursor = (ubyte *)(((size_t)cursor + 7u) & ~(size_t)7u);
        dst->atoms = (featom *)cursor;
        cursor += (size_t)screens[s].nAtoms * sizeof(featom);

        slen = strlen(screens[s].name) + 1;
        dst->name = (char *)cursor;
        memcpy(cursor, screens[s].name, slen);
        cursor += slen;

        dst->flags = screens[s].flags;
        dst->nLinks = (uword)screens[s].nLinks;
        dst->nAtoms = (uword)screens[s].nAtoms;

        for (i = 0; i < screens[s].nLinks; i++)
        {
            felink *ol = &dst->links[i];
            ol->flags = screens[s].links[i].flags;
            slen = strlen(screens[s].links[i].name) + 1;
            ol->name = (char *)cursor;
            memcpy(cursor, screens[s].links[i].name, slen);
            cursor += slen;

            slen = strlen(screens[s].links[i].linkToName) + 1;
            ol->linkToName = (char *)cursor;
            memcpy(cursor, screens[s].links[i].linkToName, slen);
            cursor += slen;
        }

        for (i = 0; i < screens[s].nAtoms; i++)
        {
            TempAtom *srcA = &screens[s].atoms[i];
            featom *oa = &dst->atoms[i];
            sdword lang;

            oa->flags = srcA->flags;
            oa->status = srcA->status;
            oa->type = srcA->type;
            oa->borderWidth = srcA->borderWidth;
            oa->tabstop = srcA->tabstop;
            oa->borderColor = srcA->borderColor;
            oa->contentColor = srcA->contentColor;
            oa->x = oa->loadedX = srcA->x;
            oa->y = oa->loadedY = srcA->y;
            oa->width = oa->loadedWidth = srcA->width;
            oa->height = oa->loadedHeight = srcA->height;
            oa->hotKeyModifiers = srcA->hotKeyModifiers;
            memcpy(oa->hotKey, srcA->hotKey, FE_NumberLanguages);
            oa->drawstyle[0] = srcA->drawstyle[0];
            oa->drawstyle[1] = srcA->drawstyle[1];

            if (srcA->name[0] != '\0')
            {
                slen = strlen(srcA->name) + 1;
                oa->name = (char *)cursor;
                memcpy(cursor, srcA->name, slen);
                cursor += slen;
            }

            if (srcA->hasRadioIndex && srcA->type == FA_RadioButton)
            {
                oa->pData = (ubyte *)(size_t)srcA->radioIndex;
            }
            else if (srcA->hasMultiLangText)
            {
                oa->pData = cursor;
                for (lang = 0; lang < FE_NumberLanguages; lang++)
                {
                    slen = strlen(srcA->texts[lang]) + 1;
                    memcpy(cursor, srcA->texts[lang], slen);
                    cursor += slen;
                }
            }
            else if (srcA->textData[0] != '\0')
            {
                oa->pData = cursor;
                slen = strlen(srcA->textData) + 1;
                for (lang = 0; lang < FE_NumberLanguages; lang++)
                {
                    memcpy(cursor, srcA->textData, slen);
                    cursor += slen;
                }
            }

            if (srcA->attribStr[0] != '\0')
            {
                slen = strlen(srcA->attribStr) + 1;
                oa->attribs = cursor;
                memcpy(cursor, srcA->attribStr, slen);
                cursor += slen;
            }
        }
    }

    free(screens);
    return hdr;
}
