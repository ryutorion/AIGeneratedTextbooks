#pragma once

#include "gmem/Alignment.h"

#include <immintrin.h>

#include <atomic>
#include <cstdint>

namespace gmem {

//------------------------------------------------------------------------------
// CacheAligned<T>
//   T をキャッシュライン（64 バイト）の境界に置き、大きさもキャッシュラインの倍数にする。
//   スレッドごとのデータを配列に並べるときに、フォールスシェアリングを防ぐ。
//------------------------------------------------------------------------------

template <class T>
struct alignas(kCacheLineSize) CacheAligned
{
    T value{};
};

//------------------------------------------------------------------------------
// SpinLock
//   ロックが取れるまで、OS に眠らされずに回り続けて待つロック。
//   クリティカルセクションが非常に短い（数十ナノ秒程度）ときに、std::mutex より速い。
//   - 読んでから書く（test-and-test-and-set）：空くまでは読むだけにして、キャッシュラインの奪い合いを減らす
//   - _mm_pause：待っている間、CPU に「回っている」ことを伝え、電力と同じコアの他のスレッドへの影響を減らす
//   - 長く待つときは std::atomic::wait で OS に眠らせてもらう
//------------------------------------------------------------------------------

class SpinLock
{
public:
    void lock() noexcept
    {
        for (;;)
        {
            // まず書き込みを試す。取れれば終わり（競合がないときの速い経路）
            if (!m_locked.exchange(true, std::memory_order_acquire))
            {
                return;
            }
            // 取れなければ、空くまで読むだけで待つ。待つ間隔を倍々に広げて（指数バックオフ）、
            // 空いた瞬間に全員が一斉に書き込みに行くのを避ける
            std::uint32_t spins = 0;
            std::uint32_t backoff = 1;
            while (m_locked.load(std::memory_order_relaxed))
            {
                if (spins < kSpinsBeforeWait)
                {
                    for (std::uint32_t i = 0; i < backoff; ++i)
                    {
                        _mm_pause();
                    }
                    spins += backoff;
                    backoff = backoff < kMaxBackoff ? backoff * 2 : kMaxBackoff;
                }
                else
                {
                    m_locked.wait(true, std::memory_order_relaxed); // 長く待つなら眠る
                }
            }
        }
    }

    [[nodiscard]] bool try_lock() noexcept
    {
        return !m_locked.load(std::memory_order_relaxed) && !m_locked.exchange(true, std::memory_order_acquire);
    }

    void unlock() noexcept
    {
        m_locked.store(false, std::memory_order_release);
        m_locked.notify_one(); // 眠っているスレッドがいれば起こす
    }

private:
    static constexpr std::uint32_t kSpinsBeforeWait = 4096;
    static constexpr std::uint32_t kMaxBackoff = 64;

    std::atomic<bool> m_locked{false};
};

} // namespace gmem
