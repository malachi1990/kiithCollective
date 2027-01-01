#ifndef ___MISSIONSETTINGS_H
#define ___MISSIONSETTINGS_H

#include <stddef.h>
#include "Types.h"
#include "Campaign.h"

/*
 * Non-map single-player mission editor model:
 *  - Opening/ending videos (.bik), intro/outro cutscenes (NIS), music track, stars, next mission
 *  - Win/loss conditions & parameters
 *  - Enemy spawn waves (time, race, ship type, count, target AI point)
 *  - Exports a ready-to-run declarative MissionScript (.script) FSM compatible with MissionScript.c
 *    and applies metadata edits live to the active CampaignMissionDef.
 */

#define MS_ED_MAX_WAVES     32
#define MS_ED_ROW_MAX       160
#define MS_ED_PATH_MAX      512

typedef enum
{
    MS_WIN_DESTROY_ALL = 0,
    MS_WIN_COLLECT_RUS,
    MS_WIN_SURVIVE_TIME,
    MS_WIN_REACH_POINT,
    MS_WIN_CUSTOM_SCRIPT,
    MS_WIN_COUNT
} MissionWinKind;

typedef enum
{
    MS_LOSS_MOTHERSHIP_DESTROYED = 0,
    MS_LOSS_ALL_SHIPS_DESTROYED,
    MS_LOSS_TIME_EXPIRED,
    MS_LOSS_CUSTOM_SCRIPT,
    MS_LOSS_COUNT
} MissionLossKind;

typedef struct
{
    real32 delaySec;
    char race[16];
    char shipType[48];
    sdword count;
    char aiPoint[48];
} MissionSpawnWave;

typedef struct
{
    bool32 active;
    bool32 dirty;
    char missionId[64];
    char title[128];

    /* Media & flow */
    char openingVideo[128];     /* e.g. 00_01.bik */
    char endingVideo[128];      /* e.g. 01_02.bik */
    char introNis[64];          /* e.g. N01 */
    char outroNis[64];
    bool32 nisRelativeMothership;
    sdword musicTrack;
    bool32 renderStars;
    char nextMission[64];
    char scriptFile[128];

    /* Win / Loss conditions */
    MissionWinKind winKind;
    sdword winParam;            /* RU target, seconds, or ship count */
    MissionLossKind lossKind;
    sdword lossParam;           /* timer seconds if MS_LOSS_TIME_EXPIRED */

    /* Enemy spawn waves */
    MissionSpawnWave waves[MS_ED_MAX_WAVES];
    sdword waveCount;
    sdword selectedWave;
    sdword selectedField;       /* UI row selection */

    char status[MS_ED_ROW_MAX];
} MissionSettingsState;

MissionSettingsState *missionSettingsGet(void);
void missionSettingsInit(void);
void missionSettingsSetActive(bool32 active);
bool32 missionSettingsIsActive(void);

/* Sync with active CampaignMissionDef */
void missionSettingsLoadFromCurrentMission(void);
bool32 missionSettingsApplyToCurrentMission(void);

/* Editing helpers */
const char *missionSettingsWinKindName(MissionWinKind kind);
const char *missionSettingsLossKindName(MissionLossKind kind);
void missionSettingsCycleWinKind(sdword dir);
void missionSettingsCycleLossKind(sdword dir);
sdword missionSettingsAddWave(real32 delaySec, const char *race, const char *shipType, sdword count, const char *aiPoint);
bool32 missionSettingsRemoveWave(sdword index);
bool32 missionSettingsCycleWaveRace(sdword index, sdword dir);
bool32 missionSettingsCycleWaveShip(sdword index, sdword dir);
bool32 missionSettingsAdjustWaveDelay(sdword index, real32 delta);
bool32 missionSettingsAdjustWaveCount(sdword index, sdword delta);

/* Script & campaign export */
char *missionSettingsGenerateScript(const MissionSettingsState *ms, size_t *outLen);
bool32 missionSettingsExportScript(const char *path);
bool32 missionSettingsExportCampaignToml(const char *path);

/* UI row formatter */
sdword missionSettingsMetaRows(char rows[][MS_ED_ROW_MAX], sdword maxRows);
sdword missionSettingsWaveRows(char rows[][MS_ED_ROW_MAX], sdword maxRows);

#endif
