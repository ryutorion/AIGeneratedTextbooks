#include "gmem/StackAllocator.h"

#include <utility>

namespace gmem {

StackAllocator::StackAllocator(StackAllocator&& other) noexcept
    : m_linear(std::move(other.m_linear)), m_top(std::exchange(other.m_top, nullptr))
{
}

StackAllocator& StackAllocator::operator=(StackAllocator&& other) noexcept
{
    if (this != &other)
    {
        m_linear = std::move(other.m_linear);
        m_top = std::exchange(other.m_top, nullptr);
    }
    return *this;
}

} // namespace gmem
