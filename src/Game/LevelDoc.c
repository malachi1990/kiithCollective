#include "LevelDoc.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

static char *ldStrndup(const char *s, size_t n)
{
    char *p = (char *)malloc(n + 1);
    if (p == NULL)
    {
        return NULL;
    }
    memcpy(p, s, n);
    p[n] = '\0';
    return p;
}

static char *ldStrdup(const char *s)
{
    return ldStrndup(s, strlen(s));
}

static void ldEntryFree(LevelEntry *e)
{
    free(e->raw);
    free(e->keyword);
    free(e->args);
    free(e->sphereFile);
    memset(e, 0, sizeof(*e));
    e->sphereEntryIdx = -1;
}

void levelDocInit(LevelDoc *doc)
{
    memset(doc, 0, sizeof(*doc));
}

void levelDocFree(LevelDoc *doc)
{
    sdword i;
    if (doc == NULL)
    {
        return;
    }
    for (i = 0; i < doc->count; i++)
    {
        ldEntryFree(&doc->entries[i]);
    }
    free(doc->entries);
    memset(doc, 0, sizeof(*doc));
}

static LevelEntry *ldAppend(LevelDoc *doc)
{
    if (doc->count >= doc->capacity)
    {
        sdword newCap = (doc->capacity == 0) ? 64 : doc->capacity * 2;
        LevelEntry *ne = (LevelEntry *)realloc(doc->entries, (size_t)newCap * sizeof(LevelEntry));
        if (ne == NULL)
        {
            return NULL;
        }
        doc->entries = ne;
        doc->capacity = newCap;
    }
    memset(&doc->entries[doc->count], 0, sizeof(LevelEntry));
    doc->entries[doc->count].sphereEntryIdx = -1;
    return &doc->entries[doc->count++];
}

LevelEntryKind levelDocKindFromKeyword(const char *k)
{
    if (k == NULL) return LD_RAW;
    if (strcasecmp(k, "MissionSphere") == 0) return LD_MISSION_SPHERE;
    if (strcasecmp(k, "Ships") == 0) return LD_SHIPS;
    if (strcasecmp(k, "Derelict") == 0) return LD_DERELICT;
    if (strcasecmp(k, "Resources") == 0) return LD_RESOURCES;
    if (strcasecmp(k, "AIPoint") == 0) return LD_AIPOINT;
    if (strcasecmp(k, "AIPath") == 0) return LD_AIPATH;
    if (strcasecmp(k, "AIBox") == 0) return LD_AIBOX;
    if (strcasecmp(k, "AISphere") == 0) return LD_AISPHERE;
    if (strcasecmp(k, "Lighting") == 0) return LD_LIGHTING;
    if (strcasecmp(k, "Background") == 0) return LD_BACKGROUND;
    if (strcasecmp(k, "HazardZone") == 0) return LD_HAZARD;
    if (strncasecmp(k, "Exclude", 7) == 0 || strncasecmp(k, "Include", 7) == 0) return LD_EXCLUDE;
    return LD_PROP;
}

const char *levelDocKindName(LevelEntryKind kind)
{
    switch (kind)
    {
        case LD_RAW:            return "raw";
        case LD_PROP:           return "property";
        case LD_MISSION_SPHERE: return "MissionSphere";
        case LD_SHIPS:          return "Ships";
        case LD_DERELICT:       return "Derelict";
        case LD_RESOURCES:      return "Resources";
        case LD_AIPOINT:        return "AIPoint";
        case LD_AIPATH:         return "AIPath";
        case LD_AIBOX:          return "AIBox";
        case LD_AISPHERE:       return "AISphere";
        case LD_EXCLUDE:        return "Exclude/Include";
        case LD_LIGHTING:       return "Lighting";
        case LD_BACKGROUND:     return "Background";
        case LD_HAZARD:         return "HazardZone";
        case LD_KIND_COUNT:     break;
    }
    return "?";
}

/* Classify one line (raw text may include a trailing '\r'). */
static bool32 ldParseLine(LevelEntry *e, const char *line, size_t len)
{
    char *work;
    char *p;
    char *semi;
    char *slashes;
    char *kw;
    char *argStart;
    size_t wl;

    e->raw = ldStrndup(line, len);
    if (e->raw == NULL)
    {
        return FALSE;
    }
    e->kind = LD_RAW;

    work = ldStrdup(e->raw);
    if (work == NULL)
    {
        return FALSE;
    }
    semi = strchr(work, ';');
    if (semi != NULL)
    {
        *semi = '\0';
    }
    slashes = strstr(work, "//");
    if (slashes != NULL)
    {
        *slashes = '\0';
    }
    /* trim */
    p = work;
    while (*p == ' ' || *p == '\t' || *p == '\r')
    {
        p++;
    }
    wl = strlen(p);
    while (wl > 0 && (p[wl - 1] == ' ' || p[wl - 1] == '\t' || p[wl - 1] == '\r'))
    {
        p[--wl] = '\0';
    }
    if (*p == '\0' || *p == '[')
    {
        free(work);
        return TRUE;
    }

    kw = p;
    argStart = p;
    while (*argStart != '\0' && *argStart != ' ' && *argStart != '\t' && *argStart != '=')
    {
        argStart++;
    }
    if (*argStart != '\0')
    {
        *argStart++ = '\0';
        while (*argStart == ' ' || *argStart == '\t' || *argStart == '=')
        {
            argStart++;
        }
    }
    e->keyword = ldStrdup(kw);
    e->args = ldStrdup(argStart);
    e->kind = levelDocKindFromKeyword(kw);
    free(work);
    return (e->keyword != NULL && e->args != NULL) ? TRUE : FALSE;
}

