#include "AllocationCounter.h"

#include <cerrno>
#include <cstdlib>
#include <new>

#if defined (__GLIBC__) && ! defined (MFX_RTSAN)
 #define MFX_COUNT_MALLOC 1
extern "C"
{
void* __libc_malloc (std::size_t);
void* __libc_calloc (std::size_t, std::size_t);
void* __libc_realloc (void*, std::size_t);
void* __libc_memalign (std::size_t, std::size_t);
}
#endif

namespace mfxtest
{

namespace
{
thread_local bool counting = false;
thread_local long allocations = 0;

void note()
{
    if (counting) ++allocations;
}

void* raw (std::size_t size)
{
#if defined (MFX_COUNT_MALLOC)
    return __libc_malloc (size);
#else
    return std::malloc (size);
#endif
}

void* allocate (std::size_t size)
{
    note();
    return raw (size == 0 ? 1 : size);
}

void* allocateAligned (std::size_t size, std::align_val_t alignment)
{
    note();
    const auto a = (std::size_t) alignment;
    const auto rounded = ((size == 0 ? 1 : size) + a - 1) / a * a;
#if defined (_MSC_VER)
    return _aligned_malloc (rounded, a);
#elif defined (MFX_COUNT_MALLOC)
    return __libc_memalign (a, rounded);
#else
    return std::aligned_alloc (a, rounded);
#endif
}

void releaseAligned (void* p)
{
#if defined (_MSC_VER)
    _aligned_free (p);
#else
    std::free (p);
#endif
}
}

AllocationScope::AllocationScope() { counting = true; allocations = 0; }
AllocationScope::~AllocationScope() { counting = false; }
long AllocationScope::count() const { return allocations; }

}

#if defined (MFX_COUNT_MALLOC)
extern "C"
{
void* malloc (std::size_t size) { mfxtest::note(); return __libc_malloc (size); }
void* calloc (std::size_t n, std::size_t size) { mfxtest::note(); return __libc_calloc (n, size); }
void* realloc (void* p, std::size_t size) { mfxtest::note(); return __libc_realloc (p, size); }
void* memalign (std::size_t alignment, std::size_t size) { mfxtest::note(); return __libc_memalign (alignment, size); }
void* aligned_alloc (std::size_t alignment, std::size_t size) { mfxtest::note(); return __libc_memalign (alignment, size); }

int posix_memalign (void** out, std::size_t alignment, std::size_t size)
{
    mfxtest::note();
    *out = __libc_memalign (alignment, size);
    return *out != nullptr ? 0 : ENOMEM;
}
}
#endif

void* operator new (std::size_t size)
{
    if (void* p = mfxtest::allocate (size)) return p;
    throw std::bad_alloc();
}

void* operator new[] (std::size_t size)
{
    if (void* p = mfxtest::allocate (size)) return p;
    throw std::bad_alloc();
}

void* operator new (std::size_t size, const std::nothrow_t&) noexcept { return mfxtest::allocate (size); }
void* operator new[] (std::size_t size, const std::nothrow_t&) noexcept { return mfxtest::allocate (size); }

void* operator new (std::size_t size, std::align_val_t a)
{
    if (void* p = mfxtest::allocateAligned (size, a)) return p;
    throw std::bad_alloc();
}

void* operator new[] (std::size_t size, std::align_val_t a)
{
    if (void* p = mfxtest::allocateAligned (size, a)) return p;
    throw std::bad_alloc();
}

void* operator new (std::size_t size, std::align_val_t a, const std::nothrow_t&) noexcept { return mfxtest::allocateAligned (size, a); }
void* operator new[] (std::size_t size, std::align_val_t a, const std::nothrow_t&) noexcept { return mfxtest::allocateAligned (size, a); }

void operator delete (void* p) noexcept { std::free (p); }
void operator delete[] (void* p) noexcept { std::free (p); }
void operator delete (void* p, std::size_t) noexcept { std::free (p); }
void operator delete[] (void* p, std::size_t) noexcept { std::free (p); }
void operator delete (void* p, const std::nothrow_t&) noexcept { std::free (p); }
void operator delete[] (void* p, const std::nothrow_t&) noexcept { std::free (p); }
void operator delete (void* p, std::align_val_t) noexcept { mfxtest::releaseAligned (p); }
void operator delete[] (void* p, std::align_val_t) noexcept { mfxtest::releaseAligned (p); }
void operator delete (void* p, std::size_t, std::align_val_t) noexcept { mfxtest::releaseAligned (p); }
void operator delete[] (void* p, std::size_t, std::align_val_t) noexcept { mfxtest::releaseAligned (p); }
void operator delete (void* p, std::align_val_t, const std::nothrow_t&) noexcept { mfxtest::releaseAligned (p); }
void operator delete[] (void* p, std::align_val_t, const std::nothrow_t&) noexcept { mfxtest::releaseAligned (p); }
