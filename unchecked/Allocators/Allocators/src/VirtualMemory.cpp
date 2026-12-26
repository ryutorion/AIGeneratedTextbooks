#include "gmem/VirtualMemory.h"

#include <Windows.h>

#include <limits>
#include <utility>

namespace gmem {
namespace {

// GetSystemInfo の結果は変わらないので、最初の1回だけ取得する
const SYSTEM_INFO& SystemInfo() noexcept
{
    static const SYSTEM_INFO info = [] {
        SYSTEM_INFO result{};
        ::GetSystemInfo(&result);
        return result;
    }();
    return info;
}

// VirtualAlloc の失敗理由を MemoryError に変換する
MemoryError ToMemoryError(DWORD lastError, MemoryError outOfMemory) noexcept
{
    switch (lastError)
    {
    case ERROR_NOT_ENOUGH_MEMORY:
    case ERROR_OUTOFMEMORY:
    case ERROR_COMMITMENT_LIMIT:
        return outOfMemory;
    case ERROR_INVALID_PARAMETER:
        return MemoryError::InvalidArgument;
    default:
        return MemoryError::SystemCallFailed;
    }
}

} // namespace

std::size_t GetPageSize() noexcept
{
    return SystemInfo().dwPageSize;
}

std::size_t GetAllocationGranularity() noexcept
{
    return SystemInfo().dwAllocationGranularity;
}

VirtualMemory::~VirtualMemory()
{
    Release();
}

VirtualMemory::VirtualMemory(VirtualMemory&& other) noexcept
    : m_base(std::exchange(other.m_base, nullptr)), m_size(std::exchange(other.m_size, 0))
{
}

VirtualMemory& VirtualMemory::operator=(VirtualMemory&& other) noexcept
{
    if (this != &other)
    {
        Release();
        m_base = std::exchange(other.m_base, nullptr);
        m_size = std::exchange(other.m_size, 0);
    }
    return *this;
}

MemoryResult<VirtualMemory> VirtualMemory::Reserve(std::size_t size) noexcept
{
    if (size == 0)
    {
        return std::unexpected(MemoryError::InvalidArgument);
    }

    const std::size_t granularity = GetAllocationGranularity();
    if (size > std::numeric_limits<std::size_t>::max() - granularity)
    {
        return std::unexpected(MemoryError::OutOfAddressSpace); // 切り上げるとあふれる
    }
    const std::size_t reserveSize = AlignUp(size, granularity);

    void* base = ::VirtualAlloc(nullptr, reserveSize, MEM_RESERVE, PAGE_NOACCESS);
    if (base == nullptr)
    {
        return std::unexpected(ToMemoryError(::GetLastError(), MemoryError::OutOfAddressSpace));
    }
    return VirtualMemory(static_cast<std::byte*>(base), reserveSize);
}

bool VirtualMemory::IsValidPageRange(std::size_t offset, std::size_t size) const noexcept
{
    const std::size_t pageSize = GetPageSize();
    return IsReserved() && IsAligned(offset, pageSize) && IsAligned(size, pageSize) && offset <= m_size &&
           size <= m_size - offset;
}

MemoryResult<void> VirtualMemory::Commit(std::size_t offset, std::size_t size) noexcept
{
    if (!IsValidPageRange(offset, size))
    {
        return std::unexpected(MemoryError::InvalidArgument);
    }
    if (size == 0)
    {
        return {};
    }

    if (::VirtualAlloc(m_base + offset, size, MEM_COMMIT, PAGE_READWRITE) == nullptr)
    {
        return std::unexpected(ToMemoryError(::GetLastError(), MemoryError::OutOfMemory));
    }
    return {};
}

void VirtualMemory::Decommit(std::size_t offset, std::size_t size) noexcept
{
    if (!IsValidPageRange(offset, size))
    {
        GMEM_ASSERT(false, "Decommit の範囲が不正です");
        return;
    }
    if (size == 0)
    {
        return;
    }

    // MEM_DECOMMIT はコミットしていないページを含んでいても成功する
    [[maybe_unused]] const BOOL result = ::VirtualFree(m_base + offset, size, MEM_DECOMMIT);
    GMEM_ASSERT(result != FALSE, "VirtualFree(MEM_DECOMMIT) に失敗しました");
}

void VirtualMemory::Release() noexcept
{
    if (m_base == nullptr)
    {
        return;
    }

    // MEM_RELEASE ではサイズに 0 を渡す決まり
    [[maybe_unused]] const BOOL result = ::VirtualFree(m_base, 0, MEM_RELEASE);
    GMEM_ASSERT(result != FALSE, "VirtualFree(MEM_RELEASE) に失敗しました");
    m_base = nullptr;
    m_size = 0;
}

} // namespace gmem
