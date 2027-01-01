#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "Blobs.h"
#include "SinglePlayer.h"
#include "Universe.h"

/* Minimal stubs for symbols referenced by Blobs.c outside this test. */
Universe universe;
BlobProperties collBlobProperties;
real32 SINGLEPLAYER_BOBBIGGESTRADIUS_LEVEL6 = 10000.0f;
bool32 singlePlayerGame = FALSE;
bool32 smGhostMode = FALSE;

bool32 allianceIsShipAlly(Ship *ship, Player *player)
{
    (void)ship;
    (void)player;
    return FALSE;
}

void battleChatterFleetAttempt(sdword chatterType, Ship *ship, sdword data)
{
    (void)chatterType;
    (void)ship;
    (void)data;
}

MissionEnum spGetCurrentMission(void)
{
    return 0;
}

bool32 smStrchr(char *str, char c)
{
    (void)str;
    (void)c;
    return FALSE;
}

void AddSpaceObjToSelectionAfterIndex(SpaceObj *obj, SpaceObjSelection *selection, sdword index)
{
    sdword i;
    for (i = selection->numSpaceObjs; i > index + 1; i--)
    {
        selection->SpaceObjPtr[i] = selection->SpaceObjPtr[i - 1];
    }
    selection->SpaceObjPtr[index + 1] = obj;
    selection->numSpaceObjs++;
}

void AddSpaceObjToSelectionBeforeIndex(SpaceObj *obj, SpaceObjSelection *selection, sdword index)
{
    sdword i;
    for (i = selection->numSpaceObjs; i > index; i--)
    {
        selection->SpaceObjPtr[i] = selection->SpaceObjPtr[i - 1];
    }
    selection->SpaceObjPtr[index] = obj;
    selection->numSpaceObjs++;
}

bool32 RemoveSpaceObjFromSelectionPreserveOrder(SpaceObjSelection *selection, SpaceObj *obj)
{
    sdword i, j;
    for (i = 0; i < selection->numSpaceObjs; i++)
    {
        if (selection->SpaceObjPtr[i] == obj)
        {
            for (j = i; j < selection->numSpaceObjs - 1; j++)
            {
                selection->SpaceObjPtr[j] = selection->SpaceObjPtr[j + 1];
            }
            selection->numSpaceObjs--;
            return TRUE;
        }
    }
    return FALSE;
}

static BlobProperties make_test_blob_props(void)
{
    BlobProperties props;
    memset(&props, 0, sizeof(props));
    props.bobDensityLow = 0.0f;
    props.bobDensityHigh = 0.0f;
    props.bobStartSphereSize = 1000.0f;
    props.bobSmallestRadius = 100.0f;
    props.bobBiggestRadius = 10000.0f;
    props.bobBiggestRadiusDefault = 10000.0f;
    props.bobOverlapFactor = 1.0f;
    props.bobSqrtOverlapFactor = 1.0f;
    props.bobRadiusCombineMargin = 0.0f;
    return props;
}

/*
 * Regression test for Mission 10 crash:
 * bobUpdateExtraCollBobInfo() asserted (spaceobj->header.objtype != OBJ_MissileType)
 * and unconditionally dereferenced spaceobj->staticinfo, even though mines
 * (OBJ_MissileType / MISSILE_Mine) are intentionally included in collision blobs.
 */
static void test_coll_blob_handles_mine_and_ships(void)
{
    BlobProperties props = make_test_blob_props();
    LinkedList blobList;
    Player testPlayer;
    ShipStaticInfo smallShipStatic;
    ShipStaticInfo bigShipStatic;
    Ship smallShip;
    Ship bigShip;
    Missile mine;
    Missile regularMissile;
    blob *b;

    memset(&testPlayer, 0, sizeof(testPlayer));
    memset(&universe, 0, sizeof(universe));
    universe.curPlayerPtr = &testPlayer;
    listInit(&universe.SpaceObjList);
    listInit(&universe.BulletList);
    listInit(&universe.MissileList);
    listInit(&blobList);

    memset(&smallShipStatic, 0, sizeof(smallShipStatic));
    smallShipStatic.common.mass = 10.0f;
    smallShipStatic.common.staticCollInfo.originalCollSphereSize = 50.0f;

    memset(&bigShipStatic, 0, sizeof(bigShipStatic));
    bigShipStatic.common.mass = 1000.0f;
    bigShipStatic.common.staticCollInfo.originalCollSphereSize = BIG_SHIP_SIZE + 100.0f;

    memset(&smallShip, 0, sizeof(smallShip));
    smallShip.header.objtype = OBJ_ShipType;
    smallShip.header.flags = SOF_Targetable;
    smallShip.staticinfo = &smallShipStatic;
    smallShip.obj.posinfo.position.x = 10.0f;

    memset(&bigShip, 0, sizeof(bigShip));
    bigShip.header.objtype = OBJ_ShipType;
    bigShip.header.flags = SOF_Targetable;
    bigShip.staticinfo = &bigShipStatic;
    bigShip.obj.posinfo.position.x = 20.0f;

    memset(&mine, 0, sizeof(mine));
    mine.header.objtype = OBJ_MissileType;
    mine.header.flags = SOF_Targetable;
    mine.missileType = MISSILE_Mine;
    mine.staticinfo = NULL;
    mine.obj.posinfo.position.x = 30.0f;

    memset(&regularMissile, 0, sizeof(regularMissile));
    regularMissile.header.objtype = OBJ_MissileType;
    regularMissile.header.flags = SOF_Targetable;
    regularMissile.missileType = MISSILE_Regular;
    regularMissile.staticinfo = NULL;
    regularMissile.target = (SpaceObjRotImpTarg *)&smallShip;
    regularMissile.obj.posinfo.position.x = 40.0f;

    listAddNode(&universe.SpaceObjList, &smallShip.header.objlink, &smallShip);
    listAddNode(&universe.SpaceObjList, &bigShip.header.objlink, &bigShip);
    listAddNode(&universe.SpaceObjList, &mine.header.objlink, &mine);
    listAddNode(&universe.SpaceObjList, &regularMissile.header.objlink, &regularMissile);
    listAddNode(&universe.MissileList, &mine.missilelink, &mine);
    listAddNode(&universe.MissileList, &regularMissile.missilelink, &regularMissile);

    bobListCreate(&props, &blobList, 0);

    assert(blobList.num == 1);
    b = (blob *)listGetStructOfNode(blobList.head);
    assert(b != NULL);
    assert(b->blobShips->numShips == 2);
    assert(b->blobSmallShips->numShips == 1);
    assert(b->blobBigShips->numShips == 1);
    assert(b->blobSmallTargets->numTargets == 1);
    assert(b->blobBigTargets->numTargets == 1);
    assert(b->blobMissileMines->numMissiles == 1);
    assert(b->blobMissileMines->MissilePtr[0] == &mine);
    assert(b->blobMissileMissiles->numMissiles == 1);
    assert(b->blobMissileMissiles->MissilePtr[0] == &regularMissile);

    bobListDelete(&blobList);
}

int main(void)
{
    test_coll_blob_handles_mine_and_ships();
    printf("test_blobs: PASS\n");
    return 0;
}
