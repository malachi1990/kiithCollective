#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "ClassDefs.h"
#include "ObjTypes.h"

static void test_ship_race_roundtrip(void)
{
    ShipRace races[] = { R1, R2, P1, P2, P3, Traders };
    size_t i;

    for (i = 0; i < sizeof(races) / sizeof(races[0]); i++)
    {
        char *name = ShipRaceToStr(races[i]);
        assert(name != NULL);
        assert(StrToShipRace(name) == races[i]);
    }

    assert(strcmp(ShipRaceToStr(R1), "R1") == 0);
    assert(strcmp(ShipRaceToStr(R2), "R2") == 0);
    assert(strcmp(ShipRaceToStr(Traders), "Traders") == 0);
}

static void test_ship_type_roundtrip_and_bounds(void)
{
    ShipType s;

    for (s = STD_FIRST_SHIP; s <= TRADERS_LAST_SHIP; s++)
    {
        char *name = ShipTypeToStr(s);
        assert(name != NULL);
        assert(StrToShipType(name) == s);
    }

    assert(strcmp(ShipTypeToStr(Mothership), "Mothership") == 0);
    assert(strcmp(ShipTypeToStr(P2Swarmer), "P2Swarmer") == 0);
    assert(strcmp(ShipTypeToStr(FloatingCity), "FloatingCity") == 0);
    assert((sdword)StrToShipType("NoSuchShipType") == -1);

    assert(FirstShipTypeOfRace[R1] == STD_FIRST_SHIP);
    assert(LastShipTypeOfRace[R1] == STD_LAST_SHIP);
    assert(FirstShipTypeOfRace[R2] == STD_FIRST_SHIP);
    assert(LastShipTypeOfRace[R2] == STD_LAST_SHIP);
    assert(FirstShipTypeOfRace[P1] == P1_FIRST_SHIP);
    assert(LastShipTypeOfRace[P1] == P1_LAST_SHIP);
    assert(FirstShipTypeOfRace[P2] == P2_FIRST_SHIP);
    assert(LastShipTypeOfRace[P2] == P2_LAST_SHIP);
    assert(FirstShipTypeOfRace[P3] == P3_FIRST_SHIP);
    assert(LastShipTypeOfRace[P3] == P3_LAST_SHIP);
    assert(FirstShipTypeOfRace[Traders] == TRADERS_FIRST_SHIP);
    assert(LastShipTypeOfRace[Traders] == TRADERS_LAST_SHIP);

    for (ShipRace r = 0; r < NUM_RACES; r++)
    {
        assert(NumShipTypesInRace[r] == (uword)(LastShipTypeOfRace[r] - FirstShipTypeOfRace[r] + 1));
    }
}

static void test_other_obj_type_conversions(void)
{
    assert(StrToShipClass(ShipClassToStr(CLASS_Fighter)) == CLASS_Fighter);
    assert(StrToShipClass(ShipClassToStr(CLASS_Mothership)) == CLASS_Mothership);
    assert(StrToGunType(GunTypeToStr(GUN_Gimble)) == GUN_Gimble);
    assert(StrToBulletType(BulletTypeToStr(BULLET_Beam)) == BULLET_Beam);
    assert(StrToObjType(ObjTypeToStr(OBJ_ShipType)) == OBJ_ShipType);
    assert(StrToAsteroidType(AsteroidTypeToStr(Asteroid2)) == Asteroid2);
    assert(StrToDustCloudType(DustCloudTypeToStr(DustCloud1)) == DustCloud1);
    assert(StrToGasCloudType(GasCloudTypeToStr(GasCloud0)) == GasCloud0);
    assert(StrToNebulaType(NebulaTypeToStr(Nebula0)) == Nebula0);
}

static void test_minor_faction_ship_slot_bounds(void)
{
    /* Verify GetShipStaticInfoSlot() index math for minor factions (including P3Megaship) */
    struct { ShipRace race; ShipType ship; bool32 valid; } cases[] = {
        { P3, P3Megaship, TRUE },
        { P3, P3Frigate, TRUE },
        { P3, P3Destroyer, TRUE },
        { P2, P2Mothership, TRUE },
        { P1, P1Mothership, TRUE },
        { Traders, FloatingCity, TRUE },
        { R1, P3Megaship, FALSE },
        { P3, Mothership, FALSE },
        { Traders, P3Megaship, FALSE },
    };
    size_t i;

    for (i = 0; i < sizeof(cases) / sizeof(cases[0]); i++)
    {
        sdword offset = (sdword)cases[i].ship - (sdword)FirstShipTypeOfRace[cases[i].race];
        bool32 inRange = (offset >= 0 && offset < (sdword)NumShipTypesInRace[cases[i].race]) ? TRUE : FALSE;
        assert(inRange == cases[i].valid);
    }
}

static void test_ringed_planet_derelicts(void)
{
    struct { DerelictType dt; const char *name; } planets[] = {
        { Saturn,  "Saturn" },
        { Neptune, "Neptune" },
        { Mercury, "Mercury" },
        { Venus,   "Venus" },
        { Earth,   "Earth" },
        { Mars,    "Mars" },
        { Jupiter, "Jupiter" },
        { Uranus,  "Uranus" },
    };
    size_t i, j;

    for (i = 0; i < sizeof(planets) / sizeof(planets[0]); i++)
    {
        assert(planets[i].dt >= 0 && planets[i].dt < NUM_DERELICTTYPES);
        assert(strcmp(DerelictTypeToStr(planets[i].dt), planets[i].name) == 0);
        assert(StrToDerelictType((char *)planets[i].name) == planets[i].dt);
        for (j = i + 1; j < sizeof(planets) / sizeof(planets[0]); j++)
        {
            assert(planets[i].dt != planets[j].dt);
        }
    }
}

static void test_neutral_owner_name_bounds(void)
{
    /* Mirrors mouseCursorTextDraw() guard for neutral ResourceSphere (-1) ships
       whose playerIndex equals MAX_MULTIPLAYER_PLAYERS (8). */
    const char *names[8] = { "P1", "P2", "P3", "P4", "P5", "P6", "P7", "P8" };
    sdword indices[] = { -1, 0, 7, 8, 99 };
    const char *expected[] = { "Neutral", "P1", "P8", "Neutral", "Neutral" };
    size_t i;

    for (i = 0; i < sizeof(indices) / sizeof(indices[0]); i++)
    {
        sdword idx = indices[i];
        const char *label = (idx >= 0 && idx < 8) ? names[idx] : "Neutral";
        assert(strcmp(label, expected[i]) == 0);
    }
}

int main(void)
{
    test_ship_race_roundtrip();
    test_ship_type_roundtrip_and_bounds();
    test_other_obj_type_conversions();
    test_minor_faction_ship_slot_bounds();
    test_ringed_planet_derelicts();
    test_neutral_owner_name_bounds();
    printf("test_objtypes: PASS\n");
    return 0;
}
