#include "MissionScript.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "File.h"
#include "Memory.h"
#include "ModManager.h"

static MissionScriptVM g_activeVM;

static void msCopyStr(char *dst, size_t maxLen, const char *src)
{
    size_t n;
    if (maxLen == 0)
    {
        return;
    }
    if (src == NULL)
    {
        dst[0] = '\0';
        return;
    }
    n = strlen(src);
    if (n >= maxLen)
    {
        n = maxLen - 1;
    }
    memcpy(dst, src, n);
    dst[n] = '\0';
}

/* Tokenizes whitespace-separated tokens while preserving quoted strings */
static sdword msTokenize(const char *line, char tokens[][MS_MAX_TEXT_LEN], sdword maxTokens)
{
    const char *p = line;
    sdword count = 0;

    while (*p != '\0' && count < maxTokens)
    {
        size_t ti = 0;
        while (*p != '\0' && isspace((unsigned char)*p))
        {
            p++;
        }
        if (*p == '\0' || *p == '#' || (*p == '/' && p[1] == '/'))
        {
            break;
        }

        if (*p == '"')
        {
            p++;
            while (*p != '\0' && *p != '"')
            {
                if (*p == '\\' && p[1] != '\0')
                {
                    p++;
                }
                if (ti + 1 < MS_MAX_TEXT_LEN)
                {
                    tokens[count][ti++] = *p;
                }
                p++;
            }
            if (*p == '"')
            {
                p++;
            }
        }
        else
        {
            while (*p != '\0' && !isspace((unsigned char)*p))
            {
                if (*p == '#' || (*p == '/' && p[1] == '/'))
                {
                    break;
                }
                if (ti + 1 < MS_MAX_TEXT_LEN)
                {
                    tokens[count][ti++] = *p;
                }
                p++;
            }
        }
        tokens[count][ti] = '\0';
        count++;
    }
    return count;
}

static bool32 msParseActionText(const char *raw, MissionScriptAction *outAct)
{
    char tokens[6][MS_MAX_TEXT_LEN];
    sdword n = msTokenize(raw, tokens, 6);

    memset(outAct, 0, sizeof(*outAct));
    if (n <= 0)
    {
        return FALSE;
    }

    if (strcasecmp(tokens[0], "Jump") == 0 && n >= 2)
    {
        outAct->type = MS_ACT_JUMP;
        msCopyStr(outAct->arg1, sizeof(outAct->arg1), tokens[1]);
        return TRUE;
    }
    if (strcasecmp(tokens[0], "SpawnFSM") == 0 && n >= 2)
    {
        outAct->type = MS_ACT_SPAWN_FSM;
        msCopyStr(outAct->arg1, sizeof(outAct->arg1), tokens[1]);
        if (n >= 3)
        {
            msCopyStr(outAct->arg2, sizeof(outAct->arg2), tokens[2]);
        }
        return TRUE;
    }
    if (strcasecmp(tokens[0], "VarSet") == 0 && n >= 3)
    {
        outAct->type = MS_ACT_VAR_SET;
        msCopyStr(outAct->arg1, sizeof(outAct->arg1), tokens[1]);
        outAct->arg_int = (sdword)strtol(tokens[2], NULL, 10);
        return TRUE;
    }
    if (strcasecmp(tokens[0], "VarInc") == 0 && n >= 2)
    {
        outAct->type = MS_ACT_VAR_INC;
        msCopyStr(outAct->arg1, sizeof(outAct->arg1), tokens[1]);
        outAct->arg_int = (n >= 3) ? (sdword)strtol(tokens[2], NULL, 10) : 1;
        return TRUE;
    }
    if (strcasecmp(tokens[0], "TimerStart") == 0 && n >= 3)
    {
        outAct->type = MS_ACT_TIMER_START;
        msCopyStr(outAct->arg1, sizeof(outAct->arg1), tokens[1]);
        outAct->arg_float = (real32)strtod(tokens[2], NULL);
        return TRUE;
    }
    if (strcasecmp(tokens[0], "TimerStop") == 0 && n >= 2)
    {
        outAct->type = MS_ACT_TIMER_STOP;
        msCopyStr(outAct->arg1, sizeof(outAct->arg1), tokens[1]);
        return TRUE;
    }
    if (strcasecmp(tokens[0], "AddObjective") == 0 && n >= 3)
    {
        outAct->type = MS_ACT_ADD_OBJECTIVE;
        msCopyStr(outAct->arg1, sizeof(outAct->arg1), tokens[1]);
        msCopyStr(outAct->arg2, sizeof(outAct->arg2), tokens[2]);
        return TRUE;
    }
    if (strcasecmp(tokens[0], "CompleteObjective") == 0 && n >= 2)
    {
        outAct->type = MS_ACT_COMPLETE_OBJECTIVE;
        msCopyStr(outAct->arg1, sizeof(outAct->arg1), tokens[1]);
        return TRUE;
    }
    if (strcasecmp(tokens[0], "PopupText") == 0 && n >= 2)
    {
        outAct->type = MS_ACT_POPUP_TEXT;
        msCopyStr(outAct->arg2, sizeof(outAct->arg2), tokens[1]);
        return TRUE;
    }
    if (strcasecmp(tokens[0], "GiveRUs") == 0 && n >= 2)
    {
        outAct->type = MS_ACT_GIVE_RUS;
        outAct->arg_int = (sdword)strtol(tokens[1], NULL, 10);
        return TRUE;
    }
    if (strcasecmp(tokens[0], "TeamAttackPlayer") == 0)
    {
        outAct->type = MS_ACT_TEAM_ATTACK_PLAYER;
        if (n >= 2)
        {
            msCopyStr(outAct->arg1, sizeof(outAct->arg1), tokens[1]);
        }
        return TRUE;
    }
    if (strcasecmp(tokens[0], "TeamMovePoint") == 0 && n >= 2)
    {
        outAct->type = MS_ACT_TEAM_MOVE_POINT;
        if (n >= 3)
        {
            msCopyStr(outAct->arg1, sizeof(outAct->arg1), tokens[1]);
            msCopyStr(outAct->arg2, sizeof(outAct->arg2), tokens[2]);
        }
        else
        {
            msCopyStr(outAct->arg2, sizeof(outAct->arg2), tokens[1]);
        }
        return TRUE;
    }
    if (strcasecmp(tokens[0], "CompleteMission") == 0)
    {
        outAct->type = MS_ACT_COMPLETE_MISSION;
        return TRUE;
    }
    if (strcasecmp(tokens[0], "BranchMission") == 0 && n >= 2)
    {
        outAct->type = MS_ACT_BRANCH_MISSION;
        msCopyStr(outAct->arg1, sizeof(outAct->arg1), tokens[1]);
        return TRUE;
    }
    if (strcasecmp(tokens[0], "FailMission") == 0)
    {
        outAct->type = MS_ACT_FAIL_MISSION;
        return TRUE;
    }
    return FALSE;
}

