// The operators that the game's own copies of the C++ vendor_libraries take from its C++ library (clash.c).

#include <stdlib.h>

void *operator new(size_t size) {
    return malloc(size);
}

void operator delete(void *ptr) noexcept {
    free(ptr);
}
