#include "Campaign.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "File.h"
#include "Memory.h"
#include "ModManager.h"

static bool32 g_campaignInitialized = FALSE;
static sdword g_numCampaigns = 0;
static CampaignDef g_campaigns[MAX_CAMPAIGNS];
static sdword g_activeCampaignIdx = 0;
static sdword g_currentMissionIdx = 0;

static void campaignCopyStr(char *dst, size_t maxLen, const char *src)
{
    size_t n;
    if (maxLen == 0)
    {
        return;
    }
    if (src == NULL)
    {
        dst[0] = '\0';
        return;
    }
    n = strlen(src);
    if (n >= maxLen)
    {
        n = maxLen - 1;
    }
    memcpy(dst, src, n);
    dst[n] = '\0';
}

static void campaignMissionInitDefaults(CampaignMissionDef *m)
{
    memset(m, 0, sizeof(*m));
    m->legacy_enum = MISSION_ENUM_NOT_INITIALISED;
    m->music_track = -1;
    m->render_stars = TRUE;
    m->sphere_radius_override = 0.0f;
}

static void campaignSeedClassicHomeworld(void)
{
    static const char *s_classicTitles[16] = {
        "Kharak System",
        "Outskirts of Kharak System",
        "Return to Kharak",
        "Great Wastelands (Traders)",
        "Great Wastelands (Revenge)",
        "Diamond Shoals",
        "The Gardens of Kadesh",
        "The Cathedral of Kadesh",
        "Sea of Lost Souls",
        "Super Nova Station",
        "Tenhauser Gate",
        "Galactic Core",
        "The Karos Graveyard",
        "Bridge of Sighs",
        "Chapel Perilous",
        "Hiigara"
    };
    CampaignDef *classic = &g_campaigns[0];
    sdword i;

    memset(classic, 0, sizeof(*classic));
    classic->active = TRUE;
    campaignCopyStr(classic->id, sizeof(classic->id), "homeworld_classic");
    campaignCopyStr(classic->name, sizeof(classic->name), "Homeworld");
    campaignCopyStr(classic->description, sizeof(classic->description), "Original 16-mission exile journey to Hiigara.");
    campaignCopyStr(classic->author, sizeof(classic->author), "Relic Entertainment");
    campaignCopyStr(classic->version, sizeof(classic->version), "1.0");
    classic->num_allowed_factions = 2;
    classic->allowed_factions[0] = R1;
    classic->allowed_factions[1] = R2;
    classic->starting_rus = 200;
    classic->carryover_fleet = TRUE;
    campaignCopyStr(classic->entry_mission, sizeof(classic->entry_mission), "mission01");
    classic->num_missions = 16;

    for (i = 0; i < 16; i++)
    {
        CampaignMissionDef *m = &classic->missions[i];
        campaignMissionInitDefaults(m);
        snprintf(m->id, sizeof(m->id), "mission%02d", i + 1);
        campaignCopyStr(m->title, sizeof(m->title), s_classicTitles[i]);
        snprintf(m->directory, sizeof(m->directory), "SinglePlayer/Mission%02d/", i + 1);
        snprintf(m->level_file, sizeof(m->level_file), "Mission%02d.mission", i + 1);
        m->legacy_enum = (MissionEnum)(MISSION_1_KHARAK_SYSTEM + i);
        if (i < 15)
        {
            snprintf(m->next_mission, sizeof(m->next_mission), "mission%02d", i + 2);
        }
        if ((i + 1) == 13)
        {
            m->render_stars = FALSE;
        }
        if ((i + 1) == 14)
        {
            m->sphere_radius_override = 50000.0f;
        }
    }

    g_numCampaigns = 1;
    g_activeCampaignIdx = 0;
    g_currentMissionIdx = 0;
}

void campaignSystemReset(void)
{
    factionSystemInit();
    memset(g_campaigns, 0, sizeof(g_campaigns));
    g_campaignInitialized = TRUE;
    campaignSeedClassicHomeworld();
}

void campaignSystemInit(void)
{
    if (!g_campaignInitialized)
    {
        campaignSystemReset();
    }
}

