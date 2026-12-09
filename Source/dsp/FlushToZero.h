#pragma once

#include <cstdint>

#if defined (_MSC_VER) && ! defined (__clang__) && defined (_M_ARM64)
 #include <intrin.h>
 #define MFX_FTZ_MSVC_ARM64 1
#elif defined (__aarch64__)
 #define MFX_FTZ_AARCH64 1
#elif defined (__x86_64__) || defined (_M_X64) || defined (__SSE__) || (defined (_M_IX86_FP) && _M_IX86_FP >= 1)
 #include <immintrin.h>
 #define MFX_FTZ_SSE 1
#else
 #error "MultiFX needs a flush-to-zero control for this architecture"
#endif

namespace mfx
{

class ScopedFlushToZero
{
public:
#if MFX_FTZ_SSE
    static constexpr unsigned int flushToZero = 0x8000u;
    static constexpr unsigned int denormalsAreZero = 0x0040u;

    ScopedFlushToZero() : saved (_mm_getcsr()) { _mm_setcsr (saved | flushToZero | denormalsAreZero); }
    ~ScopedFlushToZero() { _mm_setcsr (saved); }
#else
    static constexpr std::uint64_t flushToZero = 1ull << 24;

    ScopedFlushToZero() : saved (read()) { write (saved | flushToZero); }
    ~ScopedFlushToZero() { write (saved); }
#endif

    ScopedFlushToZero (const ScopedFlushToZero&) = delete;
    ScopedFlushToZero& operator= (const ScopedFlushToZero&) = delete;

private:
#if MFX_FTZ_SSE
    unsigned int saved;
#else
    static std::uint64_t read()
    {
 #if MFX_FTZ_MSVC_ARM64
        return (std::uint64_t) _ReadStatusReg (ARM64_FPCR);
 #elif MFX_FTZ_AARCH64
        std::uint64_t fpcr;
        asm volatile ("mrs %0, fpcr" : "=r" (fpcr) : : "memory");
        return fpcr;
 #endif
    }

    static void write (std::uint64_t fpcr)
    {
 #if MFX_FTZ_MSVC_ARM64
        _WriteStatusReg (ARM64_FPCR, (__int64) fpcr);
 #elif MFX_FTZ_AARCH64
        asm volatile ("msr fpcr, %0" : : "r" (fpcr) : "memory");
 #endif
    }

    std::uint64_t saved;
#endif
};

}
