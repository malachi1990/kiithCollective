#include "Faction.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef _WIN32
#include <strings.h>
#else
#define strcasecmp _stricmp
#endif

#include "ClassDefs.h"
#include "Debug.h"
#include "File.h"
#include "MaxMultiplayer.h"
#include "Memory.h"
#include "ModManager.h"
#include "ResearchAPI.h"

static bool32 g_factionInitialized = FALSE;
static FactionDef g_factions[MAX_FACTIONS];
static sdword g_factionCount = 0;

static ShipDefEntry g_ships[MAX_REGISTERED_SHIPS];
static sdword g_shipCount = 0;

static TechDefEntry g_techs[MAX_TECHNOLOGIES];
static sdword g_techCount = 0;

static TechBitset g_playerTechs[MAX_MULTIPLAYER_PLAYERS];

/* Base R1/R2 allowed bitmasks mirrored from Universe.c so standalone unit tests don't pull Universe.c */
static const udword g_baseShipAllowedMasks[TOTAL_NUM_SHIPS] = {
    R1_VALID | R2_VALID, /* AdvanceSupportFrigate */
    R1_VALID | R2_VALID, /* AttackBomber */
    R1_VALID | R2_VALID, /* Carrier */
    R1_VALID,            /* CloakedFighter */
    R1_VALID | R2_VALID, /* CloakGenerator */
    R1_VALID,            /* DDDFrigate */
    R2_VALID,            /* DefenseFighter */
    R2_VALID,            /* DFGFrigate */
    R1_VALID | R2_VALID, /* GravWellGenerator */
    R1_VALID | R2_VALID, /* HeavyCorvette */
    R1_VALID | R2_VALID, /* HeavyCruiser */
    R1_VALID | R2_VALID, /* HeavyDefender */
    R1_VALID | R2_VALID, /* HeavyInterceptor */
    R1_VALID | R2_VALID, /* IonCannonFrigate */
    R1_VALID | R2_VALID, /* LightCorvette */
    R1_VALID | R2_VALID, /* LightDefender */
    R1_VALID | R2_VALID, /* LightInterceptor */
    R1_VALID | R2_VALID, /* MinelayerCorvette */
    R1_VALID | R2_VALID, /* MissileDestroyer */
    R1_VALID | R2_VALID, /* Mothership */
    R1_VALID | R2_VALID, /* MultiGunCorvette */
    R1_VALID | R2_VALID, /* Probe */
    R1_VALID | R2_VALID, /* ProximitySensor */
    R1_VALID | R2_VALID, /* RepairCorvette */
    R1_VALID | R2_VALID, /* ResearchShip */
    R1_VALID | R2_VALID, /* ResourceCollector */
    R1_VALID | R2_VALID, /* ResourceController */
    R1_VALID | R2_VALID, /* SalCapCorvette */
    R1_VALID | R2_VALID, /* SensorArray */
    R1_VALID | R2_VALID, /* StandardDestroyer */
    R1_VALID | R2_VALID, /* StandardFrigate */
    R1_VALID,            /* Drone */
    R1_VALID | R2_VALID, /* TargetDrone */
    R1_VALID | R2_VALID, /* HeadShotAsteroid */
    R1_VALID | R2_VALID, /* CryoTray */
    P1_VALID,            /* P1Fighter */
    P1_VALID,            /* P1IonArrayFrigate */
    P1_VALID,            /* P1MissileCorvette */
    P1_VALID,            /* P1Mothership */
    P1_VALID,            /* P1StandardCorvette */
    P2_VALID,            /* P2AdvanceSwarmer */
    P2_VALID,            /* P2FuelPod */
    P2_VALID,            /* P2Mothership */
    P2_VALID,            /* P2MultiBeamFrigate */
    P2_VALID,            /* P2Swarmer */
    P3_VALID,            /* P3Destroyer */
    P3_VALID,            /* P3Frigate */
    P3_VALID,            /* P3Megaship */
    Traders_VALID,       /* FloatingCity */
    Traders_VALID,       /* CargoBarge */
    Traders_VALID,       /* MiningBase */
    Traders_VALID,       /* ResearchStation */
    Traders_VALID,       /* JunkYardDawg */
    Traders_VALID,       /* JunkYardHQ */
    Traders_VALID,       /* Ghostship */
    Traders_VALID,       /* Junk_LGun */
    Traders_VALID,       /* Junk_SGun */
    Traders_VALID,       /* ResearchStationBridge */
    Traders_VALID        /* ResearchStationTower */
};