bool32 levelDocLoadFromText(LevelDoc *doc, const char *text, size_t len)
{
    size_t pos = 0;
    size_t crlfCount = 0;
    size_t lfCount = 0;

    levelDocInit(doc);
    if (text == NULL)
    {
        return FALSE;
    }
    while (pos < len)
    {
        const char *nl = (const char *)memchr(text + pos, '\n', len - pos);
        size_t lineLen = (nl != NULL) ? (size_t)(nl - (text + pos)) : (len - pos);
        LevelEntry *e = ldAppend(doc);
        if (e == NULL || !ldParseLine(e, text + pos, lineLen))
        {
            levelDocFree(doc);
            return FALSE;
        }
        if (nl != NULL)
        {
            lfCount++;
            if (lineLen > 0 && text[pos + lineLen - 1] == '\r')
            {
                crlfCount++;
            }
            pos += lineLen + 1;
            if (pos >= len)
            {
                doc->trailingNewline = TRUE;
            }
        }
        else
        {
            pos = len;
        }
    }
    doc->crlf = (lfCount > 0 && crlfCount * 2 >= lfCount) ? TRUE : FALSE;
    return TRUE;
}

bool32 levelDocLoadFromFile(LevelDoc *doc, const char *path)
{
    FILE *fp;
    long size;
    char *buf;
    bool32 ok;

    levelDocInit(doc);
    fp = fopen(path, "rb");
    if (fp == NULL)
    {
        return FALSE;
    }
    fseek(fp, 0, SEEK_END);
    size = ftell(fp);
    fseek(fp, 0, SEEK_SET);
    if (size < 0)
    {
        fclose(fp);
        return FALSE;
    }
    buf = (char *)malloc((size_t)size + 1);
    if (buf == NULL)
    {
        fclose(fp);
        return FALSE;
    }
    if (size > 0 && fread(buf, 1, (size_t)size, fp) != (size_t)size)
    {
        free(buf);
        fclose(fp);
        return FALSE;
    }
    buf[size] = '\0';
    fclose(fp);
    ok = levelDocLoadFromText(doc, buf, (size_t)size);
    free(buf);
    return ok;
}

bool32 levelDocClone(LevelDoc *dst, const LevelDoc *src)
{
    sdword i;
    levelDocInit(dst);
    dst->crlf = src->crlf;
    dst->trailingNewline = src->trailingNewline;
    for (i = 0; i < src->count; i++)
    {
        const LevelEntry *s = &src->entries[i];
        LevelEntry *d = ldAppend(dst);
        if (d == NULL)
        {
            levelDocFree(dst);
            return FALSE;
        }
        d->kind = s->kind;
        d->dirty = s->dirty;
        d->deleted = s->deleted;
        d->transient = s->transient;
        d->sphereFile = (s->sphereFile != NULL) ? ldStrdup(s->sphereFile) : NULL;
        d->sphereEntryIdx = s->sphereEntryIdx;
        d->raw = (s->raw != NULL) ? ldStrdup(s->raw) : NULL;
        d->keyword = (s->keyword != NULL) ? ldStrdup(s->keyword) : NULL;
        d->args = (s->args != NULL) ? ldStrdup(s->args) : NULL;
    }
    return TRUE;
}

char *levelDocSaveToText(const LevelDoc *doc, size_t *outLen)
{
    size_t cap = 256;
    size_t pos = 0;
    char *out;
    sdword i;
    sdword lastLive = -1;

    for (i = 0; i < doc->count; i++)
    {
        if (!doc->entries[i].deleted && !doc->entries[i].transient)
        {
            const LevelEntry *e = &doc->entries[i];
            cap += (e->raw ? strlen(e->raw) : 0) + (e->keyword ? strlen(e->keyword) : 0) +
                   (e->args ? strlen(e->args) : 0) + 16;
            lastLive = i;
        }
    }
    out = (char *)malloc(cap);
    if (out == NULL)
    {
        return NULL;
    }
    for (i = 0; i < doc->count; i++)
    {
        const LevelEntry *e = &doc->entries[i];
        if (e->deleted || e->transient)
        {
            continue;
        }
        if (e->dirty && e->keyword != NULL)
        {
            bool32 cr = (e->raw != NULL) ? ((strlen(e->raw) > 0 && e->raw[strlen(e->raw) - 1] == '\r') ? TRUE : FALSE)
                                         : doc->crlf;
            pos += (size_t)sprintf(out + pos, "%s    %s", e->keyword, e->args != NULL ? e->args : "");
            if (cr)
            {
                out[pos++] = '\r';
            }
        }
        else if (e->raw != NULL)
        {
            size_t n = strlen(e->raw);
            memcpy(out + pos, e->raw, n);
            pos += n;
        }
        if (i != lastLive || doc->trailingNewline)
        {
            out[pos++] = '\n';
        }
    }
    out[pos] = '\0';
    if (outLen != NULL)
    {
        *outLen = pos;
    }
    return out;
}

bool32 levelDocSaveToFile(const LevelDoc *doc, const char *path)
{
    size_t len = 0;
    char *text = levelDocSaveToText(doc, &len);
    FILE *fp;
    bool32 ok;

    if (text == NULL)
    {
        return FALSE;
    }
    fp = fopen(path, "wb");
    if (fp == NULL)
    {
        free(text);
        return FALSE;
    }
    ok = (fwrite(text, 1, len, fp) == len) ? TRUE : FALSE;
    fclose(fp);
    free(text);
    return ok;
}

sdword levelDocEntryCount(const LevelDoc *doc)
{
    sdword i, n = 0;
    for (i = 0; i < doc->count; i++)
    {
        if (!doc->entries[i].deleted)
        {
            n++;
        }
    }
    return n;
}

sdword levelDocCountKind(const LevelDoc *doc, LevelEntryKind kind)
{
    sdword i, n = 0;
    for (i = 0; i < doc->count; i++)
    {
        if (!doc->entries[i].deleted && doc->entries[i].kind == kind)
        {
            n++;
        }
    }
    return n;
}

