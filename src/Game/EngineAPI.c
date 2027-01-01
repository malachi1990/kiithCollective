#include "EngineAPI.h"

#include <stdio.h>
#include <string.h>

#include "Campaign.h"
#include "Faction.h"
#include "MissionScript.h"
#include "ModManager.h"

static bool32 g_headless = FALSE;
static sdword g_headlessTicks = 600;
static bool32 g_simPaused = FALSE;
static sdword g_pendingSteps = 0;
static udword g_simTicks = 0;

static bool32 g_playtestActive = FALSE;
static LevelDoc g_playtestSnapshot;

void hwEngineSetHeadless(bool32 headless) { g_headless = headless; }
bool32 hwEngineIsHeadless(void) { return g_headless; }
void hwEngineSetHeadlessTicks(sdword ticks) { g_headlessTicks = (ticks > 0) ? ticks : 1; }
sdword hwEngineGetHeadlessTicks(void) { return g_headlessTicks; }

void hwEngineSetSimPaused(bool32 paused) { g_simPaused = paused; }
bool32 hwEngineIsSimPaused(void) { return g_simPaused; }

void hwEngineRequestSimSteps(sdword ticks)
{
    if (ticks > 0)
    {
        g_pendingSteps += ticks;
    }
}

bool32 hwEngineSimShouldRun(void)
{
    if (!g_simPaused)
    {
        g_simTicks++;
        return TRUE;
    }
    if (g_pendingSteps > 0)
    {
        g_pendingSteps--;
        g_simTicks++;
        return TRUE;
    }
    return FALSE;
}

udword hwEngineGetSimTickCount(void)
{
    return g_simTicks;
}

void hwEngineStepScriptTick(void)
{
    missionScriptTickActive(HW_ENGINE_TICK_SECONDS);
    g_simTicks++;
}

bool32 hwEngineBeginPlaytestSnapshot(const LevelDoc *doc)
{
    if (g_playtestActive || doc == NULL)
    {
        return FALSE;
    }
    if (!levelDocClone(&g_playtestSnapshot, doc))
    {
        return FALSE;
    }
    g_playtestActive = TRUE;
    return TRUE;
}

bool32 hwEngineEndPlaytestRestore(LevelDoc *docInOut)
{
    if (!g_playtestActive || docInOut == NULL)
    {
        return FALSE;
    }
    levelDocFree(docInOut);
    *docInOut = g_playtestSnapshot;                 /* take ownership of the snapshot */
    memset(&g_playtestSnapshot, 0, sizeof(g_playtestSnapshot));
    g_playtestActive = FALSE;
    missionScriptStopActive();
    return TRUE;
}

bool32 hwEnginePlaytestActive(void)
{
    return g_playtestActive;
}

static const char *s_smokeScript =
    "MISSION smoke\n"
    "FSM main ENTRY start\n"
    "  STATE start\n"
    "    INIT:\n"
    "      TimerStart t1 1.0; VarSet phase 0\n"
    "    WATCH:\n"
    "      TimerExpired t1 -> VarSet phase 1; Jump done\n"
    "  ENDSTATE\n"
    "  STATE done\n"
    "    WATCH:\n"
    "      Always -> CompleteMission\n"
    "  ENDSTATE\n"
    "ENDFSM\n";

int hwEngineRunHeadlessSmokeTest(sdword ticks)
{
    static MissionScriptVM vm;      /* ~10 MB: keep off the stack */
    sdword i;

    vfsInit();
    factionSystemInit();
    campaignSystemInit();
    modDiscoverInDirectory("GameData/Mods");
    modDiscoverInDirectory("Mods");
    if (modGetActiveCount() > 0)
    {
        factionDiscoverFromActiveMods();
        campaignDiscoverFromActiveMods();
    }
    if (factionGetCount() < 6 || campaignGetCount() < 1 || campaignGetActive() == NULL)
    {
        fprintf(stderr, "headless: registry init failed\n");
        return 1;
    }

    missionScriptVMInit(&vm);
    if (!missionScriptCompile(&vm, s_smokeScript) || !missionScriptStart(&vm, NULL))
    {
        fprintf(stderr, "headless: script compile/start failed\n");
        return 1;
    }
    for (i = 0; i < ticks; i++)
    {
        missionScriptTick(&vm, HW_ENGINE_TICK_SECONDS);
        g_simTicks++;
    }
    if (ticks >= 30 && !vm.mission_completed)
    {
        fprintf(stderr, "headless: script did not complete in %d ticks\n", (int)ticks);
        return 1;
    }
    printf("headless: ok (%d factions, %d campaigns, %d ticks)\n",
           (int)factionGetCount(), (int)campaignGetCount(), (int)ticks);
    return 0;
}