static const char *g_baseTechNames[NumTechnologies] = {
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

static void ensureInit(void)
{
    if (!g_factionInitialized)
    {
        factionSystemInit();
    }
}

static void populateBuildListArray(shipavailable *dst, sdword maxItems, const ShipType *types, sdword count, sdword *outCount)
{
    sdword i;
    sdword n = (count < maxItems - 1) ? count : (maxItems - 1);
    memset(dst, 0, (size_t)maxItems * sizeof(shipavailable));
    for (i = 0; i < n; i++)
    {
        dst[i].nJobs = 0;
        dst[i].itemtype = ITEM_SHIP;
        dst[i].itemstat = 0;
        dst[i].type = types[i];
        dst[i].info = NULL;
    }
    dst[n].nJobs = -1;
    dst[n].itemtype = -1;
    dst[n].type = 0;
    *outCount = n;
}

static void seedStandardRolesForR1R2(ShipRace race)
{
    factionSetRole(race, "mothership", Mothership);
    factionSetRole(race, "carrier", Carrier);
    factionSetRole(race, "research_ship", ResearchShip);
    factionSetRole(race, "resource_collector", ResourceCollector);
    factionSetRole(race, "resource_controller", ResourceController);
    factionSetRole(race, "standard_frigate", StandardFrigate);
    factionSetRole(race, "ion_frigate", IonCannonFrigate);
    factionSetRole(race, "support_frigate", AdvanceSupportFrigate);
    factionSetRole(race, "special_frigate", (race == R1) ? DDDFrigate : DFGFrigate);
    factionSetRole(race, "destroyer", StandardDestroyer);
    factionSetRole(race, "missile_destroyer", MissileDestroyer);
    factionSetRole(race, "heavy_cruiser", HeavyCruiser);
    factionSetRole(race, "light_interceptor", LightInterceptor);
    factionSetRole(race, "heavy_interceptor", HeavyInterceptor);
    factionSetRole(race, "attack_bomber", AttackBomber);
    factionSetRole(race, "special_fighter", (race == R1) ? CloakedFighter : DefenseFighter);
    factionSetRole(race, "light_corvette", LightCorvette);
    factionSetRole(race, "heavy_corvette", HeavyCorvette);
    factionSetRole(race, "multigun_corvette", MultiGunCorvette);
    factionSetRole(race, "minelayer_corvette", MinelayerCorvette);
    factionSetRole(race, "repair_corvette", RepairCorvette);
    factionSetRole(race, "salcap_corvette", SalCapCorvette);
    factionSetRole(race, "probe", Probe);
}

void factionSystemInit(void)
{
    sdword i;

    memset(g_factions, 0, sizeof(g_factions));
    memset(g_ships, 0, sizeof(g_ships));
    memset(g_techs, 0, sizeof(g_techs));
    memset(g_playerTechs, 0, sizeof(g_playerTechs));

    g_factionInitialized = TRUE;

    /* Seed all 59 built-in ships */
    g_shipCount = TOTAL_NUM_SHIPS;
    for (i = 0; i < TOTAL_NUM_SHIPS; i++)
    {
        char *baseName = ShipTypeToStr((ShipType)i);
        g_ships[i].id = (ShipType)i;
        g_ships[i].active = TRUE;
        if (baseName != NULL)
        {
            strncpy(g_ships[i].name, baseName, sizeof(g_ships[i].name) - 1);
        }
        g_ships[i].ship_class = CLASS_Fighter;
        g_ships[i].allowed_factions_mask = g_baseShipAllowedMasks[i];
    }

    /* Seed all 30 built-in technologies */
    g_techCount = NumTechnologies;
    for (i = 0; i < NumTechnologies; i++)
    {
        g_techs[i].id = i;
        g_techs[i].active = TRUE;
        strncpy(g_techs[i].name, g_baseTechNames[i], sizeof(g_techs[i].name) - 1);
        strncpy(g_techs[i].display_name, g_baseTechNames[i], sizeof(g_techs[i].display_name) - 1);
    }

    /* Seed the 6 built-in races at indices 0..5 matching RaceDefs.h */
    g_factionCount = NUM_RACES;

    /* R1 - Kushan */
    g_factions[R1].id = R1;
    g_factions[R1].active = TRUE;
    strcpy(g_factions[R1].internal_name, "R1");
    strcpy(g_factions[R1].slug, "kushan");
    strcpy(g_factions[R1].display_name, "Kushan");
    g_factions[R1].playable_in_skirmish = TRUE;
    g_factions[R1].playable_in_campaign = TRUE;
    g_factions[R1].default_base_color = colRGB(90, 130, 180);
    g_factions[R1].default_stripe_color = colRGB(220, 200, 60);
    strcpy(g_factions[R1].nis_suffix, "r1");
    g_factions[R1].fallback_asset_race = R1;
    seedStandardRolesForR1R2(R1);

    /* R2 - Taiidan */
    g_factions[R2].id = R2;
    g_factions[R2].active = TRUE;
    strcpy(g_factions[R2].internal_name, "R2");
    strcpy(g_factions[R2].slug, "taiidan");
    strcpy(g_factions[R2].display_name, "Taiidan");
    g_factions[R2].playable_in_skirmish = TRUE;
    g_factions[R2].playable_in_campaign = TRUE;
    g_factions[R2].default_base_color = colRGB(200, 160, 40);
    g_factions[R2].default_stripe_color = colRGB(180, 30, 30);
    strcpy(g_factions[R2].nis_suffix, "r2");
    g_factions[R2].fallback_asset_race = R2;
    seedStandardRolesForR1R2(R2);

    /* P1 - Turanic Raiders */
    g_factions[P1].id = P1;
    g_factions[P1].active = TRUE;
    strcpy(g_factions[P1].internal_name, "P1");
    strcpy(g_factions[P1].slug, "turanic");
    strcpy(g_factions[P1].display_name, "Turanic Raiders");
    g_factions[P1].playable_in_skirmish = FALSE;
    g_factions[P1].playable_in_campaign = FALSE;
    g_factions[P1].default_base_color = colRGB(150, 90, 50);
    g_factions[P1].default_stripe_color = colRGB(210, 180, 90);
    strcpy(g_factions[P1].nis_suffix, "r1");
    g_factions[P1].fallback_asset_race = P1;
    factionSetRole(P1, "mothership", P1Mothership);
    factionSetRole(P1, "carrier", P1Mothership);
    factionSetRole(P1, "light_interceptor", P1Fighter);
    factionSetRole(P1, "heavy_interceptor", P1Fighter);
    factionSetRole(P1, "light_corvette", P1StandardCorvette);
    factionSetRole(P1, "heavy_corvette", P1MissileCorvette);
    factionSetRole(P1, "standard_frigate", P1IonArrayFrigate);
    factionSetRole(P1, "ion_frigate", P1IonArrayFrigate);
    {
        const ShipType p1Build[] = { P1Fighter, P1StandardCorvette, P1MissileCorvette, P1IonArrayFrigate };
        g_factions[P1].has_custom_build_lists = TRUE;
        populateBuildListArray(g_factions[P1].reg_build_list, FACTION_MAX_BUILD_ITEMS, p1Build, 4, &g_factions[P1].num_reg_build);
        populateBuildListArray(g_factions[P1].big_build_list, FACTION_MAX_BUILD_ITEMS, p1Build, 4, &g_factions[P1].num_big_build);
    }

    /* P2 - Kadesh */
    g_factions[P2].id = P2;
    g_factions[P2].active = TRUE;
    strcpy(g_factions[P2].internal_name, "P2");
    strcpy(g_factions[P2].slug, "kadesh");
    strcpy(g_factions[P2].display_name, "Gardeners of Kadesh");
    g_factions[P2].playable_in_skirmish = FALSE;
    g_factions[P2].playable_in_campaign = FALSE;
    g_factions[P2].default_base_color = colRGB(230, 210, 170);
    g_factions[P2].default_stripe_color = colRGB(190, 70, 30);
    strcpy(g_factions[P2].nis_suffix, "r1");
    g_factions[P2].fallback_asset_race = P2;
    factionSetRole(P2, "mothership", P2Mothership);
    factionSetRole(P2, "carrier", P2Mothership);
    factionSetRole(P2, "light_interceptor", P2Swarmer);
    factionSetRole(P2, "heavy_interceptor", P2AdvanceSwarmer);
    factionSetRole(P2, "special_fighter", P2AdvanceSwarmer);
    factionSetRole(P2, "support_frigate", P2FuelPod);
    factionSetRole(P2, "standard_frigate", P2MultiBeamFrigate);
    factionSetRole(P2, "ion_frigate", P2MultiBeamFrigate);
    {
        const ShipType p2Build[] = { P2Swarmer, P2AdvanceSwarmer, P2FuelPod, P2MultiBeamFrigate };
        g_factions[P2].has_custom_build_lists = TRUE;
        populateBuildListArray(g_factions[P2].reg_build_list, FACTION_MAX_BUILD_ITEMS, p2Build, 4, &g_factions[P2].num_reg_build);
        populateBuildListArray(g_factions[P2].big_build_list, FACTION_MAX_BUILD_ITEMS, p2Build, 4, &g_factions[P2].num_big_build);
    }

    /* P3 - Progenitor / Keeper */
    g_factions[P3].id = P3;
    g_factions[P3].active = TRUE;
    strcpy(g_factions[P3].internal_name, "P3");
    strcpy(g_factions[P3].slug, "progenitor");
    strcpy(g_factions[P3].display_name, "Progenitor");
    g_factions[P3].playable_in_skirmish = FALSE;
    g_factions[P3].playable_in_campaign = FALSE;
    g_factions[P3].default_base_color = colRGB(80, 180, 200);
    g_factions[P3].default_stripe_color = colRGB(20, 60, 90);
    strcpy(g_factions[P3].nis_suffix, "r1");
    g_factions[P3].fallback_asset_race = P3;
    factionSetRole(P3, "mothership", P3Megaship);
    factionSetRole(P3, "standard_frigate", P3Frigate);
    factionSetRole(P3, "destroyer", P3Destroyer);
    {
        const ShipType p3Build[] = { P3Frigate, P3Destroyer };
        g_factions[P3].has_custom_build_lists = TRUE;
        populateBuildListArray(g_factions[P3].reg_build_list, FACTION_MAX_BUILD_ITEMS, p3Build, 2, &g_factions[P3].num_reg_build);
        populateBuildListArray(g_factions[P3].big_build_list, FACTION_MAX_BUILD_ITEMS, p3Build, 2, &g_factions[P3].num_big_build);
    }

    /* Traders - Bentusi */
    g_factions[Traders].id = Traders;
    g_factions[Traders].active = TRUE;
    strcpy(g_factions[Traders].internal_name, "Traders");
    strcpy(g_factions[Traders].slug, "bentusi");
    strcpy(g_factions[Traders].display_name, "Bentusi");
    g_factions[Traders].playable_in_skirmish = FALSE;
    g_factions[Traders].playable_in_campaign = FALSE;
    g_factions[Traders].default_base_color = colRGB(170, 170, 190);
    g_factions[Traders].default_stripe_color = colRGB(80, 140, 220);
    strcpy(g_factions[Traders].nis_suffix, "r1");
    g_factions[Traders].fallback_asset_race = Traders;
    factionSetRole(Traders, "mothership", FloatingCity);
    factionSetRole(Traders, "standard_frigate", CargoBarge);
}

void factionSystemReset(void)
{
    factionSystemInit();
}

sdword factionGetCount(void)
{
    ensureInit();
    return g_factionCount;
}

const FactionDef *factionGetById(ShipRace race)
{
    ensureInit();
    if (race >= (ShipRace)g_factionCount || !g_factions[race].active)
    {
        return NULL;
    }
    return &g_factions[race];
}

FactionDef *factionGetMutableById(ShipRace race)
{
    ensureInit();
    if (race >= (ShipRace)g_factionCount || !g_factions[race].active)
    {
        return NULL;
    }
    return &g_factions[race];
}

const FactionDef *factionFindBySlugOrName(const char *nameOrSlug)
{
    sdword i;
    ensureInit();
    if (nameOrSlug == NULL || nameOrSlug[0] == '\0')
    {
        return NULL;
    }
    for (i = 0; i < g_factionCount; i++)
    {
        if (!g_factions[i].active)
        {
            continue;
        }
        if (strcasecmp(g_factions[i].internal_name, nameOrSlug) == 0 ||
            strcasecmp(g_factions[i].slug, nameOrSlug) == 0 ||
            strcasecmp(g_factions[i].display_name, nameOrSlug) == 0)
        {
            return &g_factions[i];
        }
    }
    return NULL;
}

static color parseRgbArray(const char *raw, color fallback)
{
    char parts[3][32];
    sdword n = hwTomlParseStringArray(raw, &parts[0][0], 32, 3);
    if (n == 3)
    {
        int r = hwTomlParseInt(parts[0], 128);
        int g = hwTomlParseInt(parts[1], 128);
        int b = hwTomlParseInt(parts[2], 128);
        return colRGB(r, g, b);
    }
    return fallback;
}

ShipRace factionRegisterOrUpdateFromText(const char *tomlText)
{
    char section[64] = "";
    const char *lineStart;
    char parsedSlug[32] = "";
    char parsedInternal[32] = "";
    FactionDef *target = NULL;
    ShipRace assignedId = (ShipRace)-1;

    ensureInit();
    if (tomlText == NULL)
    {
        return (ShipRace)-1;
    }

    /* First pass: locate id / internal_name to see if updating an existing faction or creating a new one */
    lineStart = tomlText;
    while (*lineStart != '\0')
    {
        char line[1024];
        const char *nl = strchr(lineStart, '\n');
        size_t len = (nl != NULL) ? (size_t)(nl - lineStart) : strlen(lineStart);
        bool32 isArr = FALSE;
        char key[128], val[768];

        if (len >= sizeof(line)) len = sizeof(line) - 1;
        memcpy(line, lineStart, len);
        line[len] = '\0';
        lineStart = (nl != NULL) ? (nl + 1) : (lineStart + strlen(lineStart));

        if (hwTomlParseSection(line, section, sizeof(section), &isArr))
        {
            continue;
        }
        if (!hwTomlParseKeyValue(line, key, sizeof(key), val, sizeof(val)))
        {
            continue;
        }
        if (section[0] == '\0' || strcasecmp(section, "faction") == 0)
        {
            if (strcasecmp(key, "id") == 0 || strcasecmp(key, "slug") == 0)
            {
                hwTomlUnquoteString(val, parsedSlug, sizeof(parsedSlug));
            }
            else if (strcasecmp(key, "internal_name") == 0)
            {
                hwTomlUnquoteString(val, parsedInternal, sizeof(parsedInternal));
            }
        }
    }

    if (parsedSlug[0] == '\0' && parsedInternal[0] == '\0')
    {
        return (ShipRace)-1;
    }

    if (parsedInternal[0] != '\0')
    {
        const FactionDef *existing = factionFindBySlugOrName(parsedInternal);
        if (existing != NULL)
        {
            assignedId = existing->id;
        }
    }
    if (assignedId == (ShipRace)-1 && parsedSlug[0] != '\0')
    {
        const FactionDef *existing = factionFindBySlugOrName(parsedSlug);
        if (existing != NULL)
        {
            assignedId = existing->id;
        }
    }

    if (assignedId == (ShipRace)-1)
    {
        if (g_factionCount >= MAX_FACTIONS)
        {
            return (ShipRace)-1;
        }
        assignedId = (ShipRace)g_factionCount++;
        target = &g_factions[assignedId];
        memset(target, 0, sizeof(*target));
        target->id = assignedId;
        target->active = TRUE;
        target->default_base_color = colRGB(120, 140, 180);
        target->default_stripe_color = colRGB(220, 180, 60);
        strcpy(target->nis_suffix, "r1");
        target->fallback_asset_race = R1;
        strncpy(target->slug, (parsedSlug[0] != '\0') ? parsedSlug : parsedInternal, sizeof(target->slug) - 1);
        strncpy(target->internal_name, (parsedInternal[0] != '\0') ? parsedInternal : parsedSlug, sizeof(target->internal_name) - 1);
        strncpy(target->display_name, target->internal_name, sizeof(target->display_name) - 1);
    }
    else
    {
        target = &g_factions[assignedId];
        if (parsedSlug[0] != '\0')
        {
            strncpy(target->slug, parsedSlug, sizeof(target->slug) - 1);
        }
    }

    /* Second pass: populate properties, roles, roster, build lists */
    section[0] = '\0';
    lineStart = tomlText;
    while (*lineStart != '\0')
    {
        char line[1024];
        const char *nl = strchr(lineStart, '\n');
        size_t len = (nl != NULL) ? (size_t)(nl - lineStart) : strlen(lineStart);
        bool32 isArr = FALSE;
        char key[128], val[768];

        if (len >= sizeof(line)) len = sizeof(line) - 1;
        memcpy(line, lineStart, len);
        line[len] = '\0';
        lineStart = (nl != NULL) ? (nl + 1) : (lineStart + strlen(lineStart));

        if (hwTomlParseSection(line, section, sizeof(section), &isArr))
        {
            continue;
        }
        if (!hwTomlParseKeyValue(line, key, sizeof(key), val, sizeof(val)))
        {
            continue;
        }

        if (section[0] == '\0' || strcasecmp(section, "faction") == 0)
        {
            if (strcasecmp(key, "display_name") == 0 || strcasecmp(key, "name") == 0)
            {
                hwTomlUnquoteString(val, target->display_name, sizeof(target->display_name));
            }
            else if (strcasecmp(key, "playable_in_skirmish") == 0)
            {
                target->playable_in_skirmish = hwTomlParseBool(val, target->playable_in_skirmish);
            }
            else if (strcasecmp(key, "playable_in_campaign") == 0)
            {
                target->playable_in_campaign = hwTomlParseBool(val, target->playable_in_campaign);
            }
            else if (strcasecmp(key, "default_base_color") == 0)
            {
                target->default_base_color = parseRgbArray(val, target->default_base_color);
            }
            else if (strcasecmp(key, "default_stripe_color") == 0)
            {
                target->default_stripe_color = parseRgbArray(val, target->default_stripe_color);
            }
            else if (strcasecmp(key, "voice_bank") == 0)
            {
                hwTomlUnquoteString(val, target->voice_bank, sizeof(target->voice_bank));
            }
            else if (strcasecmp(key, "music_theme") == 0)
            {
                target->music_theme = hwTomlParseInt(val, target->music_theme);
            }
            else if (strcasecmp(key, "nis_suffix") == 0)
            {
                hwTomlUnquoteString(val, target->nis_suffix, sizeof(target->nis_suffix));
            }
            else if (strcasecmp(key, "fallback_asset_race") == 0)
            {
                char fbStr[32];
                const FactionDef *fb;
                hwTomlUnquoteString(val, fbStr, sizeof(fbStr));
                fb = factionFindBySlugOrName(fbStr);
                if (fb != NULL)
                {
                    target->fallback_asset_race = fb->id;
                }
            }
            else if (strcasecmp(key, "ships") == 0 || strcasecmp(key, "allowed_ships") == 0)
            {
                char shipNames[FACTION_MAX_BUILD_ITEMS][64];
                sdword n = hwTomlParseStringArray(val, &shipNames[0][0], 64, FACTION_MAX_BUILD_ITEMS);
                sdword k;
                for (k = 0; k < n; k++)
                {
                    ShipType st = shipRegistryFindByName(shipNames[k]);
                    if ((sdword)st == -1)
                    {
                        st = shipRegistryRegister(shipNames[k], CLASS_Fighter, 0);
                    }
                    if ((sdword)st >= 0)
                    {
                        factionAllowShip(target->id, st);
                    }
                }
            }
            else if (strcasecmp(key, "build_regular") == 0)
            {
                char shipNames[FACTION_MAX_BUILD_ITEMS][64];
                ShipType types[FACTION_MAX_BUILD_ITEMS];
                sdword n = hwTomlParseStringArray(val, &shipNames[0][0], 64, FACTION_MAX_BUILD_ITEMS - 1);
                sdword k, count = 0;
                for (k = 0; k < n; k++)
                {
                    ShipType st = shipRegistryFindByName(shipNames[k]);
                    if ((sdword)st == -1)
                    {
                        st = shipRegistryRegister(shipNames[k], CLASS_Fighter, 0);
                    }
                    if ((sdword)st >= 0)
                    {
                        factionAllowShip(target->id, st);
                        types[count++] = st;
                    }
                }
                target->has_custom_build_lists = TRUE;
                populateBuildListArray(target->reg_build_list, FACTION_MAX_BUILD_ITEMS, types, count, &target->num_reg_build);
                if (target->num_big_build == 0)
                {
                    populateBuildListArray(target->big_build_list, FACTION_MAX_BUILD_ITEMS, types, count, &target->num_big_build);
                }
            }
            else if (strcasecmp(key, "build_capital") == 0)
            {
                char shipNames[FACTION_MAX_BUILD_ITEMS][64];
                ShipType types[FACTION_MAX_BUILD_ITEMS];
                sdword n = hwTomlParseStringArray(val, &shipNames[0][0], 64, FACTION_MAX_BUILD_ITEMS - 1);
                sdword k, count = 0;
                for (k = 0; k < n; k++)
                {
                    ShipType st = shipRegistryFindByName(shipNames[k]);
                    if ((sdword)st == -1)
                    {
                        st = shipRegistryRegister(shipNames[k], CLASS_Frigate, 0);
                    }
                    if ((sdword)st >= 0)
                    {
                        factionAllowShip(target->id, st);
                        types[count++] = st;
                    }
                }
                target->has_custom_build_lists = TRUE;
                populateBuildListArray(target->big_build_list, FACTION_MAX_BUILD_ITEMS, types, count, &target->num_big_build);
            }
        }
        else if (strcasecmp(section, "roles") == 0 || strcasecmp(section, "faction.roles") == 0)
        {
            char shipName[64];
            ShipType st;
            hwTomlUnquoteString(val, shipName, sizeof(shipName));
            st = shipRegistryFindByName(shipName);
            if ((sdword)st == -1)
            {
                st = shipRegistryRegister(shipName, CLASS_Fighter, 0);
            }
            if ((sdword)st >= 0)
            {
                factionAllowShip(target->id, st);
                factionSetRole(target->id, key, st);
            }
        }
    }

    /* Also parse any inline [tech.*] sections if present */
    factionLoadTechTreeFromText(target, FALSE, tomlText);
    factionLoadTechTreeFromText(target, TRUE, tomlText);

    return target->id;
}

ShipRace factionRegisterOrUpdateFromFile(const char *filePath)
{
    char resolved[MOD_MAX_PATH_LEN];
    const char *diskPath = filePath;
    FILE *fp;
    ubyte *raw = NULL;
    sdword len;
    char *text;
    ShipRace res;

    if (filePath == NULL || filePath[0] == '\0')
    {
        return (ShipRace)-1;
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
            return (ShipRace)-1;
        }
        text = (char *)malloc((size_t)fsize + 1);
        if (text == NULL)
        {
            fclose(fp);
            return (ShipRace)-1;
        }
        if (fread(text, 1, (size_t)fsize, fp) != (size_t)fsize)
        {
            free(text);
            fclose(fp);
            return (ShipRace)-1;
        }
        text[fsize] = '\0';
        fclose(fp);
        res = factionRegisterOrUpdateFromText(text);
        free(text);
        return res;
    }

    if (!fileExists((char *)filePath, 0))
    {
        return (ShipRace)-1;
    }
    len = fileLoadAlloc((char *)filePath, (void **)&raw, 0);
    if (len <= 0 || raw == NULL)
    {
        return (ShipRace)-1;
    }
    text = (char *)malloc((size_t)len + 1);
    if (text == NULL)
    {
        memFree(raw);
        return (ShipRace)-1;
    }
    memcpy(text, raw, (size_t)len);
    text[len] = '\0';
    memFree(raw);

    res = factionRegisterOrUpdateFromText(text);
    free(text);
    return res;
}