sdword levelDocFindKind(const LevelDoc *doc, LevelEntryKind kind, sdword nth)
{
    sdword i, n = 0;
    for (i = 0; i < doc->count; i++)
    {
        if (!doc->entries[i].deleted && doc->entries[i].kind == kind)
        {
            if (n == nth)
            {
                return i;
            }
            n++;
        }
    }
    return -1;
}

sdword levelDocFindProp(const LevelDoc *doc, const char *key)
{
    sdword i;
    for (i = 0; i < doc->count; i++)
    {
        const LevelEntry *e = &doc->entries[i];
        if (!e->deleted && e->keyword != NULL && strcasecmp(e->keyword, key) == 0)
        {
            return i;
        }
    }
    return -1;
}

const LevelEntry *levelDocGetEntry(const LevelDoc *doc, sdword index)
{
    if (index < 0 || index >= doc->count || doc->entries[index].deleted)
    {
        return NULL;
    }
    return &doc->entries[index];
}

real32 levelDocGetPropFloat(const LevelDoc *doc, const char *key, real32 defaultVal)
{
    sdword i = levelDocFindProp(doc, key);
    if (i < 0 || doc->entries[i].args == NULL || doc->entries[i].args[0] == '\0')
    {
        return defaultVal;
    }
    return (real32)strtod(doc->entries[i].args, NULL);
}

sdword levelDocGetPropInt(const LevelDoc *doc, const char *key, sdword defaultVal)
{
    sdword i = levelDocFindProp(doc, key);
    if (i < 0 || doc->entries[i].args == NULL || doc->entries[i].args[0] == '\0')
    {
        return defaultVal;
    }
    return (sdword)strtol(doc->entries[i].args, NULL, 10);
}

sdword levelDocAddEntry(LevelDoc *doc, const char *keyword, const char *args)
{
    LevelEntry *e = ldAppend(doc);
    if (e == NULL)
    {
        return -1;
    }
    e->keyword = ldStrdup(keyword);
    e->args = ldStrdup(args != NULL ? args : "");
    e->kind = levelDocKindFromKeyword(keyword);
    e->dirty = TRUE;
    if (e->keyword == NULL || e->args == NULL)
    {
        return -1;
    }
    return doc->count - 1;
}

sdword levelDocAddTransientEntry(LevelDoc *doc, const char *keyword, const char *args)
{
    sdword idx = levelDocAddEntry(doc, keyword, args);
    if (idx >= 0)
    {
        doc->entries[idx].transient = TRUE;
    }
    return idx;
}

bool32 levelDocSetArgs(LevelDoc *doc, sdword index, const char *args)
{
    char *copy;
    if (levelDocGetEntry(doc, index) == NULL || doc->entries[index].keyword == NULL)
    {
        return FALSE;
    }
    copy = ldStrdup(args);
    if (copy == NULL)
    {
        return FALSE;
    }
    free(doc->entries[index].args);
    doc->entries[index].args = copy;
    doc->entries[index].dirty = TRUE;
    return TRUE;
}

bool32 levelDocSetProp(LevelDoc *doc, const char *key, const char *value)
{
    sdword i = levelDocFindProp(doc, key);
    if (i >= 0)
    {
        return levelDocSetArgs(doc, i, value);
    }
    return (levelDocAddEntry(doc, key, value) >= 0) ? TRUE : FALSE;
}

bool32 levelDocSetPropFloat(LevelDoc *doc, const char *key, real32 value)
{
    char buf[64];
    snprintf(buf, sizeof(buf), "%.1f", (double)value);
    return levelDocSetProp(doc, key, buf);
}

void levelDocSetEntrySphereRef(LevelDoc *doc, sdword index, const char *sphereFile, sdword sphereEntryIdx)
{
    LevelEntry *e;
    if (doc == NULL || index < 0 || index >= doc->count)
    {
        return;
    }
    e = &doc->entries[index];
    free(e->sphereFile);
    e->sphereFile = (sphereFile != NULL && sphereFile[0] != '\0') ? ldStrdup(sphereFile) : NULL;
    e->sphereEntryIdx = (e->sphereFile != NULL) ? sphereEntryIdx : -1;
}

bool32 levelDocRemoveEntry(LevelDoc *doc, sdword index)
{
    if (levelDocGetEntry(doc, index) == NULL)
    {
        return FALSE;
    }
    doc->entries[index].deleted = TRUE;
    return TRUE;
}

/* ---- field splitting ---------------------------------------------------- */

#define LD_MAX_FIELDS 64

typedef struct
{
    char delim;
    sdword count;
    const char *start[LD_MAX_FIELDS];
    size_t len[LD_MAX_FIELDS];
} LdFields;

static void ldSplit(const char *args, LdFields *f)
{
    const char *p = args;
    f->count = 0;
    f->delim = (strchr(args, ',') != NULL) ? ',' : ' ';
    if (f->delim == ',')
    {
        for (;;)
        {
            const char *q = strchr(p, ',');
            size_t n = (q != NULL) ? (size_t)(q - p) : strlen(p);
            if (f->count < LD_MAX_FIELDS)
            {
                f->start[f->count] = p;
                f->len[f->count] = n;
                f->count++;
            }
            if (q == NULL)
            {
                break;
            }
            p = q + 1;
        }
    }
    else
    {
        while (*p != '\0')
        {
            size_t n = 0;
            while (*p == ' ' || *p == '\t')
            {
                p++;
            }
            if (*p == '\0')
            {
                break;
            }
            while (p[n] != '\0' && p[n] != ' ' && p[n] != '\t')
            {
                n++;
            }
            if (f->count < LD_MAX_FIELDS)
            {
                f->start[f->count] = p;
                f->len[f->count] = n;
                f->count++;
            }
            p += n;
        }
    }
}

