#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "Campaign.h"
#include "Faction.h"
#include "FEFlow.h"
#include "File.h"
#include "LevelDoc.h"
#include "Memory.h"
#include "MissionScript.h"
#include "ModManager.h"

#define STB_IMAGE_IMPLEMENTATION
#include "stb_image.h"

#define DEMO_MOD_ROOT  "../GameData/Mods/base_migrated_demo"
#define DEMO_MODS_PARENT "../GameData/Mods"
#define ORIG_BIG_PATH  "../GameData/Homeworld.big"

static const char *resolveDemoPath(const char *fromBuildDir, const char *fromRepoRoot)
{
    struct stat st;
    if (stat(fromBuildDir, &st) == 0)
    {
        return fromBuildDir;
    }
    return fromRepoRoot;
}

static void test_original_assets_still_intact(void)
{
    const char *bigPath = resolveDemoPath(ORIG_BIG_PATH, "GameData/Homeworld.big");
    const char *kasPath = resolveDemoPath("../src/Missions/SinglePlayer/Mission01.kas",
                                          "src/Missions/SinglePlayer/Mission01.kas");
    struct stat st;

    assert(stat(bigPath, &st) == 0);
    assert(st.st_size == 63838917L);

    assert(stat(kasPath, &st) == 0);
    assert(st.st_size > 100000L);
}

static void test_migrated_mod_discovery_factions_and_campaigns(void)
{
    const char *modsParent = resolveDemoPath(DEMO_MODS_PARENT, "GameData/Mods");
    const CampaignDef *classic, *demo;
    const CampaignMissionDef *m13, *m14, *km1;
    sdword md1Mt, repairTech, heavyGuns;

    modResetAll();
    vfsInit();
    factionSystemReset();
    campaignSystemReset();

    assert(modDiscoverInDirectory(modsParent) >= 1);
    assert(modGetActiveCount() >= 1);
    assert(factionDiscoverFromActiveMods() == 6);
    assert(campaignDiscoverFromActiveMods() == 2);

    /* Verify ResearchDepend.script tech prerequisites migrated onto R1 */
    md1Mt = techRegistryFindByName("MassDrive1Mt");
    repairTech = techRegistryFindByName("RepairTech");
    heavyGuns = techRegistryFindByName("HeavyGuns");
    assert(md1Mt >= 0 && repairTech >= 0 && heavyGuns >= 0);

    factionPlayerResetTech(0);
    assert(!factionCanPlayerBuildShip(0, R1, TRUE, HeavyCruiser, 0));
    factionPlayerGrantTech(0, md1Mt);
    factionPlayerGrantTech(0, repairTech);
    assert(!factionCanPlayerBuildShip(0, R1, TRUE, HeavyCruiser, 0));
    factionPlayerGrantTech(0, heavyGuns);
    assert(factionCanPlayerBuildShip(0, R1, TRUE, HeavyCruiser, 0));

    /* Verify migrated homeworld_classic.toml properties from SinglePlayer.script */
    classic = campaignFindById("homeworld_classic");
    assert(classic != NULL);
    assert(classic->starting_rus == 750);
    assert(classic->num_missions == 16);
    m13 = campaignFindMission(classic, "mission13");
    m14 = campaignFindMission(classic, "mission14");
    assert(m13 != NULL && m13->render_stars == FALSE);
    assert(m14 != NULL && fabsf(m14->sphere_radius_override - 71500.0f) < 1.0f);

    /* Verify standalone runtime .kscript demo campaign executes end-to-end */
    demo = campaignFindById("gardens_of_kadesh_demo");
    assert(demo != NULL && demo->num_missions == 2);
    assert(campaignSetActive("gardens_of_kadesh_demo"));
    km1 = campaignGetCurrentMission();
    assert(km1 != NULL && strcmp(km1->id, "kadesh_m01") == 0);

    {
        char kscriptPath[512];
        const char *modRoot = resolveDemoPath(DEMO_MOD_ROOT, "GameData/Mods/base_migrated_demo");
        int tick;
        MissionScriptVM *vm;

        snprintf(kscriptPath, sizeof(kscriptPath), "%s/campaigns/kadesh_m01.kscript", modRoot);
        assert(missionScriptStartActiveFromFile(kscriptPath, NULL));
        vm = missionScriptGetActiveVM();
        assert(strcmp(missionScriptGetFSMState(vm, "MissionFlow"), "HarvestingPhase") == 0);

        for (tick = 0; tick < 30; tick++)
        {
            missionScriptTickActive(1.0f);
        }
        assert(vm->mission_completed == TRUE);
        assert(strcmp(vm->triggered_branch, "nebula_cleansed") == 0);
        assert(vm->total_rus_granted == 500);
        missionScriptStopActive();
    }
}