static bool32 msParseCondText(const char *raw, MissionScriptCond *outCond)
{
    char tokens[5][MS_MAX_TEXT_LEN];
    sdword n = msTokenize(raw, tokens, 5);

    memset(outCond, 0, sizeof(*outCond));
    if (n <= 0)
    {
        return FALSE;
    }

    if (strcasecmp(tokens[0], "Always") == 0)
    {
        outCond->type = MS_COND_ALWAYS;
        return TRUE;
    }
    if (strcasecmp(tokens[0], "TimerExpired") == 0 && n >= 2)
    {
        outCond->type = MS_COND_TIMER_EXPIRED;
        msCopyStr(outCond->arg_str, sizeof(outCond->arg_str), tokens[1]);
        return TRUE;
    }
    if (strcasecmp(tokens[0], "VarEq") == 0 && n >= 3)
    {
        outCond->type = MS_COND_VAR_EQ;
        msCopyStr(outCond->arg_str, sizeof(outCond->arg_str), tokens[1]);
        outCond->arg_int = (sdword)strtol(tokens[2], NULL, 10);
        return TRUE;
    }
    if (strcasecmp(tokens[0], "VarNe") == 0 && n >= 3)
    {
        outCond->type = MS_COND_VAR_NE;
        msCopyStr(outCond->arg_str, sizeof(outCond->arg_str), tokens[1]);
        outCond->arg_int = (sdword)strtol(tokens[2], NULL, 10);
        return TRUE;
    }
    if (strcasecmp(tokens[0], "VarGt") == 0 && n >= 3)
    {
        outCond->type = MS_COND_VAR_GT;
        msCopyStr(outCond->arg_str, sizeof(outCond->arg_str), tokens[1]);
        outCond->arg_int = (sdword)strtol(tokens[2], NULL, 10);
        return TRUE;
    }
    if (strcasecmp(tokens[0], "VarLt") == 0 && n >= 3)
    {
        outCond->type = MS_COND_VAR_LT;
        msCopyStr(outCond->arg_str, sizeof(outCond->arg_str), tokens[1]);
        outCond->arg_int = (sdword)strtol(tokens[2], NULL, 10);
        return TRUE;
    }
    if (strcasecmp(tokens[0], "TeamShipsEq") == 0 && n >= 3)
    {
        outCond->type = MS_COND_TEAM_SHIPS_EQ;
        msCopyStr(outCond->arg_str, sizeof(outCond->arg_str), tokens[1]);
        outCond->arg_int = (sdword)strtol(tokens[2], NULL, 10);
        return TRUE;
    }
    if (strcasecmp(tokens[0], "TeamShipsLt") == 0 && n >= 3)
    {
        outCond->type = MS_COND_TEAM_SHIPS_LT;
        msCopyStr(outCond->arg_str, sizeof(outCond->arg_str), tokens[1]);
        outCond->arg_int = (sdword)strtol(tokens[2], NULL, 10);
        return TRUE;
    }
    if (strcasecmp(tokens[0], "TeamShipsGt") == 0 && n >= 3)
    {
        outCond->type = MS_COND_TEAM_SHIPS_GT;
        msCopyStr(outCond->arg_str, sizeof(outCond->arg_str), tokens[1]);
        outCond->arg_int = (sdword)strtol(tokens[2], NULL, 10);
        return TRUE;
    }
    if (strcasecmp(tokens[0], "ObjectiveDone") == 0 && n >= 2)
    {
        outCond->type = MS_COND_OBJECTIVE_DONE;
        msCopyStr(outCond->arg_str, sizeof(outCond->arg_str), tokens[1]);
        return TRUE;
    }
    return FALSE;
}

