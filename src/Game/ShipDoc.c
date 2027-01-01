#include "ShipDoc.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#define sd_strcasecmp _stricmp
#else
#include <strings.h>
#define sd_strcasecmp strcasecmp
#endif

static char *sdStrdup(const char *s)
{
    size_t n;
    char *copy;
    if (s == NULL)
    {
        return NULL;
    }
    n = strlen(s);
    copy = (char *)malloc(n + 1);
    if (copy != NULL)
    {
        memcpy(copy, s, n + 1);
    }
    return copy;
}

static char *sdStrndup(const char *s, size_t n)
{
    char *copy = (char *)malloc(n + 1);
    if (copy != NULL)
    {
        memcpy(copy, s, n);
        copy[n] = '\0';
    }
    return copy;
}

static const char *sdSkipWs(const char *s)
{
    while (*s == ' ' || *s == '\t')
    {
        s++;
    }
    return s;
}

static void sdTrimTrailingWs(char *s)
{
    size_t len = strlen(s);
    while (len > 0 && (s[len - 1] == ' ' || s[len - 1] == '\t' || s[len - 1] == '\r' || s[len - 1] == '\n'))
    {
        s[--len] = '\0';
    }
}

static void sdGunFree(ShipGunDoc *g)
{
    sdword i;
    if (g == NULL)
    {
        return;
    }
    for (i = 0; i < g->count; i++)
    {
        free(g->fields[i].raw);
    }
    free(g->fields);
    free(g->comment);
    memset(g, 0, sizeof(*g));
}

static bool32 sdGunEnsureCap(ShipGunDoc *g, sdword need)
{
    if (need <= g->capacity)
    {
        return TRUE;
    }
    {
        sdword newCap = (g->capacity > 0) ? g->capacity * 2 : 16;
        ShipField *nf;
        while (newCap < need) newCap *= 2;
        nf = (ShipField *)realloc(g->fields, (size_t)newCap * sizeof(ShipField));
        if (nf == NULL)
        {
            return FALSE;
        }
        g->fields = nf;
        g->capacity = newCap;
    }
    return TRUE;
}

static bool32 sdGunClone(ShipGunDoc *dst, const ShipGunDoc *src)
{
    sdword i;
    memset(dst, 0, sizeof(*dst));
    if (src->count > 0)
    {
        dst->fields = (ShipField *)calloc((size_t)src->count, sizeof(ShipField));
        if (dst->fields == NULL)
        {
            return FALSE;
        }
        dst->capacity = src->count;
        dst->count = src->count;
        for (i = 0; i < src->count; i++)
        {
            snprintf(dst->fields[i].key, sizeof(dst->fields[i].key), "%s", src->fields[i].key);
            snprintf(dst->fields[i].value, sizeof(dst->fields[i].value), "%s", src->fields[i].value);
            dst->fields[i].raw = sdStrdup(src->fields[i].raw);
            dst->fields[i].dirty = src->fields[i].dirty;
        }
    }
    dst->comment = sdStrdup(src->comment);
    return TRUE;
}

static bool32 sdGunAppendField(ShipGunDoc *g, const char *key, const char *value, const char *raw, bool32 dirty)
{
    ShipField *f;
    if (!sdGunEnsureCap(g, g->count + 1))
    {
        return FALSE;
    }
    f = &g->fields[g->count++];
    memset(f, 0, sizeof(*f));
    snprintf(f->key, sizeof(f->key), "%s", key ? key : "");
    snprintf(f->value, sizeof(f->value), "%s", value ? value : "");
    f->raw = sdStrdup(raw);
    f->dirty = dirty;
    return TRUE;
}

static bool32 sdGunSetField(ShipGunDoc *g, const char *key, const char *value)
{
    sdword i;
    if (g == NULL || key == NULL || value == NULL)
    {
        return FALSE;
    }
    for (i = 0; i < g->count; i++)
    {
        if (sd_strcasecmp(g->fields[i].key, key) == 0)
        {
            snprintf(g->fields[i].value, sizeof(g->fields[i].value), "%s", value);
            g->fields[i].dirty = TRUE;
            return TRUE;
        }
    }
    return sdGunAppendField(g, key, value, NULL, TRUE);
}

