#pragma once

#if defined (MFX_RTSAN)
 #if ! __has_feature (realtime_sanitizer)
  #error MFX_RTSAN needs -fsanitize=realtime
 #endif
 #define MFX_NONBLOCKING [[clang::nonblocking]]
#else
 #define MFX_NONBLOCKING
#endif

namespace mfxtest
{

class AllocationScope
{
public:
    AllocationScope();
    ~AllocationScope();
    AllocationScope (const AllocationScope&) = delete;
    AllocationScope& operator= (const AllocationScope&) = delete;
    long count() const;
};

}
