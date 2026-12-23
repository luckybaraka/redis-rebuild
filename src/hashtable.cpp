#include "hashtable.h"

#include <assert.h>
#include <stdlib.h>

static const size_t kInitialSlots = 4;

static void h_init(HTab *htab, size_t n) {
    assert(n > 0 && ((n - 1) & n) == 0);  // power of two
    htab->tab = (HNode **)calloc(n, sizeof(HNode *));
    htab->mask = n - 1;
    htab->size = 0;
}

static void h_insert(HTab *htab, HNode *node) {
    size_t pos = node->hcode & htab->mask;
    node->next = htab->tab[pos];  // push onto the front of the chain
    htab->tab[pos] = node;
    htab->size++;
}

// Return the address of the pointer that points at the match: either a
// slot in the array or the previous node's next field. Deleting through it
// works the same in both cases, so the first node in a chain needs no
// special handling.
static HNode **h_lookup(HTab *htab, HNode *key, HNodeEq eq) {
    if (!htab->tab) {
        return nullptr;
    }
    HNode **from = &htab->tab[key->hcode & htab->mask];
    for (HNode *cur; (cur = *from) != nullptr; from = &cur->next) {
        if (cur->hcode == key->hcode && eq(cur, key)) {
            return from;
        }
    }
    return nullptr;
}

static HNode *h_detach(HTab *htab, HNode **from) {
    HNode *node = *from;
    *from = node->next;
    htab->size--;
    return node;
}

HNode *hm_lookup(HMap *hmap, HNode *key, HNodeEq eq) {
    HNode **from = h_lookup(&hmap->newer, key, eq);
    return from ? *from : nullptr;
}

void hm_insert(HMap *hmap, HNode *node) {
    if (!hmap->newer.tab) {
        h_init(&hmap->newer, kInitialSlots);
    }
    h_insert(&hmap->newer, node);
}

HNode *hm_delete(HMap *hmap, HNode *key, HNodeEq eq) {
    if (HNode **from = h_lookup(&hmap->newer, key, eq)) {
        return h_detach(&hmap->newer, from);
    }
    return nullptr;
}

size_t hm_size(HMap *hmap) {
    return hmap->newer.size;
}

void hm_clear(HMap *hmap) {
    free(hmap->newer.tab);
    *hmap = HMap{};
}
