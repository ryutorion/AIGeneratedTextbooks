#pragma once

#include "gmem/Allocator.h"
#include "gmem/Lock.h"

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <new>
#include <utility>

namespace gmem {

//------------------------------------------------------------------------------
// ThreadSafeAllocator<A, Lock>
//   どんなアロケータでも、ロックで包んで複数のスレッドから使えるようにする（ポリシーベース設計）。
//   ロックの種類はテンプレート引数で選ぶ：NullLock / MutexLock / SrwLock / SpinLockPolicy
//------------------------------------------------------------------------------

template <Allocator A, class Lock = SrwLock>
class ThreadSafeAllocator
{
public:
    // 包むアロケータを、引数をそのまま渡してこの中で作る（ムーブできないアロケータも包める）
    template <class... Args>
    explicit ThreadSafeAllocator(Args&&... args) : m_allocator(std::forward<Args>(args)...)
    {
    }

    ThreadSafeAllocator(const ThreadSafeAllocator&) = delete;
    ThreadSafeAllocator& operator=(const ThreadSafeAllocator&) = delete;

    [[nodiscard]] void* Allocate(std::size_t size, std::size_t alignment = kDefaultAlignment) noexcept
    {
        std::lock_guard guard(m_lock);
        return m_allocator.Allocate(size, alignment);
    }

    void Deallocate(void* ptr) noexcept
    {
        if (ptr == nullptr)
        {
            return; // ロックを取る必要もない
        }
        std::lock_guard guard(m_lock);
        m_allocator.Deallocate(ptr);
    }

    [[nodiscard]] bool Owns(const void* ptr) const noexcept
        requires OwningAllocator<A>
    {
        std::lock_guard guard(m_lock);
        return m_allocator.Owns(ptr);
    }

    void Reset() noexcept
        requires ResettableAllocator<A>
    {
        std::lock_guard guard(m_lock);
        m_allocator.Reset();
    }

    // ロックを取ったまま、中のアロケータに対して function を実行する（統計の取得など）
    template <class Function>
    decltype(auto) WithLock(Function&& function)
    {
        std::lock_guard guard(m_lock);
        return std::forward<Function>(function)(m_allocator);
    }

    // ロックを取らずに中のアロケータに触る。他のスレッドが使っていないと分かっているときだけ使う
    [[nodiscard]] A& UnsafeGet() noexcept
    {
        return m_allocator;
    }

private:
    A m_allocator;
    // ロックは、アロケータの状態と別のキャッシュラインに置く。
    // 待っているスレッドがロックを読み続けても、ロックを持っているスレッドの作業を邪魔しない
    alignas(kCacheLineSize) mutable Lock m_lock;
};

//------------------------------------------------------------------------------
// ShardedAllocator<A, Lock, N>
//   アロケータを N 個に分け（シャード）、スレッドごとに違うシャードから確保する。
//   ロックが N 個に分かれるので、競合が減る（ロックの粒度を細かくする）。
//   解放は、ポインタを持っているシャードを Owns で探してから行う（別のスレッドが確保したものも解放できる）。
//   Owns はロックを取らずに呼ぶので、A::Owns は「作った後に変わらないデータ」（管理するアドレスの範囲など）
//   だけを読むこと。TlsfAllocator や FreeListAllocator はこの条件を満たす。
//------------------------------------------------------------------------------

template <OwningAllocator A, class Lock, std::size_t N>
class ShardedAllocator
{
public:
    // シャード i を作るために、factory(i) で中のアロケータを作る
    template <class Factory>
    explicit ShardedAllocator(Factory&& factory)
    {
        for (std::size_t i = 0; i < N; ++i)
        {
            m_shards[i].Emplace(factory(i));
        }
    }

    ShardedAllocator(const ShardedAllocator&) = delete;
    ShardedAllocator& operator=(const ShardedAllocator&) = delete;

    [[nodiscard]] void* Allocate(std::size_t size, std::size_t alignment = kDefaultAlignment) noexcept
    {
        // 自分のシャードが尽きていたら、他のシャードからも試す
        const std::size_t home = ThreadShardIndex();
        for (std::size_t i = 0; i < N; ++i)
        {
            Shard& shard = m_shards[(home + i) % N];
            std::lock_guard guard(shard.lock);
            if (void* ptr = shard.Get().Allocate(size, alignment))
            {
                return ptr;
            }
        }
        return nullptr;
    }

    void Deallocate(void* ptr) noexcept
    {
        if (ptr == nullptr)
        {
            return;
        }
        // 持ち主のシャードを、ロックを取らずにアドレスの範囲で探し、そのシャードのロックだけを取る。
        // 自分のシャードから探す：ほとんどの解放は、確保したスレッド自身が行うので、
        // 他のシャード（他のスレッドが書き込んでいるキャッシュライン）を読まずに済む
        const std::size_t home = ThreadShardIndex();
        for (std::size_t i = 0; i < N; ++i)
        {
            Shard& shard = m_shards[(home + i) % N];
            if (shard.Get().Owns(ptr))
            {
                std::lock_guard guard(shard.lock);
                shard.Get().Deallocate(ptr);
                return;
            }
        }
        GMEM_ASSERT(false, "どのシャードのメモリでもありません");
    }

    [[nodiscard]] bool Owns(const void* ptr) const noexcept
    {
        for (const Shard& shard : m_shards)
        {
            if (shard.Get().Owns(ptr))
            {
                return true;
            }
        }
        return false;
    }

    [[nodiscard]] A& UnsafeShard(std::size_t index) noexcept
    {
        return m_shards[index].Get();
    }

private:
    // シャードごとに、ロックとアロケータを1つのキャッシュラインの境界から置く
    struct alignas(kCacheLineSize) Shard
    {
        template <class T>
        void Emplace(T&& allocator)
        {
            ::new (static_cast<void*>(storage)) A(std::forward<T>(allocator));
            constructed = true;
        }

        ~Shard()
        {
            if (constructed)
            {
                Get().~A();
            }
        }

        A& Get() noexcept
        {
            return *std::launder(reinterpret_cast<A*>(storage));
        }

        const A& Get() const noexcept
        {
            return *std::launder(reinterpret_cast<const A*>(storage));
        }

        mutable Lock lock;
        alignas(A) std::byte storage[sizeof(A)];
        bool constructed = false;
    };

    // スレッドごとに、最初に呼ばれた順に番号を振る
    static std::size_t ThreadShardIndex() noexcept
    {
        static std::atomic<std::size_t> s_next{0};
        thread_local const std::size_t t_index = s_next.fetch_add(1, std::memory_order_relaxed);
        return t_index % N;
    }

    std::array<Shard, N> m_shards;
};

} // namespace gmem
