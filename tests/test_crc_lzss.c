#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "CRC32.h"
#include "LZSS.h"

static void test_crc32_compute(void)
{
    const char *msg = "Homeworld";
    crc32 a = crc32Compute(msg, (unsigned int)strlen(msg));
    crc32 b = crc32Compute(msg, (unsigned int)strlen(msg));
    crc32 empty = crc32Compute("", 0);
    crc32 diff = crc32Compute("Homeworld2", 10);

    assert(a == b);
    assert(a != 0);
    assert(a != diff);
    assert(empty == 0);
}

static void test_lzss_roundtrip(void)
{
    char input[512];
    char compressed[1024];
    char expanded[512];
    int i;

    for (i = 0; i < (int)sizeof(input); i++)
    {
        input[i] = (char)('A' + (i % 7));
    }

    int comp_size = lzssCompressBuffer(input, (int)sizeof(input), compressed, (int)sizeof(compressed));
    assert(comp_size > 0);
    assert(comp_size < (int)sizeof(input));

    memset(expanded, 0, sizeof(expanded));
    int exp_size = lzssExpandBuffer(compressed, comp_size, expanded, (int)sizeof(expanded));
    assert(exp_size == (int)sizeof(input));
    assert(memcmp(input, expanded, sizeof(input)) == 0);
}

int main(void)
{
    test_crc32_compute();
    test_lzss_roundtrip();
    printf("test_crc_lzss: PASS\n");
    return 0;
}