sdword campaignGetCount(void)
{
    campaignSystemInit();
    return g_numCampaigns;
}

const CampaignDef *campaignGetByIndex(sdword index)
{
    campaignSystemInit();
    if (index < 0 || index >= g_numCampaigns || !g_campaigns[index].active)
    {
        return NULL;
    }
    return &g_campaigns[index];
}

CampaignDef *campaignGetMutableByIndex(sdword index)
{
    campaignSystemInit();
    if (index < 0 || index >= g_numCampaigns || !g_campaigns[index].active)
    {
        return NULL;
    }
    return &g_campaigns[index];
}

const CampaignDef *campaignFindById(const char *id)
{
    sdword i;
    campaignSystemInit();
    if (id == NULL || id[0] == '\0')
    {
        return NULL;
    }
    for (i = 0; i < g_numCampaigns; i++)
    {
        if (g_campaigns[i].active && strcasecmp(g_campaigns[i].id, id) == 0)
        {
            return &g_campaigns[i];
        }
    }
    return NULL;
}

CampaignDef *campaignFindMutableById(const char *id)
{
    sdword i;
    campaignSystemInit();
    if (id == NULL || id[0] == '\0')
    {
        return NULL;
    }
    for (i = 0; i < g_numCampaigns; i++)
    {
        if (g_campaigns[i].active && strcasecmp(g_campaigns[i].id, id) == 0)
        {
            return &g_campaigns[i];
        }
    }
    return NULL;
}

static void campaignParseBranchesInline(CampaignMissionDef *m, const char *raw)
{
    /* Supports inline table or array syntax:
       branches = ["rescue:m03_saved", "abandon:m03_lost"]
       or branches = { rescue = "m03_saved", abandon = "m03_lost" } */
    char items[CAMPAIGN_MAX_BRANCHES][128];
    sdword count, i;
    const char *lbrace = strchr(raw, '{');
    const char *rbrace = strrchr(raw, '}');

    m->num_branches = 0;
    if (lbrace != NULL && rbrace != NULL && rbrace > lbrace)
    {
        char buf[512];
        size_t len = (size_t)(rbrace - lbrace - 1);
        char *tok;
        char *savePtr = NULL;
        if (len >= sizeof(buf))
        {
            len = sizeof(buf) - 1;
        }
        memcpy(buf, lbrace + 1, len);
        buf[len] = '\0';

        tok = strtok_r(buf, ",", &savePtr);
        while (tok != NULL && m->num_branches < CAMPAIGN_MAX_BRANCHES)
        {
            char k[64];
            char v[64];
            if (hwTomlParseKeyValue(tok, k, sizeof(k), v, sizeof(v)))
            {
                hwTomlUnquoteString(k, m->branches[m->num_branches].trigger_name, sizeof(m->branches[0].trigger_name));
                hwTomlUnquoteString(v, m->branches[m->num_branches].target_mission_id, sizeof(m->branches[0].target_mission_id));
                if (m->branches[m->num_branches].trigger_name[0] != '\0' &&
                    m->branches[m->num_branches].target_mission_id[0] != '\0')
                {
                    m->num_branches++;
                }
            }
            tok = strtok_r(NULL, ",", &savePtr);
        }
        return;
    }

    count = hwTomlParseStringArray(raw, &items[0][0], sizeof(items[0]), CAMPAIGN_MAX_BRANCHES);
    for (i = 0; i < count && m->num_branches < CAMPAIGN_MAX_BRANCHES; i++)
    {
        char *sep = strchr(items[i], ':');
        if (sep == NULL)
        {
            sep = strchr(items[i], '=');
        }
        if (sep != NULL)
        {
            *sep = '\0';
            campaignCopyStr(m->branches[m->num_branches].trigger_name,
                            sizeof(m->branches[0].trigger_name),
                            hwTomlTrim(items[i]));
            campaignCopyStr(m->branches[m->num_branches].target_mission_id,
                            sizeof(m->branches[0].target_mission_id),
                            hwTomlTrim(sep + 1));
            if (m->branches[m->num_branches].trigger_name[0] != '\0' &&
                m->branches[m->num_branches].target_mission_id[0] != '\0')
            {
                m->num_branches++;
            }
        }
    }
}

