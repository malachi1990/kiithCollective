#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "LevelDoc.h"
#include "MapBundle.h"

static int g_failures = 0;

#define CHECK(cond) do { \
    if (!(cond)) { \
        fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        g_failures++; \
    } \
} while (0)

static void writeTextFile(const char *path, const char *content)
{
    FILE *fp = fopen(path, "wb");
    CHECK(fp != NULL);
    if (fp != NULL)
    {
        fwrite(content, 1, strlen(content), fp);
        fclose(fp);
    }
}

static void writeBinFile(const char *path, const unsigned char *data, size_t len)
{
    FILE *fp = fopen(path, "wb");
    CHECK(fp != NULL);
    if (fp != NULL)
    {
        fwrite(data, 1, len, fp);
        fclose(fp);
    }
}

static char *readAll(const char *path, size_t *outLen)
{
    FILE *fp = fopen(path, "rb");
    long sz;
    char *buf;
    if (outLen) *outLen = 0;
    if (!fp) return NULL;
    fseek(fp, 0, SEEK_END);
    sz = ftell(fp);
    fseek(fp, 0, SEEK_SET);
    buf = (char *)malloc((size_t)sz + 1);
    if (!buf) { fclose(fp); return NULL; }
    if (sz > 0) (void)fread(buf, 1, (size_t)sz, fp);
    buf[sz] = '\0';
    fclose(fp);
    if (outLen) *outLen = (size_t)sz;
    return buf;
}