static bool32 msParseWatchRule(const char *ruleBody, MissionScriptRule *outRule)
{
    const char *arrow = strstr(ruleBody, "->");
    char condPart[512];
    char actPart[512];
    size_t condLen;
    char *tok;
    char *savePtr = NULL;

    memset(outRule, 0, sizeof(*outRule));
    if (arrow == NULL)
    {
        return FALSE;
    }

    condLen = (size_t)(arrow - ruleBody);
    if (condLen >= sizeof(condPart))
    {
        condLen = sizeof(condPart) - 1;
    }
    memcpy(condPart, ruleBody, condLen);
    condPart[condLen] = '\0';
    msCopyStr(actPart, sizeof(actPart), arrow + 2);

    /* Split conditions on "&&" or "AND" (handled cleanly by replacing "&&" with '\x1f') */
    {
        char *scan = condPart;
        while ((scan = strstr(scan, "&&")) != NULL)
        {
            scan[0] = '\x1f';
            scan[1] = ' ';
        }
    }
    tok = strtok_r(condPart, "\x1f", &savePtr);
    while (tok != NULL && outRule->num_conds < MS_MAX_CONDS_PER_RULE)
    {
        MissionScriptCond c;
        if (msParseCondText(tok, &c))
        {
            outRule->conds[outRule->num_conds++] = c;
        }
        tok = strtok_r(NULL, "\x1f", &savePtr);
    }

    savePtr = NULL;
    tok = strtok_r(actPart, ";", &savePtr);
    while (tok != NULL && outRule->num_actions < MS_MAX_ACTIONS_PER_LIST)
    {
        MissionScriptAction a;
        if (msParseActionText(tok, &a))
        {
            outRule->actions[outRule->num_actions++] = a;
        }
        tok = strtok_r(NULL, ";", &savePtr);
    }

    return (outRule->num_conds > 0 && outRule->num_actions > 0) ? TRUE : FALSE;
}

void missionScriptVMInit(MissionScriptVM *vm)
{
    if (vm == NULL)
    {
        return;
    }
    memset(vm, 0, sizeof(*vm));
}

void missionScriptVMSetCallbacks(MissionScriptVM *vm, const MissionScriptCallbacks *callbacks)
{
    if (vm == NULL)
    {
        return;
    }
    if (callbacks != NULL)
    {
        vm->callbacks = *callbacks;
    }
    else
    {
        memset(&vm->callbacks, 0, sizeof(vm->callbacks));
    }
}

bool32 missionScriptCompile(MissionScriptVM *vm, const char *scriptText)
{
    const char *p;
    char line[1024];
    MissionScriptFSMDef *curFsm = NULL;
    MissionScriptStateDef *curState = NULL;
    enum { BLOCK_NONE = 0, BLOCK_INIT, BLOCK_WATCH } curBlock = BLOCK_NONE;

    if (vm == NULL || scriptText == NULL)
    {
        return FALSE;
    }

    memset(&vm->program, 0, sizeof(vm->program));
    msCopyStr(vm->program.mission_name, sizeof(vm->program.mission_name), "CustomMission");

    p = scriptText;
    while (*p != '\0')
    {
        const char *nl = strchr(p, '\n');
        size_t len = (nl != NULL) ? (size_t)(nl - p) : strlen(p);
        char *trimmed;
        char tokens[6][MS_MAX_TEXT_LEN];
        sdword nt;

        if (len >= sizeof(line))
        {
            len = sizeof(line) - 1;
        }
        memcpy(line, p, len);
        line[len] = '\0';
        p = (nl != NULL) ? (nl + 1) : (p + strlen(p));

        /* Strip comments */
        {
            bool32 inQuotes = FALSE;
            size_t ci;
            for (ci = 0; line[ci] != '\0'; ci++)
            {
                if (line[ci] == '"')
                {
                    inQuotes = !inQuotes;
                }
                else if (!inQuotes && (line[ci] == '#' || (line[ci] == '/' && line[ci + 1] == '/')))
                {
                    line[ci] = '\0';
                    break;
                }
            }
        }

        trimmed = hwTomlTrim(line);
        if (trimmed[0] == '\0')
        {
            continue;
        }

        nt = msTokenize(trimmed, tokens, 6);
        if (nt <= 0)
        {
            continue;
        }

        if (strcasecmp(tokens[0], "MISSION") == 0 && nt >= 2)
        {
            msCopyStr(vm->program.mission_name, sizeof(vm->program.mission_name), tokens[1]);
            continue;
        }

        if (strcasecmp(tokens[0], "FSM") == 0 && nt >= 2)
        {
            if (vm->program.num_fsms >= MS_MAX_FSMS)
            {
                return FALSE;
            }
            curFsm = &vm->program.fsms[vm->program.num_fsms++];
            memset(curFsm, 0, sizeof(*curFsm));
            msCopyStr(curFsm->name, sizeof(curFsm->name), tokens[1]);
            if (nt >= 4 && strcasecmp(tokens[2], "ENTRY") == 0)
            {
                msCopyStr(curFsm->entry_state, sizeof(curFsm->entry_state), tokens[3]);
            }
            curState = NULL;
            curBlock = BLOCK_NONE;
            continue;
        }

        if (strcasecmp(tokens[0], "ENDFSM") == 0)
        {
            curFsm = NULL;
            curState = NULL;
            curBlock = BLOCK_NONE;
            continue;
        }

        if (strcasecmp(tokens[0], "STATE") == 0 && nt >= 2 && curFsm != NULL)
        {
            if (curFsm->num_states >= MS_MAX_STATES_PER_FSM)
            {
                return FALSE;
            }
            curState = &curFsm->states[curFsm->num_states++];
            memset(curState, 0, sizeof(*curState));
            msCopyStr(curState->name, sizeof(curState->name), tokens[1]);
            if (curFsm->entry_state[0] == '\0')
            {
                msCopyStr(curFsm->entry_state, sizeof(curFsm->entry_state), curState->name);
            }
            curBlock = BLOCK_NONE;
            continue;
        }

        if (strcasecmp(tokens[0], "ENDSTATE") == 0)
        {
            curState = NULL;
            curBlock = BLOCK_NONE;
            continue;
        }

        if ((strcasecmp(tokens[0], "INIT:") == 0 || strcasecmp(tokens[0], "INIT") == 0) && curState != NULL)
        {
            curBlock = BLOCK_INIT;
            continue;
        }

        if ((strcasecmp(tokens[0], "WATCH:") == 0 || strcasecmp(tokens[0], "WATCH") == 0) && curState != NULL)
        {
            curBlock = BLOCK_WATCH;
            continue;
        }

        if (curState != NULL && curBlock == BLOCK_INIT)
        {
            char *savePtr = NULL;
            char *stmt = strtok_r(trimmed, ";", &savePtr);
            while (stmt != NULL && curState->num_init_actions < MS_MAX_ACTIONS_PER_LIST)
            {
                MissionScriptAction act;
                if (msParseActionText(stmt, &act))
                {
                    curState->init_actions[curState->num_init_actions++] = act;
                }
                stmt = strtok_r(NULL, ";", &savePtr);
            }
            continue;
        }

        if (curState != NULL && curBlock == BLOCK_WATCH)
        {
            const char *ruleStart = trimmed;
            MissionScriptRule rule;
            if (strncasecmp(ruleStart, "WHEN", 4) == 0 && isspace((unsigned char)ruleStart[4]))
            {
                ruleStart += 4;
                while (*ruleStart != '\0' && isspace((unsigned char)*ruleStart))
                {
                    ruleStart++;
                }
            }
            if (curState->num_watch_rules < MS_MAX_RULES_PER_STATE && msParseWatchRule(ruleStart, &rule))
            {
                curState->watch_rules[curState->num_watch_rules++] = rule;
            }
            continue;
        }
    }

    vm->loaded = (vm->program.num_fsms > 0) ? TRUE : FALSE;
    return vm->loaded;
}