bool32 campaignRegisterFromText(const char *tomlText)
{
    CampaignDef parsed;
    const char *p;
    char line[1024];
    char section[128];
    bool32 isArray = FALSE;
    CampaignMissionDef *curMission = NULL;
    CampaignDef *slot = NULL;
    sdword i;

    campaignSystemInit();
    if (tomlText == NULL)
    {
        return FALSE;
    }

    memset(&parsed, 0, sizeof(parsed));
    parsed.active = TRUE;
    campaignCopyStr(parsed.version, sizeof(parsed.version), "1.0");
    parsed.starting_rus = 500;
    parsed.carryover_fleet = TRUE;
    section[0] = '\0';

    p = tomlText;
    while (*p != '\0')
    {
        const char *nl = strchr(p, '\n');
        size_t len = (nl != NULL) ? (size_t)(nl - p) : strlen(p);
        char key[128];
        char val[512];

        if (len >= sizeof(line))
        {
            len = sizeof(line) - 1;
        }
        memcpy(line, p, len);
        line[len] = '\0';
        p = (nl != NULL) ? (nl + 1) : (p + strlen(p));

        if (hwTomlParseSection(line, section, sizeof(section), &isArray))
        {
            if (isArray && (strcasecmp(section, "missions") == 0 || strcasecmp(section, "mission") == 0))
            {
                if (parsed.num_missions < CAMPAIGN_MAX_MISSIONS)
                {
                    curMission = &parsed.missions[parsed.num_missions++];
                    campaignMissionInitDefaults(curMission);
                }
                else
                {
                    curMission = NULL;
                }
            }
            else if (strncasecmp(section, "missions.", 9) == 0 && strcasecmp(section + 9, "branches") == 0)
            {
                /* keep curMission pointing at the last mission so key = "target" adds branches */
            }
            else
            {
                curMission = NULL;
            }
            continue;
        }

        if (!hwTomlParseKeyValue(line, key, sizeof(key), val, sizeof(val)))
        {
            continue;
        }

        if (strncasecmp(section, "missions.", 9) == 0 && strcasecmp(section + 9, "branches") == 0 && curMission != NULL)
        {
            if (curMission->num_branches < CAMPAIGN_MAX_BRANCHES)
            {
                campaignCopyStr(curMission->branches[curMission->num_branches].trigger_name,
                                sizeof(curMission->branches[0].trigger_name),
                                key);
                hwTomlUnquoteString(val,
                                    curMission->branches[curMission->num_branches].target_mission_id,
                                    sizeof(curMission->branches[0].target_mission_id));
                curMission->num_branches++;
            }
            continue;
        }

        if (curMission != NULL)
        {
            if (strcasecmp(key, "id") == 0)
            {
                hwTomlUnquoteString(val, curMission->id, sizeof(curMission->id));
            }
            else if (strcasecmp(key, "title") == 0 || strcasecmp(key, "name") == 0)
            {
                hwTomlUnquoteString(val, curMission->title, sizeof(curMission->title));
            }
            else if (strcasecmp(key, "directory") == 0 || strcasecmp(key, "dir") == 0)
            {
                hwTomlUnquoteString(val, curMission->directory, sizeof(curMission->directory));
            }
            else if (strcasecmp(key, "level") == 0 || strcasecmp(key, "level_file") == 0)
            {
                hwTomlUnquoteString(val, curMission->level_file, sizeof(curMission->level_file));
            }
            else if (strcasecmp(key, "script") == 0 || strcasecmp(key, "script_file") == 0)
            {
                hwTomlUnquoteString(val, curMission->script_file, sizeof(curMission->script_file));
            }
            else if (strcasecmp(key, "music_track") == 0 || strcasecmp(key, "song_number") == 0)
            {
                curMission->music_track = hwTomlParseInt(val, -1);
            }
            else if (strcasecmp(key, "next_mission") == 0 || strcasecmp(key, "next") == 0)
            {
                hwTomlUnquoteString(val, curMission->next_mission, sizeof(curMission->next_mission));
            }
            else if (strcasecmp(key, "branches") == 0)
            {
                campaignParseBranchesInline(curMission, val);
            }
            else if (strcasecmp(key, "intro_nis") == 0)
            {
                hwTomlUnquoteString(val, curMission->intro_nis_base, sizeof(curMission->intro_nis_base));
            }
            else if (strcasecmp(key, "outro_nis") == 0)
            {
                hwTomlUnquoteString(val, curMission->outro_nis_base, sizeof(curMission->outro_nis_base));
            }
            else if (strcasecmp(key, "nis_relative_to_mothership") == 0)
            {
                curMission->nis_relative_to_mothership = hwTomlParseBool(val, FALSE);
            }
            else if (strcasecmp(key, "fleet_strength_base") == 0)
            {
                curMission->fleet_strength_base = hwTomlParseFloat(val, 0.0f);
            }
            else if (strcasecmp(key, "fleet_strength_advanced") == 0)
            {
                curMission->fleet_strength_advanced = hwTomlParseFloat(val, 0.0f);
            }
            else if (strcasecmp(key, "render_stars") == 0)
            {
                curMission->render_stars = hwTomlParseBool(val, TRUE);
            }
            else if (strcasecmp(key, "sphere_radius_override") == 0)
            {
                curMission->sphere_radius_override = hwTomlParseFloat(val, 0.0f);
            }
            else if (strcasecmp(key, "legacy_mission") == 0)
            {
                sdword mnum = hwTomlParseInt(val, 0);
                if (mnum >= 1 && mnum <= 16)
                {
                    curMission->legacy_enum = (MissionEnum)(MISSION_1_KHARAK_SYSTEM + (mnum - 1));
                }
            }
            continue;
        }

        if (section[0] == '\0' || strcasecmp(section, "campaign") == 0)
        {
            if (strcasecmp(key, "id") == 0)
            {
                hwTomlUnquoteString(val, parsed.id, sizeof(parsed.id));
            }
            else if (strcasecmp(key, "name") == 0 || strcasecmp(key, "title") == 0)
            {
                hwTomlUnquoteString(val, parsed.name, sizeof(parsed.name));
            }
            else if (strcasecmp(key, "description") == 0)
            {
                hwTomlUnquoteString(val, parsed.description, sizeof(parsed.description));
            }
            else if (strcasecmp(key, "author") == 0)
            {
                hwTomlUnquoteString(val, parsed.author, sizeof(parsed.author));
            }
            else if (strcasecmp(key, "version") == 0)
            {
                hwTomlUnquoteString(val, parsed.version, sizeof(parsed.version));
            }
            else if (strcasecmp(key, "starting_rus") == 0)
            {
                parsed.starting_rus = hwTomlParseInt(val, 500);
            }
            else if (strcasecmp(key, "carryover_fleet") == 0)
            {
                parsed.carryover_fleet = hwTomlParseBool(val, TRUE);
            }
            else if (strcasecmp(key, "entry_mission") == 0)
            {
                hwTomlUnquoteString(val, parsed.entry_mission, sizeof(parsed.entry_mission));
            }
            else if (strcasecmp(key, "allowed_factions") == 0)
            {
                char facNames[MAX_FACTIONS][64];
                sdword n = hwTomlParseStringArray(val, &facNames[0][0], sizeof(facNames[0]), MAX_FACTIONS);
                sdword fi;
                parsed.num_allowed_factions = 0;
                for (fi = 0; fi < n; fi++)
                {
                    const FactionDef *fd = factionFindBySlugOrName(facNames[fi]);
                    if (fd != NULL)
                    {
                        parsed.allowed_factions[parsed.num_allowed_factions++] = fd->id;
                    }
                }
            }
        }
    }

    if (parsed.id[0] == '\0')
    {
        return FALSE;
    }
    if (parsed.name[0] == '\0')
    {
        campaignCopyStr(parsed.name, sizeof(parsed.name), parsed.id);
    }
    if (parsed.num_allowed_factions == 0)
    {
        parsed.num_allowed_factions = 2;
        parsed.allowed_factions[0] = R1;
        parsed.allowed_factions[1] = R2;
    }
    if (parsed.entry_mission[0] == '\0' && parsed.num_missions > 0)
    {
        campaignCopyStr(parsed.entry_mission, sizeof(parsed.entry_mission), parsed.missions[0].id);
    }

    /* Normalize mission directory / level_file pairs if level_file included a directory prefix */
    for (i = 0; i < parsed.num_missions; i++)
    {
        CampaignMissionDef *m = &parsed.missions[i];
        if (m->directory[0] == '\0' && m->level_file[0] != '\0')
        {
            char *slash = strrchr(m->level_file, '/');
            char *bslash = strrchr(m->level_file, '\\');
            char *sep = (slash != NULL && (bslash == NULL || slash > bslash)) ? slash : bslash;
            if (sep != NULL)
            {
                char fileOnly[128];
                size_t dirLen = (size_t)(sep - m->level_file + 1);
                campaignCopyStr(fileOnly, sizeof(fileOnly), sep + 1);
                if (dirLen >= sizeof(m->directory))
                {
                    dirLen = sizeof(m->directory) - 1;
                }
                memcpy(m->directory, m->level_file, dirLen);
                m->directory[dirLen] = '\0';
                campaignCopyStr(m->level_file, sizeof(m->level_file), fileOnly);
            }
        }
    }

    slot = campaignFindMutableById(parsed.id);
    if (slot == NULL)
    {
        if (g_numCampaigns >= MAX_CAMPAIGNS)
        {
            return FALSE;
        }
        slot = &g_campaigns[g_numCampaigns++];
    }
    *slot = parsed;
    return TRUE;
}

