#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "Faction.h"
#include "ResearchTree.h"

static const char *kSampleResearchToml =
    "# Mod research tree overrides\n"
    "\n"
    "[[tech]]\n"
    "id = \"IonWeapons\"\n"
    "display_name = \"Heavy Ion Beams\"\n"
    "faction = \"r1\"\n"
    "mode = \"mp\"\n"
    "time_sec = 45\n"
    "icon = \"ionweapons_icon.png\"\n"
    "requires = [\"Chassis2\", \"FireControl\"]\n"
    "unlocks_ships = [\"IonCannonFrigate\"]\n"
    "\n"
    "[[tech]]\n"
    "id = \"CloakGeneratorTech\"\n"
    "faction = \"all\"\n"
    "mode = \"both\"\n"
    "disabled = true\n"
    "\n"
    "[[tech]]\n"
    "id = \"CustomShields\"\n"
    "display_name = \"Experimental Shields\"\n"
    "faction = \"r2\"\n"
    "mode = \"sp\"\n"
    "time_sec = 90\n"
    "requires = [\"Chassis3\"]\n";

int main(void)
{
    ResearchTreeDef tree;
    TechStatics mpR1, spR1, spR2;
    char buf[4096];
    size_t len;
    const char *tmpPath = "/tmp/test_research_tree.toml";
    ResearchTreeDef reloaded;

    factionSystemInit();
    researchTreeInit(&tree);

    /* Parse TOML */
    assert(researchTreeLoadFromText(&tree, kSampleResearchToml));
    assert(tree.count == 3);
    assert(techRegistryFindByName("CustomShields") >= 0);

    /* Apply to MP R1: IonWeapons overridden, CloakGeneratorTech disabled */
    memset(&mpR1, 0, sizeof(mpR1));
    researchTreeApplyToTechStatics(&tree, R1, FALSE, &mpR1);
    assert(mpR1.TimeToComplete[IonWeapons] == 45);
    assert(mpR1.TechNeededToResearch[IonWeapons] == (TechToBit(Chassis2) | TechToBit(FireControl)));
    assert((mpR1.TechNeededToBuildShip[IonCannonFrigate] & TechToBit(IonWeapons)) != 0);
    assert(mpR1.TechNeededToResearch[CloakGeneratorTech] == RM_Disabled);

    /* Apply to SP R1: MP-only IonWeapons must NOT apply, CloakGeneratorTech still disabled */
    memset(&spR1, 0, sizeof(spR1));
    spR1.TimeToComplete[IonWeapons] = 120;
    researchTreeApplyToTechStatics(&tree, R1, TRUE, &spR1);
    assert(spR1.TimeToComplete[IonWeapons] == 120);
    assert(spR1.TechNeededToResearch[CloakGeneratorTech] == RM_Disabled);

    /* Apply to SP R2: R1-only IonWeapons must NOT apply */
    memset(&spR2, 0, sizeof(spR2));
    spR2.TimeToComplete[IonWeapons] = 99;
    researchTreeApplyToTechStatics(&tree, R2, TRUE, &spR2);
    assert(spR2.TimeToComplete[IonWeapons] == 99);

    /* Round-trip serialize & file save/reload */
    len = researchTreeSerializeToText(&tree, buf, sizeof(buf));
    assert(len > 0);
    assert(strstr(buf, "id = \"IonWeapons\"") != NULL);
    assert(strstr(buf, "disabled = true") != NULL);
    assert(strstr(buf, "unlocks_ships = [\"IonCannonFrigate\"]") != NULL);

    assert(researchTreeSaveToFile(&tree, tmpPath));
    researchTreeInit(&reloaded);
    assert(researchTreeLoadFromFile(&reloaded, tmpPath));
    assert(reloaded.count == 3);
    assert(reloaded.entries[0].time_sec == 45);
    assert(reloaded.entries[1].disabled == TRUE);
    remove(tmpPath);

    printf("test_research_tree: OK\n");
    return 0;
}