sdword factionDiscoverFromActiveMods(void)
{
    sdword m, f, loaded = 0;
    ensureInit();
    for (m = 0; m < modGetActiveCount(); m++)
    {
        const ModManifest *mod = modGetActive(m);
        if (mod == NULL) continue;
        for (f = 0; f < mod->num_factions; f++)
        {
            char fullPath[MOD_MAX_PATH_LEN * 2];
            snprintf(fullPath, sizeof(fullPath), "%s/%s", mod->root_dir, mod->factions[f]);
            if (factionRegisterOrUpdateFromFile(fullPath) != (ShipRace)-1)
            {
                loaded++;
            }
            else if (factionRegisterOrUpdateFromFile(mod->factions[f]) != (ShipRace)-1)
            {
                loaded++;
            }
        }
    }
    return loaded;
}

sdword factionGetPlayableCount(bool32 forCampaign)
{
    sdword i, count = 0;
    ensureInit();
    for (i = 0; i < g_factionCount; i++)
    {
        if (!g_factions[i].active) continue;
        if (forCampaign ? g_factions[i].playable_in_campaign : g_factions[i].playable_in_skirmish)
        {
            count++;
        }
    }
    return count;
}

ShipRace factionGetPlayableByIndex(sdword index, bool32 forCampaign)
{
    sdword i, seen = 0;
    ensureInit();
    for (i = 0; i < g_factionCount; i++)
    {
        if (!g_factions[i].active) continue;
        if (forCampaign ? g_factions[i].playable_in_campaign : g_factions[i].playable_in_skirmish)
        {
            if (seen == index)
            {
                return g_factions[i].id;
            }
            seen++;
        }
    }
    return R1;
}