bool32 campaignRegisterFromFile(const char *filePath)
{
    char resolved[MOD_MAX_PATH_LEN];
    const char *diskPath = filePath;
    FILE *fp;
    void *buf = NULL;
    sdword len;
    char *text;
    bool32 ok;

    if (filePath == NULL || filePath[0] == '\0')
    {
        return FALSE;
    }

    if (vfsResolveReadPath(filePath, resolved, sizeof(resolved)))
    {
        diskPath = resolved;
    }
    fp = fopen(diskPath, "rb");
    if (fp != NULL)
    {
        long fsize;
        fseek(fp, 0, SEEK_END);
        fsize = ftell(fp);
        fseek(fp, 0, SEEK_SET);
        if (fsize <= 0)
        {
            fclose(fp);
            return FALSE;
        }
        text = (char *)malloc((size_t)fsize + 1);
        if (text == NULL)
        {
            fclose(fp);
            return FALSE;
        }
        if (fread(text, 1, (size_t)fsize, fp) != (size_t)fsize)
        {
            free(text);
            fclose(fp);
            return FALSE;
        }
        text[fsize] = '\0';
        fclose(fp);
        ok = campaignRegisterFromText(text);
        free(text);
        return ok;
    }

    if (fileExists((char *)filePath, 0))
    {
        len = fileLoadAlloc((char *)filePath, &buf, FF_ReturnNULLOnFail);
    }
    else
    {
        return FALSE;
    }

    if (len <= 0 || buf == NULL)
    {
        return FALSE;
    }
    text = (char *)malloc((size_t)len + 1);
    if (text == NULL)
    {
        memFree(buf);
        return FALSE;
    }
    memcpy(text, buf, (size_t)len);
    text[len] = '\0';
    memFree(buf);

    ok = campaignRegisterFromText(text);
    free(text);
    return ok;
}

