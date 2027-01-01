#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ShipDoc.h"
#include "ShipEditor.h"

static const char *kSampleShp =
    "[TestFrigate]\r\n"
    "; preserved comment\r\n"
    "shipclass                       CLASS_Frigate\r\n"
    "buildCost                       650\r\n"
    "buildTime                       55\r\n"
    "maxhealth                       1400\r\n"
    "maxvelocity                     240\r\n"
    "unknownCustomKey                keep_me_verbatim\r\n"
    "\r\n"
    "NUMBER_OF_GUNS                  2\r\n"
    "GUN 0\r\n"
    "{\r\n"
    "Type                            GUN_NewGimble\r\n"
    "SoundType                       GS_LargeIonCannon\r\n"
    "BulletType                      BULLET_Beam\r\n"
    "DamageLo                        25\r\n"
    "DamageHi                        45\r\n"
    "BulletRange                     3200.0\r\n"
    "FireTime                        1.2\r\n"
    "OffsetX                         15.0\r\n"
    "OffsetY                         2.0\r\n"
    "OffsetZ                         -4.0\r\n"
    "}\r\n"
    "\r\n"
    "GUN 1\r\n"
    "{\r\n"
    "Type                            GUN_Fixed\r\n"
    "DamageLo                        10\r\n"
    "DamageHi                        18\r\n"
    "BulletRange                     2200.0\r\n"
    "FireTime                        0.4\r\n"
    "OffsetX                         0.0\r\n"
    "OffsetY                         5.0\r\n"
    "OffsetZ                         12.0\r\n"
    "}\r\n";

static void test_import_and_lossless_roundtrip(void)
{
    ShipDoc doc;
    char *saved = NULL;
    size_t len = 0;
    char val[128];

    assert(shipDocLoadFromText(&doc, kSampleShp, strlen(kSampleShp)));
    assert(doc.crlf == TRUE);
    assert(shipDocGetGunCount(&doc) == 2);
    assert(shipDocGetPropInt(&doc, "buildCost", -1) == 650);
    assert(shipDocGetProp(&doc, "unknownCustomKey", val, sizeof(val)));
    assert(strcmp(val, "keep_me_verbatim") == 0);
    assert(fabsf(shipDocGetGunFieldFloat(&doc, 0, "OffsetX", 0.0f) - 15.0f) < 0.01f);

    saved = shipDocSaveToText(&doc, &len);
    assert(saved != NULL && len > 0);
    assert(strstr(saved, "; preserved comment") != NULL);
    assert(strstr(saved, "unknownCustomKey                keep_me_verbatim") != NULL);
    assert(strstr(saved, "GUN 0") != NULL);
    assert(strstr(saved, "GUN 1") != NULL);
    assert(strstr(saved, "\r\n") != NULL);

    free(saved);
    shipDocFree(&doc);
}