ShipRace factionCycleNextPlayable(ShipRace current, bool32 forCampaign)
{
    sdword total = factionGetPlayableCount(forCampaign);
    sdword i;
    if (total <= 0)
    {
        return R1;
    }
    for (i = 0; i < total; i++)
    {
        if (factionGetPlayableByIndex(i, forCampaign) == current)
        {
            return factionGetPlayableByIndex((i + 1) % total, forCampaign);
        }
    }
    return factionGetPlayableByIndex(0, forCampaign);
}

void factionSetRole(ShipRace race, const char *role, ShipType shipType)
{
    FactionDef *f;
    sdword i;
    ensureInit();
    if (race >= (ShipRace)g_factionCount || role == NULL)
    {
        return;
    }
    f = &g_factions[race];
    for (i = 0; i < f->num_roles; i++)
    {
        if (strcasecmp(f->roles[i].role, role) == 0)
        {
            f->roles[i].ship_type = shipType;
            return;
        }
    }
    if (f->num_roles < FACTION_MAX_ROLES)
    {
        strncpy(f->roles[f->num_roles].role, role, sizeof(f->roles[0].role) - 1);
        f->roles[f->num_roles].ship_type = shipType;
        f->num_roles++;
    }
}

ShipType factionResolveRole(ShipRace race, const char *role)
{
    const FactionDef *f = factionGetById(race);
    sdword i;
    if (f == NULL || role == NULL)
    {
        return (ShipType)-1;
    }
    for (i = 0; i < f->num_roles; i++)
    {
        if (strcasecmp(f->roles[i].role, role) == 0)
        {
            return f->roles[i].ship_type;
        }
    }
    return (ShipType)-1;
}

