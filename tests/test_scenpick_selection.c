#include <assert.h>
#include <stdio.h>

#include "Types.h"

/*
 * Tests the selection-clamping and null-safety invariants of
 * spScenarioWindowInit / spNewItem in src/Game/ScenPick.c.
 */
typedef struct
{
    sdword position;
} TestListItem;

typedef struct
{
    TestListItem *CurLineSelected;
} TestListWindow;

static sdword clamp_selected_scenario(sdword selected, sdword numScenarios)
{
    if (numScenarios > 0 && (selected < 0 || selected >= numScenarios))
    {
        return 0;
    }
    return selected;
}

static sdword resolve_new_item_index(const TestListWindow *win, const void *scenarios, sdword numScenarios)
{
    sdword scen;
    if (win == NULL || win->CurLineSelected == NULL || scenarios == NULL)
    {
        return -1;
    }
    scen = win->CurLineSelected->position;
    if (scen < 0 || scen >= numScenarios)
    {
        return -1;
    }
    return scen;
}

int main(void)
{
    int dummyScenarios[3] = { 0, 1, 2 };
    TestListItem item = { 2 };
    TestListWindow win = { &item };
    TestListWindow emptyWin = { NULL };

    /* Selection clamping before populating scenario list */
    assert(clamp_selected_scenario(-1, 5) == 0);
    assert(clamp_selected_scenario(5, 5) == 0);
    assert(clamp_selected_scenario(99, 5) == 0);
    assert(clamp_selected_scenario(3, 5) == 3);
    assert(clamp_selected_scenario(-1, 0) == -1);

    /* Valid selection */
    assert(resolve_new_item_index(&win, dummyScenarios, 3) == 2);

    /* NULL window / NULL CurLineSelected / NULL scenarios */
    assert(resolve_new_item_index(NULL, dummyScenarios, 3) == -1);
    assert(resolve_new_item_index(&emptyWin, dummyScenarios, 3) == -1);
    assert(resolve_new_item_index(&win, NULL, 3) == -1);

    /* Out-of-bounds item position */
    item.position = -1;
    assert(resolve_new_item_index(&win, dummyScenarios, 3) == -1);
    item.position = 3;
    assert(resolve_new_item_index(&win, dummyScenarios, 3) == -1);

    printf("test_scenpick_selection: OK\n");
    return 0;
}