static bool32 sdDocEnsureLineCap(ShipDoc *doc, sdword need)
{
    if (need <= doc->lineCap)
    {
        return TRUE;
    }
    {
        sdword newCap = (doc->lineCap > 0) ? doc->lineCap * 2 : 64;
        ShipLine *nl;
        while (newCap < need) newCap *= 2;
        nl = (ShipLine *)realloc(doc->lines, (size_t)newCap * sizeof(ShipLine));
        if (nl == NULL)
        {
            return FALSE;
        }
        doc->lines = nl;
        doc->lineCap = newCap;
    }
    return TRUE;
}

static bool32 sdDocEnsureGunCap(ShipDoc *doc, sdword need)
{
    if (need <= doc->gunCap)
    {
        return TRUE;
    }
    {
        sdword newCap = (doc->gunCap > 0) ? doc->gunCap * 2 : 8;
        ShipGunDoc *ng;
        while (newCap < need) newCap *= 2;
        ng = (ShipGunDoc *)realloc(doc->guns, (size_t)newCap * sizeof(ShipGunDoc));
        if (ng == NULL)
        {
            return FALSE;
        }
        doc->guns = ng;
        doc->gunCap = newCap;
    }
    return TRUE;
}

static bool32 sdDocAppendLine(ShipDoc *doc, ShipLineKind kind, const char *raw, const char *key, const char *val)
{
    ShipLine *ln;
    if (!sdDocEnsureLineCap(doc, doc->lineCount + 1))
    {
        return FALSE;
    }
    ln = &doc->lines[doc->lineCount++];
    memset(ln, 0, sizeof(*ln));
    ln->kind = kind;
    ln->raw = sdStrdup(raw);
    ln->key = sdStrdup(key);
    ln->value = sdStrdup(val);
    return TRUE;
}

void shipDocInit(ShipDoc *doc)
{
    if (doc != NULL)
    {
        memset(doc, 0, sizeof(*doc));
        doc->trailingNewline = TRUE;
    }
}

void shipDocFree(ShipDoc *doc)
{
    sdword i;
    if (doc == NULL)
    {
        return;
    }
    for (i = 0; i < doc->lineCount; i++)
    {
        free(doc->lines[i].raw);
        free(doc->lines[i].key);
        free(doc->lines[i].value);
    }
    free(doc->lines);
    for (i = 0; i < doc->gunCount; i++)
    {
        sdGunFree(&doc->guns[i]);
    }
    free(doc->guns);
    memset(doc, 0, sizeof(*doc));
}

bool32 shipDocClone(ShipDoc *dst, const ShipDoc *src)
{
    sdword i;
    if (dst == NULL || src == NULL)
    {
        return FALSE;
    }
    shipDocInit(dst);
    dst->hasGunAnchor = src->hasGunAnchor;
    dst->crlf = src->crlf;
    dst->trailingNewline = src->trailingNewline;
    if (src->lineCount > 0)
    {
        dst->lines = (ShipLine *)calloc((size_t)src->lineCount, sizeof(ShipLine));
        if (dst->lines == NULL)
        {
            return FALSE;
        }
        dst->lineCap = src->lineCount;
        dst->lineCount = src->lineCount;
        for (i = 0; i < src->lineCount; i++)
        {
            dst->lines[i].kind = src->lines[i].kind;
            dst->lines[i].raw = sdStrdup(src->lines[i].raw);
            dst->lines[i].key = sdStrdup(src->lines[i].key);
            dst->lines[i].value = sdStrdup(src->lines[i].value);
            dst->lines[i].dirty = src->lines[i].dirty;
            dst->lines[i].deleted = src->lines[i].deleted;
        }
    }
    if (src->gunCount > 0)
    {
        dst->guns = (ShipGunDoc *)calloc((size_t)src->gunCount, sizeof(ShipGunDoc));
        if (dst->guns == NULL)
        {
            shipDocFree(dst);
            return FALSE;
        }
        dst->gunCap = src->gunCount;
        dst->gunCount = src->gunCount;
        for (i = 0; i < src->gunCount; i++)
        {
            if (!sdGunClone(&dst->guns[i], &src->guns[i]))
            {
                shipDocFree(dst);
                return FALSE;
            }
        }
    }
    return TRUE;
}

