#include "buffer.h"

#include <assert.h>
#include <string.h>

void Buffer::append(const uint8_t *data, size_t len) {
    if (len == 0) {
        return;
    }
    if (storage_.size() - tail_ < len) {
        make_room(len);
    }
    memcpy(storage_.data() + tail_, data, len);
    tail_ += len;
}

void Buffer::consume(size_t n) {
    assert(n <= size());
    head_ += n;
    if (head_ == tail_) {
        head_ = tail_ = 0;  // empty again, start over at the front for free
    }
}

void Buffer::truncate(size_t n) {
    assert(n <= size());
    tail_ = head_ + n;
}

void Buffer::make_room(size_t len) {
    size_t used = size();

    // Slide the data to the front if that frees enough space and we copy
    // no more than was already consumed. The second condition keeps the
    // cost amortized: each byte gets moved at most once per time it is
    // consumed past.
    if (storage_.size() - used >= len && head_ >= used) {
        memmove(storage_.data(), storage_.data() + head_, used);
        head_ = 0;
        tail_ = used;
        return;
    }

    // Otherwise grow geometrically, like std::vector does.
    size_t cap = storage_.size() * 2;
    if (cap < used + len) {
        cap = used + len;
    }
    std::vector<uint8_t> bigger(cap);
    if (used > 0) {
        memcpy(bigger.data(), storage_.data() + head_, used);
    }
    storage_.swap(bigger);
    head_ = 0;
    tail_ = used;
}