static const MissionScriptFSMDef *msFindFSMDef(const MissionScriptVM *vm, const char *fsmName)
{
    sdword i;
    for (i = 0; i < vm->program.num_fsms; i++)
    {
        if (strcasecmp(vm->program.fsms[i].name, fsmName) == 0)
        {
            return &vm->program.fsms[i];
        }
    }
    return NULL;
}

static const MissionScriptStateDef *msFindStateDef(const MissionScriptFSMDef *fsm, const char *stateName)
{
    sdword i;
    if (fsm == NULL || stateName == NULL)
    {
        return NULL;
    }
    for (i = 0; i < fsm->num_states; i++)
    {
        if (strcasecmp(fsm->states[i].name, stateName) == 0)
        {
            return &fsm->states[i];
        }
    }
    return NULL;
}

void missionScriptSetVar(MissionScriptVM *vm, const char *name, sdword value)
{
    sdword i;
    if (vm == NULL || name == NULL || name[0] == '\0')
    {
        return;
    }
    for (i = 0; i < vm->num_vars; i++)
    {
        if (vm->vars[i].in_use && strcasecmp(vm->vars[i].name, name) == 0)
        {
            vm->vars[i].value = value;
            return;
        }
    }
    if (vm->num_vars < MS_MAX_VARS)
    {
        MissionScriptVar *v = &vm->vars[vm->num_vars++];
        v->in_use = TRUE;
        msCopyStr(v->name, sizeof(v->name), name);
        v->value = value;
    }
}

sdword missionScriptGetVar(const MissionScriptVM *vm, const char *name, sdword defaultVal)
{
    sdword i;
    if (vm == NULL || name == NULL)
    {
        return defaultVal;
    }
    for (i = 0; i < vm->num_vars; i++)
    {
        if (vm->vars[i].in_use && strcasecmp(vm->vars[i].name, name) == 0)
        {
            return vm->vars[i].value;
        }
    }
    return defaultVal;
}

static MissionScriptTimer *msFindOrCreateTimer(MissionScriptVM *vm, const char *name)
{
    sdword i;
    for (i = 0; i < vm->num_timers; i++)
    {
        if (vm->timers[i].in_use && strcasecmp(vm->timers[i].name, name) == 0)
        {
            return &vm->timers[i];
        }
    }
    if (vm->num_timers < MS_MAX_TIMERS)
    {
        MissionScriptTimer *t = &vm->timers[vm->num_timers++];
        memset(t, 0, sizeof(*t));
        t->in_use = TRUE;
        msCopyStr(t->name, sizeof(t->name), name);
        return t;
    }
    return NULL;
}

const MissionScriptTimer *missionScriptGetTimer(const MissionScriptVM *vm, const char *name)
{
    sdword i;
    if (vm == NULL || name == NULL)
    {
        return NULL;
    }
    for (i = 0; i < vm->num_timers; i++)
    {
        if (vm->timers[i].in_use && strcasecmp(vm->timers[i].name, name) == 0)
        {
            return &vm->timers[i];
        }
    }
    return NULL;
}

static MissionScriptObjective *msFindOrCreateObjective(MissionScriptVM *vm, const char *id)
{
    sdword i;
    for (i = 0; i < vm->num_objectives; i++)
    {
        if (vm->objectives[i].in_use && strcasecmp(vm->objectives[i].id, id) == 0)
        {
            return &vm->objectives[i];
        }
    }
    if (vm->num_objectives < MS_MAX_OBJECTIVES)
    {
        MissionScriptObjective *o = &vm->objectives[vm->num_objectives++];
        memset(o, 0, sizeof(*o));
        o->in_use = TRUE;
        msCopyStr(o->id, sizeof(o->id), id);
        return o;
    }
    return NULL;
}