static bool32 sdSplitKeyVal(const char *line, char *outKey, size_t keyMax, char *outVal, size_t valMax)
{
    const char *p = sdSkipWs(line);
    const char *kstart = p;
    size_t klen;
    if (*p == '\0' || *p == ';' || *p == '#' || (p[0] == '/' && p[1] == '/') || *p == '[' || *p == '{' || *p == '}')
    {
        return FALSE;
    }
    while (*p != '\0' && *p != ' ' && *p != '\t')
    {
        p++;
    }
    klen = (size_t)(p - kstart);
    if (klen == 0 || klen >= keyMax)
    {
        return FALSE;
    }
    memcpy(outKey, kstart, klen);
    outKey[klen] = '\0';
    p = sdSkipWs(p);
    snprintf(outVal, valMax, "%s", p);
    sdTrimTrailingWs(outVal);
    return TRUE;
}

bool32 shipDocLoadFromText(ShipDoc *doc, const char *text, size_t len)
{
    size_t pos = 0;
    sdword crlfCount = 0, lfCount = 0;
    sdword gunState = 0; /* 0 = top-level, 1 = waiting '{', 2 = inside gun block */
    ShipGunDoc *curGun = NULL;

    if (doc == NULL || text == NULL)
    {
        return FALSE;
    }
    shipDocInit(doc);
    doc->trailingNewline = (len > 0 && (text[len - 1] == '\n' || text[len - 1] == '\r')) ? TRUE : FALSE;

    while (pos < len)
    {
        size_t lineStart = pos;
        size_t lineEnd;
        char *raw;
        const char *trimmed;
        char key[SD_KEY_MAX];
        char val[SD_VAL_MAX];

        while (pos < len && text[pos] != '\n' && text[pos] != '\r')
        {
            pos++;
        }
        lineEnd = pos;
        if (pos < len)
        {
            if (text[pos] == '\r' && pos + 1 < len && text[pos + 1] == '\n')
            {
                crlfCount++;
                pos += 2;
            }
            else
            {
                lfCount++;
                pos++;
            }
        }
        raw = sdStrndup(text + lineStart, lineEnd - lineStart);
        if (raw == NULL)
        {
            shipDocFree(doc);
            return FALSE;
        }
        trimmed = sdSkipWs(raw);

        if (gunState == 1)
        {
            if (trimmed[0] == '{')
            {
                gunState = 2;
            }
            free(raw);
            continue;
        }
        else if (gunState == 2)
        {
            if (trimmed[0] == '}')
            {
                gunState = 0;
                curGun = NULL;
                free(raw);
                continue;
            }
            if (curGun != NULL)
            {
                if (sdSplitKeyVal(raw, key, sizeof(key), val, sizeof(val)))
                {
                    sdGunAppendField(curGun, key, val, raw, FALSE);
                }
                else
                {
                    sdGunAppendField(curGun, "", "", raw, FALSE);
                }
            }
            free(raw);
            continue;
        }

        if (sdSplitKeyVal(raw, key, sizeof(key), val, sizeof(val)))
        {
            if (sd_strcasecmp(key, "GUN") == 0)
            {
                if (!doc->hasGunAnchor)
                {
                    sdDocAppendLine(doc, SD_LINE_GUN_ANCHOR, NULL, NULL, NULL);
                    doc->hasGunAnchor = TRUE;
                }
                if (!sdDocEnsureGunCap(doc, doc->gunCount + 1))
                {
                    free(raw);
                    shipDocFree(doc);
                    return FALSE;
                }
                curGun = &doc->guns[doc->gunCount++];
                memset(curGun, 0, sizeof(*curGun));
                if (strchr(val, '{') != NULL)
                {
                    gunState = 2;
                }
                else
                {
                    gunState = 1;
                }
                free(raw);
                continue;
            }
            if (sd_strcasecmp(key, "NUMBER_OF_GUNS") == 0 && !doc->hasGunAnchor)
            {
                sdDocAppendLine(doc, SD_LINE_PROP, raw, key, val);
                sdDocAppendLine(doc, SD_LINE_GUN_ANCHOR, NULL, NULL, NULL);
                doc->hasGunAnchor = TRUE;
                free(raw);
                continue;
            }
            sdDocAppendLine(doc, SD_LINE_PROP, raw, key, val);
        }
        else
        {
            sdDocAppendLine(doc, SD_LINE_RAW, raw, NULL, NULL);
        }
        free(raw);
    }

    doc->crlf = (crlfCount > lfCount) ? TRUE : FALSE;
    return TRUE;
}