ShipType factionResolveEquivalentShip(ShipType requestedType, ShipRace targetRace)
{
    const FactionDef *srcF;
    sdword r, i;

    ensureInit();
    if (factionCanUseShip(targetRace, requestedType))
    {
        return requestedType;
    }

    /* Classic R1 <-> R2 special ship substitutions */
    if (targetRace == R2)
    {
        if (requestedType == CloakedFighter) return DefenseFighter;
        if (requestedType == DDDFrigate) return DFGFrigate;
    }
    else if (targetRace == R1)
    {
        if (requestedType == DefenseFighter) return CloakedFighter;
        if (requestedType == DFGFrigate) return DDDFrigate;
    }

    /* Find which role requestedType fulfills in any faction, and resolve that role in targetRace */
    for (r = 0; r < g_factionCount; r++)
    {
        srcF = &g_factions[r];
        if (!srcF->active) continue;
        for (i = 0; i < srcF->num_roles; i++)
        {
            if (srcF->roles[i].ship_type == requestedType)
            {
                ShipType mapped = factionResolveRole(targetRace, srcF->roles[i].role);
                if ((sdword)mapped >= 0)
                {
                    return mapped;
                }
            }
        }
    }

    return requestedType;
}

bool32 factionCanUseShip(ShipRace race, ShipType shipType)
{
    ensureInit();
    if (race >= MAX_FACTIONS || (sdword)shipType < 0 || (sdword)shipType >= g_shipCount)
    {
        return FALSE;
    }
    return ((g_ships[shipType].allowed_factions_mask & (1u << race)) != 0) ? TRUE : FALSE;
}