sdword campaignDiscoverFromActiveMods(void)
{
    sdword loaded = 0;
    sdword m, c;
    sdword modCount = modGetActiveCount();

    campaignSystemInit();
    for (m = 0; m < modCount; m++)
    {
        const ModManifest *manifest = modGetActive(m);
        if (manifest == NULL)
        {
            continue;
        }
        for (c = 0; c < manifest->num_campaigns; c++)
        {
            char fullPath[MOD_MAX_PATH_LEN * 2];
            snprintf(fullPath, sizeof(fullPath), "%s/%s", manifest->root_dir, manifest->campaigns[c]);
            if (campaignRegisterFromFile(fullPath))
            {
                loaded++;
            }
            else if (campaignRegisterFromFile(manifest->campaigns[c]))
            {
                loaded++;
            }
        }
    }
    return loaded;
}

size_t campaignSerializeToText(const CampaignDef *camp, char *outBuf, size_t maxLen)
{
    size_t pos = 0;
    sdword i, b;
    int n;

    if (camp == NULL || outBuf == NULL || maxLen == 0)
    {
        return 0;
    }
    outBuf[0] = '\0';

    n = snprintf(outBuf + pos, maxLen - pos,
                 "[campaign]\n"
                 "id = \"%s\"\n"
                 "name = \"%s\"\n"
                 "description = \"%s\"\n"
                 "author = \"%s\"\n"
                 "version = \"%s\"\n"
                 "starting_rus = %d\n"
                 "carryover_fleet = %s\n"
                 "entry_mission = \"%s\"\n",
                 camp->id,
                 camp->name,
                 camp->description,
                 camp->author,
                 camp->version,
                 (int)camp->starting_rus,
                 camp->carryover_fleet ? "true" : "false",
                 camp->entry_mission);
    if (n > 0)
    {
        pos += (size_t)n;
    }

    if (camp->num_allowed_factions > 0 && pos < maxLen)
    {
        n = snprintf(outBuf + pos, maxLen - pos, "allowed_factions = [");
        if (n > 0) pos += (size_t)n;
        for (i = 0; i < camp->num_allowed_factions && pos < maxLen; i++)
        {
            const FactionDef *fd = factionGetById(camp->allowed_factions[i]);
            const char *fname = (fd != NULL) ? fd->slug : "kushan";
            n = snprintf(outBuf + pos, maxLen - pos, "%s\"%s\"", (i > 0) ? ", " : "", fname);
            if (n > 0) pos += (size_t)n;
        }
        if (pos < maxLen)
        {
            n = snprintf(outBuf + pos, maxLen - pos, "]\n");
            if (n > 0) pos += (size_t)n;
        }
    }

    for (i = 0; i < camp->num_missions && pos < maxLen; i++)
    {
        const CampaignMissionDef *m = &camp->missions[i];
        n = snprintf(outBuf + pos, maxLen - pos,
                     "\n[[missions]]\n"
                     "id = \"%s\"\n"
                     "title = \"%s\"\n"
                     "directory = \"%s\"\n"
                     "level_file = \"%s\"\n"
                     "script_file = \"%s\"\n"
                     "music_track = %d\n"
                     "next_mission = \"%s\"\n"
                     "intro_nis = \"%s\"\n"
                     "outro_nis = \"%s\"\n"
                     "nis_relative_to_mothership = %s\n"
                     "fleet_strength_base = %.1f\n"
                     "fleet_strength_advanced = %.1f\n"
                     "render_stars = %s\n"
                     "sphere_radius_override = %.1f\n",
                     m->id,
                     m->title,
                     m->directory,
                     m->level_file,
                     m->script_file,
                     (int)m->music_track,
                     m->next_mission,
                     m->intro_nis_base,
                     m->outro_nis_base,
                     m->nis_relative_to_mothership ? "true" : "false",
                     (double)m->fleet_strength_base,
                     (double)m->fleet_strength_advanced,
                     m->render_stars ? "true" : "false",
                     (double)m->sphere_radius_override);
        if (n > 0)
        {
            pos += (size_t)n;
        }
        if (m->num_branches > 0 && pos < maxLen)
        {
            n = snprintf(outBuf + pos, maxLen - pos, "branches = [");
            if (n > 0) pos += (size_t)n;
            for (b = 0; b < m->num_branches && pos < maxLen; b++)
            {
                n = snprintf(outBuf + pos, maxLen - pos, "%s\"%s:%s\"",
                             (b > 0) ? ", " : "",
                             m->branches[b].trigger_name,
                             m->branches[b].target_mission_id);
                if (n > 0) pos += (size_t)n;
            }
            if (pos < maxLen)
            {
                n = snprintf(outBuf + pos, maxLen - pos, "]\n");
                if (n > 0) pos += (size_t)n;
            }
        }
    }

    if (pos >= maxLen)
    {
        pos = maxLen - 1;
        outBuf[pos] = '\0';
    }
    return pos;
}

