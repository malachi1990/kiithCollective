#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "ClassDefs.h"
#include "Faction.h"
#include "ObjTypes.h"

static const char *kHiigaran =
    "[faction]\n"
    "id = \"hiigaran\"\n"
    "internal_name = \"Hiigaran\"\n"
    "display_name = \"Hiigaran Vaygr Alliance\"\n"
    "playable_in_skirmish = true\n"
    "playable_in_campaign = true\n"
    "fallback_asset_race = \"R1\"\n"
    "nis_suffix = \"hg\"\n"
    "build_regular = [\"HgScout\", \"HgInterceptor\"]\n"
    "build_capital = [\"HgBattlecruiser\"]\n"
    "[roles]\n"
    "scout = \"HgScout\"\n"
    "fighter = \"HgInterceptor\"\n"
    "[tech.times]\n"
    "tech_alpha = 10\n"
    "tech_omega = 20\n"
    "[tech.prereqs]\n"
    "tech_omega = [\"tech_alpha\"]\n"
    "[ship.prereqs]\n"
    "HgBattlecruiser = [\"tech_omega\"]\n";

static void test_builtin_factions(void)
{
    const FactionDef *r1, *r2;
    factionSystemInit();
    assert(factionGetCount() >= 6);
    r1 = factionGetById(R1);
    r2 = factionGetById(R2);
    assert(r1 != NULL && r2 != NULL);
    assert(strcmp(r1->internal_name, "R1") == 0);
    assert(strcmp(r2->internal_name, "R2") == 0);
    assert(factionFindBySlugOrName("R2") == r2);
    assert(factionFindBySlugOrName("nope") == NULL);
    assert(factionGetById(Traders) != NULL);
    assert(factionGetBuildList(R1, FALSE) == NULL);      /* built-ins keep the legacy tables */
    assert(factionGetPlayableCount(FALSE) >= 2);
}

static void test_register_custom_faction_and_ships(void)
{
    ShipRace id;
    const FactionDef *f;
    ShipType scout, bc;
    sdword before = shipRegistryGetCount();

    id = factionRegisterOrUpdateFromText(kHiigaran);
    assert((sdword)id >= 6);
    f = factionGetById(id);
    assert(f != NULL);
    assert(strcmp(f->display_name, "Hiigaran Vaygr Alliance") == 0);
    assert(f->playable_in_skirmish && f->playable_in_campaign);
    assert(f->fallback_asset_race == R1);
    assert(strcmp(f->nis_suffix, "hg") == 0);
    assert(factionFindBySlugOrName("hiigaran") == f);
    assert(factionFindBySlugOrName("Hiigaran") == f);

    /* updating by the same id does not duplicate */
    assert(factionRegisterOrUpdateFromText(kHiigaran) == id);

    /* custom ships live past the 59 built-in ship types */
    scout = shipRegistryFindByName("HgScout");
    bc = shipRegistryFindByName("HgBattlecruiser");
    assert((sdword)scout >= TOTAL_NUM_SHIPS);
    assert((sdword)bc >= TOTAL_NUM_SHIPS);
    assert(shipRegistryGetCount() > before);
    assert(strcmp(ShipTypeToStr(scout), "HgScout") == 0);
    assert(StrToShipType("HgScout") == scout);
    assert(strcmp(ShipRaceToStr(id), "Hiigaran") == 0);
    assert(StrToShipRace("Hiigaran") == id);

    /* base-game behaviour is unchanged by the additions */
    assert(StrToShipType("Mothership") == Mothership);
    assert(StrToShipRace("R2") == R2);
}

static void test_roles_and_equivalents(void)
{
    ShipRace hg = StrToShipRace("Hiigaran");
    ShipType scout = shipRegistryFindByName("HgScout");

    assert(factionResolveRole(hg, "scout") == scout);
    assert(factionResolveRole(hg, "fighter") == shipRegistryFindByName("HgInterceptor"));
    assert((sdword)factionResolveRole(hg, "dreadnought") == -1);
    assert(factionCanUseShip(hg, scout));
    assert(!factionCanUseShip(R1, scout));

    /* classic substitutions */
    assert(factionResolveEquivalentShip(CloakedFighter, R2) == DefenseFighter);
    assert(factionResolveEquivalentShip(DDDFrigate, R2) == DFGFrigate);
    assert(factionResolveEquivalentShip(DefenseFighter, R1) == CloakedFighter);
    assert(factionResolveEquivalentShip(LightInterceptor, R1) == LightInterceptor);
}

