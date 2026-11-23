#include "AllocationGuard.h"

#include <cstdlib>
#include <new>

namespace yinyeng::test
{

std::size_t& allocationCount() noexcept
{
    thread_local std::size_t count = 0;
    return count;
}

AllocationScope::AllocationScope() noexcept : before_ (allocationCount()) {}

std::size_t AllocationScope::allocationsSoFar() const noexcept
{
    return allocationCount() - before_;
}

} // namespace yinyeng::test

// Global replacement operators, deliberately not inline (Clang rejects an
// inline replacement operator new/delete). This links only into the test binary.
void* operator new (std::size_t size)
{
    ++yinyeng::test::allocationCount();
    if (void* p = std::malloc (size))
        return p;
    throw std::bad_alloc();
}

void operator delete (void* p) noexcept { std::free (p); }
void operator delete (void* p, std::size_t) noexcept { std::free (p); }

void* operator new[] (std::size_t size)
{
    ++yinyeng::test::allocationCount();
    if (void* p = std::malloc (size))
        return p;
    throw std::bad_alloc();
}

void operator delete[] (void* p) noexcept { std::free (p); }
void operator delete[] (void* p, std::size_t) noexcept { std::free (p); }
