#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "Faction.h"

/*
 * Robust faction selection test: does NOT assume exactly 2 factions.
 * Exercises the exact selection/cycling logic used by cpNewRace() in ColPick.c
 * against both the default registry and with extra skirmish-playable factions added.
 */
static ShipRace simulate_race_button(ShipRace current, const char *buttonName, bool32 forCampaign)
{
    sdword playableCount = factionGetPlayableCount(forCampaign);
    ShipRace firstPlayable = factionGetPlayableByIndex(0, forCampaign);

    if (strcmp(buttonName, "CP_RaceOne") == 0 || playableCount <= 1)
    {
        return firstPlayable;
    }
    if (playableCount > 2)
    {
        ShipRace next = factionCycleNextPlayable(current, forCampaign);
        if (next == firstPlayable)
        {
            next = factionCycleNextPlayable(next, forCampaign);
        }
        return next;
    }
    return factionGetPlayableByIndex(1, forCampaign);
}

static void verify_selection_for_mode(bool32 forCampaign)
{
    sdword playableCount = factionGetPlayableCount(forCampaign);
    ShipRace firstPlayable;
    ShipRace sel;
    sdword i;
    bool32 seen[MAX_FACTIONS];

    assert(playableCount >= 1);
    firstPlayable = factionGetPlayableByIndex(0, forCampaign);
    assert(factionGetById(firstPlayable) != NULL);

    /* CP_RaceOne always selects index 0 playable faction */
    sel = simulate_race_button(firstPlayable, "CP_RaceOne", forCampaign);
    assert(sel == firstPlayable);
    assert(factionGetById(sel) != NULL);

    if (playableCount == 1)
    {
        sel = simulate_race_button(sel, "CP_RaceTwo", forCampaign);
        assert(sel == firstPlayable);
        return;
    }

    /* CP_RaceTwo cycles through every non-first playable faction and wraps cleanly */
    memset(seen, 0, sizeof(seen));
    for (i = 0; i < playableCount - 1; i++)
    {
        sel = simulate_race_button(sel, "CP_RaceTwo", forCampaign);
        assert(factionGetById(sel) != NULL);
        assert(sel != firstPlayable);
        assert((sdword)sel >= 0 && (sdword)sel < MAX_FACTIONS);
        seen[(sdword)sel] = TRUE;
    }
    for (i = 1; i < playableCount; i++)
    {
        ShipRace expected = factionGetPlayableByIndex(i, forCampaign);
        assert(seen[(sdword)expected] == TRUE);
    }

    /* Wrapping back to CP_RaceOne restores firstPlayable */
    sel = simulate_race_button(sel, "CP_RaceOne", forCampaign);
    assert(sel == firstPlayable);
}

int main(void)
{
    static const char *kExtraFactionToml =
        "[faction]\n"
        "id = \"custom_skirmish_test\"\n"
        "display_name = \"Custom Test Faction\"\n"
        "internal_name = \"CustomTest\"\n"
        "fallback_asset_race = \"R1\"\n"
        "playable_in_skirmish = true\n"
        "playable_in_campaign = false\n";

    factionSystemInit();

    /* 1. Default registry (works for 2 or more playable factions) */
    verify_selection_for_mode(FALSE); /* skirmish */
    verify_selection_for_mode(TRUE);  /* campaign */

    /* 2. Dynamically add another skirmish-playable faction and verify cycling still covers all */
    {
        sdword beforeCount = factionGetPlayableCount(FALSE);
        assert(factionRegisterOrUpdateFromText(kExtraFactionToml) != (ShipRace)-1);
        assert(factionGetPlayableCount(FALSE) == beforeCount + 1);
        verify_selection_for_mode(FALSE);
    }

    printf("test_faction_selection: OK\n");
    return 0;
}
