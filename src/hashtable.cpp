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

// Start a resize: the current table becomes older, and a table twice its
// size becomes newer. calloc of a large array gets lazily zeroed pages
// from the OS, so this does not touch every slot up front.
static void hm_trigger_rehashing(HMap *hmap) {
    hmap->older = hmap->newer;
    h_init(&hmap->newer, (hmap->newer.mask + 1) * 2);
    hmap->migrate_pos = 0;
}

// Move a bounded number of nodes from older to newer. Empty slots count
// toward the budget too, so a sparse older table cannot make one call
// scan a long run of empty slots.
static void hm_help_rehashing(HMap *hmap) {
    size_t nwork = 0;
    while (nwork < kRehashingWork && hmap->older.size > 0) {
        HNode **from = &hmap->older.tab[hmap->migrate_pos];
        if (*from) {
            h_insert(&hmap->newer, h_detach(&hmap->older, from));
        } else {
            hmap->migrate_pos++;
        }
        nwork++;
    }
    if (hmap->older.size == 0 && hmap->older.tab) {
        free(hmap->older.tab);
        hmap->older = HTab{};
    }
}

HNode *hm_lookup(HMap *hmap, HNode *key, HNodeEq eq) {
    hm_help_rehashing(hmap);
    HNode **from = h_lookup(&hmap->newer, key, eq);
    if (!from) {
        from = h_lookup(&hmap->older, key, eq);
    }
    return from ? *from : nullptr;
}

void hm_insert(HMap *hmap, HNode *node) {
    if (!hmap->newer.tab) {
        h_init(&hmap->newer, kInitialSlots);
    }
    h_insert(&hmap->newer, node);

    // Only one resize at a time.
    if (!hmap->older.tab) {
        size_t threshold = (hmap->newer.mask + 1) * kMaxLoadFactor;
        if (hmap->newer.size >= threshold) {
            hm_trigger_rehashing(hmap);
        }
    }
    hm_help_rehashing(hmap);
}

HNode *hm_delete(HMap *hmap, HNode *key, HNodeEq eq) {
    hm_help_rehashing(hmap);
    if (HNode **from = h_lookup(&hmap->newer, key, eq)) {
        return h_detach(&hmap->newer, from);
    }
    if (HNode **from = h_lookup(&hmap->older, key, eq)) {
        return h_detach(&hmap->older, from);
    }
    return nullptr;
}

size_t hm_size(HMap *hmap) {
    return hmap->newer.size + hmap->older.size;
}

static bool h_foreach(HTab *htab, bool (*f)(HNode *, void *), void *arg) {
    for (size_t i = 0; htab->tab && i <= htab->mask; i++) {
        HNode *node = htab->tab[i];
        while (node) {
            HNode *next = node->next;  // read first, f may free node
            if (!f(node, arg)) {
                return false;
            }
            node = next;
        }
    }
    return true;
}

void hm_foreach(HMap *hmap, bool (*f)(HNode *, void *), void *arg) {
    if (h_foreach(&hmap->newer, f, arg)) {
        h_foreach(&hmap->older, f, arg);
    }
}

void hm_clear(HMap *hmap) {
    free(hmap->newer.tab);
    free(hmap->older.tab);
    *hmap = HMap{};
}

uint64_t str_hash(const uint8_t *data, size_t len) {
    uint64_t h = 0xcbf29ce484222325ull;  // FNV offset basis
    for (size_t i = 0; i < len; i++) {
        h ^= data[i];
        h *= 0x100000001b3ull;  // FNV prime
    }
    return h;
}
