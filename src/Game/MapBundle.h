#ifndef ___MAPBUNDLE_H
#define ___MAPBUNDLE_H

#include <stddef.h>
#include "Types.h"
#include "LevelDoc.h"

/*
 * MapBundle (.hwmap): single-file self-contained skirmish map bundle.
 *
 * Packs a skirmish map's main .level file (serialized from LevelDoc), all
 * referenced .missphere files, all referenced/sibling .dist files, and an
 * optional .bmp preview image into one portable file so a map can be shared
 * and imported directly from the Multiplayer screen.
 */

#define MAP_BUNDLE_MAGIC        "#HWMAP 1"
#define MAP_BUNDLE_EXT          ".hwmap"
#define MAP_BUNDLE_NAME_MAX     128
#define MAP_BUNDLE_TITLE_MAX    160
#define MAP_BUNDLE_PATH_MAX     512
#define MAP_BUNDLE_MAX_FILES    128

bool32 mapBundleHasExtension(const char *path);
bool32 mapBundleIsBundleFile(const char *path);

/* Export the given LevelDoc (plus referenced .missphere, .dist, and optional .bmp
 * resolved relative to sourceLevelPath's directory or VFS) into a single .hwmap file. */
bool32 mapBundleExportFromLevelDoc(const LevelDoc *doc,
                                   const char *sourceLevelPath,
                                   const char *destBundlePath);

/* Import a .hwmap bundle (or a plain .level file with sibling assets) into
 * <multiPlayerRootDir>/<mapName>/. Returns TRUE on success and populates
 * optional output metadata. */
bool32 mapBundleImportToDir(const char *bundlePath,
                            const char *multiPlayerRootDir,
                            char *outMapName, size_t outMapNameMax,
                            char *outTitle, size_t outTitleMax,
                            sdword *outMaxPlayers);

/* Read metadata header from a .hwmap bundle without extracting files. */
bool32 mapBundleReadInfo(const char *bundlePath,
                         char *outMapName, size_t outMapNameMax,
                         char *outTitle, size_t outTitleMax,
                         sdword *outMaxPlayers);

#endif
