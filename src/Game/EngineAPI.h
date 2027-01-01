#ifndef ___ENGINEAPI_H
#define ___ENGINEAPI_H

#include <stddef.h>
#include "Types.h"
#include "LevelDoc.h"

/*
 * Engine lifecycle API: separates "simulate" from "render" so tools (the editor,
 * CI, mod validators) can drive the engine without a window.
 */

/* Headless mode: no SDL window / GL context. */
void hwEngineSetHeadless(bool32 headless);
bool32 hwEngineIsHeadless(void);
void hwEngineSetHeadlessTicks(sdword ticks);
sdword hwEngineGetHeadlessTicks(void);

/* Simulation pause + single-step. The universe update task consults hwEngineSimShouldRun(). */
void hwEngineSetSimPaused(bool32 paused);
bool32 hwEngineIsSimPaused(void);
void hwEngineRequestSimSteps(sdword ticks);
bool32 hwEngineSimShouldRun(void);      /* call once per sim tick; consumes a queued step when paused */
udword hwEngineGetSimTickCount(void);

/* Deterministic data-layer step used by headless runs and the editor playtest:
   advances the active MissionScript VM by one fixed tick. */
void hwEngineStepScriptTick(void);
#define HW_ENGINE_TICK_SECONDS 0.1f

/* Playtest snapshot/restore (editor "Play from here"). */
bool32 hwEngineBeginPlaytestSnapshot(const LevelDoc *doc);
bool32 hwEngineEndPlaytestRestore(LevelDoc *docInOut);
bool32 hwEnginePlaytestActive(void);

/* Headless smoke test: initializes registries, loads campaigns, runs ticks.
   Returns process exit code (0 = success). */
int hwEngineRunHeadlessSmokeTest(sdword ticks);

#endif
