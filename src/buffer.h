#pragma once

#include <stddef.h>
#include <stdint.h>

#include <vector>

// Byte queue: append at the back, consume from the front.
//
//   storage_: [ consumed | live data | free ]
//               0      head_      tail_    size()
//
// Consuming only moves head_, so draining many small requests is linear.
// When the back runs out of room, the live data is either slid to the
// front or moved to a bigger allocation.
class Buffer {
public:
    void append(const uint8_t *data, size_t len);
    void consume(size_t n);
    // Drop bytes from the back so that n remain. Used to undo a partly
    // written reply.
    void truncate(size_t n);

    const uint8_t *data() const { return storage_.data() + head_; }
    uint8_t *data() { return storage_.data() + head_; }
    size_t size() const { return tail_ - head_; }
    bool empty() const { return head_ == tail_; }

private:
    void make_room(size_t len);

    std::vector<uint8_t> storage_;
    size_t head_ = 0;
    size_t tail_ = 0;
};
