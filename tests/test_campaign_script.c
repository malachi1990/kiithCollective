#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "Campaign.h"
#include "Faction.h"
#include "MissionScript.h"

static MissionScriptVM g_vm1;
static MissionScriptVM g_vm2;

typedef struct
{
    sdword raidersAlive;
    sdword rusGranted;
    sdword objectivesAdded;
    sdword objectivesCompleted;
    char lastBranch[64];
    bool32 failed;
} MockWorld;

static sdword mockGetTeamShips(const char *teamLabel, void *userData)
{
    MockWorld *w = (MockWorld *)userData;
    if (strcmp(teamLabel, "Raiders") == 0)
    {
        return w->raidersAlive;
    }
    return 0;
}

static void mockGiveRUs(sdword amount, void *userData)
{
    MockWorld *w = (MockWorld *)userData;
    w->rusGranted += amount;
}

static void mockAddObj(const char *id, const char *text, void *userData)
{
    MockWorld *w = (MockWorld *)userData;
    (void)id;
    (void)text;
    w->objectivesAdded++;
}

static void mockCompleteObj(const char *id, void *userData)
{
    MockWorld *w = (MockWorld *)userData;
    (void)id;
    w->objectivesCompleted++;
}

static void mockCompleteMission(const char *branchTrigger, void *userData)
{
    MockWorld *w = (MockWorld *)userData;
    snprintf(w->lastBranch, sizeof(w->lastBranch), "%s", branchTrigger != NULL ? branchTrigger : "");
}

static void mockFailMission(void *userData)
{
    MockWorld *w = (MockWorld *)userData;
    w->failed = TRUE;
}

static void test_classic_and_custom_campaigns(void)
{
    const CampaignDef *classic;
    const CampaignMissionDef *m13, *m14, *cur;
    char nisFile[128], scriptFile[128];
    bool32 centre = FALSE;
    char serialized[8192];

    const char *kadeshToml =
        "[campaign]\n"
        "id = \"gardens_of_kadesh\"\n"
        "name = \"The Gardens of Kadesh\"\n"
        "author = \"ModTeam\"\n"
        "version = \"1.2\"\n"
        "starting_rus = 1200\n"
        "carryover_fleet = true\n"
        "allowed_factions = [\"R1\", \"P2\"]\n"
        "entry_mission = \"m01_arrival\"\n"
        "\n"
        "[[missions]]\n"
        "id = \"m01_arrival\"\n"
        "title = \"Arrival at the Nebula\"\n"
        "directory = \"Campaigns/Kadesh/M01/\"\n"
        "level_file = \"M01.level\"\n"
        "script_file = \"M01.kscript\"\n"
        "next_mission = \"m02_cathedral\"\n"
        "intro_nis = \"Nis/m01_intro_\"\n"
        "nis_relative_to_mothership = true\n"
        "render_stars = false\n"
        "sphere_radius_override = 42000.0\n"
        "branches = [\"spared_pod:m02_ally\", \"destroyed_pod:m02_cathedral\"]\n"
        "\n"
        "[[missions]]\n"
        "id = \"m02_ally\"\n"
        "title = \"Uneasy Truce\"\n"
        "level_file = \"Campaigns/Kadesh/M02A/M02A.level\"\n"
        "\n"
        "[[missions]]\n"
        "id = \"m02_cathedral\"\n"
        "title = \"Cathedral Assault\"\n"
        "level_file = \"Campaigns/Kadesh/M02B/M02B.level\"\n";

    campaignSystemReset();
    assert(campaignGetCount() == 1);
    assert(campaignIsClassicActive());

    classic = campaignGetActive();
    assert(classic != NULL && classic->num_missions == 16);
    m13 = campaignFindMission(classic, "mission13");
    m14 = campaignFindMission(classic, "mission14");
    assert(m13 != NULL && m13->render_stars == FALSE);
    assert(m14 != NULL && m14->sphere_radius_override > 49999.0f);

    /* Register custom branching campaign */
    assert(campaignRegisterFromText(kadeshToml));
    assert(campaignGetCount() == 2);
    assert(campaignSetActive("gardens_of_kadesh"));
    assert(!campaignIsClassicActive());

    cur = campaignGetCurrentMission();
    assert(cur != NULL && strcmp(cur->id, "m01_arrival") == 0);
    assert(!campaignCurrentMissionRenderStars());
    assert(campaignCurrentMissionSphereOverride() > 41999.0f);

    /* Faction-specific NIS resolution */
    assert(campaignResolveNISForFaction(cur, FALSE, R1, nisFile, sizeof(nisFile), scriptFile, sizeof(scriptFile), &centre));
    assert(strcmp(nisFile, "Nis/m01_intro_r1.nis") == 0);
    assert(strcmp(scriptFile, "Nis/m01_intro_r1.script") == 0);
    assert(centre == TRUE);

    assert(campaignResolveNISForFaction(cur, FALSE, R2, nisFile, sizeof(nisFile), scriptFile, sizeof(scriptFile), &centre));
    assert(strcmp(nisFile, "Nis/m01_intro_r2.nis") == 0);

    /* Branch transition */
    cur = campaignTriggerBranch("spared_pod");
    assert(cur != NULL && strcmp(cur->id, "m02_ally") == 0);
    assert(strcmp(cur->directory, "Campaigns/Kadesh/M02A/") == 0);
    assert(strcmp(cur->level_file, "M02A.level") == 0);

    /* Linear progression from entry */
    assert(campaignStartNew());
    cur = campaignAdvanceNext();
    assert(cur != NULL && strcmp(cur->id, "m02_cathedral") == 0);

    /* Campaign TOML serialization round-trip */
    assert(campaignSerializeToText(campaignGetActive(), serialized, sizeof(serialized)) > 0);
    assert(strstr(serialized, "id = \"gardens_of_kadesh\"") != NULL);
    assert(strstr(serialized, "spared_pod:m02_ally") != NULL);
}

