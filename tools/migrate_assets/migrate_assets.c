/*
 * migrate_assets: Copies and converts base Homeworld assets from Homeworld.big
 * into the new data-driven engine formats (mod.toml, factions/<race>.toml,
 * campaigns/<name>.toml, <mission>.kscript, feman/<ui>.fescreen, <tex>.png,
 * and LevelDoc-verified .mission / .level / .missphere) while leaving
 * Homeworld.big and all original assets untouched.
 */

#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

#include "BigFile.h"
#include "Color.h"
#include "CRC32.h"
#include "FEFlow.h"
#include "LevelDoc.h"
#include "LZSS.h"
#include "texreg.h"

#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb_image_write.h"

#ifndef LW_WindowXBarSpace
#define LW_WindowXBarSpace  2
#endif
#ifndef LW_BarWidth
#define LW_BarWidth         16
#endif

typedef struct
{
    char name[BF_MAX_FILENAME_LENGTH + 1];
    bigTOCFileEntry meta;
} ArchiveItem;

typedef struct
{
    FILE *fp;
    int count;
    ArchiveItem *items;
} ArchiveReader;

static bool32 ensureParentDirs(const char *filePath)
{
    char tmp[1024];
    char *p;
    snprintf(tmp, sizeof(tmp), "%s", filePath);
    for (p = tmp + 1; *p != '\0'; p++)
    {
        if (*p == '/')
        {
            *p = '\0';
            if (mkdir(tmp, 0755) != 0 && errno != EEXIST)
            {
                return FALSE;
            }
            *p = '/';
        }
    }
    return TRUE;
}

static void normalizeRelPath(const char *bigName, char *outRel, size_t outMax)
{
    size_t i;
    for (i = 0; bigName[i] != '\0' && i + 1 < outMax; i++)
    {
        char c = bigName[i];
        if (c == '\\')
        {
            c = '/';
        }
        outRel[i] = (char)tolower((unsigned char)c);
    }
    outRel[i] = '\0';
}

static void decryptBigFilename(char *filename, int len)
{
    unsigned char maskch = 213;
    while (len-- > 0)
    {
        *filename ^= (char)maskch;
        maskch = (unsigned char)*(filename++);
    }
}

static bool32 archiveOpen(ArchiveReader *ar, const char *bigPath)
{
    char hdr[16];
    size_t hdrLen = strlen(BF_FILE_HEADER) + strlen(BF_VERSION);
    int numFiles = 0, flags = 0, i;

    memset(ar, 0, sizeof(*ar));
    ar->fp = fopen(bigPath, "rb");
    if (ar->fp == NULL)
    {
        fprintf(stderr, "migrate_assets: cannot open '%s'\n", bigPath);
        return FALSE;
    }

    if (fread(hdr, 1, hdrLen, ar->fp) != hdrLen ||
        memcmp(hdr, BF_FILE_HEADER BF_VERSION, hdrLen) != 0)
    {
        fprintf(stderr, "migrate_assets: invalid bigfile header in '%s'\n", bigPath);
        fclose(ar->fp);
        ar->fp = NULL;
        return FALSE;
    }

    if (fread(&numFiles, sizeof(numFiles), 1, ar->fp) != 1 ||
        fread(&flags, sizeof(flags), 1, ar->fp) != 1 ||
        numFiles <= 0)
    {
        fclose(ar->fp);
        ar->fp = NULL;
        return FALSE;
    }
    (void)flags;

    ar->count = numFiles;
    ar->items = (ArchiveItem *)calloc((size_t)numFiles, sizeof(ArchiveItem));
    if (ar->items == NULL)
    {
        fclose(ar->fp);
        ar->fp = NULL;
        return FALSE;
    }

    if (numFiles == 13887)
    {
        bigTOCFileEntryRemaster *rem = (bigTOCFileEntryRemaster *)malloc((size_t)numFiles * sizeof(bigTOCFileEntryRemaster));
        if (rem == NULL || fread(rem, sizeof(bigTOCFileEntryRemaster), (size_t)numFiles, ar->fp) != (size_t)numFiles)
        {
            free(rem);
            free(ar->items);
            fclose(ar->fp);
            return FALSE;
        }
        for (i = 0; i < numFiles; i++)
        {
            ar->items[i].meta.nameCRC1 = rem[i].nameCRC1;
            ar->items[i].meta.nameCRC2 = rem[i].nameCRC2;
            ar->items[i].meta.nameLength = rem[i].nameLength;
            ar->items[i].meta.storedLength = rem[i].storedLength;
            ar->items[i].meta.realLength = rem[i].realLength;
            ar->items[i].meta.offset = rem[i].offset;
            ar->items[i].meta.timeStamp = rem[i].timeStamp;
            ar->items[i].meta.compressionType = rem[i].compressionType;
        }
        free(rem);
    }
    else
    {
        for (i = 0; i < numFiles; i++)
        {
            if (fread(&ar->items[i].meta, sizeof(bigTOCFileEntry), 1, ar->fp) != 1)
            {
                free(ar->items);
                fclose(ar->fp);
                return FALSE;
            }
        }
    }

    for (i = 0; i < numFiles; i++)
    {
        unsigned short nlen = ar->items[i].meta.nameLength;
        if (nlen > BF_MAX_FILENAME_LENGTH)
        {
            continue;
        }
        if (fseek(ar->fp, (long)ar->items[i].meta.offset, SEEK_SET) != 0)
        {
            continue;
        }
        if (fread(ar->items[i].name, 1, (size_t)nlen + 1, ar->fp) != (size_t)nlen + 1)
        {
            continue;
        }
        ar->items[i].name[nlen] = '\0';
        decryptBigFilename(ar->items[i].name, (int)nlen);
    }
    return TRUE;
}

static void archiveClose(ArchiveReader *ar)
{
    if (ar->fp != NULL)
    {
        fclose(ar->fp);
    }
    free(ar->items);
    memset(ar, 0, sizeof(*ar));
}

static ubyte *archiveExtractItem(ArchiveReader *ar, int idx, udword *outLen)
{
    const bigTOCFileEntry *e = &ar->items[idx].meta;
    ubyte *outBuf;

    if (fseek(ar->fp, (long)e->offset + (long)e->nameLength + 1L, SEEK_SET) != 0)
    {
        return NULL;
    }
    outBuf = (ubyte *)malloc((size_t)e->realLength + 1);
    if (outBuf == NULL)
    {
        return NULL;
    }

    if (e->compressionType == 1)
    {
        char *comp = (char *)malloc((size_t)e->storedLength);
        if (comp == NULL)
        {
            free(outBuf);
            return NULL;
        }
        if (fread(comp, 1, (size_t)e->storedLength, ar->fp) != (size_t)e->storedLength ||
            lzssExpandBuffer(comp, (sdword)e->storedLength, (char *)outBuf, (sdword)e->realLength) == -1)
        {
            free(comp);
            free(outBuf);
            return NULL;
        }
        free(comp);
    }
    else
    {
        if (e->realLength > 0 && fread(outBuf, 1, (size_t)e->realLength, ar->fp) != (size_t)e->realLength)
        {
            free(outBuf);
            return NULL;
        }
    }
    outBuf[e->realLength] = '\0';
    if (outLen != NULL)
    {
        *outLen = e->realLength;
    }
    return outBuf;
}

static int archiveFindByRelPath(const ArchiveReader *ar, const char *wantRel)
{
    int i;
    char rel[256];
    for (i = 0; i < ar->count; i++)
    {
        normalizeRelPath(ar->items[i].name, rel, sizeof(rel));
        if (strcasecmp(rel, wantRel) == 0)
        {
            return i;
        }
    }
    return -1;
}

