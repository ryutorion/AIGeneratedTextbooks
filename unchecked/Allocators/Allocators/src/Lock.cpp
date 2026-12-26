#include "gmem/Lock.h"

#include <Windows.h>

namespace gmem {

static_assert(sizeof(SRWLOCK) == sizeof(void*), "SRWLOCK はポインタ1つ分の大きさのはず");

void SrwLock::lock() noexcept
{
    ::AcquireSRWLockExclusive(reinterpret_cast<PSRWLOCK>(&m_lock));
}

void SrwLock::unlock() noexcept
{
    ::ReleaseSRWLockExclusive(reinterpret_cast<PSRWLOCK>(&m_lock));
}

bool SrwLock::try_lock() noexcept
{
    return ::TryAcquireSRWLockExclusive(reinterpret_cast<PSRWLOCK>(&m_lock)) != FALSE;
}

} // namespace gmem
