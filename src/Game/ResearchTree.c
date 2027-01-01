#include "ResearchTree.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#define rt_strcasecmp _stricmp
#else
#include <strings.h>
#define rt_strcasecmp strcasecmp
#endif

#include "Faction.h"
#include "ModManager.h"

static ResearchTreeDef g_activeTree;
static bool32 g_activeInit = FALSE;

static const char *kLegacyTechNames[NumTechnologies] = {
    "NewAlloys",
    "MassDrive1Kt",
    "CoolingSystems",
    "CloakDefenseFighter",
    "TargetingSystems",
    "PlasmaWeapons",
    "Chassis1",
    "MassDrive10Kt",
    "MediumGuns",
    "MineLayerTech",
    "Chassis2",
    "AdvancedCoolingSystems",
    "MassDrive100Kt",
    "FireControl",
    "SupportRefuelTech",
    "AdvanceTacticalSupport",
    "IonWeapons",
    "DDDFDFGFTech",
    "Chassis3",
    "MassDrive1Mt",
    "AdvancedFireControl",
    "MissileWeapons",
    "ConstructionTech",
    "HeavyGuns",
    "ProximityDetector",
    "SensorsArrayTech",
    "GravityWellGeneratorTech",
    "CloakGeneratorTech",
    "RepairTech",
    "SalvageTech"
};

static sdword rtFindLegacyTechId(const char *name)
{
    sdword i;
    if (name == NULL || name[0] == '\0')
    {
        return -1;
    }
    for (i = 0; i < (sdword)NumTechnologies; i++)
    {
        if (rt_strcasecmp(kLegacyTechNames[i], name) == 0)
        {
            return i;
        }
    }
    return -1;
}

static char *rtTrim(char *s)
{
    size_t len;
    while (*s == ' ' || *s == '\t' || *s == '\r' || *s == '\n') s++;
    len = strlen(s);
    while (len > 0 && (s[len - 1] == ' ' || s[len - 1] == '\t' || s[len - 1] == '\r' || s[len - 1] == '\n'))
    {
        s[--len] = '\0';
    }
    return s;
}

static void rtUnquote(char *s)
{
    size_t len = strlen(s);
    if (len >= 2 && ((s[0] == '"' && s[len - 1] == '"') || (s[0] == '\'' && s[len - 1] == '\'')))
    {
        memmove(s, s + 1, len - 2);
        s[len - 2] = '\0';
    }
}

static void rtParseStringArray(const char *val, char out[][RT_NAME_MAX], sdword *outCount, sdword maxItems)
{
    const char *p = val;
    *outCount = 0;
    if (val == NULL) return;
    while (*p != '\0' && *p != '[') p++;
    if (*p == '[') p++;
    while (*p != '\0' && *p != ']' && *outCount < maxItems)
    {
        char tok[RT_NAME_MAX];
        size_t len = 0;
        while (*p == ' ' || *p == '\t' || *p == ',' || *p == '\r' || *p == '\n') p++;
        if (*p == ']' || *p == '\0') break;
        if (*p == '"' || *p == '\'')
        {
            char quote = *p++;
            while (*p != '\0' && *p != quote)
            {
                if (len + 1 < sizeof(tok)) tok[len++] = *p;
                p++;
            }
            if (*p == quote) p++;
        }
        else
        {
            while (*p != '\0' && *p != ',' && *p != ']' && *p != ' ' && *p != '\t')
            {
                if (len + 1 < sizeof(tok)) tok[len++] = *p;
                p++;
            }
        }
        tok[len] = '\0';
        if (len > 0)
        {
            snprintf(out[*outCount], RT_NAME_MAX, "%s", tok);
            (*outCount)++;
        }
    }
}

void researchTreeInit(ResearchTreeDef *tree)
{
    if (tree != NULL)
    {
        memset(tree, 0, sizeof(*tree));
    }
}

void researchTreeClear(ResearchTreeDef *tree)
{
    researchTreeInit(tree);
}

sdword researchTreeFindEntry(const ResearchTreeDef *tree, const char *id, const char *faction)
{
    sdword i;
    if (tree == NULL || id == NULL || id[0] == '\0')
    {
        return -1;
    }
    for (i = 0; i < tree->count; i++)
    {
        if (rt_strcasecmp(tree->entries[i].id, id) == 0 &&
            (faction == NULL || rt_strcasecmp(tree->entries[i].faction, faction) == 0))
        {
            return i;
        }
    }
    return -1;
}

