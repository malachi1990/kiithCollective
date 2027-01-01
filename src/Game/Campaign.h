#ifndef ___CAMPAIGN_H
#define ___CAMPAIGN_H

#include <stddef.h>
#include "Types.h"
#include "ObjTypes.h"
#include "Faction.h"
#include "SinglePlayer.h"

#define MAX_CAMPAIGNS               16
#define CAMPAIGN_MAX_MISSIONS       64
#define CAMPAIGN_MAX_BRANCHES       8

typedef struct
{
    char trigger_name[64];
    char target_mission_id[64];
} CampaignBranchDef;

typedef struct
{
    char id[64];
    char title[128];
    char directory[128];
    char level_file[128];
    char script_file[128];
    MissionEnum legacy_enum;

    sdword music_track;
    char next_mission[64];

    sdword num_branches;
    CampaignBranchDef branches[CAMPAIGN_MAX_BRANCHES];

    char intro_nis_base[64];
    char outro_nis_base[64];
    bool32 nis_relative_to_mothership;

    real32 fleet_strength_base;
    real32 fleet_strength_advanced;

    bool32 render_stars;
    real32 sphere_radius_override;
} CampaignMissionDef;

typedef struct
{
    bool32 active;
    char id[64];
    char name[128];
    char description[256];
    char author[128];
    char version[32];

    sdword num_allowed_factions;
    ShipRace allowed_factions[MAX_FACTIONS];

    sdword starting_rus;
    bool32 carryover_fleet;
    char entry_mission[64];

    sdword num_missions;
    CampaignMissionDef missions[CAMPAIGN_MAX_MISSIONS];
} CampaignDef;

/* Lifecycle & discovery */
void campaignSystemInit(void);
void campaignSystemReset(void);
sdword campaignDiscoverFromActiveMods(void);

/* Registry & TOML I/O */
sdword campaignGetCount(void);
const CampaignDef *campaignGetByIndex(sdword index);
CampaignDef *campaignGetMutableByIndex(sdword index);
const CampaignDef *campaignFindById(const char *id);
CampaignDef *campaignFindMutableById(const char *id);
bool32 campaignRegisterFromText(const char *tomlText);
bool32 campaignRegisterFromFile(const char *filePath);
size_t campaignSerializeToText(const CampaignDef *camp, char *outBuf, size_t maxLen);
bool32 campaignSaveToFile(const CampaignDef *camp, const char *filePath);

/* Active campaign & mission progression */
bool32 campaignSetActive(const char *id);
const CampaignDef *campaignGetActive(void);
const CampaignDef *campaignCycleNextActive(void);
bool32 campaignIsClassicActive(void);

bool32 campaignStartNew(void);
const CampaignMissionDef *campaignFindMission(const CampaignDef *camp, const char *missionId);
const CampaignMissionDef *campaignGetCurrentMission(void);
sdword campaignGetCurrentMissionIndex(void);
bool32 campaignSetCurrentMissionById(const char *missionId);
bool32 campaignSetCurrentMissionByLegacyEnum(MissionEnum mission);
const CampaignMissionDef *campaignAdvanceNext(void);
const CampaignMissionDef *campaignTriggerBranch(const char *triggerName);

/* Per-faction NIS resolution & declarative level properties */
bool32 campaignResolveNISForFaction(const CampaignMissionDef *mission,
                                    bool32 isOutro,
                                    ShipRace playerRace,
                                    char *outNisFile,
                                    size_t nisMax,
                                    char *outScriptFile,
                                    size_t scriptMax,
                                    bool32 *outCentreMothership);
bool32 campaignCurrentMissionRenderStars(void);
real32 campaignCurrentMissionSphereOverride(void);

#endif
