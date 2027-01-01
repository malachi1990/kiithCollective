#include <assert.h>
#include <math.h>
#include <stdio.h>

#include "Hash.h"
#include "LinkedList.h"
#include "Vector.h"

typedef struct
{
    Node link;
    int value;
} TestItem;

static void test_linked_list(void)
{
    LinkedList list;
    TestItem a = { .value = 1 };
    TestItem b = { .value = 2 };
    TestItem c = { .value = 3 };

    listInit(&list);
    assert(list.num == 0);
    assert(list.head == NULL);
    assert(list.tail == NULL);

    listAddNode(&list, &a.link, &a);
    listAddNode(&list, &b.link, &b);
    listAddNodeBeginning(&list, &c.link, &c);

    assert(list.num == 3);
    assert(listGetStructOfNode(list.head) == &c);
    assert(listGetStructOfNode(list.tail) == &b);

    listMoveNodeToHead(&b.link);
    assert(listGetStructOfNode(list.head) == &b);
    assert(listGetStructOfNode(list.tail) == &a);

    listRemoveNode(&c.link);
    assert(list.num == 2);
    assert(listGetStructOfNode(list.head) == &b);
    assert(listGetStructOfNode(list.tail) == &a);

    listRemoveAll(&list);
    assert(list.num == 0);
    assert(list.head == NULL);
    assert(list.tail == NULL);
}

static void test_hash_table(void)
{
    hashtable *table = hashNewTable(8);
    int v1 = 101, v2 = 202, v3 = 303;

    assert(table != NULL);

    hashInsert(table, 10, &v1);
    hashInsert(table, 18, &v2); /* collides with 10 mod 8 */
    hashInsert(table, 26, &v3);

    assert(hashLookup(table, 10) == &v1);
    assert(hashLookup(table, 18) == &v2);
    assert(hashLookup(table, 26) == &v3);
    assert(hashLookup(table, 99) == NULL);

    hashRemove(table, 18);
    assert(hashLookup(table, 18) == NULL);
    assert(hashLookup(table, 10) == &v1);
    assert(hashLookup(table, 26) == &v3);

    hashDeleteTable(table);
}

static void test_vector_math(void)
{
    vector a = { 3.0f, 4.0f, 0.0f };
    vector b = { 0.0f, 1.0f, 0.0f };
    vector out;

    vecAdd(out, a, b);
    assert(fabsf(out.x - 3.0f) < 1e-5f);
    assert(fabsf(out.y - 5.0f) < 1e-5f);
    assert(fabsf(out.z - 0.0f) < 1e-5f);

    vecNormalize(&a);
    assert(fabsf(a.x - 0.6f) < 1e-5f);
    assert(fabsf(a.y - 0.8f) < 1e-5f);
    assert(fabsf(vecDotProduct(a, b) - 0.8f) < 1e-5f);

    vector x = { 1.0f, 0.0f, 0.0f };
    vector y = { 0.0f, 1.0f, 0.0f };
    vecCrossProduct(out, x, y);
    assert(fabsf(out.x) < 1e-5f);
    assert(fabsf(out.y) < 1e-5f);
    assert(fabsf(out.z - 1.0f) < 1e-5f);
}

int main(void)
{
    test_linked_list();
    test_hash_table();
    test_vector_math();
    printf("test_data_structures: PASS\n");
    return 0;
}
