#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "ModManager.h"
#include "Memory.h"

static char tmpRoot[256];

static void makeDir(const char *path)
{
    assert(mkdir(path, 0755) == 0);
}

static void writeFile(const char *path, const char *text)
{
    FILE *fp = fopen(path, "wb");
    assert(fp != NULL);
    fputs(text, fp);
    fclose(fp);
}

static void test_toml_helpers(void)
{
    char key[64], val[128], section[64], out[128];
    bool32 isArr = FALSE;
    char items[4][64];
    char line1[] = "  name = \"Gardens of Kadesh\"   # comment";
    char line2[] = "[[missions]]";
    char line3[] = "[faction.roles]";

    assert(hwTomlParseKeyValue(line1, key, sizeof(key), val, sizeof(val)));
    assert(strcmp(key, "name") == 0);
    hwTomlUnquoteString(val, out, sizeof(out));
    assert(strcmp(out, "Gardens of Kadesh") == 0);

    assert(hwTomlParseSection(line2, section, sizeof(section), &isArr));
    assert(strcmp(section, "missions") == 0 && isArr);
    assert(hwTomlParseSection(line3, section, sizeof(section), &isArr));
    assert(strcmp(section, "faction.roles") == 0 && !isArr);

    assert(hwTomlParseBool("true", FALSE) == TRUE);
    assert(hwTomlParseBool("false", TRUE) == FALSE);
    assert(hwTomlParseInt("-42", 0) == -42);
    assert(hwTomlParseInt("junk", 7) == 7);
    assert(hwTomlParseFloat("2.5", 0.0f) > 2.49f);

    assert(hwTomlParseStringArray("[\"a\", \"b\", \"c\"]", &items[0][0], sizeof(items[0]), 4) == 3);
    assert(strcmp(items[0], "a") == 0 && strcmp(items[2], "c") == 0);
}

static void test_vfs_priority_and_case(void)
{
    char base[320], modA[320], modB[320], f[400], resolved[512];

    snprintf(base, sizeof(base), "%s/base", tmpRoot);
    snprintf(modA, sizeof(modA), "%s/modA", tmpRoot);
    snprintf(modB, sizeof(modB), "%s/modB", tmpRoot);
    makeDir(base);
    makeDir(modA);
    makeDir(modB);

    snprintf(f, sizeof(f), "%s/Data.txt", base);
    writeFile(f, "base");
    snprintf(f, sizeof(f), "%s/data.txt", modA);
    writeFile(f, "modA");
    snprintf(f, sizeof(f), "%s/only_base.txt", base);
    writeFile(f, "x");

    vfsInit();
    assert(vfsMountCount() == 0);
    assert(vfsMountDirectory(base));
    assert(vfsMountDirectory(modA));
    assert(vfsMountDirectory(modA));            /* duplicate is idempotent */
    assert(vfsMountCount() == 2);
    assert(!vfsMountDirectory("/definitely/not/a/dir"));

    /* later mounts win, and case-insensitive lookup crosses case differences */
    assert(vfsResolveReadPath("DATA.TXT", resolved, sizeof(resolved)));
    assert(strstr(resolved, "modA") != NULL);
    assert(vfsResolveReadPath("only_base.txt", resolved, sizeof(resolved)));
    assert(strstr(resolved, "base") != NULL);
    assert(!vfsResolveReadPath("missing.txt", resolved, sizeof(resolved)));

    /* a newer mount shadows older ones */
    snprintf(f, sizeof(f), "%s/DATA.txt", modB);
    writeFile(f, "modB");
    assert(vfsMountDirectory(modB));
    assert(vfsResolveReadPath("data.txt", resolved, sizeof(resolved)));
    assert(strstr(resolved, "modB") != NULL);

    vfsClearMounts();
    assert(vfsMountCount() == 0);
}

