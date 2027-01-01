#ifndef ___LEVELDOC_H
#define ___LEVELDOC_H

#include <stddef.h>
#include "Types.h"

/*
 * LevelDoc: structured, lossless in-memory model of Homeworld .level / .missphere
 * script files. Every source line is retained verbatim (comments, blank lines,
 * unknown keywords, line endings). Only entries that were edited through this API
 * are re-emitted, so unedited files round-trip byte-for-byte.
 */

typedef enum
{
    LD_RAW = 0,         /* comment / blank / section header / anything unparsed */
    LD_PROP,            /* generic "Key value" property (smZoomMax, SongNumber, ...) */
    LD_MISSION_SPHERE,
    LD_SHIPS,
    LD_DERELICT,
    LD_RESOURCES,
    LD_AIPOINT,
    LD_AIPATH,
    LD_AIBOX,
    LD_AISPHERE,
    LD_EXCLUDE,         /* ExcludeShips / IncludeShips / ExcludeDerelict ... */
    LD_LIGHTING,
    LD_BACKGROUND,
    LD_HAZARD,
    LD_KIND_COUNT
} LevelEntryKind;

typedef struct
{
    LevelEntryKind kind;
    char *raw;          /* original line text without line terminator */
    char *keyword;      /* NULL for LD_RAW */
    char *args;         /* text after keyword, NULL for LD_RAW */
    bool32 dirty;       /* re-emit from keyword/args instead of raw */
    bool32 deleted;
    bool32 transient;   /* expanded from .missphere for editor viewing only; never saved back to .level */
    char *sphereFile;   /* source .missphere filename for transient entries, NULL otherwise */
    sdword sphereEntryIdx; /* index in source .missphere when sphereFile != NULL, else -1 */
} LevelEntry;

typedef struct
{
    LevelEntry *entries;
    sdword count;
    sdword capacity;
    bool32 crlf;                /* dominant line ending of the source */
    bool32 trailingNewline;     /* source ended with a line terminator */
} LevelDoc;

void levelDocInit(LevelDoc *doc);
void levelDocFree(LevelDoc *doc);
bool32 levelDocClone(LevelDoc *dst, const LevelDoc *src);

bool32 levelDocLoadFromText(LevelDoc *doc, const char *text, size_t len);
bool32 levelDocLoadFromFile(LevelDoc *doc, const char *path);
char *levelDocSaveToText(const LevelDoc *doc, size_t *outLen);  /* malloc'd, caller frees */
bool32 levelDocSaveToFile(const LevelDoc *doc, const char *path);

/* Query */
sdword levelDocEntryCount(const LevelDoc *doc);                 /* includes raw lines, excludes deleted */
sdword levelDocCountKind(const LevelDoc *doc, LevelEntryKind kind);
sdword levelDocFindKind(const LevelDoc *doc, LevelEntryKind kind, sdword nth);   /* entry index or -1 */
sdword levelDocFindProp(const LevelDoc *doc, const char *key);  /* entry index or -1 */
const LevelEntry *levelDocGetEntry(const LevelDoc *doc, sdword index);
LevelEntryKind levelDocKindFromKeyword(const char *keyword);
const char *levelDocKindName(LevelEntryKind kind);

/* Properties */
real32 levelDocGetPropFloat(const LevelDoc *doc, const char *key, real32 defaultVal);
sdword levelDocGetPropInt(const LevelDoc *doc, const char *key, sdword defaultVal);
bool32 levelDocSetProp(LevelDoc *doc, const char *key, const char *value);       /* adds if missing */
bool32 levelDocSetPropFloat(LevelDoc *doc, const char *key, real32 value);

/* Mutation */
sdword levelDocAddEntry(LevelDoc *doc, const char *keyword, const char *args);   /* returns index */
sdword levelDocAddTransientEntry(LevelDoc *doc, const char *keyword, const char *args);
void levelDocSetEntrySphereRef(LevelDoc *doc, sdword index, const char *sphereFile, sdword sphereEntryIdx);
bool32 levelDocRemoveEntry(LevelDoc *doc, sdword index);
bool32 levelDocSetArgs(LevelDoc *doc, sdword index, const char *args);

/* Typed field access. Fields are delimited by commas if present, else whitespace. */
sdword levelDocFieldCount(const LevelDoc *doc, sdword index);
bool32 levelDocGetField(const LevelDoc *doc, sdword index, sdword field, char *out, size_t outMax);
bool32 levelDocSetField(LevelDoc *doc, sdword index, sdword field, const char *value);

/* Position helpers (Ships, Derelict, Resources, AIPoint, AIPath, AIBox, AISphere, MissionSphere) */
bool32 levelDocGetPosition(const LevelDoc *doc, sdword index, real32 xyz[3]);
bool32 levelDocSetPosition(LevelDoc *doc, sdword index, const real32 xyz[3]);

