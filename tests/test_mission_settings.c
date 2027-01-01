#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "Campaign.h"
#include "MissionScript.h"
#include "MissionSettings.h"

static void test_mission_settings_and_script_export(void)
{
    MissionSettingsState *ms;
    char *script = NULL;
    size_t len = 0;
    const char *tmpScript = "/tmp/test_mission_settings.script";
    FILE *fp;
    char buf[2048];
    size_t got;

    campaignSystemInit();
    missionSettingsInit();
    ms = missionSettingsGet();

    missionSettingsLoadFromCurrentMission();
    snprintf(ms->openingVideo, sizeof(ms->openingVideo), "00_01.bik");
    snprintf(ms->endingVideo, sizeof(ms->endingVideo), "01_02.bik");
    snprintf(ms->introNis, sizeof(ms->introNis), "N01");
    snprintf(ms->outroNis, sizeof(ms->outroNis), "N02");
    ms->nisRelativeMothership = TRUE;
    ms->musicTrack = 12;
    ms->renderStars = FALSE;
    snprintf(ms->nextMission, sizeof(ms->nextMission), "mission02");

    /* Win/loss cycling */
    assert(ms->winKind == MS_WIN_DESTROY_ALL);
    missionSettingsCycleWinKind(1);
    assert(ms->winKind == MS_WIN_COLLECT_RUS);
    ms->winParam = 1500;
    missionSettingsCycleLossKind(1);
    assert(ms->lossKind == MS_LOSS_ALL_SHIPS_DESTROYED);

    /* Enemy spawn waves */
    assert(missionSettingsAddWave(25.0f, "P2", "P2Swarmer", 6, "SwarmPoint1") == 0);
    assert(missionSettingsAddWave(60.0f, "R2", "IonCannonFrigate", 2, "FlankNorth") == 1);
    assert(ms->waveCount == 2);
    assert(missionSettingsAdjustWaveCount(0, 2));
    assert(ms->waves[0].count == 8);
    assert(missionSettingsAdjustWaveDelay(1, 15.0f));
    assert(ms->waves[1].delaySec == 75.0f);
    assert(missionSettingsCycleWaveRace(1, 1));
    assert(missionSettingsCycleWaveShip(1, 1));
    assert(missionSettingsRemoveWave(0));
    assert(ms->waveCount == 1);

    /* Generate & export script */
    script = missionSettingsGenerateScript(ms, &len);
    assert(script != NULL && len > 0);
    assert(strstr(script, "# OpeningVideo: 00_01.bik") != NULL);
    assert(strstr(script, "# EndingVideo: 01_02.bik") != NULL);
    assert(strstr(script, "# IntroNIS: N01") != NULL);
    assert(strstr(script, "# OutroNIS: N02") != NULL);
    assert(strstr(script, "VarGt rus_collected 1500 -> CompleteMission") != NULL);
    assert(strstr(script, "TeamShipsEq player 0 -> FailMission") != NULL);
    assert(strstr(script, "TimerStart wave_0 75.0") != NULL);
    free(script);

    assert(missionSettingsExportScript(tmpScript));
    fp = fopen(tmpScript, "rb");
    assert(fp != NULL);
    got = fread(buf, 1, sizeof(buf) - 1, fp);
    fclose(fp);
    buf[got] = '\0';
    assert(strstr(buf, "FSM main ENTRY active") != NULL);
    remove(tmpScript);

    /* Verify apply updates active campaign mission */
    assert(missionSettingsApplyToCurrentMission());
    {
        const CampaignMissionDef *cm = campaignGetCurrentMission();
        assert(cm != NULL);
        assert(strcmp(cm->intro_nis_base, "N01") == 0);
        assert(strcmp(cm->outro_nis_base, "N02") == 0);
        assert(cm->music_track == 12);
        assert(cm->render_stars == FALSE);
    }
}

int main(void)
{
    test_mission_settings_and_script_export();
    printf("test_mission_settings: OK\n");
    return 0;
}
