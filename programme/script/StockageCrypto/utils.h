#ifndef UTILS_H
#define UTILS_H

#include <unistd.h>
#include <sys/types.h>

ssize_t lire_exact(int fd, void *buf, size_t n);
ssize_t envoyer_exact(int fd, const void *buf, size_t n);

#endif