static void test_mission_script_execution_and_portable_save(void)
{
    MockWorld world;
    MissionScriptCallbacks cbs;
    char savedState[4096];

    const char *scriptV1 =
        "MISSION \"AmbushAtKadesh\"\n"
        "FSM \"Main\" ENTRY \"Briefing\"\n"
        "  STATE \"Briefing\"\n"
        "    INIT:\n"
        "      VarSet \"stage\" 1\n"
        "      TimerStart \"intro_wait\" 2.0\n"
        "      AddObjective \"repel\" \"Repel the Kadesh swarmers\"\n"
        "    WATCH:\n"
        "      WHEN TimerExpired \"intro_wait\" -> GiveRUs 350; SpawnFSM \"EnemyAI\" \"Raiders\"; Jump \"Combat\"\n"
        "  ENDSTATE\n"
        "  STATE \"Combat\"\n"
        "    INIT:\n"
        "      VarSet \"stage\" 2\n"
        "      PopupText \"Swarmers inbound!\"\n"
        "    WATCH:\n"
        "      WHEN TeamShipsLt \"Raiders\" 1 -> CompleteObjective \"repel\"; BranchMission \"raiders_routed\"\n"
        "  ENDSTATE\n"
        "ENDFSM\n"
        "\n"
        "FSM \"EnemyAI\" ENTRY \"Engage\"\n"
        "  STATE \"Engage\"\n"
        "    INIT:\n"
        "      TeamAttackPlayer\n"
        "    WATCH:\n"
        "      WHEN Always -> VarInc \"ai_ticks\" 1\n"
        "  ENDSTATE\n"
        "ENDFSM\n";

    /* Modified v2 script: states reordered, new state inserted at top of FSM (would break C function-pointer index saves!) */
    const char *scriptV2Reordered =
        "MISSION \"AmbushAtKadesh\"\n"
        "FSM \"Main\" ENTRY \"NewPrologue\"\n"
        "  STATE \"NewPrologue\"\n"
        "    INIT:\n"
        "      VarSet \"stage\" 0\n"
        "  ENDSTATE\n"
        "  STATE \"Combat\"\n"
        "    WATCH:\n"
        "      WHEN TeamShipsLt \"Raiders\" 1 -> CompleteObjective \"repel\"; BranchMission \"raiders_routed\"\n"
        "  ENDSTATE\n"
        "  STATE \"Briefing\"\n"
        "  ENDSTATE\n"
        "ENDFSM\n"
        "FSM \"EnemyAI\" ENTRY \"Engage\"\n"
        "  STATE \"Retreat\"\n"
        "  ENDSTATE\n"
        "  STATE \"Engage\"\n"
        "    WATCH:\n"
        "      WHEN Always -> VarInc \"ai_ticks\" 1\n"
        "  ENDSTATE\n"
        "ENDFSM\n";

    memset(&world, 0, sizeof(world));
    world.raidersAlive = 5;

    memset(&cbs, 0, sizeof(cbs));
    cbs.getTeamShipCount = mockGetTeamShips;
    cbs.givePlayerRUs = mockGiveRUs;
    cbs.addObjective = mockAddObj;
    cbs.completeObjective = mockCompleteObj;
    cbs.onMissionComplete = mockCompleteMission;
    cbs.onMissionFailed = mockFailMission;
    cbs.userData = &world;

    missionScriptVMInit(&g_vm1);
    missionScriptVMSetCallbacks(&g_vm1, &cbs);
    assert(missionScriptCompile(&g_vm1, scriptV1));
    assert(missionScriptStart(&g_vm1, NULL));

    assert(strcmp(missionScriptGetFSMState(&g_vm1, "Main"), "Briefing") == 0);
    assert(missionScriptGetVar(&g_vm1, "stage", 0) == 1);
    assert(world.objectivesAdded == 1);

    /* Advance 1.0s: timer not yet expired */
    missionScriptTick(&g_vm1, 1.0f);
    assert(strcmp(missionScriptGetFSMState(&g_vm1, "Main"), "Briefing") == 0);

    /* Advance another 1.1s: timer expires -> RUs granted, EnemyAI spawned, Main jumps to Combat */
    missionScriptTick(&g_vm1, 1.1f);
    assert(strcmp(missionScriptGetFSMState(&g_vm1, "Main"), "Combat") == 0);
    assert(strcmp(missionScriptGetFSMState(&g_vm1, "EnemyAI"), "Engage") == 0);
    assert(world.rusGranted == 350);
    assert(missionScriptGetVar(&g_vm1, "stage", 0) == 2);
    assert(strcmp(g_vm1.last_popup, "Swarmers inbound!") == 0);

    missionScriptTick(&g_vm1, 0.1f);
    assert(missionScriptGetVar(&g_vm1, "ai_ticks", 0) >= 1);

    /* Save mid-combat state by string name */
    assert(missionScriptSaveStateToText(&g_vm1, savedState, sizeof(savedState)) > 0);
    assert(strstr(savedState, "ACTIVE_FSM \"Main\" \"\" \"Combat\"") != NULL);

    /* Load saved state into the REORDERED v2 script! */
    missionScriptVMInit(&g_vm2);
    missionScriptVMSetCallbacks(&g_vm2, &cbs);
    assert(missionScriptCompile(&g_vm2, scriptV2Reordered));
    assert(missionScriptLoadStateFromText(&g_vm2, savedState));

    assert(strcmp(missionScriptGetFSMState(&g_vm2, "Main"), "Combat") == 0);
    assert(strcmp(missionScriptGetFSMState(&g_vm2, "EnemyAI"), "Engage") == 0);
    assert(missionScriptGetVar(&g_vm2, "stage", 0) == 2);
    assert(!g_vm2.mission_completed);

    /* Destroy remaining raiders and tick -> objective completes and mission branches */
    world.raidersAlive = 0;
    missionScriptTick(&g_vm2, 0.1f);
    assert(g_vm2.mission_completed);
    assert(strcmp(g_vm2.triggered_branch, "raiders_routed") == 0);
    assert(strcmp(world.lastBranch, "raiders_routed") == 0);
    assert(world.objectivesCompleted == 1);
    assert(missionScriptGetObjective(&g_vm2, "repel")->completed == TRUE);
}

int main(void)
{
    test_classic_and_custom_campaigns();
    test_mission_script_execution_and_portable_save();
    puts("test_campaign_script: OK");
    return 0;
}