static void test_add_copy_mirror_remove_and_export(void)
{
    ShipEditorState *se;
    ShipDoc reloaded;
    const char *tmpPath = "/tmp/test_ship_editor_export.shp";
    const char *tmpRes = "/tmp/test_ship_editor_export.research.script";
    FILE *fp;
    char buf[512];
    size_t got;
    sdword idx;

    shipEditorInit();
    se = shipEditorGet();

    /* 1. Import */
    assert(shipEditorImportFromBuffer("r1", "TestFrigate", "mem://TestFrigate.shp", kSampleShp, strlen(kSampleShp)));
    assert(shipDocGetGunCount(&se->doc) == 2);
    assert(se->selectedGun == 0);

    /* 2. Add a gun */
    idx = shipEditorAddGun();
    assert(idx == 2);
    assert(shipDocGetGunCount(&se->doc) == 3);
    assert(shipDocGetPropInt(&se->doc, "NUMBER_OF_GUNS", -1) == 3);

    /* 3. Mirror-copy turret #0 (OffsetX = 15.0 -> -15.0, same DamageLo/Hi & SoundType) */
    shipEditorSelectGun(0);
    idx = shipEditorDuplicateSelectedGunMirroredX();
    assert(idx == 3);
    assert(shipDocGetGunCount(&se->doc) == 4);
    assert(fabsf(shipDocGetGunFieldFloat(&se->doc, 3, "OffsetX", 0.0f) - (-15.0f)) < 0.01f);
    assert(fabsf(shipDocGetGunFieldFloat(&se->doc, 3, "DamageHi", 0.0f) - 45.0f) < 0.01f);

    /* 4. Exact copy of turret #1 */
    shipEditorSelectGun(1);
    idx = shipEditorDuplicateSelectedGun();
    assert(idx == 4);
    assert(shipDocGetGunCount(&se->doc) == 5);
    assert(fabsf(shipDocGetGunFieldFloat(&se->doc, 4, "OffsetZ", 0.0f) - 12.0f) < 0.01f);

    /* 5. Remove gun #2 (default gun) and verify renumbering & NUMBER_OF_GUNS */
    shipEditorSelectGun(2);
    assert(shipEditorRemoveSelectedGun());
    assert(shipDocGetGunCount(&se->doc) == 4);
    assert(shipDocGetPropInt(&se->doc, "NUMBER_OF_GUNS", -1) == 4);

    /* Undo brings it back to 5 */
    assert(shipEditorUndo());
    assert(shipDocGetGunCount(&se->doc) == 5);
    assert(shipDocGetPropInt(&se->doc, "NUMBER_OF_GUNS", -1) == 5);

    /* 6. Export .shp and re-import */
    assert(shipEditorExportToFile(tmpPath));
    assert(shipDocLoadFromFile(&reloaded, tmpPath));
    assert(shipDocGetGunCount(&reloaded) == 5);
    assert(shipDocGetPropInt(&reloaded, "NUMBER_OF_GUNS", -1) == 5);
    assert(fabsf(shipDocGetGunFieldFloat(&reloaded, 3, "OffsetX", 0.0f) - (-15.0f)) < 0.01f);
    shipDocFree(&reloaded);

    /* 7. Research tree unlocks */
    assert(shipDocGetTechCount() == 30);
    {
        sdword ionIdx = shipDocFindTechByName("IonWeapons");
        sdword ch2Idx = shipDocFindTechByName("Chassis2");
        assert(ionIdx >= 0 && ch2Idx >= 0);
        shipEditorToggleTech(ionIdx);
        shipEditorToggleTech(ch2Idx);
        assert((shipEditorGetResearchMask() & (1u << ionIdx)) != 0);
        assert((shipEditorGetResearchMask() & (1u << ch2Idx)) != 0);
        assert(shipEditorExportResearchSnippet(tmpRes));

        fp = fopen(tmpRes, "rb");
        assert(fp != NULL);
        got = fread(buf, 1, sizeof(buf) - 1, fp);
        fclose(fp);
        buf[got] = '\0';
        assert(strstr(buf, "MPR1ShipDepend TestFrigate") != NULL);
        assert(strstr(buf, "IonWeapons") != NULL);
        assert(strstr(buf, "Chassis2") != NULL);
    }

    /* Round-trip CSV tech mask parsing */
    {
        udword mask = shipDocParseTechMask("Chassis2, IonWeapons");
        assert(mask == shipEditorGetResearchMask());
    }

    /* Default Kushan (R1) & Taiidan (R2) catalogs */
    assert(shipEditorGetFactionCount() == 2);
    assert(strcmp(shipEditorGetFactionSlug(0), "r1") == 0);
    assert(strcmp(shipEditorGetFactionSlug(1), "r2") == 0);
    assert(shipEditorGetFactionShipCount(0) >= 25);
    assert(shipEditorGetFactionShipCount(1) >= 25);

    remove(tmpPath);
    remove(tmpRes);
    shipEditorShutdown();
}

