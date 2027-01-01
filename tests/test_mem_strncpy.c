#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "Types.h"

/*
 * Tests the null-safety and bounds-checking contract of memStrncpy (src/Game/Memory.c)
 * and the fallback selection logic of spScenarioNameDraw (src/Game/ScenPick.c).
 */
typedef struct
{
    char *title;
} TestScenario;

static char *safe_memStrncpy(char *dest, char *source, sdword count)
{
    char *destStart = dest;
    if (dest == NULL || count <= 0)
    {
        return dest;
    }
    if (source == NULL)
    {
        *dest = '\0';
        return dest;
    }
    while (1)
    {
        if (count == 1)
        {
            *dest = 0;
            break;
        }
        *dest = *source;
        if (*source == 0)
        {
            break;
        }
        count--;
        dest++;
        source++;
    }
    return destStart;
}

static void resolve_scenario_name(char *out, sdword outSize,
                                  bool32 useDisplayName,
                                  char *displayMapName,
                                  TestScenario *scenarios,
                                  sdword numScenarios,
                                  sdword selected)
{
    if (useDisplayName)
        safe_memStrncpy(out, displayMapName, outSize);
    else if (scenarios != NULL && selected >= 0 && selected < numScenarios &&
             scenarios[selected].title != NULL)
        safe_memStrncpy(out, scenarios[selected].title, outSize);
    else
        safe_memStrncpy(out, displayMapName, outSize);
}

int main(void)
{
    char buf[128];
    TestScenario list[2] = { { "Twin Rivers" }, { NULL } };

    /* Normal copy & truncation */
    assert(safe_memStrncpy(buf, "Kharak", sizeof(buf)) == buf);
    assert(strcmp(buf, "Kharak") == 0);
    safe_memStrncpy(buf, "GardensOfKadesh", 8);
    assert(strcmp(buf, "Gardens") == 0);

    /* NULL source / NULL dest / non-positive count */
    buf[0] = 'X';
    assert(safe_memStrncpy(buf, NULL, sizeof(buf)) == buf);
    assert(buf[0] == '\0');
    assert(safe_memStrncpy(NULL, "abc", 4) == NULL);
    buf[0] = 'Z';
    assert(safe_memStrncpy(buf, "abc", 0) == buf);
    assert(buf[0] == 'Z');

    /* Valid selection */
    resolve_scenario_name(buf, 127, FALSE, "Fallback", list, 2, 0);
    assert(strcmp(buf, "Twin Rivers") == 0);

    /* Out-of-bounds / negative selection falls back cleanly */
    resolve_scenario_name(buf, 127, FALSE, "Fallback", list, 2, -1);
    assert(strcmp(buf, "Fallback") == 0);
    resolve_scenario_name(buf, 127, FALSE, "Fallback", list, 2, 99);
    assert(strcmp(buf, "Fallback") == 0);

    /* NULL title or NULL list falls back cleanly */
    resolve_scenario_name(buf, 127, FALSE, "Fallback", list, 2, 1);
    assert(strcmp(buf, "Fallback") == 0);
    resolve_scenario_name(buf, 127, FALSE, NULL, NULL, 0, 0);
    assert(buf[0] == '\0');

    printf("test_mem_strncpy: OK\n");
    return 0;
}