static void test_build_lists_and_cycling(void)
{
    ShipRace hg = StrToShipRace("Hiigaran");
    shipavailable *reg = factionGetBuildList(hg, FALSE);
    shipavailable *big = factionGetBuildList(hg, TRUE);
    sdword n = 0;
    bool32 sawScout = FALSE;

    assert(reg != NULL && big != NULL);
    while (reg[n].nJobs != -1)
    {
        if (reg[n].itemtype == ITEM_SHIP && reg[n].type == shipRegistryFindByName("HgScout"))
        {
            sawScout = TRUE;
        }
        n++;
        assert(n < FACTION_MAX_BUILD_ITEMS);
    }
    assert(sawScout);

    /* playable cycling visits every playable faction and wraps */
    {
        sdword total = factionGetPlayableCount(FALSE);
        ShipRace cur = factionGetPlayableByIndex(0, FALSE);
        sdword i;
        bool32 sawHg = FALSE;
        assert(total >= 3);
        for (i = 0; i < total; i++)
        {
            if (cur == hg) sawHg = TRUE;
            cur = factionCycleNextPlayable(cur, FALSE);
        }
        assert(sawHg);
        assert(cur == factionGetPlayableByIndex(0, FALSE));
    }
}

static void test_tech_bitset_beyond_32(void)
{
    TechBitset a, b;
    sdword i;
    techBitsetClear(&a);
    techBitsetClear(&b);
    techBitsetSet(&a, 3);
    techBitsetSet(&a, 40);
    techBitsetSet(&a, 255);
    assert(techBitsetTest(&a, 40) && techBitsetTest(&a, 255) && !techBitsetTest(&a, 41));
    techBitsetSet(&b, 40);
    assert(techBitsetContainsAll(&a, &b));
    techBitsetSet(&b, 100);
    assert(!techBitsetContainsAll(&a, &b));
    techBitsetClearBit(&a, 40);
    assert(!techBitsetTest(&a, 40));
    assert(techBitsetToLegacyMask(&a) == (1u << 3));
    {
        TechBitset legacy = techBitsetFromLegacyMask(0x80000001u);
        assert(techBitsetTest(&legacy, 0) && techBitsetTest(&legacy, 31) && !techBitsetTest(&legacy, 32));
    }

    /* register more techs than fit in 32 bits */
    for (i = 0; i < 70; i++)
    {
        char name[32];
        snprintf(name, sizeof(name), "bulk_tech_%d", (int)i);
        assert(techRegistryRegister(name, name) >= 0);
    }
    assert(techRegistryGetCount() > 64);
}

static void test_tech_tree_gates_ships(void)
{
    ShipRace hg = StrToShipRace("Hiigaran");
    ShipType bc = shipRegistryFindByName("HgBattlecruiser");
    ShipType scout = shipRegistryFindByName("HgScout");
    sdword alpha = techRegistryFindByName("tech_alpha");
    sdword omega = techRegistryFindByName("tech_omega");

    assert(alpha >= 0 && omega >= 0);
    factionPlayerResetTech(0);

    assert(factionCanPlayerBuildShip(0, hg, FALSE, scout, 0));       /* no prerequisites */
    assert(!factionCanPlayerBuildShip(0, hg, FALSE, bc, 0));         /* needs tech_omega */
    assert(!factionCanPlayerResearchTech(0, hg, FALSE, omega, 0));   /* needs tech_alpha first */
    assert(factionCanPlayerResearchTech(0, hg, FALSE, alpha, 0));

    factionPlayerGrantTech(0, alpha);
    assert(factionPlayerHasTech(0, alpha));
    assert(factionCanPlayerResearchTech(0, hg, FALSE, omega, 0));
    assert(!factionCanPlayerBuildShip(0, hg, FALSE, bc, 0));

    factionPlayerGrantTech(0, omega);
    assert(factionCanPlayerBuildShip(0, hg, FALSE, bc, 0));

    factionPlayerResetTech(0);
    assert(!factionPlayerHasTech(0, alpha));
}

static void test_manifest_hash(void)
{
    crc32 h1 = factionRegistryManifestHash();
    crc32 h2 = factionRegistryManifestHash();
    assert(h1 == h2);
    assert(factionRegisterOrUpdateFromText("[faction]\nid = \"another\"\ninternal_name = \"Another\"\n") != (ShipRace)-1);
    assert(factionRegistryManifestHash() != h1);
}

int main(void)
{
    test_builtin_factions();
    test_register_custom_faction_and_ships();
    test_roles_and_equivalents();
    test_build_lists_and_cycling();
    test_tech_bitset_beyond_32();
    test_tech_tree_gates_ships();
    test_manifest_hash();
    puts("test_factions: OK");
    return 0;
}