/* ============================================================================
   1. Binary .FIB -> Text .FESCREEN Converter
   ============================================================================ */

#pragma pack(push, 1)
typedef struct
{
    char identify[8];
    uword version;
    uword nScreens;
} DiskFibHeader;

typedef struct
{
    udword name;
    udword flags;
    uword nLinks;
    uword nAtoms;
    udword links;
    udword atoms;
} DiskFeScreen;

typedef struct
{
    udword name;
    udword flags;
    udword linkToName;
} DiskFeLink;

typedef struct
{
    udword name;
    udword flags;
    udword status;
    ubyte type;
    ubyte borderWidth;
    uword tabstop;
    color borderColor;
    color contentColor;
    sword x0, loadedX;
    sword y0, loadedY;
    sword x1, loadedWidth;
    sword y1, loadedHeight;
    udword pData;
    udword attribs;
    char hotKeyModifiers;
    char hotKey[FE_NumberLanguages];
    char pad2[2];
    udword drawstyle[2];
    udword region;
    udword pad[2];
} DiskFeAtom;
#pragma pack(pop)

static const char *atomTypeToName(ubyte t)
{
    switch (t)
    {
        case FA_UserRegion:             return "UserRegion";
        case FA_StaticText:             return "StaticText";
        case FA_Button:                 return "Button";
        case FA_CheckBox:               return "CheckBox";
        case FA_ToggleButton:           return "ToggleButton";
        case FA_ScrollBar:              return "ScrollBar";
        case FA_StatusBar:              return "StatusBar";
        case FA_TextEntry:              return "TextEntry";
        case FA_ListViewExpandButton:   return "ListViewExpandButton";
        case FA_TitleBar:               return "TitleBar";
        case FA_MenuItem:               return "MenuItem";
        case FA_RadioButton:            return "RadioButton";
        case FA_CutoutRegion:           return "CutoutRegion";
        case FA_DecorativeRegion:       return "DecorativeRegion";
        case FA_Divider:                return "Divider";
        case FA_ListWindow:             return "ListWindow";
        case FA_BitmapButton:           return "BitmapButton";
        case FA_HorizSlider:            return "HorizSlider";
        case FA_VertSlider:             return "VertSlider";
        case FA_DragButton:             return "DragButton";
        case FA_OpaqueDecorativeRegion: return "OpaqueDecorativeRegion";
        default:                        return "UserRegion";
    }
}

static void writeEscapedTomlString(FILE *fp, const char *s)
{
    fputc('"', fp);
    if (s != NULL)
    {
        for (; *s != '\0'; s++)
        {
            unsigned char c = (unsigned char)*s;
            if (c == '"') fputs("\\\"", fp);
            else if (c == '\\') fputs("\\\\", fp);
            else if (c == '\n') fputs("\\n", fp);
            else if (c == '\r') { /* skip CR */ }
            else if (c >= 32) fputc((int)c, fp);
        }
    }
    fputc('"', fp);
}

static void writeAtomFlagsArray(FILE *fp, udword flags)
{
    static const struct { udword bit; const char *name; } s_flags[] = {
        { FAF_Link,            "Link" },
        { FAF_Function,        "Function" },
        { FAF_Bitmap,          "Bitmap" },
        { FAF_Modal,           "Modal" },
        { FAF_Popup,           "Popup" },
        { FAF_CallOnCreate,    "CallOnCreate" },
        { FAF_ContentsVisible, "ContentsVisible" },
        { FAF_DefaultOK,       "DefaultOK" },
        { FAF_DefaultBack,     "DefaultBack" },
        { FAF_Draggable,       "Draggable" },
        { FAF_BorderVisible,   "BorderVisible" },
        { FAF_Disabled,        "Disabled" },
        { FAF_CallOnDelete,    "CallOnDelete" },
        { FAF_Hidden,          "Hidden" },
        { FAM_JustLeft,        "JustLeft" },
        { FAM_JustRight,       "JustRight" },
        { FAM_JustCentre,      "JustCentre" },
        { FAF_Background,      "Background" }
    };
    size_t i;
    int first = 1;
    fputc('[', fp);
    for (i = 0; i < sizeof(s_flags) / sizeof(s_flags[0]); i++)
    {
        if ((flags & s_flags[i].bit) == s_flags[i].bit)
        {
            if (!first) fputs(", ", fp);
            fprintf(fp, "\"%s\"", s_flags[i].name);
            first = 0;
        }
    }
    fputc(']', fp);
}

