#pragma once

#include "gmem/SpinLock.h"

#include <mutex>

namespace gmem {

//------------------------------------------------------------------------------
// ThreadSafeAllocator に渡すロックの方針（ポリシー）。
// どれも lock() / unlock() を持つ（std::lock_guard で使える）。
//------------------------------------------------------------------------------

// 何もしないロック。1つのスレッドからしか使わないと分かっているとき、または比較用
struct NullLock
{
    void lock() noexcept {}
    void unlock() noexcept {}
};

// 標準のミューテックス
using MutexLock = std::mutex;

// Windows の SRW ロック。<Windows.h> をヘッダに持ち込まないように、操作は .cpp で行う
class SrwLock
{
public:
    SrwLock() noexcept = default;
    SrwLock(const SrwLock&) = delete;
    SrwLock& operator=(const SrwLock&) = delete;

    void lock() noexcept;
    void unlock() noexcept;
    [[nodiscard]] bool try_lock() noexcept;

private:
    void* m_lock = nullptr; // SRWLOCK はポインタ1つ分の大きさで、0 で初期化すればよい（SRWLOCK_INIT）
};

// 第17章のスピンロック
using SpinLockPolicy = SpinLock;

} // namespace gmem