const ResearchTreeEntry *researchTreeGetEntry(const ResearchTreeDef *tree, sdword index)
{
    if (tree == NULL || index < 0 || index >= tree->count)
    {
        return NULL;
    }
    return &tree->entries[index];
}

ResearchTreeEntry *researchTreeAddOrGet(ResearchTreeDef *tree, const char *id, const char *faction)
{
    const char *useFac = (faction && faction[0]) ? faction : "all";
    sdword idx;
    ResearchTreeEntry *e;
    if (tree == NULL || id == NULL || id[0] == '\0')
    {
        return NULL;
    }
    idx = researchTreeFindEntry(tree, id, useFac);
    if (idx >= 0)
    {
        return &tree->entries[idx];
    }
    if (tree->count >= RT_MAX_TECHS)
    {
        return NULL;
    }
    e = &tree->entries[tree->count++];
    memset(e, 0, sizeof(*e));
    snprintf(e->id, sizeof(e->id), "%s", id);
    snprintf(e->faction, sizeof(e->faction), "%s", useFac);
    e->time_sec = -1;
    e->mode = RT_MODE_BOTH;
    return e;
}

bool32 researchTreeLoadFromText(ResearchTreeDef *tree, const char *tomlText)
{
    const char *p = tomlText;
    ResearchTreeEntry *cur = NULL;
    char line[512];

    if (tree == NULL || tomlText == NULL)
    {
        return FALSE;
    }

    while (*p != '\0')
    {
        size_t len = 0;
        char *t, *eq, *k, *v;

        while (*p != '\0' && *p != '\n' && *p != '\r')
        {
            if (len + 1 < sizeof(line)) line[len++] = *p;
            p++;
        }
        line[len] = '\0';
        if (*p == '\r' && p[1] == '\n') p += 2;
        else if (*p == '\r' || *p == '\n') p++;

        t = rtTrim(line);
        if (t[0] == '\0' || t[0] == '#')
        {
            continue;
        }
        if (strcmp(t, "[[tech]]") == 0)
        {
            if (tree->count >= RT_MAX_TECHS)
            {
                cur = NULL;
                continue;
            }
            cur = &tree->entries[tree->count++];
            memset(cur, 0, sizeof(*cur));
            snprintf(cur->faction, sizeof(cur->faction), "all");
            cur->time_sec = -1;
            cur->mode = RT_MODE_BOTH;
            continue;
        }
        if (cur == NULL)
        {
            continue;
        }
        eq = strchr(t, '=');
        if (eq == NULL)
        {
            continue;
        }
        *eq = '\0';
        k = rtTrim(t);
        v = rtTrim(eq + 1);

        if (rt_strcasecmp(k, "id") == 0)
        {
            rtUnquote(v);
            snprintf(cur->id, sizeof(cur->id), "%s", v);
            if (cur->id[0] != '\0')
            {
                techRegistryRegister(cur->id, cur->display_name[0] ? cur->display_name : cur->id);
            }
        }
        else if (rt_strcasecmp(k, "display_name") == 0)
        {
            rtUnquote(v);
            snprintf(cur->display_name, sizeof(cur->display_name), "%s", v);
        }
        else if (rt_strcasecmp(k, "faction") == 0)
        {
            rtUnquote(v);
            snprintf(cur->faction, sizeof(cur->faction), "%s", v);
        }
        else if (rt_strcasecmp(k, "mode") == 0)
        {
            rtUnquote(v);
            if (rt_strcasecmp(v, "sp") == 0) cur->mode = RT_MODE_SP;
            else if (rt_strcasecmp(v, "mp") == 0) cur->mode = RT_MODE_MP;
            else cur->mode = RT_MODE_BOTH;
        }
        else if (rt_strcasecmp(k, "time_sec") == 0)
        {
            cur->time_sec = (sdword)strtol(v, NULL, 10);
        }
        else if (rt_strcasecmp(k, "icon") == 0)
        {
            rtUnquote(v);
            snprintf(cur->icon, sizeof(cur->icon), "%s", v);
        }
        else if (rt_strcasecmp(k, "disabled") == 0)
        {
            cur->disabled = (rt_strcasecmp(v, "true") == 0 || strcmp(v, "1") == 0) ? TRUE : FALSE;
        }
        else if (rt_strcasecmp(k, "requires") == 0)
        {
            rtParseStringArray(v, cur->requires, &cur->num_requires, RT_MAX_LIST_ITEMS);
        }
        else if (rt_strcasecmp(k, "unlocks_ships") == 0)
        {
            rtParseStringArray(v, cur->unlocks_ships, &cur->num_unlocks_ships, RT_MAX_LIST_ITEMS);
        }
    }
    return TRUE;
}