bool32 campaignSaveToFile(const CampaignDef *camp, const char *filePath)
{
    char *buf;
    size_t maxLen = 65536;
    size_t written;
    FILE *fp;

    if (camp == NULL || filePath == NULL || filePath[0] == '\0')
    {
        return FALSE;
    }
    buf = (char *)malloc(maxLen);
    if (buf == NULL)
    {
        return FALSE;
    }
    written = campaignSerializeToText(camp, buf, maxLen);
    fp = fopen(filePath, "wb");
    if (fp == NULL)
    {
        free(buf);
        return FALSE;
    }
    if (fwrite(buf, 1, written, fp) != written)
    {
        fclose(fp);
        free(buf);
        return FALSE;
    }
    fclose(fp);
    free(buf);
    return TRUE;
}

bool32 campaignSetActive(const char *id)
{
    sdword i;
    campaignSystemInit();
    if (id == NULL)
    {
        return FALSE;
    }
    for (i = 0; i < g_numCampaigns; i++)
    {
        if (g_campaigns[i].active && strcasecmp(g_campaigns[i].id, id) == 0)
        {
            g_activeCampaignIdx = i;
            g_currentMissionIdx = 0;
            if (g_campaigns[i].entry_mission[0] != '\0')
            {
                campaignSetCurrentMissionById(g_campaigns[i].entry_mission);
            }
            return TRUE;
        }
    }
    return FALSE;
}

