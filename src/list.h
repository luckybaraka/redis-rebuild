#pragma once

// Intrusive circular doubly linked list. The list itself is a dummy node
// that points to itself when empty, so inserting and unlinking never need
// a special case for the head, the tail or an empty list.
struct DList {
    DList *prev = this;
    DList *next = this;
};

inline void dlist_init(DList *node) {
    node->prev = node->next = node;
}

inline bool dlist_empty(const DList *head) {
    return head->next == head;
}

// Unlink node from whatever list it is in. Safe to call on a node that is
// already detached (it points to itself).
inline void dlist_detach(DList *node) {
    DList *prev = node->prev;
    DList *next = node->next;
    prev->next = next;
    next->prev = prev;
    dlist_init(node);
}

// Insert node just before target. With target = the list head, that is
// the back of the list.
inline void dlist_insert_before(DList *target, DList *node) {
    DList *prev = target->prev;
    prev->next = node;
    node->prev = prev;
    node->next = target;
    target->prev = node;
}