int main(void)
{
    const char *srcDir = "/tmp/hw_test_bundle_src";
    const char *mpOutDir = "/tmp/hw_test_bundle_mp";
    const char *srcLevel = "/tmp/hw_test_bundle_src/testmap4.level";
    const char *bundlePath = "/tmp/hw_test_bundle_custom4.hwmap";
    const unsigned char fakeBmp[] = { 'B', 'M', 0x01, 0x02, 0x00, 0xFF, 0x7F, 0xAA, 0x55 };

    mkdir(srcDir, 0755);
    mkdir(mpOutDir, 0755);

    writeTextFile(srcLevel,
                  "; test map\n"
                  "[Test Skirmish (2-4)]\n"
                  "MissionSphere 0,R1,Mothership,0,0,0,30000,0,Mothership_0.missphere,1000\n"
                  "MissionSphere -1,?,ResourceSphere,0,0,0,20000,0,ResourceSphere_0.missphere,1000\n"
                  "SongNumber 1\n");

    writeTextFile("/tmp/hw_test_bundle_src/mothership_0.missphere",
                  "Ships ,0,0,0,0,R1,Mothership,1,NULL_FORMATION|?|?,?,?\n");

    writeTextFile("/tmp/hw_test_bundle_src/resourcesphere_0.missphere",
                  "Resources Asteroid,0,0,0,Sphere,astheavy.dist,10,5000,5000,0,0,0,0\n");

    writeTextFile("/tmp/hw_test_bundle_src/astheavy.dist",
                  "Asteroid0 1 1\nAsteroid3 3 2\n");

    writeBinFile("/tmp/hw_test_bundle_src/testmap4.bmp", fakeBmp, sizeof(fakeBmp));

    /* Export from LevelDoc into a single .hwmap bundle */
    {
        LevelDoc doc;
        levelDocInit(&doc);
        CHECK(levelDocLoadFromFile(&doc, srcLevel));
        CHECK(mapBundleExportFromLevelDoc(&doc, srcLevel, bundlePath));
        levelDocFree(&doc);
    }

    CHECK(mapBundleHasExtension(bundlePath));
    CHECK(mapBundleIsBundleFile(bundlePath));

    /* Inspect metadata header without extracting */
    {
        char name[MAP_BUNDLE_NAME_MAX] = "";
        char title[MAP_BUNDLE_TITLE_MAX] = "";
        sdword maxP = 0;
        CHECK(mapBundleReadInfo(bundlePath, name, sizeof(name), title, sizeof(title), &maxP));
        CHECK(strcmp(name, "hw_test_bundle_custom4") == 0);
        CHECK(strcmp(title, "Test Skirmish (2-4)") == 0);
        CHECK(maxP == 4);
    }

    /* Import into MultiPlayer directory and verify all files round-tripped */
    {
        char name[MAP_BUNDLE_NAME_MAX] = "";
        char title[MAP_BUNDLE_TITLE_MAX] = "";
        sdword maxP = 0;
        size_t len = 0;
        char *text;

        CHECK(mapBundleImportToDir(bundlePath, mpOutDir,
                                   name, sizeof(name),
                                   title, sizeof(title),
                                   &maxP));
        CHECK(strcmp(name, "hw_test_bundle_custom4") == 0);
        CHECK(maxP == 4);

        text = readAll("/tmp/hw_test_bundle_mp/hw_test_bundle_custom4/hw_test_bundle_custom4.level", &len);
        CHECK(text != NULL && strstr(text, "[Test Skirmish (2-4)]") != NULL);
        free(text);

        text = readAll("/tmp/hw_test_bundle_mp/hw_test_bundle_custom4/Mothership_0.missphere", &len);
        CHECK(text != NULL && strstr(text, "Mothership") != NULL);
        free(text);

        text = readAll("/tmp/hw_test_bundle_mp/hw_test_bundle_custom4/astheavy.dist", &len);
        CHECK(text != NULL && strstr(text, "Asteroid3 3 2") != NULL);
        free(text);

        text = readAll("/tmp/hw_test_bundle_mp/hw_test_bundle_custom4/hw_test_bundle_custom4.bmp", &len);
        CHECK(text != NULL && len == sizeof(fakeBmp) && memcmp(text, fakeBmp, sizeof(fakeBmp)) == 0);
        free(text);
    }

    /* Plain .level import must NOT append a .hwmap suffix to the map directory or .level filename */
    {
        char name[MAP_BUNDLE_NAME_MAX] = "";
        char title[MAP_BUNDLE_TITLE_MAX] = "";
        sdword maxP = 0;
        size_t len = 0;
        char *text;
        struct stat st;

        CHECK(mapBundleImportToDir(srcLevel, mpOutDir,
                                   name, sizeof(name),
                                   title, sizeof(title),
                                   &maxP));
        CHECK(strcmp(name, "testmap4") == 0);
        CHECK(strcmp(title, "Test Skirmish (2-4)") == 0);
        CHECK(maxP == 4);

        text = readAll("/tmp/hw_test_bundle_mp/testmap4/testmap4.level", &len);
        CHECK(text != NULL && strstr(text, "[Test Skirmish (2-4)]") != NULL);
        free(text);

        text = readAll("/tmp/hw_test_bundle_mp/testmap4/Mothership_0.missphere", &len);
        CHECK(text != NULL && strstr(text, "Mothership") != NULL);
        free(text);

        text = readAll("/tmp/hw_test_bundle_mp/testmap4/astheavy.dist", &len);
        CHECK(text != NULL && strstr(text, "Asteroid3 3 2") != NULL);
        free(text);

        CHECK(stat("/tmp/hw_test_bundle_mp/testmap4.hwmap", &st) != 0);
    }

    /* Also test path-traversal rejection */
    {
        const char *badBundle = "/tmp/hw_test_bad.hwmap";
        char name[64] = "";
        writeTextFile(badBundle,
                      "#HWMAP 1\nNAME bad2\nTITLE Bad\nMAXPLAYERS 2\nMAIN bad2.level\n\n"
                      "<<<FILE ../evil.txt text 4>>>\nevil\n<<<END>>>\n");
        CHECK(!mapBundleImportToDir(badBundle, mpOutDir, name, sizeof(name), NULL, 0, NULL));
        remove(badBundle);
    }

    if (g_failures == 0)
    {
        printf("PASS: test_map_bundle\n");
        return 0;
    }
    fprintf(stderr, "FAIL: %d checks failed\n", g_failures);
    return 1;
}
