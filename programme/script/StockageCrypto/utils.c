#include "utils.h"

ssize_t lire_exact(int fd, void *buf, size_t n)
{
    size_t lu = 0;
    while (lu < n) {
        ssize_t r = read(fd, (char *)buf + lu, n - lu);
        if (r < 0)  return -1;
        if (r == 0) return (ssize_t)lu;
        lu += (size_t)r;
    }
    return (ssize_t)lu;
}

ssize_t envoyer_exact(int fd, const void *buf, size_t n)
{
    size_t envoye = 0;
    while (envoye < n) {
        ssize_t s = write(fd, (const char *)buf + envoye, n - envoye);
        if (s <= 0) return -1;
        envoye += (size_t)s;
    }
    return (ssize_t)envoye;
}