static void test_mod_manifest(void)
{
    ModManifest m;
    const char *text =
        "[mod]\n"
        "id = \"hiigara_rising\"\n"
        "name = \"Hiigara Rising\"\n"
        "version = \"0.3\"\n"
        "author = \"Somebody\"\n"
        "dependencies = [\"base\", \"extras\"]\n"
        "campaigns = [\"campaigns/rising.toml\"]\n"
        "factions = [\"factions/hiigaran.toml\", \"factions/vaygr.toml\"]\n"
        "ui_screens = [\"ui/menu.fescreen\"]\n";

    assert(modLoadManifestFromText(text, "/mods/hiigara_rising", &m));
    assert(strcmp(m.id, "hiigara_rising") == 0);
    assert(strcmp(m.name, "Hiigara Rising") == 0);
    assert(strcmp(m.version, "0.3") == 0);
    assert(m.num_dependencies == 2 && strcmp(m.dependencies[1], "extras") == 0);
    assert(m.num_campaigns == 1 && strcmp(m.campaigns[0], "campaigns/rising.toml") == 0);
    assert(m.num_factions == 2 && strcmp(m.factions[1], "factions/vaygr.toml") == 0);
    assert(m.num_ui_screens == 1);
    assert(strcmp(m.root_dir, "/mods/hiigara_rising") == 0);
}

static void test_mod_discovery_mounts_directory(void)
{
    char modsDir[320], oneMod[360], manifest[420];
    snprintf(modsDir, sizeof(modsDir), "%s/Mods", tmpRoot);
    snprintf(oneMod, sizeof(oneMod), "%s/Mods/cool", tmpRoot);
    snprintf(manifest, sizeof(manifest), "%s/Mods/cool/mod.toml", tmpRoot);
    makeDir(modsDir);
    makeDir(oneMod);
    writeFile(manifest, "[mod]\nid = \"cool\"\nname = \"Cool\"\n");

    modResetAll();
    vfsInit();
    assert(modDiscoverInDirectory(modsDir) == 1);
    assert(modGetActiveCount() == 1);
    assert(strcmp(modGetActive(0)->id, "cool") == 0);
    assert(vfsMountCount() == 1);
    modResetAll();
    vfsClearMounts();
}

static void test_text_ui_screens(void)
{
    const char *text =
        "[[screen]]\n"
        "name = \"ModMenu\"\n"
        "[[atom]]\n"
        "name = \"Title\"\n"
        "type = \"StaticText\"\n"
        "x = 10\n"
        "y = 20\n"
        "width = 200\n"
        "height = 30\n"
        "text = \"Hello\"\n"
        "[[link]]\n"
        "name = \"Play\"\n"
        "target = \"Other\"\n"
        "[[screen]]\n"
        "name = \"Other\"\n";
    fibfileheader *hdr = feParseTextScreens(text);
    fescreen *screens;
    sdword i;
    bool32 foundTitle = FALSE;

    assert(hdr != NULL);
    assert(hdr->nScreens == 2);
    screens = (fescreen *)(hdr + 1);
    assert(strcmp(screens[0].name, "ModMenu") == 0);
    assert(screens[0].nLinks == 1);
    assert(strcmp(screens[0].links[0].linkToName, "Other") == 0);
    for (i = 0; i < screens[0].nAtoms; i++)
    {
        if (screens[0].atoms[i].type == FA_StaticText && screens[0].atoms[i].x == 10 && screens[0].atoms[i].y == 20)
        {
            foundTitle = TRUE;
        }
    }
    assert(foundTitle);
    assert(strcmp(screens[1].name, "Other") == 0);
    assert(screens[1].nAtoms >= 1);
    memFree(hdr);

    assert(feParseTextScreens("# nothing here\n") == NULL);
}

int main(void)
{
    snprintf(tmpRoot, sizeof(tmpRoot), "/tmp/hwtest_vfs_XXXXXX");
    assert(mkdtemp(tmpRoot) != NULL);

    test_toml_helpers();
    test_vfs_priority_and_case();
    test_mod_manifest();
    test_mod_discovery_mounts_directory();
    test_text_ui_screens();

    {
        char cmd[400];
        snprintf(cmd, sizeof(cmd), "rm -rf %s", tmpRoot);
        if (system(cmd) != 0)
        {
            fprintf(stderr, "warning: could not remove %s\n", tmpRoot);
        }
    }
    puts("test_vfs_mods: OK");
    return 0;
}