sdword levelDocFieldCount(const LevelDoc *doc, sdword index)
{
    LdFields f;
    if (levelDocGetEntry(doc, index) == NULL || doc->entries[index].args == NULL)
    {
        return 0;
    }
    ldSplit(doc->entries[index].args, &f);
    return f.count;
}

bool32 levelDocGetField(const LevelDoc *doc, sdword index, sdword field, char *out, size_t outMax)
{
    LdFields f;
    size_t n;
    const char *s;
    if (levelDocGetEntry(doc, index) == NULL || doc->entries[index].args == NULL || outMax == 0)
    {
        return FALSE;
    }
    ldSplit(doc->entries[index].args, &f);
    if (field < 0 || field >= f.count)
    {
        return FALSE;
    }
    s = f.start[field];
    n = f.len[field];
    while (n > 0 && (*s == ' ' || *s == '\t'))
    {
        s++;
        n--;
    }
    while (n > 0 && (s[n - 1] == ' ' || s[n - 1] == '\t'))
    {
        n--;
    }
    if (n >= outMax)
    {
        n = outMax - 1;
    }
    memcpy(out, s, n);
    out[n] = '\0';
    return TRUE;
}

bool32 levelDocSetField(LevelDoc *doc, sdword index, sdword field, const char *value)
{
    LdFields f;
    char *rebuilt;
    size_t cap;
    size_t pos = 0;
    sdword i;
    bool32 ok;

    if (levelDocGetEntry(doc, index) == NULL || doc->entries[index].args == NULL)
    {
        return FALSE;
    }
    ldSplit(doc->entries[index].args, &f);
    if (field < 0 || field >= f.count)
    {
        return FALSE;
    }
    cap = strlen(doc->entries[index].args) + strlen(value) + 8;
    rebuilt = (char *)malloc(cap);
    if (rebuilt == NULL)
    {
        return FALSE;
    }
    for (i = 0; i < f.count; i++)
    {
        if (i > 0)
        {
            rebuilt[pos++] = f.delim;
        }
        if (i == field)
        {
            size_t n = strlen(value);
            memcpy(rebuilt + pos, value, n);
            pos += n;
        }
        else
        {
            memcpy(rebuilt + pos, f.start[i], f.len[i]);
            pos += f.len[i];
        }
    }
    rebuilt[pos] = '\0';
    ok = levelDocSetArgs(doc, index, rebuilt);
    free(rebuilt);
    return ok;
}

static bool32 ldLooksNumeric(const char *s)
{
    return (isdigit((unsigned char)s[0]) || ((s[0] == '-' || s[0] == '+' || s[0] == '.') && s[1] != '\0')) ? TRUE : FALSE;
}

/* Index of the X field for this entry, or -1 if the kind has no position. */
static sdword ldPositionField(const LevelDoc *doc, sdword index)
{
    const LevelEntry *e = &doc->entries[index];
    char tmp[64];
    switch (e->kind)
    {
        case LD_SHIPS:
            if (!levelDocGetField(doc, index, 0, tmp, sizeof(tmp)))
            {
                return -1;
            }
            return (tmp[0] == '\0' || !ldLooksNumeric(tmp)) ? 1 : 0;
        case LD_DERELICT:
        case LD_RESOURCES:
        case LD_AIPOINT:
        case LD_AIPATH:
        case LD_AIBOX:
        case LD_AISPHERE:
        case LD_HAZARD:
            return 1;
        case LD_MISSION_SPHERE:
            if (!levelDocGetField(doc, index, 2, tmp, sizeof(tmp)))
            {
                return -1;
            }
            return ldLooksNumeric(tmp) ? 2 : 3;
        default:
            break;
    }
    return -1;
}

bool32 levelDocGetPosition(const LevelDoc *doc, sdword index, real32 xyz[3])
{
    sdword pf;
    char tmp[64];
    sdword k;
    if (levelDocGetEntry(doc, index) == NULL)
    {
        return FALSE;
    }
    pf = ldPositionField(doc, index);
    if (pf < 0)
    {
        return FALSE;
    }
    for (k = 0; k < 3; k++)
    {
        if (!levelDocGetField(doc, index, pf + k, tmp, sizeof(tmp)))
        {
            return FALSE;
        }
        xyz[k] = (real32)strtod(tmp, NULL);
    }
    return TRUE;
}

bool32 levelDocSetPosition(LevelDoc *doc, sdword index, const real32 xyz[3])
{
    sdword pf;
    sdword k;
    if (levelDocGetEntry(doc, index) == NULL)
    {
        return FALSE;
    }
    pf = ldPositionField(doc, index);
    if (pf < 0)
    {
        return FALSE;
    }
    for (k = 0; k < 3; k++)
    {
        char tmp[64];
        snprintf(tmp, sizeof(tmp), "%.1f", (double)xyz[k]);
        if (!levelDocSetField(doc, index, pf + k, tmp))
        {
            return FALSE;
        }
    }
    return TRUE;
}

bool32 levelDocGetShip(const LevelDoc *doc, sdword index, LevelShipInfo *out)
{
    sdword pf;
    char tmp[96];
    const LevelEntry *e = levelDocGetEntry(doc, index);
    if (e == NULL || e->kind != LD_SHIPS)
    {
        return FALSE;
    }
    pf = ldPositionField(doc, index);
    memset(out, 0, sizeof(*out));
    if (pf < 0 || !levelDocGetPosition(doc, index, out->position))
    {
        return FALSE;
    }
    if (pf > 0 && levelDocGetField(doc, index, 0, tmp, sizeof(tmp)))
    {
        snprintf(out->label, sizeof(out->label), "%s", tmp);
    }
    if (levelDocGetField(doc, index, pf + 3, tmp, sizeof(tmp))) out->rotation = (real32)strtod(tmp, NULL);
    if (levelDocGetField(doc, index, pf + 4, tmp, sizeof(tmp))) snprintf(out->race, sizeof(out->race), "%s", tmp);
    if (levelDocGetField(doc, index, pf + 5, tmp, sizeof(tmp))) snprintf(out->shipType, sizeof(out->shipType), "%s", tmp);
    if (levelDocGetField(doc, index, pf + 6, tmp, sizeof(tmp))) out->count = (sdword)strtol(tmp, NULL, 10);
    return TRUE;
}

