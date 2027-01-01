#ifndef ___SHIPDOC_H
#define ___SHIPDOC_H

#include <stddef.h>
#include "Types.h"

/*
 * ShipDoc: structured, lossless in-memory model of Homeworld .shp ship definition files.
 * Every non-gun line is retained verbatim (comments, blank lines, unknown properties,
 * line endings). GUN <idx> { ... } blocks are parsed into structured records that can
 * be added, removed, edited, duplicated (normal or X-mirrored), and re-emitted with
 * sequential indices and an accurate NUMBER_OF_GUNS count.
 */

#define SD_KEY_MAX          64
#define SD_VAL_MAX          256
#define SD_FIELD_MAX        64
#define SD_NUM_TECHS        30

typedef struct
{
    char key[SD_KEY_MAX];
    char value[SD_VAL_MAX];
    char *raw;                  /* original line text without terminator, if unedited */
    bool32 dirty;
} ShipField;

typedef struct
{
    ShipField *fields;
    sdword count;
    sdword capacity;
    char *comment;              /* optional header/trailing comment preserved if set */
} ShipGunDoc;

typedef enum
{
    SD_LINE_RAW = 0,            /* comment, blank line, or section marker */
    SD_LINE_PROP,               /* top-level "key value" property */
    SD_LINE_GUN_ANCHOR          /* placeholder where all GUN blocks are emitted */
} ShipLineKind;

typedef struct
{
    ShipLineKind kind;
    char *raw;                  /* original line text without terminator */
    char *key;                  /* NULL for RAW / GUN_ANCHOR */
    char *value;                /* NULL for RAW / GUN_ANCHOR */
    bool32 dirty;
    bool32 deleted;
} ShipLine;

typedef struct
{
    ShipLine *lines;
    sdword lineCount;
    sdword lineCap;

    ShipGunDoc *guns;
    sdword gunCount;
    sdword gunCap;

    bool32 hasGunAnchor;
    bool32 crlf;
    bool32 trailingNewline;
} ShipDoc;

void shipDocInit(ShipDoc *doc);
void shipDocFree(ShipDoc *doc);
bool32 shipDocClone(ShipDoc *dst, const ShipDoc *src);

bool32 shipDocLoadFromText(ShipDoc *doc, const char *text, size_t len);
bool32 shipDocLoadFromFile(ShipDoc *doc, const char *path);
char *shipDocSaveToText(const ShipDoc *doc, size_t *outLen);   /* malloc'd, caller frees */
bool32 shipDocSaveToFile(const ShipDoc *doc, const char *path);

/* Top-level properties */
bool32 shipDocGetProp(const ShipDoc *doc, const char *key, char *outVal, size_t outMax);
real32 shipDocGetPropFloat(const ShipDoc *doc, const char *key, real32 defaultVal);
sdword shipDocGetPropInt(const ShipDoc *doc, const char *key, sdword defaultVal);
bool32 shipDocSetProp(ShipDoc *doc, const char *key, const char *value);
bool32 shipDocSetPropFloat(ShipDoc *doc, const char *key, real32 value);
bool32 shipDocSetPropInt(ShipDoc *doc, const char *key, sdword value);

/* Guns / turrets */
sdword shipDocGetGunCount(const ShipDoc *doc);
const ShipGunDoc *shipDocGetGun(const ShipDoc *doc, sdword gunIndex);
sdword shipDocAddGun(ShipDoc *doc, const ShipGunDoc *tmpl);                 /* NULL = default gun */
sdword shipDocDuplicateGun(ShipDoc *doc, sdword gunIndex);                  /* exact copy */
sdword shipDocDuplicateGunMirroredX(ShipDoc *doc, sdword gunIndex);         /* copy with OffsetX negated */
bool32 shipDocRemoveGun(ShipDoc *doc, sdword gunIndex);

bool32 shipDocGetGunField(const ShipDoc *doc, sdword gunIndex, const char *key, char *outVal, size_t outMax);
real32 shipDocGetGunFieldFloat(const ShipDoc *doc, sdword gunIndex, const char *key, real32 defaultVal);
bool32 shipDocSetGunField(ShipDoc *doc, sdword gunIndex, const char *key, const char *value);
bool32 shipDocSetGunFieldFloat(ShipDoc *doc, sdword gunIndex, const char *key, real32 value);

/* Research tree unlock metadata (matches TechnologyType in ResearchAPI.h) */
sdword shipDocGetTechCount(void);
const char *shipDocGetTechName(sdword techIndex);
const char *shipDocGetTechDefaultUnlocks(sdword techIndex);
sdword shipDocFindTechByName(const char *name);
bool32 shipDocFormatTechMask(udword mask, char *outBuf, size_t outMax);
bool32 shipDocFormatShipDependLine(const char *prefix, const char *shipType, udword techMask, char *outBuf, size_t outMax);
udword shipDocParseTechMask(const char *csv);

#endif