bool32 researchTreeLoadFromFile(ResearchTreeDef *tree, const char *filePath)
{
    FILE *fp;
    long sz;
    char *buf;
    size_t got;
    bool32 ok;

    if (tree == NULL || filePath == NULL || filePath[0] == '\0')
    {
        return FALSE;
    }
    fp = fopen(filePath, "rb");
    if (fp == NULL)
    {
        return FALSE;
    }
    fseek(fp, 0, SEEK_END);
    sz = ftell(fp);
    fseek(fp, 0, SEEK_SET);
    if (sz < 0)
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
    got = fread(buf, 1, (size_t)sz, fp);
    fclose(fp);
    buf[got] = '\0';
    ok = researchTreeLoadFromText(tree, buf);
    free(buf);
    return ok;
}

static size_t rtAppend(char *out, size_t maxLen, size_t used, const char *s)
{
    size_t n = strlen(s);
    if (used + n >= maxLen)
    {
        if (maxLen > used)
        {
            size_t take = maxLen - used - 1;
            memcpy(out + used, s, take);
            out[maxLen - 1] = '\0';
            return maxLen - 1;
        }
        return used;
    }
    memcpy(out + used, s, n + 1);
    return used + n;
}

size_t researchTreeSerializeToText(const ResearchTreeDef *tree, char *outBuf, size_t maxLen)
{
    sdword i, j;
    size_t used = 0;
    char line[512];

    if (tree == NULL || outBuf == NULL || maxLen == 0)
    {
        return 0;
    }
    outBuf[0] = '\0';
    used = rtAppend(outBuf, maxLen, used, "# Data-driven research tree overrides\n");

    for (i = 0; i < tree->count; i++)
    {
        const ResearchTreeEntry *e = &tree->entries[i];
        const char *modeStr = (e->mode == RT_MODE_SP) ? "sp" : ((e->mode == RT_MODE_MP) ? "mp" : "both");
        used = rtAppend(outBuf, maxLen, used, "\n[[tech]]\n");
        snprintf(line, sizeof(line), "id = \"%s\"\n", e->id);
        used = rtAppend(outBuf, maxLen, used, line);
        if (e->display_name[0])
        {
            snprintf(line, sizeof(line), "display_name = \"%s\"\n", e->display_name);
            used = rtAppend(outBuf, maxLen, used, line);
        }
        snprintf(line, sizeof(line), "faction = \"%s\"\nmode = \"%s\"\n", e->faction, modeStr);
        used = rtAppend(outBuf, maxLen, used, line);
        if (e->time_sec >= 0)
        {
            snprintf(line, sizeof(line), "time_sec = %d\n", (int)e->time_sec);
            used = rtAppend(outBuf, maxLen, used, line);
        }
        if (e->icon[0])
        {
            snprintf(line, sizeof(line), "icon = \"%s\"\n", e->icon);
            used = rtAppend(outBuf, maxLen, used, line);
        }
        if (e->disabled)
        {
            used = rtAppend(outBuf, maxLen, used, "disabled = true\n");
        }
        if (e->num_requires > 0)
        {
            used = rtAppend(outBuf, maxLen, used, "requires = [");
            for (j = 0; j < e->num_requires; j++)
            {
                snprintf(line, sizeof(line), "%s\"%s\"", (j > 0) ? ", " : "", e->requires[j]);
                used = rtAppend(outBuf, maxLen, used, line);
            }
            used = rtAppend(outBuf, maxLen, used, "]\n");
        }
        if (e->num_unlocks_ships > 0)
        {
            used = rtAppend(outBuf, maxLen, used, "unlocks_ships = [");
            for (j = 0; j < e->num_unlocks_ships; j++)
            {
                snprintf(line, sizeof(line), "%s\"%s\"", (j > 0) ? ", " : "", e->unlocks_ships[j]);
                used = rtAppend(outBuf, maxLen, used, line);
            }
            used = rtAppend(outBuf, maxLen, used, "]\n");
        }
    }
    return used;
}