const CampaignDef *campaignGetActive(void)
{
    campaignSystemInit();
    return &g_campaigns[g_activeCampaignIdx];
}

const CampaignDef *campaignCycleNextActive(void)
{
    campaignSystemInit();
    if (g_numCampaigns <= 0)
    {
        return NULL;
    }
    g_activeCampaignIdx = (g_activeCampaignIdx + 1) % g_numCampaigns;
    g_currentMissionIdx = 0;
    if (g_campaigns[g_activeCampaignIdx].entry_mission[0] != '\0')
    {
        campaignSetCurrentMissionById(g_campaigns[g_activeCampaignIdx].entry_mission);
    }
    return &g_campaigns[g_activeCampaignIdx];
}

bool32 campaignIsClassicActive(void)
{
    const CampaignDef *active = campaignGetActive();
    return (active != NULL && strcasecmp(active->id, "homeworld_classic") == 0) ? TRUE : FALSE;
}

const CampaignMissionDef *campaignFindMission(const CampaignDef *camp, const char *missionId)
{
    sdword i;
    if (camp == NULL || missionId == NULL || missionId[0] == '\0')
    {
        return NULL;
    }
    for (i = 0; i < camp->num_missions; i++)
    {
        if (strcasecmp(camp->missions[i].id, missionId) == 0)
        {
            return &camp->missions[i];
        }
    }
    return NULL;
}

bool32 campaignStartNew(void)
{
    const CampaignDef *active = campaignGetActive();
    if (active == NULL || active->num_missions == 0)
    {
        return FALSE;
    }
    if (active->entry_mission[0] != '\0' && campaignSetCurrentMissionById(active->entry_mission))
    {
        return TRUE;
    }
    g_currentMissionIdx = 0;
    return TRUE;
}

const CampaignMissionDef *campaignGetCurrentMission(void)
{
    const CampaignDef *active = campaignGetActive();
    if (active == NULL || g_currentMissionIdx < 0 || g_currentMissionIdx >= active->num_missions)
    {
        return NULL;
    }
    return &active->missions[g_currentMissionIdx];
}

sdword campaignGetCurrentMissionIndex(void)
{
    campaignSystemInit();
    return g_currentMissionIdx;
}