bool32 shipDocLoadFromFile(ShipDoc *doc, const char *path)
{
    FILE *fp;
    long sz;
    char *buf;
    size_t got;
    bool32 ok;

    if (doc == NULL || path == NULL || path[0] == '\0')
    {
        return FALSE;
    }
    fp = fopen(path, "rb");
    if (fp == NULL)
    {
        return FALSE;
    }
    fseek(fp, 0, SEEK_END);
    sz = ftell(fp);
    fseek(fp, 0, SEEK_SET);
    if (sz < 0)
    {
        fclose(fp);
        return FALSE;
    }
    buf = (char *)malloc((size_t)sz + 1);
    if (buf == NULL)
    {
        fclose(fp);
        return FALSE;
    }
    got = fread(buf, 1, (size_t)sz, fp);
    fclose(fp);
    buf[got] = '\0';
    ok = shipDocLoadFromText(doc, buf, got);
    free(buf);
    return ok;
}

typedef struct
{
    char *buf;
    size_t len;
    size_t cap;
} SdStrBuf;

static bool32 sdBufAppend(SdStrBuf *b, const char *s, size_t n)
{
    if (b->len + n + 1 > b->cap)
    {
        size_t newCap = (b->cap > 0) ? b->cap * 2 : 1024;
        char *nb;
        while (newCap < b->len + n + 1) newCap *= 2;
        nb = (char *)realloc(b->buf, newCap);
        if (nb == NULL)
        {
            return FALSE;
        }
        b->buf = nb;
        b->cap = newCap;
    }
    memcpy(b->buf + b->len, s, n);
    b->len += n;
    b->buf[b->len] = '\0';
    return TRUE;
}

static bool32 sdBufAppendStr(SdStrBuf *b, const char *s)
{
    return sdBufAppend(b, s, strlen(s));
}

static void sdEmitGuns(const ShipDoc *doc, SdStrBuf *b, const char *eol)
{
    sdword g, f;
    char hdr[128];
    for (g = 0; g < doc->gunCount; g++)
    {
        const ShipGunDoc *gun = &doc->guns[g];
        snprintf(hdr, sizeof(hdr), "GUN %d", (int)g);
        sdBufAppendStr(b, hdr);
        sdBufAppendStr(b, eol);
        sdBufAppendStr(b, "{");
        sdBufAppendStr(b, eol);
        for (f = 0; f < gun->count; f++)
        {
            const ShipField *fld = &gun->fields[f];
            if (!fld->dirty && fld->raw != NULL)
            {
                sdBufAppendStr(b, fld->raw);
            }
            else if (fld->key[0] != '\0')
            {
                char line[SD_KEY_MAX + SD_VAL_MAX + 16];
                snprintf(line, sizeof(line), "%-24s%s", fld->key, fld->value);
                sdBufAppendStr(b, line);
            }
            sdBufAppendStr(b, eol);
        }
        sdBufAppendStr(b, "}");
        sdBufAppendStr(b, eol);
        if (g + 1 < doc->gunCount)
        {
            sdBufAppendStr(b, eol);
        }
    }
}