static bool32 convertFibToFescreen(const ubyte *buf, udword len, const char *srcName, const char *outPath)
{
    const DiskFibHeader *hdr;
    const DiskFeScreen *screens;
    FILE *fp;
    uword s, i;

    if (len < sizeof(DiskFibHeader))
    {
        return FALSE;
    }
    hdr = (const DiskFibHeader *)buf;
    if (strncmp(hdr->identify, FIB_Identify, strlen(FIB_Identify)) != 0 || hdr->version != FIB_Version)
    {
        return FALSE;
    }
    if (!ensureParentDirs(outPath))
    {
        return FALSE;
    }
    fp = fopen(outPath, "wb");
    if (fp == NULL)
    {
        return FALSE;
    }

    fprintf(fp, "# Converted from %s (FIB v0x%x, %u screens)\n", srcName, (unsigned)hdr->version, (unsigned)hdr->nScreens);
    screens = (const DiskFeScreen *)(buf + sizeof(DiskFibHeader));

    for (s = 0; s < hdr->nScreens; s++)
    {
        const DiskFeScreen *sc = &screens[s];
        const char *scName = (sc->name < len) ? (const char *)(buf + sc->name) : "";
        const DiskFeLink *links = (sc->links < len) ? (const DiskFeLink *)(buf + sc->links) : NULL;
        const DiskFeAtom *atoms = (sc->atoms < len) ? (const DiskFeAtom *)(buf + sc->atoms) : NULL;

        fprintf(fp, "\n[[screen]]\nname = ");
        writeEscapedTomlString(fp, scName);
        fprintf(fp, "\nflags = %u\n", (unsigned)sc->flags);

        if (links != NULL)
        {
            for (i = 0; i < sc->nLinks; i++)
            {
                const DiskFeLink *lk = &links[i];
                const char *lname = (lk->name != 0 && lk->name < len) ? (const char *)(buf + lk->name) : "";
                const char *ltarget = (lk->linkToName != 0 && lk->linkToName < len) ? (const char *)(buf + lk->linkToName) : "";
                fprintf(fp, "\n[[link]]\nname = ");
                writeEscapedTomlString(fp, lname);
                fprintf(fp, "\ntarget = ");
                writeEscapedTomlString(fp, ltarget);
                fprintf(fp, "\nflags = %u\n", (unsigned)lk->flags);
            }
        }

        if (atoms != NULL)
        {
            for (i = 0; i < sc->nAtoms; i++)
            {
                const DiskFeAtom *at = &atoms[i];
                const char *aname = (at->name != 0 && at->name < len) ? (const char *)(buf + at->name) : "";
                ubyte effType = at->type;
                int w = (int)at->x1 - (int)at->x0;
                int h = (int)at->y1 - (int)at->y0;

                if (effType == FA_ListWindow)
                {
                    w -= (LW_BarWidth + LW_WindowXBarSpace);
                }
                if (at->pData != 0 && effType != FA_RadioButton && !(at->flags & FAF_Bitmap))
                {
                    effType = FA_StaticText;
                }

                fprintf(fp, "\n[[atom]]\nname = ");
                writeEscapedTomlString(fp, aname);
                fprintf(fp, "\ntype = \"%s\"\n", atomTypeToName(effType));
                fputs("flags = ", fp);
                writeAtomFlagsArray(fp, at->flags);
                fprintf(fp, "\nflags_raw = 0x%08x\n", (unsigned)at->flags);
                if (at->status != 0 && at->status != 0xcdcdcdcdU)
                {
                    fprintf(fp, "status = 0x%08x\n", (unsigned)at->status);
                }
                fprintf(fp, "x = %d\ny = %d\nwidth = %d\nheight = %d\n",
                        (int)at->x0, (int)at->y0, w, h);
                if (at->tabstop != 0)
                {
                    fprintf(fp, "tabstop = %u\n", (unsigned)at->tabstop);
                }
                if (at->borderWidth != 0)
                {
                    fprintf(fp, "border_width = %u\n", (unsigned)at->borderWidth);
                }
                fprintf(fp, "border_color = [%u, %u, %u, %u]\n",
                        (unsigned)colRed(at->borderColor),
                        (unsigned)colGreen(at->borderColor),
                        (unsigned)colBlue(at->borderColor),
                        (unsigned)colAlpha(at->borderColor));
                fprintf(fp, "content_color = [%u, %u, %u, %u]\n",
                        (unsigned)colRed(at->contentColor),
                        (unsigned)colGreen(at->contentColor),
                        (unsigned)colBlue(at->contentColor),
                        (unsigned)colAlpha(at->contentColor));
                if (at->drawstyle[0] != 0 || at->drawstyle[1] != 0)
                {
                    fprintf(fp, "drawstyle0 = 0x%08x\ndrawstyle1 = 0x%08x\n",
                            (unsigned)at->drawstyle[0], (unsigned)at->drawstyle[1]);
                }
                if (at->hotKeyModifiers != 0)
                {
                    fprintf(fp, "hotkey_mod = %d\n", (int)at->hotKeyModifiers);
                }
                if (at->hotKey[0] != 0 || at->hotKey[1] != 0 || at->hotKey[2] != 0 || at->hotKey[3] != 0 || at->hotKey[4] != 0)
                {
                    fprintf(fp, "hotkeys = [\"%d\", \"%d\", \"%d\", \"%d\", \"%d\"]\n",
                            (int)(unsigned char)at->hotKey[0],
                            (int)(unsigned char)at->hotKey[1],
                            (int)(unsigned char)at->hotKey[2],
                            (int)(unsigned char)at->hotKey[3],
                            (int)(unsigned char)at->hotKey[4]);
                }

                if (at->pData != 0)
                {
                    if (effType == FA_RadioButton)
                    {
                        fprintf(fp, "radio_index = %u\n", (unsigned)at->pData);
                    }
                    else if (at->pData < len && !(at->flags & FAF_Bitmap))
                    {
                        const char *p = (const char *)(buf + at->pData);
                        int lang;
                        fputs("texts = [", fp);
                        for (lang = 0; lang < FE_NumberLanguages; lang++)
                        {
                            size_t sl;
                            if (lang > 0) fputs(", ", fp);
                            if ((const ubyte *)p >= buf + len)
                            {
                                fputs("\"\"", fp);
                            }
                            else
                            {
                                writeEscapedTomlString(fp, p);
                                sl = strlen(p);
                                p += sl + 1;
                            }
                        }
                        fputs("]\n", fp);
                    }
                }

                if (at->attribs != 0 && at->attribs < len &&
                    (effType == FA_StaticText || effType == FA_BitmapButton))
                {
                    fprintf(fp, "attrib = ");
                    writeEscapedTomlString(fp, (const char *)(buf + at->attribs));
                    fputc('\n', fp);
                }
            }

            if (strcmp(scName, "Main_game_screen") == 0)
            {
                fputs(
                    "\n# Injected Map Editor button\n"
                    "[[atom]]\n"
                    "name = \"FE_MapEditor\"\n"
                    "type = \"Button\"\n"
                    "flags = [\"Function\", \"ContentsVisible\", \"BorderVisible\"]\n"
                    "x = 440\n"
                    "y = 365\n"
                    "width = 140\n"
                    "height = 32\n"
                    "tabstop = 6\n"
                    "border_width = 2\n"
                    "border_color = [0, 50, 100, 255]\n"
                    "content_color = [0, 0, 0, 255]\n"
                    "drawstyle0 = 0x00000001\n"
                    "drawstyle1 = 0x00000004\n"
                    "\n[[atom]]\n"
                    "name = \"\"\n"
                    "type = \"StaticText\"\n"
                    "flags = [\"ContentsVisible\", \"BorderVisible\", \"JustLeft\", \"JustRight\", \"JustCentre\"]\n"
                    "x = 460\n"
                    "y = 375\n"
                    "width = 100\n"
                    "height = 12\n"
                    "border_color = [0, 0, 0, 255]\n"
                    "content_color = [255, 200, 0, 255]\n"
                    "text = \"MAP EDITOR\"\n"
                    "attrib = \"HW_EuroseCond_11.hff\"\n",
                    fp);
            }

            if (strcmp(scName, "Create_new_game") == 0)
            {
                fputs(
                    "\n# Injected Campaign Selector controls\n"
                    "[[atom]]\n"
                    "name = \"\"\n"
                    "type = \"StaticText\"\n"
                    "flags = [\"ContentsVisible\", \"BorderVisible\", \"JustLeft\"]\n"
                    "x = 121\n"
                    "y = 342\n"
                    "width = 120\n"
                    "height = 12\n"
                    "border_color = [0, 0, 0, 255]\n"
                    "content_color = [255, 200, 0, 255]\n"
                    "text = \"CAMPAIGN\"\n"
                    "attrib = \"HW_EuroseCond_11.hff\"\n"
                    "\n[[atom]]\n"
                    "name = \"FE_NextCampaign\"\n"
                    "type = \"Button\"\n"
                    "flags = [\"Function\", \"ContentsVisible\", \"BorderVisible\"]\n"
                    "x = 123\n"
                    "y = 358\n"
                    "width = 86\n"
                    "height = 24\n"
                    "tabstop = 8\n"
                    "border_width = 2\n"
                    "border_color = [0, 50, 100, 255]\n"
                    "content_color = [0, 0, 0, 255]\n"
                    "drawstyle0 = 0x00000001\n"
                    "drawstyle1 = 0x00000004\n"
                    "\n[[atom]]\n"
                    "name = \"\"\n"
                    "type = \"StaticText\"\n"
                    "flags = [\"ContentsVisible\", \"BorderVisible\", \"JustLeft\", \"JustRight\", \"JustCentre\"]\n"
                    "x = 128\n"
                    "y = 364\n"
                    "width = 76\n"
                    "height = 12\n"
                    "border_color = [0, 0, 0, 255]\n"
                    "content_color = [255, 200, 0, 255]\n"
                    "text = \"&CAMPAIGN\"\n"
                    "attrib = \"HW_EuroseCond_11.hff\"\n"
                    "\n[[atom]]\n"
                    "name = \"FE_DrawCampaignName\"\n"
                    "type = \"UserRegion\"\n"
                    "flags = [\"Function\", \"ContentsVisible\"]\n"
                    "x = 214\n"
                    "y = 358\n"
                    "width = 256\n"
                    "height = 24\n"
                    "border_color = [0, 50, 100, 255]\n"
                    "content_color = [0, 0, 0, 255]\n"
                    "\n[[atom]]\n"
                    "name = \"FE_DrawCampaignDesc\"\n"
                    "type = \"UserRegion\"\n"
                    "flags = [\"Function\", \"ContentsVisible\"]\n"
                    "x = 123\n"
                    "y = 386\n"
                    "width = 347\n"
                    "height = 28\n"
                    "border_color = [0, 0, 0, 255]\n"
                    "content_color = [0, 0, 0, 255]\n",
                    fp);
            }
        }
    }

    fclose(fp);
    return TRUE;
}