static void test_edit_gun_damage_and_ship_stats(void)
{
    ShipEditorState *se;
    ShipDoc reloaded;
    char *saved = NULL;
    size_t len = 0;
    char rows[10][SE_ROW_MAX];
    sdword nrows;

    shipEditorInit();
    se = shipEditorGet();
    assert(shipEditorImportFromBuffer("r1", "TestFrigate", "mem://TestFrigate.shp", kSampleShp, strlen(kSampleShp)));
    shipEditorSelectGun(0);

    /* Edit top-level ship stats */
    assert(shipDocSetPropFloat(&se->doc, "maxhealth", 2500.0f));
    assert(shipDocSetPropFloat(&se->doc, "maxvelocity", 360.0f));
    assert(shipDocSetPropFloat(&se->doc, "mass", 180.0f));
    assert(shipDocSetPropInt(&se->doc, "buildCost", 900));
    assert(shipDocSetPropInt(&se->doc, "buildTime", 42));
    assert(shipDocSetPropFloat(&se->doc, "maxFuel", 1200.0f));

    /* Edit gun damage, range, speed, fire time, and offset directly */
    assert(shipDocSetGunFieldFloat(&se->doc, 0, "DamageLo", 55.0f));
    assert(shipDocSetGunFieldFloat(&se->doc, 0, "DamageHi", 95.0f));
    assert(shipDocSetGunFieldFloat(&se->doc, 0, "BulletRange", 4500.0f));
    assert(shipDocSetGunFieldFloat(&se->doc, 0, "BulletSpeed", 6000.0f));
    assert(shipDocSetGunFieldFloat(&se->doc, 0, "FireTime", 0.75f));
    assert(shipDocSetGunFieldFloat(&se->doc, 0, "OffsetX", 22.5f));

    /* Nudge helpers + undo */
    assert(shipEditorAdjustSelectedGunDamage(10.0f));
    assert(fabsf(shipDocGetGunFieldFloat(&se->doc, 0, "DamageLo", 0.0f) - 65.0f) < 0.01f);
    assert(fabsf(shipDocGetGunFieldFloat(&se->doc, 0, "DamageHi", 0.0f) - 105.0f) < 0.01f);
    assert(shipEditorUndo());
    assert(fabsf(shipDocGetGunFieldFloat(&se->doc, 0, "DamageLo", 0.0f) - 55.0f) < 0.01f);

    /* Negative damage/firetime clamping */
    assert(shipEditorAdjustSelectedGunDamage(-500.0f));
    assert(fabsf(shipDocGetGunFieldFloat(&se->doc, 0, "DamageLo", -1.0f) - 0.0f) < 0.01f);
    assert(shipEditorUndo());
    assert(shipEditorAdjustSelectedGunFireTime(-10.0f));
    assert(fabsf(shipDocGetGunFieldFloat(&se->doc, 0, "FireTime", 0.0f) - 0.05f) < 0.01f);
    assert(shipEditorUndo());

    /* Inspector rows reflect edited stats */
    nrows = shipEditorInspectorRows(rows, 9);
    assert(nrows >= 8);
    assert(strstr(rows[1], "2500") != NULL);
    assert(strstr(rows[1], "360") != NULL);
    assert(strstr(rows[2], "900") != NULL);
    assert(strstr(rows[5], "55.0") != NULL);
    assert(strstr(rows[5], "95.0") != NULL);
    assert(strstr(rows[6], "4500") != NULL);
    assert(strstr(rows[6], "6000") != NULL);

    /* Round-trip export/import preserves edited stats and gun values */
    saved = shipDocSaveToText(&se->doc, &len);
    assert(saved != NULL && len > 0);
    assert(shipDocLoadFromText(&reloaded, saved, len));
    assert(fabsf(shipDocGetPropFloat(&reloaded, "maxhealth", 0.0f) - 2500.0f) < 0.01f);
    assert(shipDocGetPropInt(&reloaded, "buildCost", 0) == 900);
    assert(fabsf(shipDocGetGunFieldFloat(&reloaded, 0, "DamageLo", 0.0f) - 55.0f) < 0.01f);
    assert(fabsf(shipDocGetGunFieldFloat(&reloaded, 0, "DamageHi", 0.0f) - 95.0f) < 0.01f);
    assert(fabsf(shipDocGetGunFieldFloat(&reloaded, 0, "BulletRange", 0.0f) - 4500.0f) < 0.01f);
    assert(fabsf(shipDocGetGunFieldFloat(&reloaded, 0, "BulletSpeed", 0.0f) - 6000.0f) < 0.01f);
    assert(fabsf(shipDocGetGunFieldFloat(&reloaded, 0, "FireTime", 0.0f) - 0.75f) < 0.01f);
    free(saved);
    shipDocFree(&reloaded);
    shipEditorShutdown();
}

static bool32 sv_rect_is_valid(sdword x0, sdword y0, sdword x1, sdword y1, sdword margin)
{
    return ((x1 - x0) > margin * 2 && (y1 - y0) > margin * 2) ? TRUE : FALSE;
}

static real32 sv_compute_distance(real32 minZoom, real32 approxRadius, real32 zoomScalar)
{
    real32 z = (zoomScalar > 0.1f) ? zoomScalar : 1.2f;
    real32 dist = (minZoom + approxRadius) * z;
    if (dist < 15.0f) dist = 15.0f;
    return dist;
}

static void test_shipview_rect_and_zoom_invariants(void)
{
    /* Degenerate / too-small rectangles rejected cleanly */
    assert(!sv_rect_is_valid(10, 10, 10, 100, 4));
    assert(!sv_rect_is_valid(10, 10, 16, 100, 4));
    assert(!sv_rect_is_valid(10, 10, 100, 18, 4));
    assert(sv_rect_is_valid(366, 4, 814, 684, 4));

    /* Zoom distance clamping matches svRenderShipInRect */
    assert(sv_compute_distance(0.0f, 5.0f, 0.5f) == 15.0f);
    assert(fabsf(sv_compute_distance(50.0f, 100.0f, 0.0f) - 180.0f) < 0.01f);
    assert(fabsf(sv_compute_distance(50.0f, 100.0f, 2.0f) - 300.0f) < 0.01f);
}

int main(void)
{
    test_import_and_lossless_roundtrip();
    test_add_copy_mirror_remove_and_export();
    test_edit_gun_damage_and_ship_stats();
    test_shipview_rect_and_zoom_invariants();
    printf("test_shipdoc_editor: OK\n");
    return 0;
}