static void test_converted_fescreens_pngs_and_levels(void)
{
    const char *modRoot = resolveDemoPath(DEMO_MOD_ROOT, "GameData/Mods/base_migrated_demo");
    static const char *s_uiFiles[] = {
        "feman/construction_manager.fescreen",
        "feman/research_manager.fescreen",
        "feman/front_end.fescreen",
        "feman/multiplayer_game.fescreen"
    };
    static const char *s_pngFiles[] = {
        "feman/texdecorative/region_hw_logo.png",
        "researchgui/race1/gravitywellgeneratortech_icon.png",
        "r1/mothership/rl0/lod0/bridgetop.png"
    };
    size_t i;
    char resolved[512];
    LevelDoc m13Doc;

    /* VFS case-insensitive resolution into the migrated mod */
    assert(vfsResolveReadPath("FEMan/Construction_Manager.fescreen", resolved, sizeof(resolved)));
    assert(vfsResolveReadPath("FEMan/TexDecorative/Region_HW_Logo.png", resolved, sizeof(resolved)));

    /* Parse converted retail .fescreen files into live fibfileheader arenas */
    for (i = 0; i < sizeof(s_uiFiles) / sizeof(s_uiFiles[0]); i++)
    {
        char full[512];
        void *buf = NULL;
        sdword len;
        fibfileheader *hdr;
        fescreen *sc;

        snprintf(full, sizeof(full), "%s/%s", modRoot, s_uiFiles[i]);
        len = fileLoadAlloc(full, &buf, 0);
        assert(len > 0 && buf != NULL);
        hdr = feParseTextScreens((const char *)buf);
        memFree(buf);
        assert(hdr != NULL);
        assert(hdr->nScreens >= 1);
        sc = (fescreen *)((ubyte *)hdr + sizeof(fibfileheader));
        assert(sc[0].name != NULL && sc[0].name[0] != '\0');
        assert(sc[0].nAtoms >= 1);
        if (strstr(s_uiFiles[i], "front_end.fescreen") != NULL)
        {
            sdword si, ai;
            bool32 foundNext = FALSE, foundName = FALSE;
            for (si = 0; si < (sdword)hdr->nScreens; si++)
            {
                if (strcmp(sc[si].name, "Create_new_game") == 0)
                {
                    for (ai = 0; ai < (sdword)sc[si].nAtoms; ai++)
                    {
                        if (sc[si].atoms[ai].name != NULL)
                        {
                            if (strcmp(sc[si].atoms[ai].name, "FE_NextCampaign") == 0) foundNext = TRUE;
                            if (strcmp(sc[si].atoms[ai].name, "FE_DrawCampaignName") == 0) foundName = TRUE;
                        }
                    }
                }
            }
            assert(foundNext && foundName);
        }
        memFree(hdr);
    }

    /* Decode converted .png textures */
    for (i = 0; i < sizeof(s_pngFiles) / sizeof(s_pngFiles[0]); i++)
    {
        char full[512];
        int w = 0, h = 0, comp = 0;
        unsigned char *pixels;

        if (!vfsResolveReadPath(s_pngFiles[i], full, sizeof(full)))
        {
            snprintf(full, sizeof(full), "%s/%s", modRoot, s_pngFiles[i]);
        }
        pixels = stbi_load(full, &w, &h, &comp, 4);
        assert(pixels != NULL);
        assert(w > 0 && h > 0);
        stbi_image_free(pixels);
    }

    /* Load migrated Mission 13 .mission file and verify RenderStars = 0 */
    {
        char m13Path[512];
        snprintf(m13Path, sizeof(m13Path), "%s/singleplayer/mission13/mission13.mission", modRoot);
        assert(levelDocLoadFromFile(&m13Doc, m13Path));
        assert(levelDocGetPropInt(&m13Doc, "SongNumber", -1) == 7);
        assert(levelDocGetPropInt(&m13Doc, "RenderStars", 1) == 0);
        assert(levelDocCountKind(&m13Doc, LD_MISSION_SPHERE) >= 1);
        levelDocFree(&m13Doc);
    }

    /* Resetting VFS/mods cleanly restores fallback to built-in / original assets */
    modResetAll();
    factionSystemReset();
    campaignSystemReset();
    assert(modGetActiveCount() == 0);
    assert(campaignGetCount() == 1 && campaignIsClassicActive());
}

int main(void)
{
    test_original_assets_still_intact();
    test_migrated_mod_discovery_factions_and_campaigns();
    test_converted_fescreens_pngs_and_levels();
    puts("test_migrated_assets: OK");
    return 0;
}