/* ============================================================================
   2. Binary .LIF -> 32-bit RGBA .PNG Converter
   ============================================================================ */

static bool32 convertLifToPng(const ubyte *buf, udword len, const char *outPath)
{
    const lifheader_disk *hdr;
    int w, h, npix, i;
    ubyte *rgba;
    int ok;

    if (len < sizeof(lifheader_disk))
    {
        return FALSE;
    }
    hdr = (const lifheader_disk *)buf;
    if (strcmp(hdr->ident, LIF_FileIdentifier) != 0 || hdr->version != LIF_FileVersion)
    {
        return FALSE;
    }
    w = (int)hdr->width;
    h = (int)hdr->height;
    if (w <= 0 || h <= 0 || w > 4096 || h > 4096 || hdr->data == 0 || hdr->data >= len)
    {
        return FALSE;
    }
    npix = w * h;
    rgba = (ubyte *)malloc((size_t)npix * 4);
    if (rgba == NULL)
    {
        return FALSE;
    }

    if ((hdr->flags & TRF_Paletted) && hdr->palette != 0)
    {
        const ubyte *indices = buf + hdr->data;
        const color *pal;
        if (hdr->palette == 0 || hdr->palette + 256 * sizeof(color) > len ||
            hdr->data + (udword)npix > len)
        {
            free(rgba);
            return FALSE;
        }
        pal = (const color *)(buf + hdr->palette);
        for (i = 0; i < npix; i++)
        {
            color c = pal[indices[i]];
            rgba[i * 4 + 0] = colRed(c);
            rgba[i * 4 + 1] = colGreen(c);
            rgba[i * 4 + 2] = colBlue(c);
            rgba[i * 4 + 3] = (hdr->flags & TRF_Alpha) ? colAlpha(c) : 255;
        }
    }
    else
    {
        const color *pixels = (const color *)(buf + hdr->data);
        if (hdr->data + (udword)npix * sizeof(color) > len)
        {
            free(rgba);
            return FALSE;
        }
        for (i = 0; i < npix; i++)
        {
            color c = pixels[i];
            rgba[i * 4 + 0] = colRed(c);
            rgba[i * 4 + 1] = colGreen(c);
            rgba[i * 4 + 2] = colBlue(c);
            rgba[i * 4 + 3] = (hdr->flags & TRF_Alpha) ? colAlpha(c) : 255;
        }
    }

    if (!ensureParentDirs(outPath))
    {
        free(rgba);
        return FALSE;
    }
    ok = stbi_write_png(outPath, w, h, 4, rgba, w * 4);
    free(rgba);
    return ok ? TRUE : FALSE;
}

static bool32 shouldConvertLifInDemo(const char *relPath, bool32 allLifs)
{
    if (allLifs)
    {
        return TRUE;
    }
    /* Convert all UI, HUD, research icons, mouse cursors, and primary R1/R2/P1/P2 ship LOD0 textures */
    if (strncmp(relPath, "feman/", 6) == 0) return TRUE;
    if (strncmp(relPath, "researchgui/", 12) == 0) return TRUE;
    if (strncmp(relPath, "cursors/", 8) == 0) return TRUE;
    if (strstr(relPath, "/lod0/") != NULL &&
        (strncmp(relPath, "r1/mothership/", 14) == 0 ||
         strncmp(relPath, "r1/heavyinterceptor/", 20) == 0 ||
         strncmp(relPath, "r1/ioncannonfrigate/", 20) == 0 ||
         strncmp(relPath, "r2/mothership/", 14) == 0 ||
         strncmp(relPath, "r2/heavyinterceptor/", 20) == 0 ||
         strncmp(relPath, "p1/p1ionarrayfrigate/", 21) == 0 ||
         strncmp(relPath, "p2/p2swarmer/", 13) == 0 ||
         strncmp(relPath, "p2/p2mothership/", 16) == 0))
    {
        return TRUE;
    }
    return FALSE;
}

/* ============================================================================
   3. ResearchDepend.script -> Base Faction TOML Exporter (All 6 Races)
   ============================================================================ */

typedef struct
{
    char key[64];
    char deps[256];
    int timeVal;
} ParsedTechRule;

static void exportResearchTreeSections(FILE *fp, const char *researchScript, const char *spPrefix, const char *mpPrefix)
{
    const char *prefixes[2] = { spPrefix, mpPrefix };
    const char *secKind[2] = { "sp", "mp" };
    int pass;

    if (researchScript == NULL)
    {
        return;
    }

    for (pass = 0; pass < 2; pass++)
    {
        const char *pfx = prefixes[pass];
        size_t pfxLen = strlen(pfx);
        char shipDepKey[32], techDepKey[32];
        const char *p;

        snprintf(shipDepKey, sizeof(shipDepKey), "%sShipDepend", pfx);
        snprintf(techDepKey, sizeof(techDepKey), "%sTechDepend", pfx);

        fprintf(fp, "\n[tech.%s.times]\n", secKind[pass]);
        p = researchScript;
        while (*p != '\0')
        {
            const char *nl = strchr(p, '\n');
            size_t len = (nl != NULL) ? (size_t)(nl - p) : strlen(p);
            char line[512], tok1[96], tok2[96];
            char *semi;
            if (len >= sizeof(line)) len = sizeof(line) - 1;
            memcpy(line, p, len);
            line[len] = '\0';
            p = (nl != NULL) ? (nl + 1) : (p + len);
            semi = strchr(line, ';');
            if (semi != NULL) *semi = '\0';
            if (sscanf(line, "%95s %95s", tok1, tok2) == 2 &&
                strncasecmp(tok1, pfx, pfxLen) == 0 &&
                strcasecmp(tok1, shipDepKey) != 0 &&
                strcasecmp(tok1, techDepKey) != 0 &&
                isdigit((unsigned char)tok2[0]))
            {
                fprintf(fp, "%s = %s\n", tok1 + pfxLen, tok2);
            }
        }

        fprintf(fp, "\n[tech.%s.prereqs]\n", secKind[pass]);
        p = researchScript;
        while (*p != '\0')
        {
            const char *nl = strchr(p, '\n');
            size_t len = (nl != NULL) ? (size_t)(nl - p) : strlen(p);
            char line[512], kw[64], target[64], rest[384];
            char *semi;
            if (len >= sizeof(line)) len = sizeof(line) - 1;
            memcpy(line, p, len);
            line[len] = '\0';
            p = (nl != NULL) ? (nl + 1) : (p + len);
            semi = strchr(line, ';');
            if (semi != NULL) *semi = '\0';
            rest[0] = '\0';
            if (sscanf(line, "%63s %63s %383[^\r\n]", kw, target, rest) >= 3 &&
                strcasecmp(kw, techDepKey) == 0)
            {
                char *tok, *save = NULL;
                int first = 1;
                fprintf(fp, "%s = [", target);
                for (tok = strtok_r(rest, ", \t\r\n", &save); tok != NULL; tok = strtok_r(NULL, ", \t\r\n", &save))
                {
                    if (!first) fputs(", ", fp);
                    fprintf(fp, "\"%s\"", tok);
                    first = 0;
                }
                fputs("]\n", fp);
            }
        }

        fprintf(fp, "\n[tech.%s.ship_prereqs]\n", secKind[pass]);
        p = researchScript;
        while (*p != '\0')
        {
            const char *nl = strchr(p, '\n');
            size_t len = (nl != NULL) ? (size_t)(nl - p) : strlen(p);
            char line[512], kw[64], target[64], rest[384];
            char *semi;
            if (len >= sizeof(line)) len = sizeof(line) - 1;
            memcpy(line, p, len);
            line[len] = '\0';
            p = (nl != NULL) ? (nl + 1) : (p + len);
            semi = strchr(line, ';');
            if (semi != NULL) *semi = '\0';
            rest[0] = '\0';
            if (sscanf(line, "%63s %63s %383[^\r\n]", kw, target, rest) >= 3 &&
                strcasecmp(kw, shipDepKey) == 0)
            {
                char *tok, *save = NULL;
                int first = 1;
                fprintf(fp, "%s = [", target);
                for (tok = strtok_r(rest, ", \t\r\n", &save); tok != NULL; tok = strtok_r(NULL, ", \t\r\n", &save))
                {
                    if (!first) fputs(", ", fp);
                    fprintf(fp, "\"%s\"", tok);
                    first = 0;
                }
                fputs("]\n", fp);
            }
        }
    }
}

