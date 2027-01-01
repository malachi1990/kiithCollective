#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "Debug.h"
#include "Memory.h"
#include "StringSupport.h"
#include "StringsOnly.h"

/* Minimal runtime stubs so pure-C game modules can be unit-tested standalone. */

char *MessageStrings[NumStrings] = {0};

#if MEM_USE_NAMES
void *memAllocAttemptFunction(sdword length, char *name, udword flags)
#else
void *memAllocAttemptFunction(sdword length, udword flags)
#endif
{
#if MEM_USE_NAMES
    (void)name;
#endif
    (void)flags;
    if (length <= 0)
    {
        return NULL;
    }
    return calloc(1, (size_t)length);
}

#if MEM_USE_NAMES
void *memAllocFunction(sdword length, char *name, udword flags)
#else
void *memAllocFunction(sdword length, udword flags)
#endif
{
#if MEM_USE_NAMES
    return memAllocAttemptFunction(length, name, flags);
#else
    return memAllocAttemptFunction(length, flags);
#endif
}

#if MEM_USE_NAMES
void *memReallocFunction(void *currentPointer, sdword newSize, char *name, udword flags)
#else
void *memReallocFunction(void *currentPointer, sdword newSize, udword flags)
#endif
{
#if MEM_USE_NAMES
    (void)name;
#endif
    (void)flags;
    return realloc(currentPointer, (size_t)newSize);
}

void memFree(void *pointer)
{
    free(pointer);
}

void dbgWarning(char *file, sdword line, char *string)
{
    fprintf(stderr, "WARN %s:%d: %s\n", file, line, string);
}

void dbgWarningf(char *file, sdword line, char *format, ...)
{
    va_list args;
    fprintf(stderr, "WARN %s:%d: ", file, line);
    va_start(args, format);
    vfprintf(stderr, format, args);
    va_end(args);
    fputc('\n', stderr);
}

void dbgFatal(char *file, sdword line, char *string)
{
    fprintf(stderr, "FATAL %s:%d: %s\n", file, line, string);
    abort();
}

void dbgFatalf(char *file, sdword line, char *format, ...)
{
    va_list args;
    fprintf(stderr, "FATAL %s:%d: ", file, line);
    va_start(args, format);
    vfprintf(stderr, format, args);
    va_end(args);
    fputc('\n', stderr);
    abort();
}

void dbgNonFatal(char *file, sdword line, char *string)
{
    fprintf(stderr, "NONFATAL %s:%d: %s\n", file, line, string);
}

void dbgNonFatalf(char *file, sdword line, char *format, ...)
{
    va_list args;
    fprintf(stderr, "NONFATAL %s:%d: ", file, line);
    va_start(args, format);
    vfprintf(stderr, format, args);
    va_end(args);
    fputc('\n', stderr);
}