void factionAllowShip(ShipRace race, ShipType shipType)
{
    ensureInit();
    if (race >= MAX_FACTIONS || (sdword)shipType < 0 || (sdword)shipType >= g_shipCount)
    {
        return;
    }
    g_ships[shipType].allowed_factions_mask |= (1u << race);
}

shipavailable *factionGetBuildList(ShipRace race, bool32 canBuildBigShips)
{
    FactionDef *f = factionGetMutableById(race);
    if (f == NULL || !f->has_custom_build_lists)
    {
        return NULL;
    }
    return canBuildBigShips ? f->big_build_list : f->reg_build_list;
}

/*=============================================================================
    Dynamic Ship Registry
=============================================================================*/

sdword shipRegistryGetCount(void)
{
    ensureInit();
    return g_shipCount;
}

ShipType shipRegistryRegister(const char *name, ShipClass shipClass, udword allowedFactionsMask)
{
    ShipType existing;
    ShipDefEntry *entry;

    ensureInit();
    if (name == NULL || name[0] == '\0')
    {
        return (ShipType)-1;
    }
    existing = shipRegistryFindByName(name);
    if ((sdword)existing >= 0)
    {
        g_ships[existing].allowed_factions_mask |= allowedFactionsMask;
        return existing;
    }
    if (g_shipCount >= MAX_REGISTERED_SHIPS)
    {
        return (ShipType)-1;
    }
    entry = &g_ships[g_shipCount];
    memset(entry, 0, sizeof(*entry));
    entry->id = (ShipType)g_shipCount;
    entry->active = TRUE;
    strncpy(entry->name, name, sizeof(entry->name) - 1);
    entry->ship_class = shipClass;
    entry->allowed_factions_mask = allowedFactionsMask;
    g_shipCount++;
    return entry->id;
}

const ShipDefEntry *shipRegistryGet(ShipType type)
{
    ensureInit();
    if ((sdword)type < 0 || (sdword)type >= g_shipCount || !g_ships[type].active)
    {
        return NULL;
    }
    return &g_ships[type];
}

ShipType shipRegistryFindByName(const char *name)
{
    sdword i;
    ensureInit();
    if (name == NULL || name[0] == '\0')
    {
        return (ShipType)-1;
    }
    for (i = 0; i < g_shipCount; i++)
    {
        if (g_ships[i].active && strcasecmp(g_ships[i].name, name) == 0)
        {
            return g_ships[i].id;
        }
    }
    return (ShipType)-1;
}

const char *shipRegistryGetName(ShipType type)
{
    const ShipDefEntry *e = shipRegistryGet(type);
    return (e != NULL) ? e->name : NULL;
}

/*=============================================================================
    Dynamic Tech Registry & 256-bit TechBitset
=============================================================================*/

void techBitsetClear(TechBitset *bs)
{
    memset(bs, 0, sizeof(*bs));
}