static bool32 exportAllBaseFactions(const char *outDir, const char *researchScript)
{
    char path[1024];
    FILE *fp;

    /* 1. R1 - Kushan */
    snprintf(path, sizeof(path), "%s/factions/r1_kushan.toml", outDir);
    if (!ensureParentDirs(path) || (fp = fopen(path, "wb")) == NULL) return FALSE;
    fputs(
        "# Migrated from base Homeworld Race 1 (Kushan) tables & ResearchDepend.script\n"
        "[faction]\n"
        "id = \"kushan\"\n"
        "internal_name = \"R1\"\n"
        "display_name = \"Kushan\"\n"
        "playable_in_skirmish = true\n"
        "playable_in_campaign = true\n"
        "default_base_color = [95, 120, 170]\n"
        "default_stripe_color = [210, 180, 60]\n"
        "nis_suffix = \"r1\"\n"
        "fallback_asset_race = \"R1\"\n"
        "build_regular = [\"HeavyDefender\", \"LightInterceptor\", \"HeavyInterceptor\", \"CloakedFighter\", \"AttackBomber\", \"LightCorvette\", \"HeavyCorvette\", \"RepairCorvette\", \"SalCapCorvette\", \"MinelayerCorvette\", \"MultiGunCorvette\", \"ResourceCollector\", \"StandardFrigate\", \"AdvanceSupportFrigate\", \"DDDFrigate\", \"IonCannonFrigate\", \"GravWellGenerator\", \"CloakGenerator\", \"Probe\", \"ProximitySensor\", \"SensorArray\", \"ResearchShip\"]\n"
        "build_capital = [\"HeavyDefender\", \"LightInterceptor\", \"HeavyInterceptor\", \"CloakedFighter\", \"AttackBomber\", \"LightCorvette\", \"HeavyCorvette\", \"RepairCorvette\", \"SalCapCorvette\", \"MinelayerCorvette\", \"MultiGunCorvette\", \"ResourceCollector\", \"ResourceController\", \"StandardFrigate\", \"AdvanceSupportFrigate\", \"DDDFrigate\", \"IonCannonFrigate\", \"StandardDestroyer\", \"MissileDestroyer\", \"HeavyCruiser\", \"Carrier\", \"Probe\", \"ProximitySensor\", \"SensorArray\", \"ResearchShip\", \"GravWellGenerator\", \"CloakGenerator\"]\n"
        "\n[roles]\n"
        "mothership = \"Mothership\"\n"
        "carrier = \"Carrier\"\n"
        "research_ship = \"ResearchShip\"\n"
        "resource_collector = \"ResourceCollector\"\n"
        "resource_controller = \"ResourceController\"\n"
        "scout = \"LightInterceptor\"\n"
        "interceptor = \"HeavyInterceptor\"\n"
        "special_fighter = \"CloakedFighter\"\n"
        "special_frigate = \"DDDFrigate\"\n"
        "standard_frigate = \"StandardFrigate\"\n"
        "ion_frigate = \"IonCannonFrigate\"\n"
        "destroyer = \"StandardDestroyer\"\n"
        "heavy_cruiser = \"HeavyCruiser\"\n",
        fp);
    exportResearchTreeSections(fp, researchScript, "SPR1", "MPR1");
    fclose(fp);

    /* 2. R2 - Taiidan */
    snprintf(path, sizeof(path), "%s/factions/r2_taiidan.toml", outDir);
    if ((fp = fopen(path, "wb")) == NULL) return FALSE;
    fputs(
        "# Migrated from base Homeworld Race 2 (Taiidan) tables & ResearchDepend.script\n"
        "[faction]\n"
        "id = \"taiidan\"\n"
        "internal_name = \"R2\"\n"
        "display_name = \"Taiidan\"\n"
        "playable_in_skirmish = true\n"
        "playable_in_campaign = true\n"
        "default_base_color = [210, 170, 40]\n"
        "default_stripe_color = [180, 35, 35]\n"
        "nis_suffix = \"r2\"\n"
        "fallback_asset_race = \"R2\"\n"
        "build_regular = [\"HeavyDefender\", \"LightInterceptor\", \"HeavyInterceptor\", \"DefenseFighter\", \"AttackBomber\", \"LightCorvette\", \"HeavyCorvette\", \"RepairCorvette\", \"SalCapCorvette\", \"MinelayerCorvette\", \"MultiGunCorvette\", \"ResourceCollector\", \"StandardFrigate\", \"AdvanceSupportFrigate\", \"DFGFrigate\", \"IonCannonFrigate\", \"GravWellGenerator\", \"CloakGenerator\", \"Probe\", \"ProximitySensor\", \"SensorArray\", \"ResearchShip\"]\n"
        "build_capital = [\"HeavyDefender\", \"LightInterceptor\", \"HeavyInterceptor\", \"DefenseFighter\", \"AttackBomber\", \"LightCorvette\", \"HeavyCorvette\", \"RepairCorvette\", \"SalCapCorvette\", \"MinelayerCorvette\", \"MultiGunCorvette\", \"ResourceCollector\", \"ResourceController\", \"StandardFrigate\", \"AdvanceSupportFrigate\", \"DFGFrigate\", \"IonCannonFrigate\", \"StandardDestroyer\", \"MissileDestroyer\", \"HeavyCruiser\", \"Carrier\", \"Probe\", \"ProximitySensor\", \"SensorArray\", \"ResearchShip\", \"GravWellGenerator\", \"CloakGenerator\"]\n"
        "\n[roles]\n"
        "mothership = \"Mothership\"\n"
        "carrier = \"Carrier\"\n"
        "research_ship = \"ResearchShip\"\n"
        "resource_collector = \"ResourceCollector\"\n"
        "resource_controller = \"ResourceController\"\n"
        "scout = \"LightInterceptor\"\n"
        "interceptor = \"HeavyInterceptor\"\n"
        "special_fighter = \"DefenseFighter\"\n"
        "special_frigate = \"DFGFrigate\"\n"
        "standard_frigate = \"StandardFrigate\"\n"
        "ion_frigate = \"IonCannonFrigate\"\n"
        "destroyer = \"StandardDestroyer\"\n"
        "heavy_cruiser = \"HeavyCruiser\"\n",
        fp);
    exportResearchTreeSections(fp, researchScript, "SPR2", "MPR2");
    fclose(fp);

    /* 3. P1 - Turanic Raiders */
    snprintf(path, sizeof(path), "%s/factions/p1_turanic_raiders.toml", outDir);
    if ((fp = fopen(path, "wb")) == NULL) return FALSE;
    fputs(
        "# Migrated from base Homeworld Pirate Race 1 (Turanic Raiders)\n"
        "[faction]\n"
        "id = \"turanic\"\n"
        "internal_name = \"P1\"\n"
        "display_name = \"Turanic Raiders\"\n"
        "playable_in_skirmish = false\n"
        "playable_in_campaign = false\n"
        "default_base_color = [150, 90, 55]\n"
        "default_stripe_color = [215, 165, 65]\n"
        "nis_suffix = \"r1\"\n"
        "fallback_asset_race = \"R1\"\n"
        "allowed_ships = [\"P1Mothership\", \"P1Fighter\", \"P1StandardCorvette\", \"P1MissileCorvette\", \"P1IonArrayFrigate\"]\n"
        "build_regular = [\"P1Fighter\", \"P1StandardCorvette\", \"P1MissileCorvette\", \"P1IonArrayFrigate\"]\n"
        "build_capital = [\"P1Fighter\", \"P1StandardCorvette\", \"P1MissileCorvette\", \"P1IonArrayFrigate\"]\n"
        "\n[roles]\n"
        "mothership = \"P1Mothership\"\n"
        "carrier = \"P1Mothership\"\n"
        "interceptor = \"P1Fighter\"\n"
        "ion_frigate = \"P1IonArrayFrigate\"\n",
        fp);
    fclose(fp);

    /* 4. P2 - Kadeshi (Gardeners of Kadesh) */
    snprintf(path, sizeof(path), "%s/factions/p2_kadeshi.toml", outDir);
    if ((fp = fopen(path, "wb")) == NULL) return FALSE;
    fputs(
        "# Migrated from base Homeworld Pirate Race 2 (Gardeners of Kadesh)\n"
        "[faction]\n"
        "id = \"kadesh\"\n"
        "internal_name = \"P2\"\n"
        "display_name = \"Gardeners of Kadesh\"\n"
        "playable_in_skirmish = false\n"
        "playable_in_campaign = false\n"
        "default_base_color = [235, 225, 190]\n"
        "default_stripe_color = [200, 95, 30]\n"
        "nis_suffix = \"r1\"\n"
        "fallback_asset_race = \"R1\"\n"
        "allowed_ships = [\"P2Mothership\", \"P2Swarmer\", \"P2AdvanceSwarmer\", \"P2FuelPod\", \"P2MultiBeamFrigate\"]\n"
        "build_regular = [\"P2Swarmer\", \"P2AdvanceSwarmer\", \"P2FuelPod\", \"P2MultiBeamFrigate\"]\n"
        "build_capital = [\"P2Swarmer\", \"P2AdvanceSwarmer\", \"P2FuelPod\", \"P2MultiBeamFrigate\"]\n"
        "\n[roles]\n"
        "mothership = \"P2Mothership\"\n"
        "carrier = \"P2Mothership\"\n"
        "scout = \"P2Swarmer\"\n"
        "interceptor = \"P2AdvanceSwarmer\"\n"
        "ion_frigate = \"P2MultiBeamFrigate\"\n",
        fp);
    fclose(fp);

    /* 5. P3 - Progenitors / Keepers */
    snprintf(path, sizeof(path), "%s/factions/p3_progenitors.toml", outDir);
    if ((fp = fopen(path, "wb")) == NULL) return FALSE;
    fputs(
        "# Migrated from base Homeworld Race P3\n"
        "[faction]\n"
        "id = \"progenitor\"\n"
        "internal_name = \"P3\"\n"
        "display_name = \"Progenitor Keepers\"\n"
        "playable_in_skirmish = false\n"
        "playable_in_campaign = false\n"
        "fallback_asset_race = \"R1\"\n"
        "allowed_ships = [\"P3Megaship\", \"P3Destroyer\", \"P3Frigate\"]\n"
        "\n[roles]\n"
        "mothership = \"P3Megaship\"\n"
        "destroyer = \"P3Destroyer\"\n"
        "standard_frigate = \"P3Frigate\"\n",
        fp);
    fclose(fp);

    /* 6. Traders - Bentusi */
    snprintf(path, sizeof(path), "%s/factions/traders_bentusi.toml", outDir);
    if ((fp = fopen(path, "wb")) == NULL) return FALSE;
    fputs(
        "# Migrated from base Homeworld Traders (Bentusi & neutral stations)\n"
        "[faction]\n"
        "id = \"bentusi\"\n"
        "internal_name = \"Traders\"\n"
        "display_name = \"Bentusi Traders\"\n"
        "playable_in_skirmish = false\n"
        "playable_in_campaign = false\n"
        "fallback_asset_race = \"R1\"\n"
        "allowed_ships = [\"FloatingCity\", \"CargoBarge\", \"MiningBase\", \"ResearchStation\", \"JunkYardDawg\", \"JunkYardHQ\", \"Ghostship\", \"Junk_LGun\", \"Junk_SGun\", \"ResearchStationBridge\", \"ResearchStationTower\"]\n"
        "\n[roles]\n"
        "mothership = \"FloatingCity\"\n",
        fp);
    fclose(fp);

    return TRUE;
}

