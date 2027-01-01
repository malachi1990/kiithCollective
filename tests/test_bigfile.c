#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "BigFile.h"
#include "CRC32.h"

static void make_toc_entry(bigTOCFileEntry *entry, const char *name, udword length, udword offset)
{
    int len = (int)strlen(name);
    int half = len / 2;

    memset(entry, 0, sizeof(*entry));
    entry->nameCRC1 = crc32Compute(name, (unsigned int)half);
    entry->nameCRC2 = crc32Compute(name + half, (unsigned int)(len - half));
    entry->nameLength = (unsigned short)len;
    entry->storedLength = length;
    entry->realLength = length;
    entry->offset = offset;
    entry->compressionType = 0;
}

static void test_filename_encrypt_decrypt(void)
{
    char buf[64] = "FEMan\\Front_end.fib";
    char orig[64];
    int len = (int)strlen(buf);

    strcpy(orig, buf);
    bigFilenameEncrypt(buf);
    assert(memcmp(buf, orig, (size_t)len) != 0);
    bigFilenameDecrypt(buf, len);
    assert(strcmp(buf, orig) == 0);
}

static void test_big_toc_sort_and_lookup(void)
{
    bigTOCFileEntry entries[3];
    make_toc_entry(&entries[0], "ships\\r1\\interceptor.ship", 100, 0);
    make_toc_entry(&entries[1], "feman\\front_end.fib", 250, 128);
    make_toc_entry(&entries[2], "singleplayer\\mission01\\mission01.level", 512, 400);

    bigTOC toc;
    toc.numFiles = 3;
    toc.flags = 0;
    toc.fileEntries = entries;

    bigTOCSort(&toc);
    assert((toc.flags & BF_FLAG_TOC_SORTED) != 0);
    assert(bigTOCCRC(&toc) != 0);

    udword found_idx = 999;
    assert(bigTOCFileExists(&toc, "FEMan\\Front_end.fib", &found_idx) == TRUE);
    assert(entries[found_idx].realLength == 250);

    assert(bigTOCFileExists(&toc, "singleplayer/mission01/mission01.level", &found_idx) == TRUE);
    assert(entries[found_idx].realLength == 512);

    assert(bigTOCFileExists(&toc, "does\\not\\exist.txt", &found_idx) == FALSE);
}

int main(void)
{
    test_filename_encrypt_decrypt();
    test_big_toc_sort_and_lookup();
    printf("test_bigfile: PASS\n");
    return 0;
}
