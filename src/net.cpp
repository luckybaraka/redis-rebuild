#include "net.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

void die(const char *what) {
    fprintf(stderr, "[%d] %s: %s\n", errno, what, strerror(errno));
    exit(1);
}

int32_t read_full(int fd, char *buf, size_t n) {
    errno = 0;
    while (n > 0) {
        ssize_t got = read(fd, buf, n);
        if (got < 0 && errno == EINTR) {
            continue;  // interrupted by a signal before any data, try again
        }
        if (got <= 0) {
            return -1;  // error, or EOF with errno still 0
        }
        n -= (size_t)got;
        buf += got;
    }
    return 0;
}

int32_t write_all(int fd, const char *buf, size_t n) {
    while (n > 0) {
        ssize_t sent = write(fd, buf, n);
        if (sent < 0 && errno == EINTR) {
            continue;  // a partial write returns a count, not EINTR
        }
        if (sent <= 0) {
            return -1;
        }
        n -= (size_t)sent;
        buf += sent;
    }
    return 0;
}