void techBitsetSet(TechBitset *bs, sdword techId)
{
    if (bs != NULL && techId >= 0 && techId < MAX_TECHNOLOGIES)
    {
        bs->words[techId / 32] |= (1u << (techId % 32));
    }
}

void techBitsetClearBit(TechBitset *bs, sdword techId)
{
    if (bs != NULL && techId >= 0 && techId < MAX_TECHNOLOGIES)
    {
        bs->words[techId / 32] &= ~(1u << (techId % 32));
    }
}

bool32 techBitsetTest(const TechBitset *bs, sdword techId)
{
    if (bs == NULL || techId < 0 || techId >= MAX_TECHNOLOGIES)
    {
        return FALSE;
    }
    return ((bs->words[techId / 32] & (1u << (techId % 32))) != 0) ? TRUE : FALSE;
}

bool32 techBitsetContainsAll(const TechBitset *have, const TechBitset *required)
{
    sdword i;
    for (i = 0; i < TECH_BITSET_WORDS; i++)
    {
        if ((have->words[i] & required->words[i]) != required->words[i])
        {
            return FALSE;
        }
    }
    return TRUE;
}

TechBitset techBitsetFromLegacyMask(udword mask)
{
    TechBitset bs;
    techBitsetClear(&bs);
    bs.words[0] = mask;
    return bs;
}

udword techBitsetToLegacyMask(const TechBitset *bs)
{
    return (bs != NULL) ? bs->words[0] : 0;
}

sdword techRegistryGetCount(void)
{
    ensureInit();
    return g_techCount;
}

sdword techRegistryRegister(const char *name, const char *displayName)
{
    sdword existing;
    TechDefEntry *e;
    ensureInit();
    if (name == NULL || name[0] == '\0')
    {
        return -1;
    }
    existing = techRegistryFindByName(name);
    if (existing >= 0)
    {
        if (displayName != NULL && displayName[0] != '\0')
        {
            strncpy(g_techs[existing].display_name, displayName, sizeof(g_techs[existing].display_name) - 1);
        }
        return existing;
    }
    if (g_techCount >= MAX_TECHNOLOGIES)
    {
        return -1;
    }
    e = &g_techs[g_techCount];
    e->id = g_techCount;
    e->active = TRUE;
    strncpy(e->name, name, sizeof(e->name) - 1);
    strncpy(e->display_name, (displayName != NULL && displayName[0] != '\0') ? displayName : name, sizeof(e->display_name) - 1);
    g_techCount++;
    return e->id;
}

sdword techRegistryFindByName(const char *name)
{
    sdword i;
    ensureInit();
    if (name == NULL || name[0] == '\0')
    {
        return -1;
    }
    for (i = 0; i < g_techCount; i++)
    {
        if (g_techs[i].active && strcasecmp(g_techs[i].name, name) == 0)
        {
            return g_techs[i].id;
        }
    }
    return -1;
}

const char *techRegistryGetName(sdword techId)
{
    ensureInit();
    if (techId < 0 || techId >= g_techCount || !g_techs[techId].active)
    {
        return NULL;
    }
    return g_techs[techId].name;
}

bool32 factionLoadTechTreeFromText(FactionDef *faction, bool32 forCampaign, const char *tomlText)
{
    FactionTechTree *tree;
    char section[64] = "";
    const char *lineStart;
    bool32 touched = FALSE;

    ensureInit();
    if (faction == NULL || tomlText == NULL)
    {
        return FALSE;
    }
    tree = forCampaign ? &faction->sp_tech_tree : &faction->mp_tech_tree;

    lineStart = tomlText;
    while (*lineStart != '\0')
    {
        char line[1024];
        const char *nl = strchr(lineStart, '\n');
        size_t len = (nl != NULL) ? (size_t)(nl - lineStart) : strlen(lineStart);
        bool32 isArr = FALSE;
        char key[128], val[768];

        if (len >= sizeof(line)) len = sizeof(line) - 1;
        memcpy(line, lineStart, len);
        line[len] = '\0';
        lineStart = (nl != NULL) ? (nl + 1) : (lineStart + strlen(lineStart));

        if (hwTomlParseSection(line, section, sizeof(section), &isArr))
        {
            continue;
        }
        if (!hwTomlParseKeyValue(line, key, sizeof(key), val, sizeof(val)))
        {
            continue;
        }

        if (strcasecmp(section, "tech.times") == 0 ||
            (forCampaign && strcasecmp(section, "tech.sp.times") == 0) ||
            (!forCampaign && strcasecmp(section, "tech.mp.times") == 0))
        {
            sdword tid = techRegistryRegister(key, key);
            if (tid >= 0)
            {
                tree->tech_time_sec[tid] = hwTomlParseInt(val, 30);
                tree->tech_enabled[tid] = (tree->tech_time_sec[tid] >= 0) ? TRUE : FALSE;
                touched = TRUE;
            }
        }
        else if (strcasecmp(section, "tech.prereqs") == 0 ||
                 (forCampaign && strcasecmp(section, "tech.sp.prereqs") == 0) ||
                 (!forCampaign && strcasecmp(section, "tech.mp.prereqs") == 0))
        {
            sdword tid = techRegistryRegister(key, key);
            if (tid >= 0)
            {
                char reqNames[16][64];
                sdword n = hwTomlParseStringArray(val, &reqNames[0][0], 64, 16);
                sdword k;
                techBitsetClear(&tree->tech_prereqs[tid]);
                for (k = 0; k < n; k++)
                {
                    sdword reqId = techRegistryRegister(reqNames[k], reqNames[k]);
                    if (reqId >= 0)
                    {
                        techBitsetSet(&tree->tech_prereqs[tid], reqId);
                    }
                }
                tree->tech_enabled[tid] = TRUE;
                touched = TRUE;
            }
        }
        else if (strcasecmp(section, "tech.unlocks") == 0 ||
                 strcasecmp(section, "ship.prereqs") == 0 ||
                 (forCampaign && strcasecmp(section, "tech.sp.ship_prereqs") == 0) ||
                 (!forCampaign && strcasecmp(section, "tech.mp.ship_prereqs") == 0))
        {
            ShipType st = shipRegistryFindByName(key);
            if ((sdword)st == -1)
            {
                st = shipRegistryRegister(key, CLASS_Fighter, 0);
            }
            if ((sdword)st >= 0)
            {
                if (strcasecmp(val, "\"disabled\"") == 0 || strcasecmp(val, "disabled") == 0)
                {
                    tree->ship_disabled[st] = TRUE;
                }
                else
                {
                    char reqNames[16][64];
                    sdword n = hwTomlParseStringArray(val, &reqNames[0][0], 64, 16);
                    sdword k;
                    techBitsetClear(&tree->ship_tech_prereqs[st]);
                    for (k = 0; k < n; k++)
                    {
                        sdword reqId = techRegistryRegister(reqNames[k], reqNames[k]);
                        if (reqId >= 0)
                        {
                            techBitsetSet(&tree->ship_tech_prereqs[st], reqId);
                        }
                    }
                }
                touched = TRUE;
            }
        }
    }

    if (touched)
    {
        tree->configured = TRUE;
    }
    return touched;
}