static bool32 ldSetShipField(LevelDoc *doc, sdword index, sdword rel, const char *value)
{
    const LevelEntry *e = levelDocGetEntry(doc, index);
    sdword pf;
    if (e == NULL || e->kind != LD_SHIPS)
    {
        return FALSE;
    }
    pf = ldPositionField(doc, index);
    if (pf < 0)
    {
        return FALSE;
    }
    return levelDocSetField(doc, index, pf + rel, value);
}

bool32 levelDocSetShipRace(LevelDoc *doc, sdword index, const char *race)
{
    return ldSetShipField(doc, index, 4, race);
}

bool32 levelDocSetShipType(LevelDoc *doc, sdword index, const char *shipType)
{
    return ldSetShipField(doc, index, 5, shipType);
}

bool32 levelDocSetShipCount(LevelDoc *doc, sdword index, sdword count)
{
    char tmp[32];
    snprintf(tmp, sizeof(tmp), "%d", (int)count);
    return ldSetShipField(doc, index, 6, tmp);
}

bool32 levelDocEnsureIncludeShip(LevelDoc *doc, const char *race, const char *shipType)
{
    sdword i;
    bool32 excluded = FALSE;
    char args[128];

    if (doc == NULL || race == NULL || race[0] == '\0' || shipType == NULL || shipType[0] == '\0')
    {
        return FALSE;
    }
    for (i = 0; i < doc->count; i++)
    {
        const LevelEntry *e = levelDocGetEntry(doc, i);
        char f0[64], f1[64];
        if (e == NULL || e->keyword == NULL) continue;
        if (strcasecmp(e->keyword, "ExcludeShips") == 0)
        {
            if (levelDocGetField(doc, i, 0, f0, sizeof(f0)) &&
                levelDocGetField(doc, i, 1, f1, sizeof(f1)) &&
                strcasecmp(f0, race) == 0 &&
                (strcasecmp(f1, "All") == 0 || strcasecmp(f1, shipType) == 0))
            {
                excluded = TRUE;
            }
        }
        else if (strcasecmp(e->keyword, "IncludeShips") == 0)
        {
            if (levelDocGetField(doc, i, 0, f0, sizeof(f0)) &&
                levelDocGetField(doc, i, 1, f1, sizeof(f1)) &&
                strcasecmp(f0, race) == 0 &&
                (strcasecmp(f1, "All") == 0 || strcasecmp(f1, shipType) == 0))
            {
                return TRUE;    /* already included */
            }
        }
    }
    if (!excluded)
    {
        return FALSE;
    }
    snprintf(args, sizeof(args), "%s,%s", race, shipType);
    return (levelDocAddEntry(doc, "IncludeShips", args) >= 0) ? TRUE : FALSE;
}

sdword levelDocAddShip(LevelDoc *doc, const char *label, const real32 xyz[3], real32 rotDeg,
                       const char *race, const char *shipType, sdword count)
{
    char args[256];
    snprintf(args, sizeof(args), "%s,%.1f,%.1f,%.1f,%.1f,%s,%s,%d,NULL_FORMATION|?|?,0,?",
             (label != NULL) ? label : "",
             (double)xyz[0], (double)xyz[1], (double)xyz[2], (double)rotDeg,
             race, shipType, (int)count);
    return levelDocAddEntry(doc, "Ships", args);
}

sdword levelDocAddAIPoint(LevelDoc *doc, const char *label, const real32 xyz[3])
{
    char args[160];
    snprintf(args, sizeof(args), "%s,%.1f,%.1f,%.1f,0.0", label, (double)xyz[0], (double)xyz[1], (double)xyz[2]);
    return levelDocAddEntry(doc, "AIPoint", args);
}

sdword levelDocAddAISphere(LevelDoc *doc, const char *label, const real32 xyz[3], real32 diameter)
{
    char args[160];
    snprintf(args, sizeof(args), "%s,%.1f,%.1f,%.1f,%.1f", label,
             (double)xyz[0], (double)xyz[1], (double)xyz[2], (double)diameter);
    return levelDocAddEntry(doc, "AISphere", args);
}

sdword levelDocAddAIBox(LevelDoc *doc, const char *label, const real32 xyz[3], real32 w, real32 h, real32 d)
{
    char args[200];
    snprintf(args, sizeof(args), "%s,%.1f,%.1f,%.1f,%.1f,%.1f,%.1f", label,
             (double)xyz[0], (double)xyz[1], (double)xyz[2], (double)w, (double)h, (double)d);
    return levelDocAddEntry(doc, "AIBox", args);
}