char *shipDocSaveToText(const ShipDoc *doc, size_t *outLen)
{
    SdStrBuf b = { NULL, 0, 0 };
    const char *eol;
    sdword i;
    bool32 gunsEmitted = FALSE;

    if (doc == NULL)
    {
        return NULL;
    }
    eol = doc->crlf ? "\r\n" : "\n";

    for (i = 0; i < doc->lineCount; i++)
    {
        const ShipLine *ln = &doc->lines[i];
        if (ln->deleted)
        {
            continue;
        }
        if (ln->kind == SD_LINE_GUN_ANCHOR)
        {
            if (doc->gunCount > 0)
            {
                sdEmitGuns(doc, &b, eol);
            }
            gunsEmitted = TRUE;
            continue;
        }
        if (ln->kind == SD_LINE_PROP && ln->key != NULL && sd_strcasecmp(ln->key, "NUMBER_OF_GUNS") == 0)
        {
            char line[64];
            snprintf(line, sizeof(line), "NUMBER_OF_GUNS                  %d", (int)doc->gunCount);
            if (!ln->dirty && ln->raw != NULL)
            {
                sdBufAppendStr(&b, ln->raw);
            }
            else
            {
                sdBufAppendStr(&b, line);
            }
        }
        else if (!ln->dirty && ln->raw != NULL)
        {
            sdBufAppendStr(&b, ln->raw);
        }
        else if (ln->kind == SD_LINE_PROP && ln->key != NULL)
        {
            char line[SD_KEY_MAX + SD_VAL_MAX + 32];
            snprintf(line, sizeof(line), "%-32s%s", ln->key, ln->value ? ln->value : "");
            sdBufAppendStr(&b, line);
        }
        else if (ln->raw != NULL)
        {
            sdBufAppendStr(&b, ln->raw);
        }
        sdBufAppendStr(&b, eol);
    }

    if (!gunsEmitted && doc->gunCount > 0)
    {
        char ngLine[64];
        snprintf(ngLine, sizeof(ngLine), "NUMBER_OF_GUNS                  %d", (int)doc->gunCount);
        sdBufAppendStr(&b, ngLine);
        sdBufAppendStr(&b, eol);
        sdEmitGuns(doc, &b, eol);
    }

    if (b.buf == NULL)
    {
        b.buf = sdStrdup("");
        b.len = 0;
    }
    if (!doc->trailingNewline && b.len > 0)
    {
        size_t eolLen = strlen(eol);
        if (b.len >= eolLen && strcmp(b.buf + b.len - eolLen, eol) == 0)
        {
            b.len -= eolLen;
            b.buf[b.len] = '\0';
        }
    }
    if (outLen != NULL)
    {
        *outLen = b.len;
    }
    return b.buf;
}

bool32 shipDocSaveToFile(const ShipDoc *doc, const char *path)
{
    size_t len = 0;
    char *text;
    FILE *fp;
    size_t written;

    if (doc == NULL || path == NULL || path[0] == '\0')
    {
        return FALSE;
    }
    text = shipDocSaveToText(doc, &len);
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
    written = (len > 0) ? fwrite(text, 1, len, fp) : 0;
    fclose(fp);
    free(text);
    return (written == len) ? TRUE : FALSE;
}

static sdword sdFindPropIndex(const ShipDoc *doc, const char *key)
{
    sdword i;
    if (doc == NULL || key == NULL)
    {
        return -1;
    }
    for (i = 0; i < doc->lineCount; i++)
    {
        if (!doc->lines[i].deleted && doc->lines[i].kind == SD_LINE_PROP &&
            doc->lines[i].key != NULL && sd_strcasecmp(doc->lines[i].key, key) == 0)
        {
            return i;
        }
    }
    return -1;
}

bool32 shipDocGetProp(const ShipDoc *doc, const char *key, char *outVal, size_t outMax)
{
    sdword idx = sdFindPropIndex(doc, key);
    if (idx < 0 || outVal == NULL || outMax == 0)
    {
        return FALSE;
    }
    snprintf(outVal, outMax, "%s", doc->lines[idx].value ? doc->lines[idx].value : "");
    return TRUE;
}

real32 shipDocGetPropFloat(const ShipDoc *doc, const char *key, real32 defaultVal)
{
    char buf[SD_VAL_MAX];
    if (!shipDocGetProp(doc, key, buf, sizeof(buf)))
    {
        return defaultVal;
    }
    return (real32)strtod(buf, NULL);
}

sdword shipDocGetPropInt(const ShipDoc *doc, const char *key, sdword defaultVal)
{
    char buf[SD_VAL_MAX];
    if (!shipDocGetProp(doc, key, buf, sizeof(buf)))
    {
        return defaultVal;
    }
    return (sdword)strtol(buf, NULL, 10);
}

bool32 shipDocSetProp(ShipDoc *doc, const char *key, const char *value)
{
    sdword idx;
    if (doc == NULL || key == NULL || value == NULL)
    {
        return FALSE;
    }
    idx = sdFindPropIndex(doc, key);
    if (idx >= 0)
    {
        free(doc->lines[idx].value);
        doc->lines[idx].value = sdStrdup(value);
        doc->lines[idx].dirty = TRUE;
        return TRUE;
    }
    if (!sdDocAppendLine(doc, SD_LINE_PROP, NULL, key, value))
    {
        return FALSE;
    }
    doc->lines[doc->lineCount - 1].dirty = TRUE;
    return TRUE;
}

