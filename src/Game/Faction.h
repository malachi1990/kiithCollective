#ifndef ___FACTION_H
#define ___FACTION_H

#include <stddef.h>
#include "Types.h"
#include "Color.h"
#include "ObjTypes.h"
#include "ConsMgr.h"
#include "CRC32.h"

#define MAX_FACTIONS                32
#define MAX_REGISTERED_SHIPS        256
#define MAX_TECHNOLOGIES            256
#define TECH_BITSET_WORDS           (MAX_TECHNOLOGIES / 32)
#define FACTION_MAX_ROLES           32
#define FACTION_MAX_BUILD_ITEMS     64

typedef struct
{
    udword words[TECH_BITSET_WORDS];
} TechBitset;

typedef struct
{
    char role[32];
    ShipType ship_type;
} FactionRoleEntry;

typedef struct
{
    bool32 configured;
    TechBitset tech_prereqs[MAX_TECHNOLOGIES];
    sdword tech_time_sec[MAX_TECHNOLOGIES];
    bool32 tech_enabled[MAX_TECHNOLOGIES];

    TechBitset ship_tech_prereqs[MAX_REGISTERED_SHIPS];
    bool32 ship_disabled[MAX_REGISTERED_SHIPS];
} FactionTechTree;

typedef struct
{
    ShipRace id;
    bool32 active;
    char internal_name[32];     /* e.g. "R1", "P2", "Hiigaran" */
    char slug[32];              /* e.g. "kushan", "kadesh", "hiigaran" */
    char display_name[64];      /* e.g. "Kushan", "Gardeners of Kadesh" */

    bool32 playable_in_skirmish;
    bool32 playable_in_campaign;

    color default_base_color;
    color default_stripe_color;

    char voice_bank[128];
    sdword music_theme;
    char nis_suffix[16];
    ShipRace fallback_asset_race;

    sdword num_roles;
    FactionRoleEntry roles[FACTION_MAX_ROLES];

    bool32 has_custom_build_lists;
    sdword num_reg_build;
    shipavailable reg_build_list[FACTION_MAX_BUILD_ITEMS];
    sdword num_big_build;
    shipavailable big_build_list[FACTION_MAX_BUILD_ITEMS];

    FactionTechTree sp_tech_tree;
    FactionTechTree mp_tech_tree;
} FactionDef;

typedef struct
{
    ShipType id;
    bool32 active;
    char name[64];
    ShipClass ship_class;
    udword allowed_factions_mask;   /* bitmask over MAX_FACTIONS (32) */
    sdword default_build_cost;
    sdword default_build_time;
} ShipDefEntry;

typedef struct
{
    sdword id;
    bool32 active;
    char name[64];
    char display_name[64];
} TechDefEntry;

/* Lifecycle & discovery */
void factionSystemInit(void);
void factionSystemReset(void);
sdword factionDiscoverFromActiveMods(void);

/* Faction registry API */
sdword factionGetCount(void);
const FactionDef *factionGetById(ShipRace race);
FactionDef *factionGetMutableById(ShipRace race);
const FactionDef *factionFindBySlugOrName(const char *nameOrSlug);
ShipRace factionRegisterOrUpdateFromText(const char *tomlText);
ShipRace factionRegisterOrUpdateFromFile(const char *filePath);

/* Playable faction iteration (Skirmish / Multiplayer / Campaign) */
sdword factionGetPlayableCount(bool32 forCampaign);
ShipRace factionGetPlayableByIndex(sdword index, bool32 forCampaign);
ShipRace factionCycleNextPlayable(ShipRace current, bool32 forCampaign);

/* Role resolution & ship roster API */
void factionSetRole(ShipRace race, const char *role, ShipType shipType);
ShipType factionResolveRole(ShipRace race, const char *role);
ShipType factionResolveEquivalentShip(ShipType requestedType, ShipRace targetRace);
bool32 factionCanUseShip(ShipRace race, ShipType shipType);
void factionAllowShip(ShipRace race, ShipType shipType);
shipavailable *factionGetBuildList(ShipRace race, bool32 canBuildBigShips);

/* Dynamic Ship Registry API */
sdword shipRegistryGetCount(void);
ShipType shipRegistryRegister(const char *name, ShipClass shipClass, udword allowedFactionsMask);
const ShipDefEntry *shipRegistryGet(ShipType type);
ShipType shipRegistryFindByName(const char *name);
const char *shipRegistryGetName(ShipType type);

/* Dynamic Tech Registry & 256-bit TechBitset API */
void techBitsetClear(TechBitset *bs);
void techBitsetSet(TechBitset *bs, sdword techId);
void techBitsetClearBit(TechBitset *bs, sdword techId);
bool32 techBitsetTest(const TechBitset *bs, sdword techId);
bool32 techBitsetContainsAll(const TechBitset *have, const TechBitset *required);
TechBitset techBitsetFromLegacyMask(udword mask);
udword techBitsetToLegacyMask(const TechBitset *bs);

sdword techRegistryGetCount(void);
sdword techRegistryRegister(const char *name, const char *displayName);
sdword techRegistryFindByName(const char *name);
const char *techRegistryGetName(sdword techId);

bool32 factionLoadTechTreeFromText(FactionDef *faction, bool32 forCampaign, const char *tomlText);
void factionPlayerGrantTech(sdword playerIndex, sdword techId);
bool32 factionPlayerHasTech(sdword playerIndex, sdword techId);
const TechBitset *factionPlayerGetTechBitset(sdword playerIndex);
void factionPlayerResetTech(sdword playerIndex);
bool32 factionCanPlayerBuildShip(sdword playerIndex, ShipRace race, bool32 isSinglePlayer, ShipType shipType, udword legacyHasTechMask);
bool32 factionCanPlayerResearchTech(sdword playerIndex, ShipRace race, bool32 isSinglePlayer, sdword techId, udword legacyHasTechMask);

/* Deterministic manifest hash for multiplayer lobby mod-sync verification */
crc32 factionRegistryManifestHash(void);

#endif