bool32 campaignSetCurrentMissionById(const char *missionId)
{
    const CampaignDef *active = campaignGetActive();
    sdword i;
    if (active == NULL || missionId == NULL)
    {
        return FALSE;
    }
    for (i = 0; i < active->num_missions; i++)
    {
        if (strcasecmp(active->missions[i].id, missionId) == 0)
        {
            g_currentMissionIdx = i;
            return TRUE;
        }
    }
    return FALSE;
}

bool32 campaignSetCurrentMissionByLegacyEnum(MissionEnum mission)
{
    const CampaignDef *active = campaignGetActive();
    sdword i;
    if (active == NULL || mission == MISSION_ENUM_NOT_INITIALISED)
    {
        return FALSE;
    }
    for (i = 0; i < active->num_missions; i++)
    {
        if (active->missions[i].legacy_enum == mission)
        {
            g_currentMissionIdx = i;
            return TRUE;
        }
    }
    return FALSE;
}

const CampaignMissionDef *campaignAdvanceNext(void)
{
    const CampaignMissionDef *cur = campaignGetCurrentMission();
    if (cur == NULL)
    {
        return NULL;
    }
    if (cur->next_mission[0] == '\0')
    {
        return NULL;
    }
    if (!campaignSetCurrentMissionById(cur->next_mission))
    {
        return NULL;
    }
    return campaignGetCurrentMission();
}

const CampaignMissionDef *campaignTriggerBranch(const char *triggerName)
{
    const CampaignMissionDef *cur = campaignGetCurrentMission();
    sdword i;
    if (cur == NULL || triggerName == NULL || triggerName[0] == '\0')
    {
        return NULL;
    }
    for (i = 0; i < cur->num_branches; i++)
    {
        if (strcasecmp(cur->branches[i].trigger_name, triggerName) == 0)
        {
            if (campaignSetCurrentMissionById(cur->branches[i].target_mission_id))
            {
                return campaignGetCurrentMission();
            }
        }
    }
    return NULL;
}

bool32 campaignResolveNISForFaction(const CampaignMissionDef *mission,
                                    bool32 isOutro,
                                    ShipRace playerRace,
                                    char *outNisFile,
                                    size_t nisMax,
                                    char *outScriptFile,
                                    size_t scriptMax,
                                    bool32 *outCentreMothership)
{
    const char *base;
    const FactionDef *fd;
    const char *suffix = "r1";

    if (mission == NULL || outNisFile == NULL || outScriptFile == NULL)
    {
        return FALSE;
    }
    base = isOutro ? mission->outro_nis_base : mission->intro_nis_base;
    if (base == NULL || base[0] == '\0')
    {
        return FALSE;
    }

    fd = factionGetById(playerRace);
    if (fd != NULL && fd->nis_suffix[0] != '\0')
    {
        suffix = fd->nis_suffix;
    }
    else if (playerRace == R2)
    {
        suffix = "r2";
    }

    if (strstr(base, ".nis") != NULL)
    {
        size_t stemLen = (size_t)(strstr(base, ".nis") - base);
        char stem[64];
        if (stemLen >= sizeof(stem))
        {
            stemLen = sizeof(stem) - 1;
        }
        memcpy(stem, base, stemLen);
        stem[stemLen] = '\0';
        snprintf(outNisFile, nisMax, "%s", base);
        snprintf(outScriptFile, scriptMax, "%s.script", stem);
    }
    else
    {
        snprintf(outNisFile, nisMax, "%s%s.nis", base, suffix);
        snprintf(outScriptFile, scriptMax, "%s%s.script", base, suffix);
    }

    if (outCentreMothership != NULL)
    {
        *outCentreMothership = mission->nis_relative_to_mothership;
    }
    return TRUE;
}

bool32 campaignCurrentMissionRenderStars(void)
{
    const CampaignMissionDef *cur = campaignGetCurrentMission();
    if (cur != NULL)
    {
        return cur->render_stars;
    }
    return TRUE;
}

real32 campaignCurrentMissionSphereOverride(void)
{
    const CampaignMissionDef *cur = campaignGetCurrentMission();
    if (cur != NULL)
    {
        return cur->sphere_radius_override;
    }
    return 0.0f;
}
