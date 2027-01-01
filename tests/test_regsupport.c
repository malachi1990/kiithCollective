#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "File.h"
#include "Memory.h"

/* Filesystem-backed stand-ins for File.c so registry modules can be tested without .big support. */

bool32 fileExists(char *fileName, udword flags)
{
    FILE *fp;
    (void)flags;
    fp = fopen(fileName, "rb");
    if (fp == NULL)
    {
        return FALSE;
    }
    fclose(fp);
    return TRUE;
}

sdword fileLoadAlloc(char *fileName, void **address, udword flags)
{
    FILE *fp = fopen(fileName, "rb");
    long size;
    char *buf;
    (void)flags;
    if (fp == NULL)
    {
        *address = NULL;
        return 0;
    }
    fseek(fp, 0, SEEK_END);
    size = ftell(fp);
    fseek(fp, 0, SEEK_SET);
    buf = (char *)memAlloc((sdword)size + 1, "testfile", 0);
    if (size > 0 && fread(buf, 1, (size_t)size, fp) != (size_t)size)
    {
        size = 0;
    }
    buf[size] = '\0';
    fclose(fp);
    *address = buf;
    return (sdword)size;
}