bool32 shipDocSetPropFloat(ShipDoc *doc, const char *key, real32 value)
{
    char buf[64];
    snprintf(buf, sizeof(buf), "%.2f", (double)value);
    return shipDocSetProp(doc, key, buf);
}

bool32 shipDocSetPropInt(ShipDoc *doc, const char *key, sdword value)
{
    char buf[32];
    snprintf(buf, sizeof(buf), "%d", (int)value);
    return shipDocSetProp(doc, key, buf);
}

static void sdSyncNumGunsProp(ShipDoc *doc)
{
    sdword idx = sdFindPropIndex(doc, "NUMBER_OF_GUNS");
    char buf[32];
    snprintf(buf, sizeof(buf), "%d", (int)doc->gunCount);
    if (idx >= 0)
    {
        free(doc->lines[idx].value);
        doc->lines[idx].value = sdStrdup(buf);
        doc->lines[idx].dirty = TRUE;
    }
    else
    {
        if (!doc->hasGunAnchor)
        {
            sdDocAppendLine(doc, SD_LINE_PROP, NULL, "NUMBER_OF_GUNS", buf);
            doc->lines[doc->lineCount - 1].dirty = TRUE;
            sdDocAppendLine(doc, SD_LINE_GUN_ANCHOR, NULL, NULL, NULL);
            doc->hasGunAnchor = TRUE;
        }
        else
        {
            shipDocSetProp(doc, "NUMBER_OF_GUNS", buf);
        }
    }
}

sdword shipDocGetGunCount(const ShipDoc *doc)
{
    return (doc != NULL) ? doc->gunCount : 0;
}

const ShipGunDoc *shipDocGetGun(const ShipDoc *doc, sdword gunIndex)
{
    if (doc == NULL || gunIndex < 0 || gunIndex >= doc->gunCount)
    {
        return NULL;
    }
    return &doc->guns[gunIndex];
}

static void sdInitDefaultGun(ShipGunDoc *g)
{
    memset(g, 0, sizeof(*g));
    sdGunAppendField(g, "Type", "GUN_NewGimble", NULL, TRUE);
    sdGunAppendField(g, "SoundType", "GS_Laser", NULL, TRUE);
    sdGunAppendField(g, "BulletType", "BULLET_Laser", NULL, TRUE);
    sdGunAppendField(g, "DamageLo", "10", NULL, TRUE);
    sdGunAppendField(g, "DamageHi", "20", NULL, TRUE);
    sdGunAppendField(g, "BulletLength", "20.0", NULL, TRUE);
    sdGunAppendField(g, "BulletRange", "2000.0", NULL, TRUE);
    sdGunAppendField(g, "BulletSpeed", "4500.0", NULL, TRUE);
    sdGunAppendField(g, "BulletLifeTime", "0.6", NULL, TRUE);
    sdGunAppendField(g, "FireTime", "0.5", NULL, TRUE);
    sdGunAppendField(g, "BurstFireTime", "0.0", NULL, TRUE);
    sdGunAppendField(g, "BurstWaitTime", "0.0", NULL, TRUE);
    sdGunAppendField(g, "minturnangle", "-180.0", NULL, TRUE);
    sdGunAppendField(g, "maxturnangle", "180.0", NULL, TRUE);
    sdGunAppendField(g, "mindeclination", "-10.0", NULL, TRUE);
    sdGunAppendField(g, "maxdeclination", "85.0", NULL, TRUE);
    sdGunAppendField(g, "OffsetX", "0.0", NULL, TRUE);
    sdGunAppendField(g, "OffsetY", "0.0", NULL, TRUE);
    sdGunAppendField(g, "OffsetZ", "0.0", NULL, TRUE);
}

sdword shipDocAddGun(ShipDoc *doc, const ShipGunDoc *tmpl)
{
    ShipGunDoc *g;
    if (doc == NULL || !sdDocEnsureGunCap(doc, doc->gunCount + 1))
    {
        return -1;
    }
    g = &doc->guns[doc->gunCount];
    if (tmpl != NULL)
    {
        if (!sdGunClone(g, tmpl))
        {
            return -1;
        }
    }
    else
    {
        sdInitDefaultGun(g);
    }
    doc->gunCount++;
    sdSyncNumGunsProp(doc);
    return doc->gunCount - 1;
}

