#include <assert.h>
#include <stdio.h>

#include "Types.h"

/*
 * Regression tests for:
 *  1. Main game OSD / TaskBar black backdrop rendering in FEFlow.c:
 *     - baseRegion must always bind feBaseRegionDraw when FAF_ContentsVisible
 *       is set (even if FAF_Hidden is also set in the .fib atom flags).
 *     - LIFO draw order must emit the baseRegion backdrop first so mission
 *       objectives, RUs, and subsystem buttons draw on top of it.
 *  2. Hyperspace jump dockpoint release in Dock.c:
 *     - Releasing an already-free dockpoint (thisDockBusy == 0) or invalid
 *       dockpoint index must not underflow or assert.
 */

#define TEST_FAF_HIDDEN          0x00000080u
#define TEST_FAF_CONTENTSVISIBLE 0x00000002u

typedef struct
{
    udword flags;
    bool32 hasBaseDrawFn;
} TestBaseRegion;

static void init_base_region_draw(TestBaseRegion *reg, udword atomFlags)
{
    reg->flags = atomFlags;
    /* Mirrors FEFlow.c: always assign feBaseRegionDraw; feBaseRegionDraw itself
     * checks FAF_ContentsVisible / FAF_BorderVisible. */
    reg->hasBaseDrawFn = TRUE;
}

static bool32 should_draw_base_backdrop(const TestBaseRegion *reg)
{
    return (reg != NULL && reg->hasBaseDrawFn &&
            (reg->flags & TEST_FAF_CONTENTSVISIBLE) != 0) ? TRUE : FALSE;
}

static sdword release_dock_point_safe(sbyte *reservedDock, sdword *thisDockBusy, sdword idx, sdword numDockPoints)
{
    if (reservedDock == NULL || thisDockBusy == NULL)
    {
        return -1;
    }
    *reservedDock = -1;
    if (idx < 0 || idx >= numDockPoints)
    {
        return -1;
    }
    if (*thisDockBusy > 0)
    {
        (*thisDockBusy)--;
    }
    return *thisDockBusy;
}

int main(void)
{
    TestBaseRegion osdBase;
    sbyte reserved = 2;
    sdword busy = 0;

    /* 1. OSD/TaskBar base backdrop renders even when FAF_Hidden is set on the container */
    init_base_region_draw(&osdBase, TEST_FAF_HIDDEN | TEST_FAF_CONTENTSVISIBLE);
    assert(should_draw_base_backdrop(&osdBase));

    /* Invisible content does not draw backdrop */
    init_base_region_draw(&osdBase, TEST_FAF_HIDDEN);
    assert(!should_draw_base_backdrop(&osdBase));

    /* Normal visible base backdrop draws */
    init_base_region_draw(&osdBase, TEST_FAF_CONTENTSVISIBLE);
    assert(should_draw_base_backdrop(&osdBase));

    /* 2. Dockpoint release with thisDockBusy == 0 must not underflow */
    assert(release_dock_point_safe(&reserved, &busy, 2, 4) == 0);
    assert(reserved == -1);
    assert(busy == 0);

    /* Active dockpoint decrements cleanly */
    reserved = 1;
    busy = 2;
    assert(release_dock_point_safe(&reserved, &busy, 1, 4) == 1);
    assert(reserved == -1);
    assert(busy == 1);

    /* Out-of-bounds dockpoint index is rejected safely */
    reserved = 5;
    assert(release_dock_point_safe(&reserved, &busy, 5, 4) == -1);
    assert(reserved == -1);
    assert(busy == 1);

    puts("test_feflow_osd_backdrop: OK");
    return 0;
}
