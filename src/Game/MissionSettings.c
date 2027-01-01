#include "MissionSettings.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <direct.h>
#define ms_strcasecmp _stricmp
#else
#include <strings.h>
#include <sys/stat.h>
#define ms_strcasecmp strcasecmp
#endif

static MissionSettingsState g_ms;

static const char *kWinNames[MS_WIN_COUNT] = {
    "Destroy All Enemies",
    "Collect RUs",
    "Survive Timer (s)",
    "Reach AI Point",
    "Custom Script"
};

static const char *kLossNames[MS_LOSS_COUNT] = {
    "Mothership Destroyed",
    "All Ships Destroyed",
    "Timer Expired (s)",
    "Custom Script"
};

static const char *kWaveRaces[] = { "R2", "P1", "P2", "P3", "R1" };
static const char *kWaveShips[] = {
    "HeavyInterceptor",
    "AttackBomber",
    "StandardFrigate",
    "IonCannonFrigate",
    "StandardDestroyer",
    "HeavyCruiser",
    "P2Swarmer",
    "P2AdvanceSwarmer",
    "P2MultiBeamFrigate",
    "P1Fighter",
    "P1IonArrayFrigate"
};

static void msSetStatus(const char *msg)
{
    snprintf(g_ms.status, sizeof(g_ms.status), "%s", msg ? msg : "");
}

static void msExpandHomePath(const char *path, char *out, size_t outMax)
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

