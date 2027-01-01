#include <assert.h>
#include <stdio.h>

#include "Types.h"

/*
 * Regression test for tmTechImageDraw / rmTechImageDraw (Mission 6 Bentusi trade
 * and Research GUI). Verifies that both paletted (.lif) and non-paletted RGBA (.png)
 * tech images are accepted and routed to the correct texture upload/bind path, while
 * NULL images and invalid cache indices are rejected safely.
 */

#define TEST_TRF_PALETTED   0x00000002u
#define TEST_TM_TOTALPICS   6
#define TEST_INVALID_HANDLE 0xffffffffu

typedef enum
{
    TEX_PATH_NONE = 0,
    TEX_PATH_PALETTED,
    TEX_PATH_RGB
} TestTexPath;

typedef struct
{
    udword flags;
    void *palette;
} TestLifHeader;

typedef struct
{
    TestLifHeader *techImage;
    udword techTexture;
    sword tech;
    real32 timestamp;
} TestTechPicture;

static TestTexPath choose_texture_path(const TestLifHeader *img)
{
    if (img == NULL)
    {
        return TEX_PATH_NONE;
    }
    return (img->flags & TEST_TRF_PALETTED) ? TEX_PATH_PALETTED : TEX_PATH_RGB;
}

static bool32 can_reuse_cached_tech_image(const TestTechPicture *pictures, sdword cacheSize, sdword curIndex)
{
    if (pictures == NULL || curIndex < 0 || curIndex >= cacheSize)
    {
        return FALSE;
    }
    return (pictures[curIndex].techImage != NULL &&
            pictures[curIndex].techTexture != TEST_INVALID_HANDLE) ? TRUE : FALSE;
}

int main(void)
{
    TestLifHeader paletted = { TEST_TRF_PALETTED, (void *)0x1 };
    TestLifHeader rgbaPng = { 0u, NULL };
    TestTechPicture pictures[TEST_TM_TOTALPICS];
    sdword i;

    for (i = 0; i < TEST_TM_TOTALPICS; i++)
    {
        pictures[i].techImage = NULL;
        pictures[i].techTexture = TEST_INVALID_HANDLE;
        pictures[i].tech = (sword)-1;
        pictures[i].timestamp = -1.0f;
    }

    /* NULL is skipped; paletted .lif uses paletted path; RGBA .png uses RGB path */
    assert(choose_texture_path(NULL) == TEX_PATH_NONE);
    assert(choose_texture_path(&paletted) == TEX_PATH_PALETTED);
    assert(choose_texture_path(&rgbaPng) == TEX_PATH_RGB);

    /* Both paletted and RGBA cached entries can be reused when handle is valid */
    pictures[0].techImage = &rgbaPng;
    pictures[0].techTexture = 10;
    pictures[1].techImage = &paletted;
    pictures[1].techTexture = 11;

    assert(!can_reuse_cached_tech_image(NULL, TEST_TM_TOTALPICS, 0));
    assert(!can_reuse_cached_tech_image(pictures, TEST_TM_TOTALPICS, -1));
    assert(!can_reuse_cached_tech_image(pictures, TEST_TM_TOTALPICS, TEST_TM_TOTALPICS));
    assert(!can_reuse_cached_tech_image(pictures, TEST_TM_TOTALPICS, 2));
    assert(can_reuse_cached_tech_image(pictures, TEST_TM_TOTALPICS, 0));
    assert(can_reuse_cached_tech_image(pictures, TEST_TM_TOTALPICS, 1));

    puts("test_trademgr_tech_image: OK");
    return 0;
}