bool32 researchTreeSaveToFile(const ResearchTreeDef *tree, const char *filePath)
{
    size_t cap = 65536;
    char *buf;
    size_t len;
    FILE *fp;
    if (tree == NULL || filePath == NULL || filePath[0] == '\0') return FALSE;
    buf = (char *)malloc(cap);
    if (buf == NULL) return FALSE;
    len = researchTreeSerializeToText(tree, buf, cap);
    fp = fopen(filePath, "wb");
    if (fp == NULL) { free(buf); return FALSE; }
    fwrite(buf, 1, len, fp);
    fclose(fp);
    free(buf);
    return TRUE;
}

ResearchTreeDef *researchTreeGetActive(void)
{
    if (!g_activeInit)
    {
        researchTreeInit(&g_activeTree);
        g_activeInit = TRUE;
    }
    return &g_activeTree;
}

sdword researchTreeDiscoverFromActiveMods(void)
{
    ResearchTreeDef *tree = researchTreeGetActive();
    char resolved[512];
    researchTreeClear(tree);
    if (vfsResolveReadPath("research_tree.toml", resolved, sizeof(resolved)))
    {
        researchTreeLoadFromFile(tree, resolved);
    }
    if (vfsResolveReadPath("research/research_tree.toml", resolved, sizeof(resolved)))
    {
        researchTreeLoadFromFile(tree, resolved);
    }
    return tree->count;
}

static bool32 rtFactionMatches(const char *entryFaction, ShipRace race)
{
    if (entryFaction == NULL || entryFaction[0] == '\0' || rt_strcasecmp(entryFaction, "all") == 0)
    {
        return TRUE;
    }
    if (race == R1 && (rt_strcasecmp(entryFaction, "r1") == 0 || rt_strcasecmp(entryFaction, "kushan") == 0))
    {
        return TRUE;
    }
    if (race == R2 && (rt_strcasecmp(entryFaction, "r2") == 0 || rt_strcasecmp(entryFaction, "taiidan") == 0))
    {
        return TRUE;
    }
    {
        const FactionDef *fd = factionGetById(race);
        if (fd != NULL && (rt_strcasecmp(entryFaction, fd->slug) == 0 || rt_strcasecmp(entryFaction, fd->internal_name) == 0))
        {
            return TRUE;
        }
    }
    return FALSE;
}

void researchTreeApplyToTechStatics(const ResearchTreeDef *tree,
                                    ShipRace race,
                                    bool32 isSinglePlayer,
                                    TechStatics *techstat)
{
    sdword i, j;
    if (tree == NULL || techstat == NULL)
    {
        return;
    }
    for (i = 0; i < tree->count; i++)
    {
        const ResearchTreeEntry *e = &tree->entries[i];
        sdword techId;
        if (e->mode == RT_MODE_SP && !isSinglePlayer) continue;
        if (e->mode == RT_MODE_MP && isSinglePlayer) continue;
        if (!rtFactionMatches(e->faction, race)) continue;

        techId = rtFindLegacyTechId(e->id);
        if (techId < 0 || techId >= (sdword)NumTechnologies)
        {
            continue;
        }
        if (e->time_sec >= 0)
        {
            techstat->TimeToComplete[techId] = e->time_sec;
        }
        if (e->disabled)
        {
            techstat->TechNeededToResearch[techId] = RM_Disabled;
            continue;
        }
        if (e->num_requires > 0)
        {
            udword reqMask = 0;
            for (j = 0; j < e->num_requires; j++)
            {
                sdword reqId = rtFindLegacyTechId(e->requires[j]);
                if (reqId >= 0 && reqId < (sdword)NumTechnologies)
                {
                    reqMask |= TechToBit(reqId);
                }
            }
            techstat->TechNeededToResearch[techId] = reqMask;
        }
        for (j = 0; j < e->num_unlocks_ships; j++)
        {
            ShipType st = StrToShipType((char *)e->unlocks_ships[j]);
            if (st >= 0 && st < STD_LAST_SHIP)
            {
                techstat->TechNeededToBuildShip[st] |= TechToBit(techId);
            }
        }
    }
}