const MissionScriptObjective *missionScriptGetObjective(const MissionScriptVM *vm, const char *id)
{
    sdword i;
    if (vm == NULL || id == NULL)
    {
        return NULL;
    }
    for (i = 0; i < vm->num_objectives; i++)
    {
        if (vm->objectives[i].in_use && strcasecmp(vm->objectives[i].id, id) == 0)
        {
            return &vm->objectives[i];
        }
    }
    return NULL;
}

const char *missionScriptGetFSMState(const MissionScriptVM *vm, const char *fsmName)
{
    sdword i;
    if (vm == NULL || fsmName == NULL)
    {
        return NULL;
    }
    for (i = 0; i < vm->num_active_fsms; i++)
    {
        if (vm->active_fsms[i].active && strcasecmp(vm->active_fsms[i].fsm_name, fsmName) == 0)
        {
            return vm->active_fsms[i].current_state;
        }
    }
    return NULL;
}

static void msExecuteActionList(MissionScriptVM *vm,
                                sdword activeFsmIdx,
                                const MissionScriptAction *actions,
                                sdword numActions,
                                bool32 *outJumped);

static bool32 msEnterState(MissionScriptVM *vm, sdword activeFsmIdx, const char *targetStateName, sdword depth)
{
    MissionScriptActiveFSM *inst;
    const MissionScriptFSMDef *fsmDef;
    const MissionScriptStateDef *stateDef;
    bool32 jumpedInInit = FALSE;

    if (depth > 8 || activeFsmIdx < 0 || activeFsmIdx >= vm->num_active_fsms)
    {
        return FALSE;
    }
    inst = &vm->active_fsms[activeFsmIdx];
    fsmDef = msFindFSMDef(vm, inst->fsm_name);
    stateDef = msFindStateDef(fsmDef, targetStateName);
    if (stateDef == NULL)
    {
        return FALSE;
    }

    msCopyStr(inst->current_state, sizeof(inst->current_state), stateDef->name);
    msExecuteActionList(vm, activeFsmIdx, stateDef->init_actions, stateDef->num_init_actions, &jumpedInInit);
    return TRUE;
}

static bool32 msSpawnFSMInstance(MissionScriptVM *vm, const char *fsmName, const char *teamLabel)
{
    const MissionScriptFSMDef *fsmDef = msFindFSMDef(vm, fsmName);
    sdword idx;
    MissionScriptActiveFSM *inst;

    if (fsmDef == NULL || vm->num_active_fsms >= MS_MAX_ACTIVE_FSMS)
    {
        return FALSE;
    }

    idx = vm->num_active_fsms++;
    inst = &vm->active_fsms[idx];
    memset(inst, 0, sizeof(*inst));
    inst->active = TRUE;
    msCopyStr(inst->fsm_name, sizeof(inst->fsm_name), fsmDef->name);
    msCopyStr(inst->team_label, sizeof(inst->team_label), teamLabel != NULL ? teamLabel : "");

    if (fsmDef->entry_state[0] != '\0')
    {
        return msEnterState(vm, idx, fsmDef->entry_state, 0);
    }
    return TRUE;
}