sdword shipDocDuplicateGun(ShipDoc *doc, sdword gunIndex)
{
    ShipGunDoc copy;
    sdword newIdx;
    if (doc == NULL || gunIndex < 0 || gunIndex >= doc->gunCount)
    {
        return -1;
    }
    if (!sdGunClone(&copy, &doc->guns[gunIndex]))
    {
        return -1;
    }
    newIdx = shipDocAddGun(doc, &copy);
    sdGunFree(&copy);
    return newIdx;
}

sdword shipDocDuplicateGunMirroredX(ShipDoc *doc, sdword gunIndex)
{
    sdword newIdx = shipDocDuplicateGun(doc, gunIndex);
    if (newIdx >= 0)
    {
        real32 ox = shipDocGetGunFieldFloat(doc, newIdx, "OffsetX", 0.0f);
        shipDocSetGunFieldFloat(doc, newIdx, "OffsetX", -ox);
    }
    return newIdx;
}

bool32 shipDocRemoveGun(ShipDoc *doc, sdword gunIndex)
{
    sdword i;
    if (doc == NULL || gunIndex < 0 || gunIndex >= doc->gunCount)
    {
        return FALSE;
    }
    sdGunFree(&doc->guns[gunIndex]);
    for (i = gunIndex; i + 1 < doc->gunCount; i++)
    {
        doc->guns[i] = doc->guns[i + 1];
    }
    doc->gunCount--;
    memset(&doc->guns[doc->gunCount], 0, sizeof(ShipGunDoc));
    sdSyncNumGunsProp(doc);
    return TRUE;
}

bool32 shipDocGetGunField(const ShipDoc *doc, sdword gunIndex, const char *key, char *outVal, size_t outMax)
{
    sdword i;
    const ShipGunDoc *g = shipDocGetGun(doc, gunIndex);
    if (g == NULL || key == NULL || outVal == NULL || outMax == 0)
    {
        return FALSE;
    }
    for (i = 0; i < g->count; i++)
    {
        if (sd_strcasecmp(g->fields[i].key, key) == 0)
        {
            snprintf(outVal, outMax, "%s", g->fields[i].value);
            return TRUE;
        }
    }
    return FALSE;
}

real32 shipDocGetGunFieldFloat(const ShipDoc *doc, sdword gunIndex, const char *key, real32 defaultVal)
{
    char buf[SD_VAL_MAX];
    if (!shipDocGetGunField(doc, gunIndex, key, buf, sizeof(buf)))
    {
        return defaultVal;
    }
    return (real32)strtod(buf, NULL);
}

bool32 shipDocSetGunField(ShipDoc *doc, sdword gunIndex, const char *key, const char *value)
{
    if (doc == NULL || gunIndex < 0 || gunIndex >= doc->gunCount)
    {
        return FALSE;
    }
    return sdGunSetField(&doc->guns[gunIndex], key, value);
}

bool32 shipDocSetGunFieldFloat(ShipDoc *doc, sdword gunIndex, const char *key, real32 value)
{
    char buf[64];
    snprintf(buf, sizeof(buf), "%.2f", (double)value);
    return shipDocSetGunField(doc, gunIndex, key, buf);
}

/* ---- Research tree unlock table (matches TechnologyType in ResearchAPI.h) ---- */

typedef struct
{
    const char *name;
    const char *defaultUnlocks;
} ShipTechMeta;