bool32 levelDocGetResource(const LevelDoc *doc, sdword index, LevelResourceInfo *out)
{
    char tmp[96];
    const LevelEntry *e = levelDocGetEntry(doc, index);
    if (e == NULL || e->kind != LD_RESOURCES || out == NULL)
    {
        return FALSE;
    }
    memset(out, 0, sizeof(*out));
    if (!levelDocGetField(doc, index, 0, out->objType, sizeof(out->objType)))
    {
        return FALSE;
    }
    if (!levelDocGetPosition(doc, index, out->position))
    {
        return FALSE;
    }
    if (levelDocGetField(doc, index, 4, tmp, sizeof(tmp))) snprintf(out->layout, sizeof(out->layout), "%s", tmp);
    if (levelDocGetField(doc, index, 5, tmp, sizeof(tmp))) snprintf(out->distFile, sizeof(out->distFile), "%s", tmp);
    if (levelDocGetField(doc, index, 6, tmp, sizeof(tmp))) out->count = (sdword)strtol(tmp, NULL, 10);
    if (levelDocGetField(doc, index, 7, tmp, sizeof(tmp))) out->radius = (real32)strtod(tmp, NULL);
    if (levelDocGetField(doc, index, 8, tmp, sizeof(tmp))) out->length = (real32)strtod(tmp, NULL);
    if (levelDocGetField(doc, index, 9, tmp, sizeof(tmp))) out->roty = (real32)strtod(tmp, NULL);
    if (levelDocGetField(doc, index, 10, tmp, sizeof(tmp))) out->rotz = (real32)strtod(tmp, NULL);
    if (levelDocGetField(doc, index, 12, tmp, sizeof(tmp)) && tmp[0] != '?') out->resourceValue = (sdword)strtol(tmp, NULL, 10);
    return TRUE;
}

bool32 levelDocSetResourceType(LevelDoc *doc, sdword index, const char *objType)
{
    const LevelEntry *e = levelDocGetEntry(doc, index);
    if (e == NULL || e->kind != LD_RESOURCES || objType == NULL) return FALSE;
    return levelDocSetField(doc, index, 0, objType);
}

bool32 levelDocSetResourceDist(LevelDoc *doc, sdword index, const char *distFile)
{
    const LevelEntry *e = levelDocGetEntry(doc, index);
    if (e == NULL || e->kind != LD_RESOURCES || distFile == NULL) return FALSE;
    return levelDocSetField(doc, index, 5, distFile);
}

bool32 levelDocSetResourceCount(LevelDoc *doc, sdword index, sdword count)
{
    char tmp[32];
    const LevelEntry *e = levelDocGetEntry(doc, index);
    if (e == NULL || e->kind != LD_RESOURCES) return FALSE;
    snprintf(tmp, sizeof(tmp), "%d", (int)count);
    return levelDocSetField(doc, index, 6, tmp);
}

bool32 levelDocSetResourceRadius(LevelDoc *doc, sdword index, real32 radius)
{
    char tmp[32];
    const LevelEntry *e = levelDocGetEntry(doc, index);
    if (e == NULL || e->kind != LD_RESOURCES) return FALSE;
    snprintf(tmp, sizeof(tmp), "%.1f", (double)radius);
    return levelDocSetField(doc, index, 7, tmp);
}

bool32 levelDocSetResourceValue(LevelDoc *doc, sdword index, sdword resourceValue)
{
    char tmp[32];
    const LevelEntry *e = levelDocGetEntry(doc, index);
    if (e == NULL || e->kind != LD_RESOURCES) return FALSE;
    if (resourceValue < 0) resourceValue = 0;
    snprintf(tmp, sizeof(tmp), "%d", (int)resourceValue);
    return levelDocSetField(doc, index, 12, tmp);
}

sdword levelDocAddResource(LevelDoc *doc, const char *objType, const real32 xyz[3],
                           const char *layout, const char *distFile, sdword count, real32 radius)
{
    char args[256];
    snprintf(args, sizeof(args), "%s,%.1f,%.1f,%.1f,%s,%s,%d,%.1f,%.1f,0.0,0.0,0,?",
             (objType != NULL) ? objType : "Asteroid",
             (double)xyz[0], (double)xyz[1], (double)xyz[2],
             (layout != NULL) ? layout : "Sphere",
             (distFile != NULL) ? distFile : "AsteroidCentre.dist",
             (int)count, (double)radius, (double)(radius * 2.0f));
    return levelDocAddEntry(doc, "Resources", args);
}

bool32 levelDocIsPlanetDerelict(const char *derelictType)
{
    if (derelictType == NULL || derelictType[0] == '\0')
    {
        return FALSE;
    }
    return (strcasecmp(derelictType, "AngelMoon") == 0 ||
            strcasecmp(derelictType, "AngelMoon_clean") == 0 ||
            strcasecmp(derelictType, "Homeworld") == 0 ||
            strcasecmp(derelictType, "PlanetOfOrigin") == 0 ||
            strcasecmp(derelictType, "PlanetOfOrigin_scarred") == 0 ||
            strcasecmp(derelictType, "Saturn") == 0 ||
            strcasecmp(derelictType, "Neptune") == 0 ||
            strcasecmp(derelictType, "Mercury") == 0 ||
            strcasecmp(derelictType, "Venus") == 0 ||
            strcasecmp(derelictType, "Earth") == 0 ||
            strcasecmp(derelictType, "Mars") == 0 ||
            strcasecmp(derelictType, "Jupiter") == 0 ||
            strcasecmp(derelictType, "Uranus") == 0) ? TRUE : FALSE;
}

bool32 levelDocGetDerelict(const LevelDoc *doc, sdword index, LevelDerelictInfo *out)
{
    char tmp[64];
    const LevelEntry *e = levelDocGetEntry(doc, index);
    if (e == NULL || e->kind != LD_DERELICT || out == NULL)
    {
        return FALSE;
    }
    memset(out, 0, sizeof(*out));
    out->scale = 1.0f;
    if (!levelDocGetField(doc, index, 0, out->derelictType, sizeof(out->derelictType)))
    {
        return FALSE;
    }
    if (!levelDocGetPosition(doc, index, out->position))
    {
        return FALSE;
    }
    if (levelDocGetField(doc, index, 4, tmp, sizeof(tmp))) out->roty = (real32)strtod(tmp, NULL);
    if (levelDocGetField(doc, index, 5, tmp, sizeof(tmp))) out->rotz = (real32)strtod(tmp, NULL);
    if (levelDocGetField(doc, index, 8, tmp, sizeof(tmp)))
    {
        const char *st = strstr(tmp, "scale(");
        if (st != NULL)
        {
            real32 s = 1.0f;
            if (sscanf(st, "scale(%f)", &s) == 1 && s > 0.0f)
            {
                if (s < 0.05f) s = 0.05f;
                if (s > 20.0f) s = 20.0f;
                out->scale = s;
            }
        }
    }
    return TRUE;
}