static void msExecuteActionList(MissionScriptVM *vm,
                                sdword activeFsmIdx,
                                const MissionScriptAction *actions,
                                sdword numActions,
                                bool32 *outJumped)
{
    sdword i;
    for (i = 0; i < numActions; i++)
    {
        const MissionScriptAction *a = &actions[i];
        switch (a->type)
        {
            case MS_ACT_NOP:
                break;

            case MS_ACT_JUMP:
                if (outJumped != NULL)
                {
                    *outJumped = TRUE;
                }
                msEnterState(vm, activeFsmIdx, a->arg1, 1);
                return;

            case MS_ACT_SPAWN_FSM:
                msSpawnFSMInstance(vm, a->arg1, a->arg2);
                break;

            case MS_ACT_VAR_SET:
                missionScriptSetVar(vm, a->arg1, a->arg_int);
                break;

            case MS_ACT_VAR_INC:
                missionScriptSetVar(vm, a->arg1, missionScriptGetVar(vm, a->arg1, 0) + a->arg_int);
                break;

            case MS_ACT_TIMER_START:
            {
                MissionScriptTimer *t = msFindOrCreateTimer(vm, a->arg1);
                if (t != NULL)
                {
                    t->duration_sec = a->arg_float;
                    t->remaining_sec = a->arg_float;
                    t->running = TRUE;
                    t->expired = (a->arg_float <= 0.0f) ? TRUE : FALSE;
                }
                break;
            }

            case MS_ACT_TIMER_STOP:
            {
                MissionScriptTimer *t = msFindOrCreateTimer(vm, a->arg1);
                if (t != NULL)
                {
                    t->running = FALSE;
                }
                break;
            }

            case MS_ACT_ADD_OBJECTIVE:
            {
                MissionScriptObjective *obj = msFindOrCreateObjective(vm, a->arg1);
                if (obj != NULL)
                {
                    msCopyStr(obj->text, sizeof(obj->text), a->arg2);
                    obj->completed = FALSE;
                }
                if (vm->callbacks.addObjective != NULL)
                {
                    vm->callbacks.addObjective(a->arg1, a->arg2, vm->callbacks.userData);
                }
                break;
            }

            case MS_ACT_COMPLETE_OBJECTIVE:
            {
                MissionScriptObjective *obj = msFindOrCreateObjective(vm, a->arg1);
                if (obj != NULL)
                {
                    obj->completed = TRUE;
                }
                if (vm->callbacks.completeObjective != NULL)
                {
                    vm->callbacks.completeObjective(a->arg1, vm->callbacks.userData);
                }
                break;
            }

            case MS_ACT_POPUP_TEXT:
                msCopyStr(vm->last_popup, sizeof(vm->last_popup), a->arg2);
                if (vm->callbacks.popupMessage != NULL)
                {
                    vm->callbacks.popupMessage(a->arg2, vm->callbacks.userData);
                }
                break;

            case MS_ACT_GIVE_RUS:
                vm->total_rus_granted += a->arg_int;
                if (vm->callbacks.givePlayerRUs != NULL)
                {
                    vm->callbacks.givePlayerRUs(a->arg_int, vm->callbacks.userData);
                }
                break;

            case MS_ACT_TEAM_ATTACK_PLAYER:
            {
                const char *team = (a->arg1[0] != '\0') ? a->arg1 : vm->active_fsms[activeFsmIdx].team_label;
                if (vm->callbacks.teamCommand != NULL)
                {
                    vm->callbacks.teamCommand(team, "AttackPlayer", "", vm->callbacks.userData);
                }
                break;
            }

            case MS_ACT_TEAM_MOVE_POINT:
            {
                const char *team = (a->arg1[0] != '\0') ? a->arg1 : vm->active_fsms[activeFsmIdx].team_label;
                if (vm->callbacks.teamCommand != NULL)
                {
                    vm->callbacks.teamCommand(team, "MovePoint", a->arg2, vm->callbacks.userData);
                }
                break;
            }

            case MS_ACT_COMPLETE_MISSION:
                vm->mission_completed = TRUE;
                if (vm->callbacks.onMissionComplete != NULL)
                {
                    vm->callbacks.onMissionComplete("", vm->callbacks.userData);
                }
                break;

            case MS_ACT_BRANCH_MISSION:
                vm->mission_completed = TRUE;
                msCopyStr(vm->triggered_branch, sizeof(vm->triggered_branch), a->arg1);
                if (vm->callbacks.onMissionComplete != NULL)
                {
                    vm->callbacks.onMissionComplete(a->arg1, vm->callbacks.userData);
                }
                break;

            case MS_ACT_FAIL_MISSION:
                vm->mission_failed = TRUE;
                if (vm->callbacks.onMissionFailed != NULL)
                {
                    vm->callbacks.onMissionFailed(vm->callbacks.userData);
                }
                break;
        }
    }
}

static bool32 msEvalCondition(const MissionScriptVM *vm, sdword activeFsmIdx, const MissionScriptCond *c)
{
    switch (c->type)
    {
        case MS_COND_ALWAYS:
            return TRUE;

        case MS_COND_TIMER_EXPIRED:
        {
            const MissionScriptTimer *t = missionScriptGetTimer(vm, c->arg_str);
            return (t != NULL && t->expired) ? TRUE : FALSE;
        }

        case MS_COND_VAR_EQ:
            return (missionScriptGetVar(vm, c->arg_str, 0) == c->arg_int) ? TRUE : FALSE;

        case MS_COND_VAR_NE:
            return (missionScriptGetVar(vm, c->arg_str, 0) != c->arg_int) ? TRUE : FALSE;

        case MS_COND_VAR_GT:
            return (missionScriptGetVar(vm, c->arg_str, 0) > c->arg_int) ? TRUE : FALSE;

        case MS_COND_VAR_LT:
            return (missionScriptGetVar(vm, c->arg_str, 0) < c->arg_int) ? TRUE : FALSE;

        case MS_COND_TEAM_SHIPS_EQ:
        case MS_COND_TEAM_SHIPS_LT:
        case MS_COND_TEAM_SHIPS_GT:
        {
            const char *team = (c->arg_str[0] != '\0' && strcasecmp(c->arg_str, "self") != 0)
                               ? c->arg_str
                               : vm->active_fsms[activeFsmIdx].team_label;
            sdword count = 0;
            if (vm->callbacks.getTeamShipCount != NULL)
            {
                count = vm->callbacks.getTeamShipCount(team, vm->callbacks.userData);
            }
            if (c->type == MS_COND_TEAM_SHIPS_EQ) return (count == c->arg_int) ? TRUE : FALSE;
            if (c->type == MS_COND_TEAM_SHIPS_LT) return (count < c->arg_int) ? TRUE : FALSE;
            return (count > c->arg_int) ? TRUE : FALSE;
        }

        case MS_COND_OBJECTIVE_DONE:
        {
            const MissionScriptObjective *o = missionScriptGetObjective(vm, c->arg_str);
            return (o != NULL && o->completed) ? TRUE : FALSE;
        }
    }
    return FALSE;
}

bool32 missionScriptStart(MissionScriptVM *vm, const char *entryFsmName)
{
    const char *startName;
    if (vm == NULL || !vm->loaded || vm->program.num_fsms <= 0)
    {
        return FALSE;
    }

    vm->num_active_fsms = 0;
    vm->num_vars = 0;
    vm->num_timers = 0;
    vm->num_objectives = 0;
    vm->mission_completed = FALSE;
    vm->mission_failed = FALSE;
    vm->triggered_branch[0] = '\0';
    vm->last_popup[0] = '\0';
    vm->total_rus_granted = 0;
    vm->started = TRUE;

    startName = (entryFsmName != NULL && entryFsmName[0] != '\0')
                ? entryFsmName
                : vm->program.fsms[0].name;
    return msSpawnFSMInstance(vm, startName, "");
}