static void msEnsureParentDirs(const char *path)
{
    char buf[MS_ED_PATH_MAX];
    size_t i;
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

MissionSettingsState *missionSettingsGet(void)
{
    return &g_ms;
}

void missionSettingsInit(void)
{
    memset(&g_ms, 0, sizeof(g_ms));
    g_ms.renderStars = TRUE;
    g_ms.winKind = MS_WIN_DESTROY_ALL;
    g_ms.winParam = 1000;
    g_ms.lossKind = MS_LOSS_MOTHERSHIP_DESTROYED;
    g_ms.lossParam = 600;
    g_ms.selectedWave = -1;
    msSetStatus("Mission Settings ready");
}

void missionSettingsSetActive(bool32 active)
{
    g_ms.active = active ? TRUE : FALSE;
    if (g_ms.active)
    {
        missionSettingsLoadFromCurrentMission();
    }
}

bool32 missionSettingsIsActive(void)
{
    return g_ms.active;
}

void missionSettingsLoadFromCurrentMission(void)
{
    const CampaignMissionDef *cm = campaignGetCurrentMission();
    if (cm == NULL)
    {
        snprintf(g_ms.missionId, sizeof(g_ms.missionId), "custom_mission");
        snprintf(g_ms.title, sizeof(g_ms.title), "Custom Mission");
        msSetStatus("No active campaign mission");
        return;
    }
    snprintf(g_ms.missionId, sizeof(g_ms.missionId), "%s", cm->id);
    snprintf(g_ms.title, sizeof(g_ms.title), "%s", cm->title);
    snprintf(g_ms.introNis, sizeof(g_ms.introNis), "%s", cm->intro_nis_base);
    snprintf(g_ms.outroNis, sizeof(g_ms.outroNis), "%s", cm->outro_nis_base);
    g_ms.nisRelativeMothership = cm->nis_relative_to_mothership;
    g_ms.musicTrack = cm->music_track;
    g_ms.renderStars = cm->render_stars;
    snprintf(g_ms.nextMission, sizeof(g_ms.nextMission), "%s", cm->next_mission);
    snprintf(g_ms.scriptFile, sizeof(g_ms.scriptFile), "%s", cm->script_file);
    g_ms.dirty = FALSE;
    msSetStatus("Loaded mission settings");
}

bool32 missionSettingsApplyToCurrentMission(void)
{
    const CampaignDef *active = campaignGetActive();
    CampaignDef *mutCamp;
    sdword idx;
    if (active == NULL)
    {
        msSetStatus("No active campaign");
        return FALSE;
    }
    mutCamp = campaignFindMutableById(active->id);
    idx = campaignGetCurrentMissionIndex();
    if (mutCamp == NULL || idx < 0 || idx >= mutCamp->num_missions)
    {
        msSetStatus("Mission not mutable");
        return FALSE;
    }
    {
        CampaignMissionDef *m = &mutCamp->missions[idx];
        snprintf(m->title, sizeof(m->title), "%s", g_ms.title);
        snprintf(m->intro_nis_base, sizeof(m->intro_nis_base), "%s", g_ms.introNis);
        snprintf(m->outro_nis_base, sizeof(m->outro_nis_base), "%s", g_ms.outroNis);
        m->nis_relative_to_mothership = g_ms.nisRelativeMothership;
        m->music_track = g_ms.musicTrack;
        m->render_stars = g_ms.renderStars;
        snprintf(m->next_mission, sizeof(m->next_mission), "%s", g_ms.nextMission);
        snprintf(m->script_file, sizeof(m->script_file), "%s", g_ms.scriptFile);
    }
    g_ms.dirty = FALSE;
    msSetStatus("Applied settings to active mission");
    return TRUE;
}

const char *missionSettingsWinKindName(MissionWinKind kind)
{
    if (kind < 0 || kind >= MS_WIN_COUNT) return "Unknown";
    return kWinNames[kind];
}

const char *missionSettingsLossKindName(MissionLossKind kind)
{
    if (kind < 0 || kind >= MS_LOSS_COUNT) return "Unknown";
    return kLossNames[kind];
}

void missionSettingsCycleWinKind(sdword dir)
{
    sdword k = (sdword)g_ms.winKind;
    k = (k + (dir >= 0 ? 1 : (MS_WIN_COUNT - 1))) % MS_WIN_COUNT;
    g_ms.winKind = (MissionWinKind)k;
    g_ms.dirty = TRUE;
}

void missionSettingsCycleLossKind(sdword dir)
{
    sdword k = (sdword)g_ms.lossKind;
    k = (k + (dir >= 0 ? 1 : (MS_LOSS_COUNT - 1))) % MS_LOSS_COUNT;
    g_ms.lossKind = (MissionLossKind)k;
    g_ms.dirty = TRUE;
}

sdword missionSettingsAddWave(real32 delaySec, const char *race, const char *shipType, sdword count, const char *aiPoint)
{
    MissionSpawnWave *w;
    if (g_ms.waveCount >= MS_ED_MAX_WAVES)
    {
        return -1;
    }
    w = &g_ms.waves[g_ms.waveCount];
    memset(w, 0, sizeof(*w));
    w->delaySec = (delaySec >= 0.0f) ? delaySec : 0.0f;
    snprintf(w->race, sizeof(w->race), "%s", (race && race[0]) ? race : "R2");
    snprintf(w->shipType, sizeof(w->shipType), "%s", (shipType && shipType[0]) ? shipType : "HeavyInterceptor");
    w->count = (count > 0) ? count : 1;
    snprintf(w->aiPoint, sizeof(w->aiPoint), "%s", (aiPoint && aiPoint[0]) ? aiPoint : "EnemySpawn1");
    g_ms.selectedWave = g_ms.waveCount;
    g_ms.waveCount++;
    g_ms.dirty = TRUE;
    msSetStatus("Added enemy spawn wave");
    return g_ms.selectedWave;
}

bool32 missionSettingsRemoveWave(sdword index)
{
    sdword i;
    if (index < 0 || index >= g_ms.waveCount)
    {
        return FALSE;
    }
    for (i = index; i + 1 < g_ms.waveCount; i++)
    {
        g_ms.waves[i] = g_ms.waves[i + 1];
    }
    g_ms.waveCount--;
    if (g_ms.selectedWave >= g_ms.waveCount)
    {
        g_ms.selectedWave = g_ms.waveCount - 1;
    }
    g_ms.dirty = TRUE;
    msSetStatus("Removed enemy spawn wave");
    return TRUE;
}

bool32 missionSettingsCycleWaveRace(sdword index, sdword dir)
{
    const sdword n = (sdword)(sizeof(kWaveRaces) / sizeof(kWaveRaces[0]));
    sdword i, cur = 0;
    if (index < 0 || index >= g_ms.waveCount) return FALSE;
    for (i = 0; i < n; i++)
    {
        if (ms_strcasecmp(g_ms.waves[index].race, kWaveRaces[i]) == 0) { cur = i; break; }
    }
    cur = (cur + (dir >= 0 ? 1 : (n - 1))) % n;
    snprintf(g_ms.waves[index].race, sizeof(g_ms.waves[index].race), "%s", kWaveRaces[cur]);
    g_ms.dirty = TRUE;
    return TRUE;
}

bool32 missionSettingsCycleWaveShip(sdword index, sdword dir)
{
    const sdword n = (sdword)(sizeof(kWaveShips) / sizeof(kWaveShips[0]));
    sdword i, cur = 0;
    if (index < 0 || index >= g_ms.waveCount) return FALSE;
    for (i = 0; i < n; i++)
    {
        if (ms_strcasecmp(g_ms.waves[index].shipType, kWaveShips[i]) == 0) { cur = i; break; }
    }
    cur = (cur + (dir >= 0 ? 1 : (n - 1))) % n;
    snprintf(g_ms.waves[index].shipType, sizeof(g_ms.waves[index].shipType), "%s", kWaveShips[cur]);
    g_ms.dirty = TRUE;
    return TRUE;
}

bool32 missionSettingsAdjustWaveDelay(sdword index, real32 delta)
{
    if (index < 0 || index >= g_ms.waveCount) return FALSE;
    g_ms.waves[index].delaySec += delta;
    if (g_ms.waves[index].delaySec < 0.0f) g_ms.waves[index].delaySec = 0.0f;
    g_ms.dirty = TRUE;
    return TRUE;
}

bool32 missionSettingsAdjustWaveCount(sdword index, sdword delta)
{
    if (index < 0 || index >= g_ms.waveCount) return FALSE;
    g_ms.waves[index].count += delta;
    if (g_ms.waves[index].count < 1) g_ms.waves[index].count = 1;
    g_ms.dirty = TRUE;
    return TRUE;
}

typedef struct
{
    char *buf;
    size_t len;
    size_t cap;
} MsBuf;

static void msBufAppend(MsBuf *b, const char *s)
{
    size_t n = strlen(s);
    if (b->len + n + 1 > b->cap)
    {
        size_t nc = (b->cap > 0) ? b->cap * 2 : 1024;
        char *nb;
        while (nc < b->len + n + 1) nc *= 2;
        nb = (char *)realloc(b->buf, nc);
        if (nb == NULL) return;
        b->buf = nb;
        b->cap = nc;
    }
    memcpy(b->buf + b->len, s, n);
    b->len += n;
    b->buf[b->len] = '\0';
}

char *missionSettingsGenerateScript(const MissionSettingsState *ms, size_t *outLen)
{
    MsBuf b = { NULL, 0, 0 };
    char line[256];
    sdword i;

    if (ms == NULL)
    {
        return NULL;
    }
    snprintf(line, sizeof(line), "MISSION %s\n", ms->missionId[0] ? ms->missionId : "custom_mission");
    msBufAppend(&b, line);
    if (ms->openingVideo[0])
    {
        snprintf(line, sizeof(line), "# OpeningVideo: %s\n", ms->openingVideo);
        msBufAppend(&b, line);
    }
    if (ms->endingVideo[0])
    {
        snprintf(line, sizeof(line), "# EndingVideo: %s\n", ms->endingVideo);
        msBufAppend(&b, line);
    }
    if (ms->introNis[0])
    {
        snprintf(line, sizeof(line), "# IntroNIS: %s\n", ms->introNis);
        msBufAppend(&b, line);
    }
    if (ms->outroNis[0])
    {
        snprintf(line, sizeof(line), "# OutroNIS: %s\n", ms->outroNis);
        msBufAppend(&b, line);
    }

    msBufAppend(&b, "\nFSM main ENTRY active\n");
    msBufAppend(&b, "  STATE active\n");
    msBufAppend(&b, "    INIT:\n");
    msBufAppend(&b, "      VarSet phase 0\n");
    if (ms->winKind == MS_WIN_SURVIVE_TIME)
    {
        snprintf(line, sizeof(line), "      TimerStart win_timer %d.0\n", (int)(ms->winParam > 0 ? ms->winParam : 60));
        msBufAppend(&b, line);
    }
    if (ms->lossKind == MS_LOSS_TIME_EXPIRED)
    {
        snprintf(line, sizeof(line), "      TimerStart loss_timer %d.0\n", (int)(ms->lossParam > 0 ? ms->lossParam : 600));
        msBufAppend(&b, line);
    }
    for (i = 0; i < ms->waveCount; i++)
    {
        snprintf(line, sizeof(line), "      TimerStart wave_%d %.1f\n", (int)i, (double)ms->waves[i].delaySec);
        msBufAppend(&b, line);
    }
    msBufAppend(&b, "    WATCH:\n");

    for (i = 0; i < ms->waveCount; i++)
    {
        const MissionSpawnWave *w = &ms->waves[i];
        snprintf(line, sizeof(line),
                 "      TimerExpired wave_%d -> VarSet spawned_wave_%d 1; TeamAttackPlayer wave_%d  # %s %dx %s @ %s\n",
                 (int)i, (int)i, (int)i, w->race, (int)w->count, w->shipType, w->aiPoint);
        msBufAppend(&b, line);
    }

    switch (ms->winKind)
    {
        case MS_WIN_DESTROY_ALL:
            msBufAppend(&b, "      TeamShipsEq enemy 0 -> CompleteMission\n");
            break;
        case MS_WIN_COLLECT_RUS:
            snprintf(line, sizeof(line), "      VarGt rus_collected %d -> CompleteMission\n", (int)ms->winParam);
            msBufAppend(&b, line);
            break;
        case MS_WIN_SURVIVE_TIME:
            msBufAppend(&b, "      TimerExpired win_timer -> CompleteMission\n");
            break;
        case MS_WIN_REACH_POINT:
            msBufAppend(&b, "      VarEq reached_goal 1 -> CompleteMission\n");
            break;
        default:
            msBufAppend(&b, "      # Custom win condition\n");
            break;
    }

    switch (ms->lossKind)
    {
        case MS_LOSS_MOTHERSHIP_DESTROYED:
            msBufAppend(&b, "      TeamShipsEq player_mothership 0 -> FailMission\n");
            break;
        case MS_LOSS_ALL_SHIPS_DESTROYED:
            msBufAppend(&b, "      TeamShipsEq player 0 -> FailMission\n");
            break;
        case MS_LOSS_TIME_EXPIRED:
            msBufAppend(&b, "      TimerExpired loss_timer -> FailMission\n");
            break;
        default:
            msBufAppend(&b, "      # Custom loss condition\n");
            break;
    }

    msBufAppend(&b, "  ENDSTATE\n");
    msBufAppend(&b, "ENDFSM\n");

    if (outLen != NULL)
    {
        *outLen = b.len;
    }
    return b.buf;
}

bool32 missionSettingsExportScript(const char *path)
{
    char expanded[MS_ED_PATH_MAX];
    size_t len = 0;
    char *text;
    FILE *fp;
    if (path == NULL || path[0] == '\0') return FALSE;
    msExpandHomePath(path, expanded, sizeof(expanded));
    msEnsureParentDirs(expanded);
    text = missionSettingsGenerateScript(&g_ms, &len);
    if (text == NULL) return FALSE;
    fp = fopen(expanded, "wb");
    if (fp == NULL) { free(text); return FALSE; }
    fwrite(text, 1, len, fp);
    fclose(fp);
    free(text);
    snprintf(g_ms.scriptFile, sizeof(g_ms.scriptFile), "%s", expanded);
    missionSettingsApplyToCurrentMission();
    msSetStatus("Exported mission script");
    return TRUE;
}

bool32 missionSettingsExportCampaignToml(const char *path)
{
    char expanded[MS_ED_PATH_MAX];
    const CampaignDef *camp = campaignGetActive();
    missionSettingsApplyToCurrentMission();
    if (camp == NULL || path == NULL || path[0] == '\0') return FALSE;
    msExpandHomePath(path, expanded, sizeof(expanded));
    msEnsureParentDirs(expanded);
    if (!campaignSaveToFile(camp, expanded))
    {
        msSetStatus("Failed to export campaign TOML");
        return FALSE;
    }
    msSetStatus("Exported campaign TOML");
    return TRUE;
}

sdword missionSettingsMetaRows(char rows[][MS_ED_ROW_MAX], sdword maxRows)
{
    sdword n = 0;
    if (maxRows < 8) return 0;
    snprintf(rows[n++], MS_ED_ROW_MAX, "Mission: %s - %s%s", g_ms.missionId, g_ms.title, g_ms.dirty ? " *" : "");
    snprintf(rows[n++], MS_ED_ROW_MAX, "Opening Video: %s", g_ms.openingVideo[0] ? g_ms.openingVideo : "(none)");
    snprintf(rows[n++], MS_ED_ROW_MAX, "Ending Video:  %s", g_ms.endingVideo[0] ? g_ms.endingVideo : "(none)");
    snprintf(rows[n++], MS_ED_ROW_MAX, "Intro NIS:     %s   Outro NIS: %s",
             g_ms.introNis[0] ? g_ms.introNis : "(none)",
             g_ms.outroNis[0] ? g_ms.outroNis : "(none)");
    snprintf(rows[n++], MS_ED_ROW_MAX, "NIS Rel MS:    %s   Stars: %s   Music: %d",
             g_ms.nisRelativeMothership ? "ON" : "OFF",
             g_ms.renderStars ? "ON" : "OFF",
             (int)g_ms.musicTrack);
    snprintf(rows[n++], MS_ED_ROW_MAX, "Next Mission:  %s", g_ms.nextMission[0] ? g_ms.nextMission : "(end)");
    snprintf(rows[n++], MS_ED_ROW_MAX, "Win Cond [W]:  %s (%d)", missionSettingsWinKindName(g_ms.winKind), (int)g_ms.winParam);
    snprintf(rows[n++], MS_ED_ROW_MAX, "Loss Cond [L]: %s (%d)", missionSettingsLossKindName(g_ms.lossKind), (int)g_ms.lossParam);
    if (n < maxRows)
    {
        snprintf(rows[n++], MS_ED_ROW_MAX, "Script File:   %s", g_ms.scriptFile[0] ? g_ms.scriptFile : "(none)");
    }
    return n;
}

sdword missionSettingsWaveRows(char rows[][MS_ED_ROW_MAX], sdword maxRows)
{
    sdword i, n = 0;
    for (i = 0; i < g_ms.waveCount && n < maxRows; i++)
    {
        const MissionSpawnWave *w = &g_ms.waves[i];
        snprintf(rows[n++], MS_ED_ROW_MAX, "%c Wave %d: t=%.0fs  %s  %dx %s  @ %s",
                 (i == g_ms.selectedWave) ? '>' : ' ',
                 (int)i, (double)w->delaySec, w->race, (int)w->count, w->shipType, w->aiPoint);
    }
    if (n == 0 && maxRows > 0)
    {
        snprintf(rows[n++], MS_ED_ROW_MAX, "  (no enemy spawn waves - press A to add)");
    }
    return n;
}