/* Ships helpers */
typedef struct
{
    char label[48];
    real32 position[3];
    real32 rotation;
    char race[32];
    char shipType[64];
    sdword count;
} LevelShipInfo;

bool32 levelDocGetShip(const LevelDoc *doc, sdword index, LevelShipInfo *out);
bool32 levelDocSetShipRace(LevelDoc *doc, sdword index, const char *race);
bool32 levelDocSetShipType(LevelDoc *doc, sdword index, const char *shipType);
bool32 levelDocSetShipCount(LevelDoc *doc, sdword index, sdword count);
bool32 levelDocEnsureIncludeShip(LevelDoc *doc, const char *race, const char *shipType);
sdword levelDocAddShip(LevelDoc *doc, const char *label, const real32 xyz[3], real32 rotDeg,
                       const char *race, const char *shipType, sdword count);

/* AI entity creation */
sdword levelDocAddAIPoint(LevelDoc *doc, const char *label, const real32 xyz[3]);
sdword levelDocAddAISphere(LevelDoc *doc, const char *label, const real32 xyz[3], real32 diameter);
sdword levelDocAddAIBox(LevelDoc *doc, const char *label, const real32 xyz[3], real32 w, real32 h, real32 d);

/* Resources helpers: Resources <type>,<x>,<y>,<z>,<layout>,<dist>,<count>,<radius>,<len>,<roty>,<rotz>,<attr>,<param> */
typedef struct
{
    char objType[32];
    real32 position[3];
    char layout[32];
    char distFile[64];
    sdword count;
    real32 radius;
    real32 length;
    real32 roty;
    real32 rotz;
    sdword resourceValue;
} LevelResourceInfo;

bool32 levelDocGetResource(const LevelDoc *doc, sdword index, LevelResourceInfo *out);
bool32 levelDocSetResourceType(LevelDoc *doc, sdword index, const char *objType);
bool32 levelDocSetResourceDist(LevelDoc *doc, sdword index, const char *distFile);
bool32 levelDocSetResourceCount(LevelDoc *doc, sdword index, sdword count);
bool32 levelDocSetResourceRadius(LevelDoc *doc, sdword index, real32 radius);
bool32 levelDocSetResourceValue(LevelDoc *doc, sdword index, sdword resourceValue);
sdword levelDocAddResource(LevelDoc *doc, const char *objType, const real32 xyz[3],
                           const char *layout, const char *distFile, sdword count, real32 radius);

/* Derelicts helpers: Derelict <type>,<x>,<y>,<z>,<roty>,<rotz>,<attr>,<param>,<misc> */
typedef struct
{
    char derelictType[64];
    real32 position[3];
    real32 roty;
    real32 rotz;
    real32 scale;   /* per-instance scale multiplier (used for worldRender planets; default 1.0) */
} LevelDerelictInfo;

bool32 levelDocIsPlanetDerelict(const char *derelictType);
bool32 levelDocGetDerelict(const LevelDoc *doc, sdword index, LevelDerelictInfo *out);
bool32 levelDocSetDerelictType(LevelDoc *doc, sdword index, const char *derelictType);
bool32 levelDocSetDerelictRotation(LevelDoc *doc, sdword index, real32 roty, real32 rotz);
bool32 levelDocSetDerelictScale(LevelDoc *doc, sdword index, real32 scale);
sdword levelDocAddDerelict(LevelDoc *doc, const char *derelictType, const real32 xyz[3], real32 roty, real32 rotz);

/* Environmental Hazard Zone helpers: HazardZone <label>,<x>,<y>,<z>,<radius>,<dps>,<interval>,<shielded_by_dust> */
typedef struct
{
    char label[48];
    real32 position[3];
    real32 radius;
    real32 dps;
    real32 interval;
    bool32 shieldedByDust;
} LevelHazardInfo;

bool32 levelDocGetHazard(const LevelDoc *doc, sdword index, LevelHazardInfo *out);
bool32 levelDocSetHazardRadius(LevelDoc *doc, sdword index, real32 radius);
bool32 levelDocSetHazardDps(LevelDoc *doc, sdword index, real32 dps);
bool32 levelDocSetHazardShielded(LevelDoc *doc, sdword index, bool32 shielded);
sdword levelDocAddHazard(LevelDoc *doc, const char *label, const real32 xyz[3],
                         real32 radius, real32 dps, real32 interval, bool32 shieldedByDust);

/* Map metadata helpers: bracketed [Title] header line and "; Info: ..." comment line */
bool32 levelDocGetMapTitle(const LevelDoc *doc, char *out, size_t outMax);
bool32 levelDocSetMapTitle(LevelDoc *doc, const char *title);
bool32 levelDocGetMapDescription(const LevelDoc *doc, char *out, size_t outMax);
bool32 levelDocSetMapDescription(LevelDoc *doc, const char *description);

/* Structural equality of two docs after normalizing through serialization (for tests/editor undo) */
bool32 levelDocEquals(const LevelDoc *a, const LevelDoc *b);

#endif
