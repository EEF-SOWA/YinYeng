#pragma once

#include <cstddef>

namespace yinyeng::test
{

// Counts operator new calls made by the calling thread, so a test can prove a
// "no allocation" claim. Per-thread so other threads (JUCE timer thread) cannot
// skew a measured window.
std::size_t& allocationCount() noexcept;

class AllocationScope
{
public:
    AllocationScope() noexcept;

    [[nodiscard]] std::size_t allocationsSoFar() const noexcept;

private:
    std::size_t before_;
};

} // namespace yinyeng::test