void missionScriptTick(MissionScriptVM *vm, real32 dtSeconds)
{
    sdword i, r, c;
    sdword snapshotFsmCount;

    if (vm == NULL || !vm->loaded || !vm->started || vm->mission_completed || vm->mission_failed)
    {
        return;
    }

    /* Update active timers */
    if (dtSeconds > 0.0f)
    {
        for (i = 0; i < vm->num_timers; i++)
        {
            MissionScriptTimer *t = &vm->timers[i];
            if (t->in_use && t->running && !t->expired)
            {
                t->remaining_sec -= dtSeconds;
                if (t->remaining_sec <= 0.0f)
                {
                    t->remaining_sec = 0.0f;
                    t->running = FALSE;
                    t->expired = TRUE;
                }
            }
        }
    }

    /* Execute watch rules for each active FSM */
    snapshotFsmCount = vm->num_active_fsms;
    for (i = 0; i < snapshotFsmCount; i++)
    {
        MissionScriptActiveFSM *inst = &vm->active_fsms[i];
        const MissionScriptFSMDef *fsmDef;
        const MissionScriptStateDef *stateDef;

        if (!inst->active)
        {
            continue;
        }
        fsmDef = msFindFSMDef(vm, inst->fsm_name);
        stateDef = msFindStateDef(fsmDef, inst->current_state);
        if (stateDef == NULL)
        {
            continue;
        }

        for (r = 0; r < stateDef->num_watch_rules; r++)
        {
            const MissionScriptRule *rule = &stateDef->watch_rules[r];
            bool32 allTrue = TRUE;
            bool32 jumped = FALSE;

            for (c = 0; c < rule->num_conds; c++)
            {
                if (!msEvalCondition(vm, i, &rule->conds[c]))
                {
                    allTrue = FALSE;
                    break;
                }
            }
            if (allTrue)
            {
                msExecuteActionList(vm, i, rule->actions, rule->num_actions, &jumped);
                if (jumped || vm->mission_completed || vm->mission_failed)
                {
                    break;
                }
            }
        }
    }
}

size_t missionScriptSaveStateToText(const MissionScriptVM *vm, char *outBuf, size_t maxLen)
{
    size_t pos = 0;
    sdword i;
    int n;

    if (vm == NULL || outBuf == NULL || maxLen == 0)
    {
        return 0;
    }
    outBuf[0] = '\0';

    n = snprintf(outBuf + pos, maxLen - pos,
                 "KSCRIPT_SAVE 1\n"
                 "MISSION \"%s\"\n"
                 "STATUS %d %d \"%s\"\n",
                 vm->program.mission_name,
                 (int)vm->mission_completed,
                 (int)vm->mission_failed,
                 vm->triggered_branch);
    if (n > 0) pos += (size_t)n;

    for (i = 0; i < vm->num_active_fsms && pos < maxLen; i++)
    {
        const MissionScriptActiveFSM *f = &vm->active_fsms[i];
        if (!f->active) continue;
        n = snprintf(outBuf + pos, maxLen - pos,
                     "ACTIVE_FSM \"%s\" \"%s\" \"%s\"\n",
                     f->fsm_name, f->team_label, f->current_state);
        if (n > 0) pos += (size_t)n;
    }

    for (i = 0; i < vm->num_vars && pos < maxLen; i++)
    {
        const MissionScriptVar *v = &vm->vars[i];
        if (!v->in_use) continue;
        n = snprintf(outBuf + pos, maxLen - pos,
                     "VAR \"%s\" %d\n",
                     v->name, (int)v->value);
        if (n > 0) pos += (size_t)n;
    }

    for (i = 0; i < vm->num_timers && pos < maxLen; i++)
    {
        const MissionScriptTimer *t = &vm->timers[i];
        if (!t->in_use) continue;
        n = snprintf(outBuf + pos, maxLen - pos,
                     "TIMER \"%s\" %.3f %.3f %d %d\n",
                     t->name,
                     (double)t->duration_sec,
                     (double)t->remaining_sec,
                     (int)t->running,
                     (int)t->expired);
        if (n > 0) pos += (size_t)n;
    }

    for (i = 0; i < vm->num_objectives && pos < maxLen; i++)
    {
        const MissionScriptObjective *o = &vm->objectives[i];
        if (!o->in_use) continue;
        n = snprintf(outBuf + pos, maxLen - pos,
                     "OBJECTIVE \"%s\" %d \"%s\"\n",
                     o->id, (int)o->completed, o->text);
        if (n > 0) pos += (size_t)n;
    }

    if (pos >= maxLen)
    {
        pos = maxLen - 1;
        outBuf[pos] = '\0';
    }
    return pos;
}