/* ============================================================================
   4. SinglePlayer.script -> Campaign TOML + Demo Runtime .kscript Exporter
   ============================================================================ */

static bool32 exportCampaignsAndDemoScript(const char *outDir, const char *spScript)
{
    static const char *s_titles[16] = {
        "Kharak System",
        "Outskirts of Kharak System",
        "Return to Kharak",
        "Great Wastelands (Traders)",
        "Great Wastelands (Revenge)",
        "Diamond Shoals",
        "The Gardens of Kadesh",
        "The Cathedral of Kadesh",
        "Sea of Lost Souls",
        "Super Nova Station",
        "Tenhauser Gate",
        "Galactic Core",
        "The Karos Graveyard",
        "Bridge of Sighs",
        "Chapel Perilous",
        "Hiigara"
    };
    static const char *s_introNis[16] = {
        "nis/n01", "nis/n02.nis", "nis/n04.nis", "nis/n03",
        "nis/n05", "nis/n06.nis", "nis/n07.nis", "nis/n08",
        "nis/n09.nis", "", "", "", "", "nis/n10", "", "nis/n11"
    };
    float baseStr[17] = {0};
    float advStr[17] = {0};
    int startRUs = 750;
    float m14SphereOverride = 71500.0f;
    char path[1024];
    FILE *fp;
    int i;

    if (spScript != NULL)
    {
        const char *p = spScript;
        while (*p != '\0')
        {
            const char *nl = strchr(p, '\n');
            size_t len = (nl != NULL) ? (size_t)(nl - p) : strlen(p);
            char line[512], kw[96];
            int lvl = 0;
            float b = 0.0f, a = 0.0f;
            if (len >= sizeof(line)) len = sizeof(line) - 1;
            memcpy(line, p, len);
            line[len] = '\0';
            p = (nl != NULL) ? (nl + 1) : (p + len);

            if (sscanf(line, "%95s %d %f %f", kw, &lvl, &b, &a) == 4 &&
                strcasecmp(kw, "BaseFleetStrengthForLevel") == 0 &&
                lvl >= 1 && lvl <= 16)
            {
                baseStr[lvl] = b;
                advStr[lvl] = a;
            }
            else if (sscanf(line, "%95s %d", kw, &lvl) == 2 &&
                     strcasecmp(kw, "SINGLEPLAYER_STARTINGRUS") == 0)
            {
                startRUs = lvl;
            }
            else if (sscanf(line, "%95s %f", kw, &b) == 2 &&
                     strcasecmp(kw, "SINGLEPLAYER_MISSION14_SPHERE_OVERRIDE") == 0)
            {
                m14SphereOverride = b;
            }
        }
    }

    snprintf(path, sizeof(path), "%s/campaigns/homeworld_classic.toml", outDir);
    if (!ensureParentDirs(path) || (fp = fopen(path, "wb")) == NULL)
    {
        return FALSE;
    }

    fprintf(fp,
            "# Migrated from SinglePlayer.c + SinglePlayer.script in Homeworld.big\n"
            "[campaign]\n"
            "id = \"homeworld_classic\"\n"
            "name = \"Homeworld\"\n"
            "description = \"Original 16-mission exile campaign migrated from Homeworld.big.\"\n"
            "author = \"Relic Entertainment\"\n"
            "version = \"1.2.2\"\n"
            "starting_rus = %d\n"
            "carryover_fleet = true\n"
            "allowed_factions = [\"kushan\", \"taiidan\"]\n"
            "entry_mission = \"mission01\"\n",
            startRUs);

    for (i = 1; i <= 16; i++)
    {
        fprintf(fp,
                "\n[[missions]]\n"
                "id = \"mission%02d\"\n"
                "title = \"%s\"\n"
                "directory = \"singleplayer/mission%02d/\"\n"
                "level_file = \"mission%02d.mission\"\n"
                "legacy_mission = %d\n"
                "next_mission = \"%s\"\n"
                "intro_nis = \"%s\"\n"
                "fleet_strength_base = %.1f\n"
                "fleet_strength_advanced = %.1f\n"
                "render_stars = %s\n"
                "sphere_radius_override = %.1f\n",
                i,
                s_titles[i - 1],
                i,
                i,
                i,
                (i < 16) ? "" : "",
                s_introNis[i - 1],
                (double)baseStr[i],
                (double)advStr[i],
                (i == 13) ? "false" : "true",
                (i == 14) ? (double)m14SphereOverride : 0.0);
        /* rewrite next_mission cleanly when i < 16 */
    }
    fclose(fp);

    /* Rewrite with proper next_mission IDs */
    fp = fopen(path, "wb");
    if (fp == NULL) return FALSE;
    fprintf(fp,
            "# Migrated from SinglePlayer.c + SinglePlayer.script in Homeworld.big\n"
            "[campaign]\n"
            "id = \"homeworld_classic\"\n"
            "name = \"Homeworld\"\n"
            "description = \"Original 16-mission exile campaign migrated from Homeworld.big.\"\n"
            "author = \"Relic Entertainment\"\n"
            "version = \"1.2.2\"\n"
            "starting_rus = %d\n"
            "carryover_fleet = true\n"
            "allowed_factions = [\"kushan\", \"taiidan\"]\n"
            "entry_mission = \"mission01\"\n",
            startRUs);

    for (i = 1; i <= 16; i++)
    {
        char nextId[32] = "";
        if (i < 16)
        {
            snprintf(nextId, sizeof(nextId), "mission%02d", i + 1);
        }
        fprintf(fp,
                "\n[[missions]]\n"
                "id = \"mission%02d\"\n"
                "title = \"%s\"\n"
                "directory = \"singleplayer/mission%02d/\"\n"
                "level_file = \"mission%02d.mission\"\n"
                "legacy_mission = %d\n"
                "next_mission = \"%s\"\n"
                "intro_nis = \"%s\"\n"
                "fleet_strength_base = %.1f\n"
                "fleet_strength_advanced = %.1f\n"
                "render_stars = %s\n"
                "sphere_radius_override = %.1f\n",
                i,
                s_titles[i - 1],
                i,
                i,
                i,
                nextId,
                s_introNis[i - 1],
                (double)baseStr[i],
                (double)advStr[i],
                (i == 13) ? "false" : "true",
                (i == 14) ? (double)m14SphereOverride : 0.0);
    }
    fclose(fp);

    /* Companion data-driven demo campaign using runtime .kscript (Mission 07 Gardens of Kadesh) */
    snprintf(path, sizeof(path), "%s/campaigns/gardens_of_kadesh_demo.toml", outDir);
    fp = fopen(path, "wb");
    if (fp == NULL) return FALSE;
    fputs(
        "# Demo standalone campaign running extracted Mission 07 & 08 levels via runtime .kscript\n"
        "[campaign]\n"
        "id = \"gardens_of_kadesh_demo\"\n"
        "name = \"Gardens of Kadesh (Runtime Script Demo)\"\n"
        "description = \"Demonstrates base Mission 07/08 level assets driven by a runtime .kscript FSM.\"\n"
        "author = \"Gardens of Kadesh Engine Demo\"\n"
        "version = \"1.0\"\n"
        "starting_rus = 1500\n"
        "carryover_fleet = true\n"
        "allowed_factions = [\"kushan\", \"taiidan\", \"kadesh\"]\n"
        "entry_mission = \"kadesh_m01\"\n"
        "\n[[missions]]\n"
        "id = \"kadesh_m01\"\n"
        "title = \"Into the Great Nebula\"\n"
        "directory = \"singleplayer/mission07/\"\n"
        "level_file = \"mission07.mission\"\n"
        "script_file = \"../../campaigns/kadesh_m01.kscript\"\n"
        "next_mission = \"kadesh_m02\"\n"
        "fleet_strength_base = 10000.0\n"
        "fleet_strength_advanced = 24000.0\n"
        "render_stars = true\n"
        "branches = [\"nebula_cleansed:kadesh_m02\"]\n"
        "\n[[missions]]\n"
        "id = \"kadesh_m02\"\n"
        "title = \"The Cathedral of Kadesh\"\n"
        "directory = \"singleplayer/mission08/\"\n"
        "level_file = \"mission08.mission\"\n"
        "fleet_strength_base = 10603.0\n"
        "fleet_strength_advanced = 25950.0\n",
        fp);
    fclose(fp);

    snprintf(path, sizeof(path), "%s/campaigns/kadesh_m01.kscript", outDir);
    fp = fopen(path, "wb");
    if (fp == NULL) return FALSE;
    fputs(
        "# Runtime MissionScript (.kscript) migrated from Mission 07 opening/ambush flow\n"
        "MISSION \"GardensOfKadeshDemo\"\n"
        "\n"
        "FSM \"MissionFlow\" ENTRY \"HarvestingPhase\"\n"
        "  STATE \"HarvestingPhase\"\n"
        "    INIT:\n"
        "      VarSet \"ambush_wave\" 0\n"
        "      TimerStart \"nebula_arrival\" 8.0\n"
        "      AddObjective \"harvest_nebula\" \"Harvest resources in the Great Nebula\"\n"
        "      PopupText \"Rich resource veins detected ahead.\"\n"
        "    WATCH:\n"
        "      WHEN TimerExpired \"nebula_arrival\" -> CompleteObjective \"harvest_nebula\"; Jump \"KadeshiContact\"\n"
        "  ENDSTATE\n"
        "\n"
        "  STATE \"KadeshiContact\"\n"
        "    INIT:\n"
        "      VarSet \"ambush_wave\" 1\n"
        "      AddObjective \"defend_mothership\" \"Defend the Mothership against Kadeshi Swarmers\"\n"
        "      PopupText \"If you will not join, then die!\"\n"
        "      SpawnFSM \"SwarmerWing\" \"Swarmers\"\n"
        "      TimerStart \"reinforce_timer\" 15.0\n"
        "    WATCH:\n"
        "      WHEN TimerExpired \"reinforce_timer\" -> GiveRUs 500; CompleteObjective \"defend_mothership\"; BranchMission \"nebula_cleansed\"\n"
        "  ENDSTATE\n"
        "ENDFSM\n"
        "\n"
        "FSM \"SwarmerWing\" ENTRY \"Attack\"\n"
        "  STATE \"Attack\"\n"
        "    INIT:\n"
        "      TeamAttackPlayer\n"
        "    WATCH:\n"
        "      WHEN Always -> VarInc \"swarmer_ticks\" 1\n"
        "  ENDSTATE\n"
        "ENDFSM\n",
        fp);
    fclose(fp);

    return TRUE;
}

