#include <vector>

#include "check.h"
#include "hashtable.h"  // container_of
#include "list.h"

struct Item {
    DList link;
    int id = 0;
};

static std::vector<int> ids(DList &head) {
    std::vector<int> out;
    for (DList *n = head.next; n != &head; n = n->next) {
        out.push_back(container_of(n, Item, link)->id);
    }
    return out;
}

static void test_empty() {
    DList head;
    CHECK(dlist_empty(&head));
    CHECK(ids(head).empty());
}

static void test_insert_at_back_keeps_order() {
    DList head;
    Item a, b, c;
    a.id = 1;
    b.id = 2;
    c.id = 3;
    dlist_insert_before(&head, &a.link);
    dlist_insert_before(&head, &b.link);
    dlist_insert_before(&head, &c.link);
    CHECK(!dlist_empty(&head));
    CHECK(ids(head) == (std::vector<int>{1, 2, 3}));
}

static void test_detach_front_middle_back() {
    DList head;
    Item items[4];
    for (int i = 0; i < 4; i++) {
        items[i].id = i;
        dlist_insert_before(&head, &items[i].link);
    }
    dlist_detach(&items[1].link);  // middle
    CHECK(ids(head) == (std::vector<int>{0, 2, 3}));
    dlist_detach(&items[0].link);  // front
    dlist_detach(&items[3].link);  // back
    CHECK(ids(head) == (std::vector<int>{2}));
    dlist_detach(&items[2].link);
    CHECK(dlist_empty(&head));
}

// Detaching twice must be harmless: connections are detached on close no
// matter what state they are in.
static void test_double_detach_is_safe() {
    DList head;
    Item a, b;
    b.id = 7;
    dlist_insert_before(&head, &a.link);
    dlist_insert_before(&head, &b.link);
    dlist_detach(&a.link);
    dlist_detach(&a.link);
    CHECK(ids(head) == (std::vector<int>{7}));
}

// Moving a node to the back is detach then insert: the idle timer touch.
static void test_move_to_back() {
    DList head;
    Item items[3];
    for (int i = 0; i < 3; i++) {
        items[i].id = i;
        dlist_insert_before(&head, &items[i].link);
    }
    dlist_detach(&items[0].link);
    dlist_insert_before(&head, &items[0].link);
    CHECK(ids(head) == (std::vector<int>{1, 2, 0}));
}

int main() {
    RUN(test_empty);
    RUN(test_insert_at_back_keeps_order);
    RUN(test_detach_front_middle_back);
    RUN(test_double_detach_is_safe);
    RUN(test_move_to_back);
    return check_summary();
}