bool32 missionScriptLoadStateFromText(MissionScriptVM *vm, const char *stateText)
{
    const char *p;
    char line[1024];
    bool32 sawHeader = FALSE;

    if (vm == NULL || !vm->loaded || stateText == NULL)
    {
        return FALSE;
    }

    vm->num_active_fsms = 0;
    vm->num_vars = 0;
    vm->num_timers = 0;
    vm->num_objectives = 0;
    vm->mission_completed = FALSE;
    vm->mission_failed = FALSE;
    vm->triggered_branch[0] = '\0';

    p = stateText;
    while (*p != '\0')
    {
        const char *nl = strchr(p, '\n');
        size_t len = (nl != NULL) ? (size_t)(nl - p) : strlen(p);
        char tokens[6][MS_MAX_TEXT_LEN];
        sdword nt;

        if (len >= sizeof(line))
        {
            len = sizeof(line) - 1;
        }
        memcpy(line, p, len);
        line[len] = '\0';
        p = (nl != NULL) ? (nl + 1) : (p + strlen(p));

        nt = msTokenize(line, tokens, 6);
        if (nt <= 0)
        {
            continue;
        }

        if (strcasecmp(tokens[0], "KSCRIPT_SAVE") == 0)
        {
            sawHeader = TRUE;
        }
        else if (strcasecmp(tokens[0], "STATUS") == 0 && nt >= 4)
        {
            vm->mission_completed = (strtol(tokens[1], NULL, 10) != 0) ? TRUE : FALSE;
            vm->mission_failed = (strtol(tokens[2], NULL, 10) != 0) ? TRUE : FALSE;
            msCopyStr(vm->triggered_branch, sizeof(vm->triggered_branch), tokens[3]);
        }
        else if (strcasecmp(tokens[0], "ACTIVE_FSM") == 0 && nt >= 4)
        {
            const MissionScriptFSMDef *fsmDef = msFindFSMDef(vm, tokens[1]);
            if (fsmDef != NULL && vm->num_active_fsms < MS_MAX_ACTIVE_FSMS)
            {
                MissionScriptActiveFSM *inst = &vm->active_fsms[vm->num_active_fsms++];
                const MissionScriptStateDef *stDef = msFindStateDef(fsmDef, tokens[3]);
                memset(inst, 0, sizeof(*inst));
                inst->active = TRUE;
                msCopyStr(inst->fsm_name, sizeof(inst->fsm_name), fsmDef->name);
                msCopyStr(inst->team_label, sizeof(inst->team_label), tokens[2]);
                /* Resolve saved state BY NAME; fall back to FSM entry_state if removed in script update */
                msCopyStr(inst->current_state, sizeof(inst->current_state),
                          (stDef != NULL) ? stDef->name : fsmDef->entry_state);
            }
        }
        else if (strcasecmp(tokens[0], "VAR") == 0 && nt >= 3)
        {
            missionScriptSetVar(vm, tokens[1], (sdword)strtol(tokens[2], NULL, 10));
        }
        else if (strcasecmp(tokens[0], "TIMER") == 0 && nt >= 6)
        {
            MissionScriptTimer *t = msFindOrCreateTimer(vm, tokens[1]);
            if (t != NULL)
            {
                t->duration_sec = (real32)strtod(tokens[2], NULL);
                t->remaining_sec = (real32)strtod(tokens[3], NULL);
                t->running = (strtol(tokens[4], NULL, 10) != 0) ? TRUE : FALSE;
                t->expired = (strtol(tokens[5], NULL, 10) != 0) ? TRUE : FALSE;
            }
        }
        else if (strcasecmp(tokens[0], "OBJECTIVE") == 0 && nt >= 4)
        {
            MissionScriptObjective *o = msFindOrCreateObjective(vm, tokens[1]);
            if (o != NULL)
            {
                o->completed = (strtol(tokens[2], NULL, 10) != 0) ? TRUE : FALSE;
                msCopyStr(o->text, sizeof(o->text), tokens[3]);
            }
        }
    }

    if (!sawHeader)
    {
        return FALSE;
    }
    vm->started = TRUE;
    return TRUE;
}

MissionScriptVM *missionScriptGetActiveVM(void)
{
    return &g_activeVM;
}

bool32 missionScriptIsActiveRunning(void)
{
    return (g_activeVM.loaded && g_activeVM.started) ? TRUE : FALSE;
}

void missionScriptStopActive(void)
{
    missionScriptVMInit(&g_activeVM);
}

bool32 missionScriptStartActiveFromFile(const char *filePath, const MissionScriptCallbacks *callbacks)
{
    char resolved[MOD_MAX_PATH_LEN];
    const char *diskPath = filePath;
    FILE *fp;
    void *buf = NULL;
    sdword len = 0;
    char *text = NULL;
    bool32 ok;

    if (filePath == NULL || filePath[0] == '\0')
    {
        return FALSE;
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
            return FALSE;
        }
        text = (char *)malloc((size_t)fsize + 1);
        if (text == NULL)
        {
            fclose(fp);
            return FALSE;
        }
        if (fread(text, 1, (size_t)fsize, fp) != (size_t)fsize)
        {
            free(text);
            fclose(fp);
            return FALSE;
        }
        text[fsize] = '\0';
        fclose(fp);

        missionScriptVMInit(&g_activeVM);
        missionScriptVMSetCallbacks(&g_activeVM, callbacks);
        ok = missionScriptCompile(&g_activeVM, text) && missionScriptStart(&g_activeVM, NULL);
        free(text);
        return ok;
    }

    if (fileExists((char *)filePath, 0))
    {
        len = fileLoadAlloc((char *)filePath, &buf, FF_ReturnNULLOnFail);
    }
    else
    {
        return FALSE;
    }

    if (len <= 0 || buf == NULL)
    {
        return FALSE;
    }
    text = (char *)malloc((size_t)len + 1);
    if (text == NULL)
    {
        memFree(buf);
        return FALSE;
    }
    memcpy(text, buf, (size_t)len);
    text[len] = '\0';
    memFree(buf);

    missionScriptVMInit(&g_activeVM);
    missionScriptVMSetCallbacks(&g_activeVM, callbacks);
    ok = missionScriptCompile(&g_activeVM, text) && missionScriptStart(&g_activeVM, NULL);
    free(text);
    return ok;
}

void missionScriptTickActive(real32 dtSeconds)
{
    if (missionScriptIsActiveRunning())
    {
        missionScriptTick(&g_activeVM, dtSeconds);
    }
}
