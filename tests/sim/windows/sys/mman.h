// compat.cpp: VirtualAlloc.
#pragma once
#include <cstddef>
#define PROT_READ 1
#define PROT_WRITE 2
#define MAP_PRIVATE 2
#define MAP_ANONYMOUS 0x20
#define MAP_NORESERVE 0x4000
#define MAP_FAILED ((void*)-1)
void* mmap(void* at, size_t len, int prot, int flags, int fd, long long off);
int munmap(void* p, size_t len);
