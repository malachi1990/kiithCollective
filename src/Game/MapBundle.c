#include "MapBundle.h"
#include "ModManager.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

#ifdef _WIN32
#include <direct.h>
#else
#include <dirent.h>
#endif

/* ---- small helpers ------------------------------------------------------ */

static bool32 mbHasSuffixCI(const char *s, const char *suffix)
{
    size_t sl, su;
    if (s == NULL || suffix == NULL) return FALSE;
    sl = strlen(s);
    su = strlen(suffix);
    if (sl < su) return FALSE;
    return strcasecmp(s + sl - su, suffix) == 0;
}

bool32 mapBundleHasExtension(const char *path)
{
    return mbHasSuffixCI(path, MAP_BUNDLE_EXT);
}

static bool32 mbIsSafeLeafName(const char *name)
{
    if (name == NULL || name[0] == '\0') return FALSE;
    if (strstr(name, "..") != NULL) return FALSE;
    if (strchr(name, '/') != NULL || strchr(name, '\\') != NULL) return FALSE;
    if (name[0] == '.') return FALSE;
    return TRUE;
}

static void mbEnsureDirs(const char *path)
{
    char buf[MAP_BUNDLE_PATH_MAX];
    size_t i;
    if (path == NULL) return;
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

static void mbMkdir(const char *dir)
{
    if (dir == NULL || dir[0] == '\0') return;
    mbEnsureDirs(dir);
#ifdef _WIN32
    _mkdir(dir);
#else
    mkdir(dir, 0755);
#endif
}

static void mbDirname(const char *path, char *out, size_t outMax)
{
    const char *lastSlash = NULL;
    const char *p;
    if (out == NULL || outMax == 0) return;
    out[0] = '\0';
    if (path == NULL) return;
    for (p = path; *p != '\0'; p++)
    {
        if (*p == '/' || *p == '\\') lastSlash = p;
    }
    if (lastSlash != NULL)
    {
        size_t len = (size_t)(lastSlash - path);
        if (len >= outMax) len = outMax - 1;
        memcpy(out, path, len);
        out[len] = '\0';
    }
}

static void mbBasenameNoExt(const char *path, char *out, size_t outMax)
{
    const char *base = path;
    const char *p;
    char *dot;
    if (out == NULL || outMax == 0) return;
    out[0] = '\0';
    if (path == NULL) return;
    for (p = path; *p != '\0'; p++)
    {
        if (*p == '/' || *p == '\\') base = p + 1;
    }
    snprintf(out, outMax, "%s", base);
    dot = strrchr(out, '.');
    if (dot != NULL) *dot = '\0';
}

static sdword mbDetectMaxPlayers(const char *mapName)
{
    const char *p;
    sdword players = 2;
    if (mapName == NULL) return players;
    for (p = mapName; *p != '\0'; p++)
    {
        if (*p >= '0' && *p <= '9')
        {
            sdword v = (sdword)(*p - '0');
            if (v >= 2 && v <= 8)
            {
                players = v;
            }
        }
    }
    return players;
}

static void mbTrimLine(char *s)
{
    size_t len;
    if (s == NULL) return;
    len = strlen(s);
    while (len > 0 && (s[len - 1] == '\r' || s[len - 1] == '\n' || s[len - 1] == ' ' || s[len - 1] == '\t'))
    {
        s[--len] = '\0';
    }
}

static char *mbReadAllBytes(const char *path, size_t *outLen)
{
    FILE *fp;
    long sz;
    char *buf;
    if (outLen != NULL) *outLen = 0;
    if (path == NULL || path[0] == '\0') return NULL;
    fp = fopen(path, "rb");
    if (fp == NULL) return NULL;
    if (fseek(fp, 0, SEEK_END) != 0) { fclose(fp); return NULL; }
    sz = ftell(fp);
    if (sz < 0) { fclose(fp); return NULL; }
    if (fseek(fp, 0, SEEK_SET) != 0) { fclose(fp); return NULL; }
    buf = (char *)malloc((size_t)sz + 1);
    if (buf == NULL) { fclose(fp); return NULL; }
    if (sz > 0 && fread(buf, 1, (size_t)sz, fp) != (size_t)sz)
    {
        free(buf);
        fclose(fp);
        return NULL;
    }
    buf[sz] = '\0';
    fclose(fp);
    if (outLen != NULL) *outLen = (size_t)sz;
    return buf;
}

static bool32 mbWriteAllBytes(const char *path, const char *data, size_t len)
{
    FILE *fp;
    mbEnsureDirs(path);
    fp = fopen(path, "wb");
    if (fp == NULL) return FALSE;
    if (len > 0 && fwrite(data, 1, len, fp) != len)
    {
        fclose(fp);
        return FALSE;
    }
    fclose(fp);
    return TRUE;
}

/* ---- base64 for binary assets (e.g. .bmp preview) ----------------------- */

static const char kB64Chars[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

static char *mbBase64Encode(const unsigned char *src, size_t len, size_t *outLen)
{
    size_t cap = ((len + 2) / 3) * 4 + 1;
    char *out = (char *)malloc(cap);
    size_t i = 0, o = 0;
    if (out == NULL) return NULL;
    while (i < len)
    {
        unsigned int a = src[i++];
        unsigned int b = (i < len) ? src[i++] : 0;
        unsigned int c = (i < len) ? src[i++] : 0;
        unsigned int triple = (a << 16) | (b << 8) | c;
        out[o++] = kB64Chars[(triple >> 18) & 0x3F];
        out[o++] = kB64Chars[(triple >> 12) & 0x3F];
        out[o++] = (i - 1 > len || (len % 3 == 1 && i >= len)) ? '=' : kB64Chars[(triple >> 6) & 0x3F];
        out[o++] = (i > len) ? '=' : kB64Chars[triple & 0x3F];
    }
    /* Fix exact padding */
    if (len % 3 == 1) { out[o - 2] = '='; out[o - 1] = '='; }
    else if (len % 3 == 2) { out[o - 1] = '='; }
    out[o] = '\0';
    if (outLen != NULL) *outLen = o;
    return out;
}

static int mbB64Val(char c)
{
    if (c >= 'A' && c <= 'Z') return c - 'A';
    if (c >= 'a' && c <= 'z') return c - 'a' + 26;
    if (c >= '0' && c <= '9') return c - '0' + 52;
    if (c == '+') return 62;
    if (c == '/') return 63;
    return -1;
}

static unsigned char *mbBase64Decode(const char *src, size_t len, size_t *outLen)
{
    size_t cap = (len / 4) * 3 + 4;
    unsigned char *out = (unsigned char *)malloc(cap);
    size_t i = 0, o = 0;
    if (out == NULL) return NULL;
    while (i < len)
    {
        int vals[4];
        int n = 0;
        int pad = 0;
        while (n < 4 && i < len)
        {
            char c = src[i++];
            if (c == ' ' || c == '\t' || c == '\r' || c == '\n') continue;
            if (c == '=') { vals[n++] = 0; pad++; }
            else
            {
                int v = mbB64Val(c);
                if (v < 0) { free(out); return NULL; }
                vals[n++] = v;
            }
        }
        if (n < 4) break;
        out[o++] = (unsigned char)((vals[0] << 2) | (vals[1] >> 4));
        if (pad < 2) out[o++] = (unsigned char)(((vals[1] & 0x0F) << 4) | (vals[2] >> 2));
        if (pad < 1) out[o++] = (unsigned char)(((vals[2] & 0x03) << 6) | vals[3]);
    }
    if (outLen != NULL) *outLen = o;
    return out;
}

/* ---- case-insensitive asset lookup in source dir ------------------------ */

static bool32 mbResolveAssetInDir(const char *dir, const char *fileName, char *outPath, size_t outMax)
{
    char candidate[MAP_BUNDLE_PATH_MAX];
    FILE *fp;
    if (fileName == NULL || fileName[0] == '\0' || !mbIsSafeLeafName(fileName)) return FALSE;

    if (dir != NULL && dir[0] != '\0')
    {
        snprintf(candidate, sizeof(candidate), "%s/%s", dir, fileName);
        fp = fopen(candidate, "rb");
        if (fp != NULL)
        {
            fclose(fp);
            snprintf(outPath, outMax, "%s", candidate);
            return TRUE;
        }

#ifndef _WIN32
        {
            DIR *d = opendir(dir);
            if (d != NULL)
            {
                struct dirent *ent;
                while ((ent = readdir(d)) != NULL)
                {
                    if (strcasecmp(ent->d_name, fileName) == 0)
                    {
                        snprintf(outPath, outMax, "%s/%s", dir, ent->d_name);
                        closedir(d);
                        return TRUE;
                    }
                }
                closedir(d);
            }
        }
#endif
    }

    if (vfsResolveReadPath(fileName, outPath, outMax))
    {
        return TRUE;
    }
    return FALSE;
}

/* ---- bundle asset list -------------------------------------------------- */

typedef struct
{
    char name[MAP_BUNDLE_NAME_MAX];
    bool32 isBinary;
    char *data;
    size_t len;
} MbAsset;

typedef struct
{
    MbAsset items[MAP_BUNDLE_MAX_FILES];
    sdword count;
} MbAssetList;

static void mbAssetListFree(MbAssetList *list)
{
    sdword i;
    for (i = 0; i < list->count; i++)
    {
        free(list->items[i].data);
    }
    memset(list, 0, sizeof(*list));
}

static bool32 mbAssetListContains(const MbAssetList *list, const char *name)
{
    sdword i;
    for (i = 0; i < list->count; i++)
    {
        if (strcasecmp(list->items[i].name, name) == 0) return TRUE;
    }
    return FALSE;
}

static bool32 mbAssetListAddOwned(MbAssetList *list, const char *name, char *data, size_t len, bool32 isBinary)
{
    if (list->count >= MAP_BUNDLE_MAX_FILES || !mbIsSafeLeafName(name) || data == NULL)
    {
        free(data);
        return FALSE;
    }
    if (mbAssetListContains(list, name))
    {
        free(data);
        return TRUE;
    }
    snprintf(list->items[list->count].name, MAP_BUNDLE_NAME_MAX, "%s", name);
    list->items[list->count].data = data;
    list->items[list->count].len = len;
    list->items[list->count].isBinary = isBinary;
    list->count++;
    return TRUE;
}

static void mbAssetListTryAddFile(MbAssetList *list, const char *srcDir, const char *leafName, bool32 isBinary)
{
    char resolved[MAP_BUNDLE_PATH_MAX];
    char *data;
    size_t len = 0;
    if (!mbIsSafeLeafName(leafName) || mbAssetListContains(list, leafName)) return;
    if (!mbResolveAssetInDir(srcDir, leafName, resolved, sizeof(resolved))) return;
    data = mbReadAllBytes(resolved, &len);
    if (data != NULL)
    {
        mbAssetListAddOwned(list, leafName, data, len, isBinary);
    }
}

/* Scan a .missphere text buffer for Resources lines and collect field 5 (.dist filename). */
static void mbCollectDistsFromMissphere(const char *text, MbAssetList *list, const char *srcDir)
{
    LevelDoc ms;
    sdword i;
    if (text == NULL) return;
    levelDocInit(&ms);
    if (levelDocLoadFromText(&ms, text, strlen(text)))
    {
        for (i = 0; i < ms.count; i++)
        {
            const LevelEntry *e = levelDocGetEntry(&ms, i);
            if (e != NULL && e->kind == LD_RESOURCES)
            {
                LevelResourceInfo ri;
                if (levelDocGetResource(&ms, i, &ri) && ri.distFile[0] != '\0')
                {
                    if (strncasecmp(ri.distFile, "render:", 7) != 0)
                    {
                        mbAssetListTryAddFile(list, srcDir, ri.distFile, FALSE);
                    }
                }
            }
        }
    }
    levelDocFree(&ms);
}

static void mbExtractTitleFromDoc(const LevelDoc *doc, const char *fallback, char *out, size_t outMax)
{
    sdword i;
    if (out == NULL || outMax == 0) return;
    out[0] = '\0';
    if (doc != NULL)
    {
        for (i = 0; i < doc->count; i++)
        {
            const LevelEntry *e = levelDocGetEntry(doc, i);
            if (e != NULL && e->kind == LD_RAW && e->raw != NULL && e->raw[0] == '[')
            {
                const char *end = strrchr(e->raw, ']');
                if (end != NULL && end > e->raw + 1)
                {
                    size_t len = (size_t)(end - (e->raw + 1));
                    if (len >= outMax) len = outMax - 1;
                    memcpy(out, e->raw + 1, len);
                    out[len] = '\0';
                    return;
                }
            }
        }
    }
    if (fallback != NULL)
    {
        snprintf(out, outMax, "%s", fallback);
    }
}

/* ---- public API --------------------------------------------------------- */

bool32 mapBundleIsBundleFile(const char *path)
{
    FILE *fp;
    char line[64];
    if (path == NULL || path[0] == '\0') return FALSE;
    fp = fopen(path, "rb");
    if (fp == NULL) return FALSE;
    if (fgets(line, sizeof(line), fp) == NULL)
    {
        fclose(fp);
        return FALSE;
    }
    fclose(fp);
    mbTrimLine(line);
    return strcmp(line, MAP_BUNDLE_MAGIC) == 0;
}

static bool32 mbExportBundleFromLevelDoc(const LevelDoc *doc,
                                        const char *sourceLevelPath,
                                        const char *destBundlePath,
                                        const char *mapNameOverride)
{
    char srcDir[MAP_BUNDLE_PATH_MAX];
    char srcBase[MAP_BUNDLE_NAME_MAX];
    char mapName[MAP_BUNDLE_NAME_MAX];
    char mainFileName[MAP_BUNDLE_NAME_MAX];
    char title[MAP_BUNDLE_TITLE_MAX];
    char *levelText = NULL;
    size_t levelLen = 0;
    MbAssetList assets;
    sdword maxPlayers;
    sdword i;
    FILE *fp;

    if (doc == NULL || destBundlePath == NULL || destBundlePath[0] == '\0')
    {
        return FALSE;
    }

    memset(&assets, 0, sizeof(assets));
    mbDirname(sourceLevelPath, srcDir, sizeof(srcDir));
    mbBasenameNoExt(sourceLevelPath, srcBase, sizeof(srcBase));
    if (mapNameOverride != NULL && mapNameOverride[0] != '\0')
    {
        snprintf(mapName, sizeof(mapName), "%s", mapNameOverride);
    }
    else
    {
        mbBasenameNoExt(destBundlePath, mapName, sizeof(mapName));
    }
    if (mapName[0] == '\0')
    {
        snprintf(mapName, sizeof(mapName), "%s", (srcBase[0] != '\0') ? srcBase : "custom_map2");
    }
    snprintf(mainFileName, sizeof(mainFileName), "%s.level", mapName);
    maxPlayers = mbDetectMaxPlayers(mapName);
    mbExtractTitleFromDoc(doc, mapName, title, sizeof(title));

    levelText = levelDocSaveToText(doc, &levelLen);
    if (levelText == NULL)
    {
        return FALSE;
    }
    mbAssetListAddOwned(&assets, mainFileName, levelText, levelLen, FALSE);

    /* Collect all referenced .missphere files */
    for (i = 0; i < doc->count; i++)
    {
        const LevelEntry *e = levelDocGetEntry(doc, i);
        if (e != NULL && e->kind == LD_MISSION_SPHERE)
        {
            char sphereFile[MAP_BUNDLE_NAME_MAX];
            if (levelDocGetField((LevelDoc *)doc, i, 8, sphereFile, sizeof(sphereFile)) && sphereFile[0] != '\0')
            {
                mbAssetListTryAddFile(&assets, srcDir, sphereFile, FALSE);
            }
        }
    }

    /* Collect .dist files referenced inside any included .missphere */
    {
        sdword baseCount = assets.count;
        for (i = 1; i < baseCount; i++)
        {
            if (mbHasSuffixCI(assets.items[i].name, ".missphere"))
            {
                mbCollectDistsFromMissphere(assets.items[i].data, &assets, srcDir);
            }
        }
    }

    /* Also grab any sibling .dist files from source directory (handles indirect/legacy refs) */
#ifndef _WIN32
    if (srcDir[0] != '\0')
    {
        DIR *d = opendir(srcDir);
        if (d != NULL)
        {
            struct dirent *ent;
            while ((ent = readdir(d)) != NULL)
            {
                if (mbHasSuffixCI(ent->d_name, ".dist"))
                {
                    mbAssetListTryAddFile(&assets, srcDir, ent->d_name, FALSE);
                }
            }
            closedir(d);
        }
    }
#endif

    /* Optional preview bitmap (.bmp) matching source or map name */
    if (srcBase[0] != '\0')
    {
        char bmpName[MAP_BUNDLE_NAME_MAX + 8];
        char resolvedBmp[MAP_BUNDLE_PATH_MAX];
        snprintf(bmpName, sizeof(bmpName), "%s.bmp", srcBase);
        if (mbResolveAssetInDir(srcDir, bmpName, resolvedBmp, sizeof(resolvedBmp)))
        {
            size_t blen = 0;
            char *bdata = mbReadAllBytes(resolvedBmp, &blen);
            if (bdata != NULL)
            {
                char outBmpName[MAP_BUNDLE_NAME_MAX + 8];
                snprintf(outBmpName, sizeof(outBmpName), "%s.bmp", mapName);
                mbAssetListAddOwned(&assets, outBmpName, bdata, blen, TRUE);
            }
        }
    }

    mbEnsureDirs(destBundlePath);
    fp = fopen(destBundlePath, "wb");
    if (fp == NULL)
    {
        mbAssetListFree(&assets);
        return FALSE;
    }

    fprintf(fp, "%s\n", MAP_BUNDLE_MAGIC);
    fprintf(fp, "NAME %s\n", mapName);
    fprintf(fp, "TITLE %s\n", title);
    fprintf(fp, "MAXPLAYERS %d\n", (int)maxPlayers);
    fprintf(fp, "MAIN %s\n\n", mainFileName);

    for (i = 0; i < assets.count; i++)
    {
        const MbAsset *a = &assets.items[i];
        if (a->isBinary)
        {
            size_t encLen = 0;
            char *enc = mbBase64Encode((const unsigned char *)a->data, a->len, &encLen);
            if (enc == NULL) continue;
            fprintf(fp, "<<<FILE %s base64 %lu>>>\n", a->name, (unsigned long)encLen);
            if (encLen > 0) fwrite(enc, 1, encLen, fp);
            fprintf(fp, "\n<<<END>>>\n\n");
            free(enc);
        }
        else
        {
            fprintf(fp, "<<<FILE %s text %lu>>>\n", a->name, (unsigned long)a->len);
            if (a->len > 0) fwrite(a->data, 1, a->len, fp);
            fprintf(fp, "\n<<<END>>>\n\n");
        }
    }

    fclose(fp);
    mbAssetListFree(&assets);
    return TRUE;
}

bool32 mapBundleExportFromLevelDoc(const LevelDoc *doc,
                                   const char *sourceLevelPath,
                                   const char *destBundlePath)
{
    return mbExportBundleFromLevelDoc(doc, sourceLevelPath, destBundlePath, NULL);
}

bool32 mapBundleReadInfo(const char *bundlePath,
                         char *outMapName, size_t outMapNameMax,
                         char *outTitle, size_t outTitleMax,
                         sdword *outMaxPlayers)
{
    FILE *fp;
    char line[512];
    char name[MAP_BUNDLE_NAME_MAX] = "";
    char title[MAP_BUNDLE_TITLE_MAX] = "";
    sdword maxPlayers = 2;

    if (bundlePath == NULL || bundlePath[0] == '\0') return FALSE;
    fp = fopen(bundlePath, "rb");
    if (fp == NULL) return FALSE;

    if (fgets(line, sizeof(line), fp) == NULL) { fclose(fp); return FALSE; }
    mbTrimLine(line);
    if (strcmp(line, MAP_BUNDLE_MAGIC) != 0)
    {
        fclose(fp);
        return FALSE;
    }

    while (fgets(line, sizeof(line), fp) != NULL)
    {
        mbTrimLine(line);
        if (line[0] == '\0' || strncmp(line, "<<<FILE ", 8) == 0) break;
        if (strncmp(line, "NAME ", 5) == 0) snprintf(name, sizeof(name), "%s", line + 5);
        else if (strncmp(line, "TITLE ", 6) == 0) snprintf(title, sizeof(title), "%s", line + 6);
        else if (strncmp(line, "MAXPLAYERS ", 11) == 0) maxPlayers = atoi(line + 11);
    }
    fclose(fp);

    if (name[0] == '\0') return FALSE;
    if (title[0] == '\0') snprintf(title, sizeof(title), "%s", name);
    if (outMapName != NULL && outMapNameMax > 0) snprintf(outMapName, outMapNameMax, "%s", name);
    if (outTitle != NULL && outTitleMax > 0) snprintf(outTitle, outTitleMax, "%s", title);
    if (outMaxPlayers != NULL) *outMaxPlayers = maxPlayers;
    return TRUE;
}

static bool32 mbImportPlainLevel(const char *levelPath,
                                const char *multiPlayerRootDir,
                                char *outMapName, size_t outMapNameMax,
                                char *outTitle, size_t outTitleMax,
                                sdword *outMaxPlayers)
{
    LevelDoc doc;
    char tmpBundle[MAP_BUNDLE_PATH_MAX];
    char mapName[MAP_BUNDLE_NAME_MAX];
    bool32 ok;

    mbBasenameNoExt(levelPath, mapName, sizeof(mapName));
    if (!mbIsSafeLeafName(mapName)) return FALSE;

    levelDocInit(&doc);
    if (!levelDocLoadFromFile(&doc, levelPath))
    {
        levelDocFree(&doc);
        return FALSE;
    }

    snprintf(tmpBundle, sizeof(tmpBundle), "%s/%s.hwmap.tmp", multiPlayerRootDir, mapName);
    ok = mbExportBundleFromLevelDoc(&doc, levelPath, tmpBundle, mapName);
    levelDocFree(&doc);
    if (!ok) return FALSE;

    ok = mapBundleImportToDir(tmpBundle, multiPlayerRootDir,
                              outMapName, outMapNameMax,
                              outTitle, outTitleMax,
                              outMaxPlayers);
    remove(tmpBundle);
    return ok;
}

bool32 mapBundleImportToDir(const char *bundlePath,
                            const char *multiPlayerRootDir,
                            char *outMapName, size_t outMapNameMax,
                            char *outTitle, size_t outTitleMax,
                            sdword *outMaxPlayers)
{
    FILE *fp;
    char line[512];
    char mapName[MAP_BUNDLE_NAME_MAX] = "";
    char title[MAP_BUNDLE_TITLE_MAX] = "";
    sdword maxPlayers = 2;
    char targetDir[MAP_BUNDLE_PATH_MAX];
    sdword extracted = 0;

    if (bundlePath == NULL || bundlePath[0] == '\0' ||
        multiPlayerRootDir == NULL || multiPlayerRootDir[0] == '\0')
    {
        return FALSE;
    }

    if (!mapBundleIsBundleFile(bundlePath))
    {
        return mbImportPlainLevel(bundlePath, multiPlayerRootDir,
                                  outMapName, outMapNameMax,
                                  outTitle, outTitleMax,
                                  outMaxPlayers);
    }

    fp = fopen(bundlePath, "rb");
    if (fp == NULL) return FALSE;

    if (fgets(line, sizeof(line), fp) == NULL) { fclose(fp); return FALSE; }
    mbTrimLine(line);
    if (strcmp(line, MAP_BUNDLE_MAGIC) != 0)
    {
        fclose(fp);
        return FALSE;
    }

    while (fgets(line, sizeof(line), fp) != NULL)
    {
        mbTrimLine(line);
        if (strncmp(line, "NAME ", 5) == 0) snprintf(mapName, sizeof(mapName), "%s", line + 5);
        else if (strncmp(line, "TITLE ", 6) == 0) snprintf(title, sizeof(title), "%s", line + 6);
        else if (strncmp(line, "MAXPLAYERS ", 11) == 0) maxPlayers = atoi(line + 11);
        else if (strncmp(line, "<<<FILE ", 8) == 0) break;
    }

    if (!mbIsSafeLeafName(mapName))
    {
        fclose(fp);
        return FALSE;
    }
    if (title[0] == '\0') snprintf(title, sizeof(title), "%s", mapName);

    snprintf(targetDir, sizeof(targetDir), "%s/%s", multiPlayerRootDir, mapName);
    mbMkdir(targetDir);

    /* Parse all <<<FILE name mode len>>> blocks */
    do
    {
        char fileName[MAP_BUNDLE_NAME_MAX] = "";
        char mode[16] = "";
        unsigned long byteLen = 0;
        char *payload;
        char outFile[MAP_BUNDLE_PATH_MAX];
        char endLine[64];

        mbTrimLine(line);
        if (line[0] == '\0') continue;
        if (strncmp(line, "<<<FILE ", 8) != 0) continue;

        if (sscanf(line + 8, "%127s %15s %lu>>>", fileName, mode, &byteLen) != 3)
        {
            fclose(fp);
            return FALSE;
        }
        if (!mbIsSafeLeafName(fileName))
        {
            fclose(fp);
            return FALSE;
        }

        payload = (char *)malloc(byteLen + 1);
        if (payload == NULL)
        {
            fclose(fp);
            return FALSE;
        }
        if (byteLen > 0 && fread(payload, 1, byteLen, fp) != byteLen)
        {
            free(payload);
            fclose(fp);
            return FALSE;
        }
        payload[byteLen] = '\0';

        /* Consume trailing newline and <<<END>>> line */
        if (fgets(endLine, sizeof(endLine), fp) != NULL)
        {
            mbTrimLine(endLine);
            if (strcmp(endLine, "<<<END>>>") != 0 && fgets(endLine, sizeof(endLine), fp) != NULL)
            {
                mbTrimLine(endLine);
            }
        }

        snprintf(outFile, sizeof(outFile), "%s/%s", targetDir, fileName);
        if (strcmp(mode, "base64") == 0)
        {
            size_t decLen = 0;
            unsigned char *dec = mbBase64Decode(payload, byteLen, &decLen);
            free(payload);
            if (dec == NULL || !mbWriteAllBytes(outFile, (const char *)dec, decLen))
            {
                free(dec);
                fclose(fp);
                return FALSE;
            }
            free(dec);
        }
        else
        {
            bool32 ok = mbWriteAllBytes(outFile, payload, byteLen);
            free(payload);
            if (!ok)
            {
                fclose(fp);
                return FALSE;
            }
        }
        extracted++;
    } while (fgets(line, sizeof(line), fp) != NULL);

    fclose(fp);
    if (extracted == 0) return FALSE;

    if (outMapName != NULL && outMapNameMax > 0) snprintf(outMapName, outMapNameMax, "%s", mapName);
    if (outTitle != NULL && outTitleMax > 0) snprintf(outTitle, outTitleMax, "%s", title);
    if (outMaxPlayers != NULL) *outMaxPlayers = maxPlayers;
    return TRUE;
}
