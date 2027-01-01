#ifndef ___MISSIONSCRIPT_H
#define ___MISSIONSCRIPT_H

#include <stddef.h>
#include "Types.h"

#define MS_MAX_NAME_LEN             64
#define MS_MAX_TEXT_LEN             128
#define MS_MAX_FSMS                 16
#define MS_MAX_STATES_PER_FSM       16
#define MS_MAX_ACTIONS_PER_LIST     12
#define MS_MAX_RULES_PER_STATE      12
#define MS_MAX_CONDS_PER_RULE       4
#define MS_MAX_ACTIVE_FSMS          24
#define MS_MAX_VARS                 64
#define MS_MAX_TIMERS               32
#define MS_MAX_OBJECTIVES           16

typedef enum
{
    MS_COND_ALWAYS = 0,
    MS_COND_TIMER_EXPIRED,
    MS_COND_VAR_EQ,
    MS_COND_VAR_NE,
    MS_COND_VAR_GT,
    MS_COND_VAR_LT,
    MS_COND_TEAM_SHIPS_EQ,
    MS_COND_TEAM_SHIPS_LT,
    MS_COND_TEAM_SHIPS_GT,
    MS_COND_OBJECTIVE_DONE
} MissionScriptCondType;

typedef enum
{
    MS_ACT_NOP = 0,
    MS_ACT_JUMP,
    MS_ACT_SPAWN_FSM,
    MS_ACT_VAR_SET,
    MS_ACT_VAR_INC,
    MS_ACT_TIMER_START,
    MS_ACT_TIMER_STOP,
    MS_ACT_ADD_OBJECTIVE,
    MS_ACT_COMPLETE_OBJECTIVE,
    MS_ACT_POPUP_TEXT,
    MS_ACT_GIVE_RUS,
    MS_ACT_TEAM_ATTACK_PLAYER,
    MS_ACT_TEAM_MOVE_POINT,
    MS_ACT_COMPLETE_MISSION,
    MS_ACT_BRANCH_MISSION,
    MS_ACT_FAIL_MISSION
} MissionScriptActionType;

typedef struct
{
    MissionScriptCondType type;
    char arg_str[MS_MAX_NAME_LEN];
    sdword arg_int;
} MissionScriptCond;

typedef struct
{
    MissionScriptActionType type;
    char arg1[MS_MAX_NAME_LEN];
    char arg2[MS_MAX_TEXT_LEN];
    sdword arg_int;
    real32 arg_float;
} MissionScriptAction;

typedef struct
{
    sdword num_conds;
    MissionScriptCond conds[MS_MAX_CONDS_PER_RULE];
    sdword num_actions;
    MissionScriptAction actions[MS_MAX_ACTIONS_PER_LIST];
} MissionScriptRule;

typedef struct
{
    char name[MS_MAX_NAME_LEN];
    sdword num_init_actions;
    MissionScriptAction init_actions[MS_MAX_ACTIONS_PER_LIST];
    sdword num_watch_rules;
    MissionScriptRule watch_rules[MS_MAX_RULES_PER_STATE];
} MissionScriptStateDef;

typedef struct
{
    char name[MS_MAX_NAME_LEN];
    char entry_state[MS_MAX_NAME_LEN];
    sdword num_states;
    MissionScriptStateDef states[MS_MAX_STATES_PER_FSM];
} MissionScriptFSMDef;

typedef struct
{
    char mission_name[MS_MAX_NAME_LEN];
    sdword num_fsms;
    MissionScriptFSMDef fsms[MS_MAX_FSMS];
} MissionScriptProgram;

typedef struct
{
    bool32 active;
    char fsm_name[MS_MAX_NAME_LEN];
    char team_label[MS_MAX_NAME_LEN];
    char current_state[MS_MAX_NAME_LEN];
} MissionScriptActiveFSM;

typedef struct
{
    bool32 in_use;
    char name[MS_MAX_NAME_LEN];
    sdword value;
} MissionScriptVar;

typedef struct
{
    bool32 in_use;
    char name[MS_MAX_NAME_LEN];
    real32 duration_sec;
    real32 remaining_sec;
    bool32 running;
    bool32 expired;
} MissionScriptTimer;

typedef struct
{
    bool32 in_use;
    char id[MS_MAX_NAME_LEN];
    char text[MS_MAX_TEXT_LEN];
    bool32 completed;
} MissionScriptObjective;

typedef struct
{
    sdword (*getTeamShipCount)(const char *teamLabel, void *userData);
    void (*givePlayerRUs)(sdword amount, void *userData);
    void (*addObjective)(const char *id, const char *text, void *userData);
    void (*completeObjective)(const char *id, void *userData);
    void (*popupMessage)(const char *text, void *userData);
    void (*teamCommand)(const char *teamLabel, const char *cmd, const char *target, void *userData);
    void (*onMissionComplete)(const char *branchTrigger, void *userData);
    void (*onMissionFailed)(void *userData);
    void *userData;
} MissionScriptCallbacks;

typedef struct
{
    bool32 loaded;
    bool32 started;
    MissionScriptProgram program;

    sdword num_active_fsms;
    MissionScriptActiveFSM active_fsms[MS_MAX_ACTIVE_FSMS];

    sdword num_vars;
    MissionScriptVar vars[MS_MAX_VARS];

    sdword num_timers;
    MissionScriptTimer timers[MS_MAX_TIMERS];

    sdword num_objectives;
    MissionScriptObjective objectives[MS_MAX_OBJECTIVES];

    bool32 mission_completed;
    bool32 mission_failed;
    char triggered_branch[MS_MAX_NAME_LEN];
    char last_popup[MS_MAX_TEXT_LEN];
    sdword total_rus_granted;

    MissionScriptCallbacks callbacks;
} MissionScriptVM;

/* VM Lifecycle, Compilation & Execution */
void missionScriptVMInit(MissionScriptVM *vm);
void missionScriptVMSetCallbacks(MissionScriptVM *vm, const MissionScriptCallbacks *callbacks);
bool32 missionScriptCompile(MissionScriptVM *vm, const char *scriptText);
bool32 missionScriptStart(MissionScriptVM *vm, const char *entryFsmName);
void missionScriptTick(MissionScriptVM *vm, real32 dtSeconds);

/* State Inspection & Mutation Helpers */
void missionScriptSetVar(MissionScriptVM *vm, const char *name, sdword value);
sdword missionScriptGetVar(const MissionScriptVM *vm, const char *name, sdword defaultVal);
const MissionScriptTimer *missionScriptGetTimer(const MissionScriptVM *vm, const char *name);
const MissionScriptObjective *missionScriptGetObjective(const MissionScriptVM *vm, const char *id);
const char *missionScriptGetFSMState(const MissionScriptVM *vm, const char *fsmName);

/* Portable Name-Based Save / Load (immune to C function pointer layout & state reordering) */
size_t missionScriptSaveStateToText(const MissionScriptVM *vm, char *outBuf, size_t maxLen);
bool32 missionScriptLoadStateFromText(MissionScriptVM *vm, const char *stateText);

/* Engine-wide active runtime script hook (used by SinglePlayer / KAS / Editor) */
MissionScriptVM *missionScriptGetActiveVM(void);
bool32 missionScriptIsActiveRunning(void);
void missionScriptStopActive(void);
bool32 missionScriptStartActiveFromFile(const char *filePath, const MissionScriptCallbacks *callbacks);
void missionScriptTickActive(real32 dtSeconds);

#endif