void factionPlayerGrantTech(sdword playerIndex, sdword techId)
{
    ensureInit();
    if (playerIndex >= 0 && playerIndex < MAX_MULTIPLAYER_PLAYERS)
    {
        techBitsetSet(&g_playerTechs[playerIndex], techId);
    }
}

bool32 factionPlayerHasTech(sdword playerIndex, sdword techId)
{
    ensureInit();
    if (playerIndex < 0 || playerIndex >= MAX_MULTIPLAYER_PLAYERS)
    {
        return FALSE;
    }
    return techBitsetTest(&g_playerTechs[playerIndex], techId);
}

const TechBitset *factionPlayerGetTechBitset(sdword playerIndex)
{
    ensureInit();
    if (playerIndex < 0 || playerIndex >= MAX_MULTIPLAYER_PLAYERS)
    {
        return NULL;
    }
    return &g_playerTechs[playerIndex];
}

void factionPlayerResetTech(sdword playerIndex)
{
    ensureInit();
    if (playerIndex >= 0 && playerIndex < MAX_MULTIPLAYER_PLAYERS)
    {
        techBitsetClear(&g_playerTechs[playerIndex]);
    }
}

static TechBitset combinedPlayerTechs(sdword playerIndex, udword legacyHasTechMask)
{
    TechBitset combined = techBitsetFromLegacyMask(legacyHasTechMask);
    if (playerIndex >= 0 && playerIndex < MAX_MULTIPLAYER_PLAYERS)
    {
        sdword i;
        for (i = 0; i < TECH_BITSET_WORDS; i++)
        {
            combined.words[i] |= g_playerTechs[playerIndex].words[i];
        }
    }
    return combined;
}

bool32 factionCanPlayerBuildShip(sdword playerIndex, ShipRace race, bool32 isSinglePlayer, ShipType shipType, udword legacyHasTechMask)
{
    const FactionDef *f = factionGetById(race);
    const FactionTechTree *tree;
    TechBitset have;

    if ((sdword)shipType < 0 || (sdword)shipType >= g_shipCount)
    {
        return FALSE;
    }
    if (f == NULL)
    {
        return FALSE;
    }
    tree = isSinglePlayer ? &f->sp_tech_tree : &f->mp_tech_tree;
    if (!tree->configured)
    {
        return TRUE;
    }
    if (tree->ship_disabled[shipType])
    {
        return FALSE;
    }
    have = combinedPlayerTechs(playerIndex, legacyHasTechMask);
    return techBitsetContainsAll(&have, &tree->ship_tech_prereqs[shipType]);
}

bool32 factionCanPlayerResearchTech(sdword playerIndex, ShipRace race, bool32 isSinglePlayer, sdword techId, udword legacyHasTechMask)
{
    const FactionDef *f = factionGetById(race);
    const FactionTechTree *tree;
    TechBitset have;

    if (techId < 0 || techId >= g_techCount || f == NULL)
    {
        return FALSE;
    }
    tree = isSinglePlayer ? &f->sp_tech_tree : &f->mp_tech_tree;
    if (!tree->configured)
    {
        return FALSE;
    }
    if (!tree->tech_enabled[techId])
    {
        return FALSE;
    }
    have = combinedPlayerTechs(playerIndex, legacyHasTechMask);
    if (techBitsetTest(&have, techId))
    {
        return FALSE;
    }
    return techBitsetContainsAll(&have, &tree->tech_prereqs[techId]);
}

crc32 factionRegistryManifestHash(void)
{
    /* Compute deterministic hash over active factions, ship names/masks, and tech names */
    char scratch[256];
    crc32 acc = 0;
    sdword i;

    ensureInit();
    for (i = 0; i < g_factionCount; i++)
    {
        int n;
        if (!g_factions[i].active) continue;
        n = snprintf(scratch, sizeof(scratch), "F:%u:%s:%s:%d:%d;",
                     (unsigned)g_factions[i].id,
                     g_factions[i].internal_name,
                     g_factions[i].slug,
                     (int)g_factions[i].playable_in_skirmish,
                     (int)g_factions[i].playable_in_campaign);
        if (n > 0)
        {
            acc ^= crc32Compute(scratch, (unsigned int)n);
            acc = (acc << 5) | (acc >> 27);
        }
    }
    for (i = 0; i < g_shipCount; i++)
    {
        int n;
        if (!g_ships[i].active) continue;
        n = snprintf(scratch, sizeof(scratch), "S:%d:%s:%08x;",
                     i, g_ships[i].name, (unsigned)g_ships[i].allowed_factions_mask);
        if (n > 0)
        {
            acc ^= crc32Compute(scratch, (unsigned int)n);
            acc = (acc << 3) | (acc >> 29);
        }
    }
    for (i = 0; i < g_techCount; i++)
    {
        int n;
        if (!g_techs[i].active) continue;
        n = snprintf(scratch, sizeof(scratch), "T:%d:%s;", i, g_techs[i].name);
        if (n > 0)
        {
            acc ^= crc32Compute(scratch, (unsigned int)n);
            acc = (acc << 7) | (acc >> 25);
        }
    }
    return acc;
}