bool32 levelDocSetDerelictType(LevelDoc *doc, sdword index, const char *derelictType)
{
    const LevelEntry *e = levelDocGetEntry(doc, index);
    if (e == NULL || e->kind != LD_DERELICT || derelictType == NULL) return FALSE;
    return levelDocSetField(doc, index, 0, derelictType);
}

static real32 ldNormalizeAngleDeg(real32 deg)
{
    while (deg < 0.0f) deg += 360.0f;
    while (deg >= 360.0f) deg -= 360.0f;
    return deg;
}

bool32 levelDocSetDerelictRotation(LevelDoc *doc, sdword index, real32 roty, real32 rotz)
{
    char buf[32];
    const LevelEntry *e = levelDocGetEntry(doc, index);
    if (e == NULL || e->kind != LD_DERELICT) return FALSE;
    snprintf(buf, sizeof(buf), "%.1f", (double)ldNormalizeAngleDeg(roty));
    if (!levelDocSetField(doc, index, 4, buf)) return FALSE;
    snprintf(buf, sizeof(buf), "%.1f", (double)ldNormalizeAngleDeg(rotz));
    return levelDocSetField(doc, index, 5, buf);
}

bool32 levelDocSetDerelictScale(LevelDoc *doc, sdword index, real32 scale)
{
    LevelDerelictInfo di;
    char buf[48];
    if (!levelDocGetDerelict(doc, index, &di) || !levelDocIsPlanetDerelict(di.derelictType))
    {
        return FALSE;
    }
    if (scale < 0.05f) scale = 0.05f;
    if (scale > 20.0f) scale = 20.0f;
    snprintf(buf, sizeof(buf), "scale(%.2f)", (double)scale);
    return levelDocSetField(doc, index, 8, buf);
}

sdword levelDocAddDerelict(LevelDoc *doc, const char *derelictType, const real32 xyz[3], real32 roty, real32 rotz)
{
    char args[200];
    snprintf(args, sizeof(args), "%s,%.1f,%.1f,%.1f,%.1f,%.1f,0,?,?",
             (derelictType != NULL) ? derelictType : "Scaffold",
             (double)xyz[0], (double)xyz[1], (double)xyz[2], (double)roty, (double)rotz);
    return levelDocAddEntry(doc, "Derelict", args);
}

bool32 levelDocGetHazard(const LevelDoc *doc, sdword index, LevelHazardInfo *out)
{
    char tmp[64];
    const LevelEntry *e = levelDocGetEntry(doc, index);
    if (e == NULL || e->kind != LD_HAZARD || out == NULL)
    {
        return FALSE;
    }
    memset(out, 0, sizeof(*out));
    if (levelDocGetField(doc, index, 0, tmp, sizeof(tmp))) snprintf(out->label, sizeof(out->label), "%s", tmp);
    if (!levelDocGetPosition(doc, index, out->position))
    {
        return FALSE;
    }
    out->radius = (levelDocGetField(doc, index, 4, tmp, sizeof(tmp))) ? (real32)strtod(tmp, NULL) : 5000.0f;
    out->dps = (levelDocGetField(doc, index, 5, tmp, sizeof(tmp))) ? (real32)strtod(tmp, NULL) : 15.0f;
    out->interval = (levelDocGetField(doc, index, 6, tmp, sizeof(tmp))) ? (real32)strtod(tmp, NULL) : 1.0f;
    out->shieldedByDust = (levelDocGetField(doc, index, 7, tmp, sizeof(tmp)) && strtol(tmp, NULL, 10) != 0) ? TRUE : FALSE;
    return TRUE;
}

bool32 levelDocSetHazardRadius(LevelDoc *doc, sdword index, real32 radius)
{
    char tmp[32];
    const LevelEntry *e = levelDocGetEntry(doc, index);
    if (e == NULL || e->kind != LD_HAZARD) return FALSE;
    snprintf(tmp, sizeof(tmp), "%.1f", (double)radius);
    return levelDocSetField(doc, index, 4, tmp);
}

bool32 levelDocSetHazardDps(LevelDoc *doc, sdword index, real32 dps)
{
    char tmp[32];
    const LevelEntry *e = levelDocGetEntry(doc, index);
    if (e == NULL || e->kind != LD_HAZARD) return FALSE;
    snprintf(tmp, sizeof(tmp), "%.1f", (double)dps);
    return levelDocSetField(doc, index, 5, tmp);
}

bool32 levelDocSetHazardShielded(LevelDoc *doc, sdword index, bool32 shielded)
{
    const LevelEntry *e = levelDocGetEntry(doc, index);
    if (e == NULL || e->kind != LD_HAZARD) return FALSE;
    return levelDocSetField(doc, index, 7, shielded ? "1" : "0");
}

sdword levelDocAddHazard(LevelDoc *doc, const char *label, const real32 xyz[3],
                         real32 radius, real32 dps, real32 interval, bool32 shieldedByDust)
{
    char args[200];
    snprintf(args, sizeof(args), "%s,%.1f,%.1f,%.1f,%.1f,%.1f,%.2f,%d",
             (label != NULL && label[0] != '\0') ? label : "Hazard1",
             (double)xyz[0], (double)xyz[1], (double)xyz[2],
             (double)radius, (double)dps, (double)interval, shieldedByDust ? 1 : 0);
    return levelDocAddEntry(doc, "HazardZone", args);
}

