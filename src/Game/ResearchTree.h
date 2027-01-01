#ifndef ___RESEARCHTREE_H
#define ___RESEARCHTREE_H

#include <stddef.h>
#include "Types.h"
#include "ObjTypes.h"
#include "ResearchAPI.h"

/*
 * Data-driven Research Tree descriptor (research_tree.toml).
 * Overrides ResearchDepend.script prerequisites, ship unlocks, research times,
 * display names, and icon paths per faction and mode (sp/mp/both). Any unknown
 * tech id is registered with Faction.c's dynamic techRegistry.
 */

#define RT_MAX_TECHS        128
#define RT_MAX_LIST_ITEMS   16
#define RT_NAME_MAX         64
#define RT_TEXT_MAX         128

typedef enum
{
    RT_MODE_BOTH = 0,
    RT_MODE_SP,
    RT_MODE_MP
} ResearchTreeMode;

typedef struct
{
    char id[RT_NAME_MAX];
    char display_name[RT_TEXT_MAX];
    char faction[32];                           /* "all", "r1", "r2", or faction slug */
    ResearchTreeMode mode;
    sdword time_sec;                            /* < 0 = keep default from ResearchDepend.script */
    char icon[RT_TEXT_MAX];
    bool32 disabled;

    sdword num_requires;
    char requires[RT_MAX_LIST_ITEMS][RT_NAME_MAX];

    sdword num_unlocks_ships;
    char unlocks_ships[RT_MAX_LIST_ITEMS][RT_NAME_MAX];
} ResearchTreeEntry;

typedef struct
{
    ResearchTreeEntry entries[RT_MAX_TECHS];
    sdword count;
} ResearchTreeDef;

void researchTreeInit(ResearchTreeDef *tree);
void researchTreeClear(ResearchTreeDef *tree);

bool32 researchTreeLoadFromText(ResearchTreeDef *tree, const char *tomlText);
bool32 researchTreeLoadFromFile(ResearchTreeDef *tree, const char *filePath);
size_t researchTreeSerializeToText(const ResearchTreeDef *tree, char *outBuf, size_t maxLen);
bool32 researchTreeSaveToFile(const ResearchTreeDef *tree, const char *filePath);

/* Query & mutation */
sdword researchTreeFindEntry(const ResearchTreeDef *tree, const char *id, const char *faction);
const ResearchTreeEntry *researchTreeGetEntry(const ResearchTreeDef *tree, sdword index);
ResearchTreeEntry *researchTreeAddOrGet(ResearchTreeDef *tree, const char *id, const char *faction);

/* Global active tree loaded from mods (applied after ResearchDepend.script) */
ResearchTreeDef *researchTreeGetActive(void);
sdword researchTreeDiscoverFromActiveMods(void);
void researchTreeApplyToTechStatics(const ResearchTreeDef *tree,
                                    ShipRace race,
                                    bool32 isSinglePlayer,
                                    TechStatics *techstat);

#endif