int main(int argc, char *argv[])
{
    const char *bigPath;
    const char *outDir;
    bool32 allLifs = FALSE;
    ArchiveReader ar;
    int i;
    int fibConverted = 0, lifConverted = 0, levelsMigrated = 0;
    char *researchScript = NULL;
    char *spScript = NULL;
    char uiList[32][128];
    int uiCount = 0;

    if (argc < 3)
    {
        fprintf(stderr, "Usage: %s <Homeworld.big> <output_mod_dir> [--all-lifs]\n", argv[0]);
        return 1;
    }
    bigPath = argv[1];
    outDir = argv[2];
    if (argc >= 4 && strcmp(argv[3], "--all-lifs") == 0)
    {
        allLifs = TRUE;
    }

    if (!archiveOpen(&ar, bigPath))
    {
        return 1;
    }

    /* Extract ResearchDepend.script and SinglePlayer.script in memory */
    {
        int rIdx = archiveFindByRelPath(&ar, "researchdepend.script");
        int sIdx = archiveFindByRelPath(&ar, "singleplayer.script");
        udword len = 0;
        if (rIdx >= 0) researchScript = (char *)archiveExtractItem(&ar, rIdx, &len);
        if (sIdx >= 0) spScript = (char *)archiveExtractItem(&ar, sIdx, &len);
    }

    /* Export migrated TOML factions and campaigns */
    if (!exportAllBaseFactions(outDir, researchScript) ||
        !exportCampaignsAndDemoScript(outDir, spScript))
    {
        fprintf(stderr, "migrate_assets: failed writing TOML factions/campaigns\n");
        free(researchScript);
        free(spScript);
        archiveClose(&ar);
        return 1;
    }
    free(researchScript);
    free(spScript);

    /* Iterate archive TOC to convert .fib -> .fescreen, .lif -> .png, and .mission/.level/.missphere */
    for (i = 0; i < ar.count; i++)
    {
        char rel[256];
        const char *dot;
        normalizeRelPath(ar.items[i].name, rel, sizeof(rel));
        dot = strrchr(rel, '.');
        if (dot == NULL)
        {
            continue;
        }

        if (strcasecmp(dot, ".fib") == 0)
        {
            udword len = 0;
            ubyte *bytes = archiveExtractItem(&ar, i, &len);
            if (bytes != NULL)
            {
                char outRel[256], outPath[1024];
                size_t stem = (size_t)(dot - rel);
                memcpy(outRel, rel, stem);
                strcpy(outRel + stem, ".fescreen");
                snprintf(outPath, sizeof(outPath), "%s/%s", outDir, outRel);
                if (convertFibToFescreen(bytes, len, ar.items[i].name, outPath))
                {
                    fibConverted++;
                    if (uiCount < 16)
                    {
                        snprintf(uiList[uiCount++], sizeof(uiList[0]), "%s", outRel);
                    }
                }
                free(bytes);
            }
        }
        else if (strcasecmp(dot, ".lif") == 0 && shouldConvertLifInDemo(rel, allLifs))
        {
            udword len = 0;
            ubyte *bytes = archiveExtractItem(&ar, i, &len);
            if (bytes != NULL)
            {
                char outRel[256], outPath[1024];
                size_t stem = (size_t)(dot - rel);
                memcpy(outRel, rel, stem);
                strcpy(outRel + stem, ".png");
                snprintf(outPath, sizeof(outPath), "%s/%s", outDir, outRel);
                if (convertLifToPng(bytes, len, outPath))
                {
                    lifConverted++;
                }
                free(bytes);
            }
        }
        else if (strcasecmp(dot, ".mission") == 0 ||
                 strcasecmp(dot, ".level") == 0 ||
                 strcasecmp(dot, ".missphere") == 0 ||
                 strcasecmp(dot, ".dist") == 0)
        {
            udword len = 0;
            ubyte *bytes = archiveExtractItem(&ar, i, &len);
            if (bytes != NULL)
            {
                char outPath[1024];
                LevelDoc doc;
                snprintf(outPath, sizeof(outPath), "%s/%s", outDir, rel);
                if (ensureParentDirs(outPath) && levelDocLoadFromText(&doc, (const char *)bytes, (size_t)len))
                {
                    /* Stamp declarative RenderStars = 0 on Mission 13 Karos Graveyard */
                    if (strstr(rel, "mission13/mission13.mission") != NULL)
                    {
                        levelDocSetProp(&doc, "RenderStars", "0");
                    }
                    if (levelDocSaveToFile(&doc, outPath))
                    {
                        levelsMigrated++;
                    }
                    levelDocFree(&doc);
                }
                free(bytes);
            }
        }
    }

    /* Write top-level mod.toml */
    {
        char modTomlPath[1024];
        FILE *fp;
        int u;
        snprintf(modTomlPath, sizeof(modTomlPath), "%s/mod.toml", outDir);
        fp = fopen(modTomlPath, "wb");
        if (fp == NULL)
        {
            archiveClose(&ar);
            return 1;
        }
        fputs(
            "# Auto-generated by tools/migrate_assets from GameData/Homeworld.big\n"
            "# Original GameData/Homeworld.big remains untouched.\n"
            "[mod]\n"
            "id = \"base_migrated_demo\"\n"
            "name = \"Homeworld Base Assets (Migrated Format Demo)\"\n"
            "version = \"1.2.2\"\n"
            "author = \"Relic Entertainment (Converted by migrate_assets)\"\n"
            "factions = [\"factions/r1_kushan.toml\", \"factions/r2_taiidan.toml\", \"factions/p1_turanic_raiders.toml\", \"factions/p2_kadeshi.toml\", \"factions/p3_progenitors.toml\", \"factions/traders_bentusi.toml\"]\n"
            "campaigns = [\"campaigns/homeworld_classic.toml\", \"campaigns/gardens_of_kadesh_demo.toml\"]\n"
            "ui_screens = [",
            fp);
        for (u = 0; u < uiCount; u++)
        {
            fprintf(fp, "%s\"%s\"", (u > 0) ? ", " : "", uiList[u]);
        }
        fputs("]\n", fp);
        fclose(fp);
    }

    archiveClose(&ar);
    printf("migrate_assets: wrote mod '%s'\n"
           "  factions   : 6 TOML files\n"
           "  campaigns  : 2 TOML manifests + 1 runtime .kscript\n"
           "  ui screens : %d .fib -> .fescreen files\n"
           "  textures   : %d .lif -> .png files\n"
           "  levels     : %d .mission/.level/.missphere/.dist files round-tripped via LevelDoc\n",
           outDir, fibConverted, lifConverted, levelsMigrated);
    return 0;
}
