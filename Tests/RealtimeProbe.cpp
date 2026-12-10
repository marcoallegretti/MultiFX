#include "AllocationCounter.h"

#include <cstdlib>

void allocateWhileNonblocking() noexcept MFX_NONBLOCKING
{
    void* volatile p = std::malloc (8);
    std::free (p);
}

int main()
{
    allocateWhileNonblocking();
    return 0;
}