static const ShipTechMeta kTechTable[SD_NUM_TECHS] = {
    { "NewAlloys",                "HeavyInterceptor, LightCorvette" },
    { "MassDrive1Kt",             "LightCorvette, SalCapCorvette" },
    { "CoolingSystems",           "HeavyCorvette" },
    { "CloakDefenseFighter",      "CloakedFighter / DefenseFighter" },
    { "TargetingSystems",         "MultiGunCorvette" },
    { "PlasmaWeapons",            "AttackBomber" },
    { "Chassis1",                 "Corvette chassis tier" },
    { "MassDrive10Kt",            "StandardFrigate, AdvanceSupportFrigate" },
    { "MediumGuns",               "HeavyCorvette, MultiGunCorvette" },
    { "MineLayerTech",            "MinelayerCorvette" },
    { "Chassis2",                 "Frigate chassis tier" },
    { "AdvancedCoolingSystems",   "IonCannonFrigate, HeavyCruiser" },
    { "MassDrive100Kt",           "Destroyer, Carrier" },
    { "FireControl",              "IonCannonFrigate, Destroyer" },
    { "SupportRefuelTech",        "AdvanceSupportFrigate" },
    { "AdvanceTacticalSupport",   "Support / Repair upgrades" },
    { "IonWeapons",               "IonCannonFrigate" },
    { "DDDFDFGFTech",             "DroneFrigate / DefenseFieldFrigate" },
    { "Chassis3",                 "Capital ship chassis tier" },
    { "MassDrive1Mt",             "HeavyCruiser" },
    { "AdvancedFireControl",      "HeavyCruiser, MissileDestroyer" },
    { "MissileWeapons",           "MissileDestroyer" },
    { "ConstructionTech",         "Carrier" },
    { "HeavyGuns",                "HeavyCruiser, Destroyer" },
    { "ProximityDetector",        "ProximitySensor" },
    { "SensorsArrayTech",         "SensorArray" },
    { "GravityWellGeneratorTech", "GravWellGenerator" },
    { "CloakGeneratorTech",       "CloakGenerator" },
    { "RepairTech",               "RepairCorvette" },
    { "SalvageTech",              "SalCapCorvette" }
};

sdword shipDocGetTechCount(void)
{
    return SD_NUM_TECHS;
}

const char *shipDocGetTechName(sdword techIndex)
{
    if (techIndex < 0 || techIndex >= SD_NUM_TECHS)
    {
        return "";
    }
    return kTechTable[techIndex].name;
}

const char *shipDocGetTechDefaultUnlocks(sdword techIndex)
{
    if (techIndex < 0 || techIndex >= SD_NUM_TECHS)
    {
        return "";
    }
    return kTechTable[techIndex].defaultUnlocks;
}

sdword shipDocFindTechByName(const char *name)
{
    sdword i;
    if (name == NULL || name[0] == '\0')
    {
        return -1;
    }
    for (i = 0; i < SD_NUM_TECHS; i++)
    {
        if (sd_strcasecmp(kTechTable[i].name, name) == 0)
        {
            return i;
        }
    }
    return -1;
}

bool32 shipDocFormatTechMask(udword mask, char *outBuf, size_t outMax)
{
    sdword i;
    size_t used = 0;
    if (outBuf == NULL || outMax == 0)
    {
        return FALSE;
    }
    outBuf[0] = '\0';
    for (i = 0; i < SD_NUM_TECHS; i++)
    {
        if (mask & (1u << i))
        {
            int w = snprintf(outBuf + used, outMax - used, "%s%s",
                             (used > 0) ? "," : "", kTechTable[i].name);
            if (w < 0 || (size_t)w >= outMax - used)
            {
                return FALSE;
            }
            used += (size_t)w;
        }
    }
    return TRUE;
}

bool32 shipDocFormatShipDependLine(const char *prefix, const char *shipType, udword techMask, char *outBuf, size_t outMax)
{
    char techs[512];
    if (prefix == NULL || shipType == NULL || outBuf == NULL || outMax == 0)
    {
        return FALSE;
    }
    shipDocFormatTechMask(techMask, techs, sizeof(techs));
    if (techs[0] != '\0')
    {
        snprintf(outBuf, outMax, "%s %s,%s", prefix, shipType, techs);
    }
    else
    {
        snprintf(outBuf, outMax, "%s %s", prefix, shipType);
    }
    return TRUE;
}

udword shipDocParseTechMask(const char *csv)
{
    udword mask = 0;
    char tok[SD_KEY_MAX];
    const char *p = csv;
    if (csv == NULL)
    {
        return 0;
    }
    while (*p != '\0')
    {
        size_t len = 0;
        while (*p == ' ' || *p == '\t' || *p == ',')
        {
            p++;
        }
        while (*p != '\0' && *p != ',' && *p != ' ' && *p != '\t' && *p != '\r' && *p != '\n')
        {
            if (len + 1 < sizeof(tok))
            {
                tok[len++] = *p;
            }
            p++;
        }
        tok[len] = '\0';
        if (len > 0)
        {
            sdword idx = shipDocFindTechByName(tok);
            if (idx >= 0)
            {
                mask |= (1u << idx);
            }
        }
    }
    return mask;
}