static bool32 ldIsTitleLine(const char *s, const char **outStart, size_t *outLen)
{
    const char *p, *end;
    if (s == NULL) return FALSE;
    p = s;
    while (*p == ' ' || *p == '\t') p++;
    if (*p != '[') return FALSE;
    end = p + strlen(p);
    while (end > p && (end[-1] == ' ' || end[-1] == '\t' || end[-1] == '\r' || end[-1] == '\n')) end--;
    if (end <= p + 1 || end[-1] != ']') return FALSE;
    if (outStart != NULL) *outStart = p + 1;
    if (outLen != NULL) *outLen = (size_t)((end - 1) - (p + 1));
    return TRUE;
}

static bool32 ldIsInfoCommentLine(const char *s, const char **outStart)
{
    const char *p;
    if (s == NULL) return FALSE;
    p = s;
    while (*p == ' ' || *p == '\t') p++;
    if (*p != ';') return FALSE;
    p++;
    while (*p == ' ' || *p == '\t') p++;
    if (strncasecmp(p, "Info:", 5) != 0) return FALSE;
    p += 5;
    while (*p == ' ' || *p == '\t') p++;
    if (outStart != NULL) *outStart = p;
    return TRUE;
}

static bool32 ldInsertRawAt(LevelDoc *doc, sdword pos, const char *rawLine)
{
    if (doc == NULL || rawLine == NULL) return FALSE;
    if (pos < 0) pos = 0;
    if (pos > doc->count) pos = doc->count;
    if (doc->count >= doc->capacity)
    {
        sdword newCap = (doc->capacity > 0) ? doc->capacity * 2 : 32;
        LevelEntry *ne = (LevelEntry *)realloc(doc->entries, (size_t)newCap * sizeof(LevelEntry));
        if (ne == NULL) return FALSE;
        doc->entries = ne;
        doc->capacity = newCap;
    }
    if (pos < doc->count)
    {
        memmove(&doc->entries[pos + 1], &doc->entries[pos],
                (size_t)(doc->count - pos) * sizeof(LevelEntry));
    }
    memset(&doc->entries[pos], 0, sizeof(LevelEntry));
    doc->entries[pos].kind = LD_RAW;
    doc->entries[pos].raw = strdup(rawLine);
    if (doc->entries[pos].raw == NULL) return FALSE;
    doc->count++;
    return TRUE;
}

bool32 levelDocGetMapTitle(const LevelDoc *doc, char *out, size_t outMax)
{
    sdword i;
    if (doc == NULL || out == NULL || outMax == 0) return FALSE;
    out[0] = '\0';
    for (i = 0; i < doc->count; i++)
    {
        const LevelEntry *e = &doc->entries[i];
        const char *start = NULL;
        size_t len = 0;
        if (!e->deleted && e->kind == LD_RAW && ldIsTitleLine(e->raw, &start, &len))
        {
            if (len >= outMax) len = outMax - 1;
            memcpy(out, start, len);
            out[len] = '\0';
            return TRUE;
        }
    }
    return FALSE;
}

bool32 levelDocSetMapTitle(LevelDoc *doc, const char *title)
{
    char buf[256];
    sdword i;
    if (doc == NULL || title == NULL || title[0] == '\0') return FALSE;
    snprintf(buf, sizeof(buf), "[%s]", title);
    for (i = 0; i < doc->count; i++)
    {
        LevelEntry *e = &doc->entries[i];
        if (!e->deleted && e->kind == LD_RAW && ldIsTitleLine(e->raw, NULL, NULL))
        {
            char *copy = strdup(buf);
            if (copy == NULL) return FALSE;
            free(e->raw);
            e->raw = copy;
            e->dirty = FALSE;
            return TRUE;
        }
    }
    return ldInsertRawAt(doc, 0, buf);
}

bool32 levelDocGetMapDescription(const LevelDoc *doc, char *out, size_t outMax)
{
    sdword i;
    if (doc == NULL || out == NULL || outMax == 0) return FALSE;
    out[0] = '\0';
    for (i = 0; i < doc->count; i++)
    {
        const LevelEntry *e = &doc->entries[i];
        const char *start = NULL;
        if (!e->deleted && e->kind == LD_RAW && ldIsInfoCommentLine(e->raw, &start))
        {
            size_t len = strlen(start);
            while (len > 0 && (start[len - 1] == ' ' || start[len - 1] == '\t' ||
                               start[len - 1] == '\r' || start[len - 1] == '\n'))
            {
                len--;
            }
            if (len >= outMax) len = outMax - 1;
            memcpy(out, start, len);
            out[len] = '\0';
            return TRUE;
        }
    }
    return FALSE;
}

bool32 levelDocSetMapDescription(LevelDoc *doc, const char *description)
{
    char buf[320];
    sdword i, titleIdx = -1;
    if (doc == NULL || description == NULL) return FALSE;
    snprintf(buf, sizeof(buf), "; Info: %s", description);
    for (i = 0; i < doc->count; i++)
    {
        LevelEntry *e = &doc->entries[i];
        if (e->deleted || e->kind != LD_RAW) continue;
        if (ldIsInfoCommentLine(e->raw, NULL))
        {
            char *copy = strdup(buf);
            if (copy == NULL) return FALSE;
            free(e->raw);
            e->raw = copy;
            e->dirty = FALSE;
            return TRUE;
        }
        if (titleIdx < 0 && ldIsTitleLine(e->raw, NULL, NULL))
        {
            titleIdx = i;
        }
    }
    return ldInsertRawAt(doc, (titleIdx >= 0) ? titleIdx : 0, buf);
}

bool32 levelDocEquals(const LevelDoc *a, const LevelDoc *b)
{
    size_t la = 0, lb = 0;
    char *ta = levelDocSaveToText(a, &la);
    char *tb = levelDocSaveToText(b, &lb);
    bool32 same = (ta != NULL && tb != NULL && la == lb && memcmp(ta, tb, la) == 0) ? TRUE : FALSE;
    free(ta);
    free(tb);
    return same;
}
