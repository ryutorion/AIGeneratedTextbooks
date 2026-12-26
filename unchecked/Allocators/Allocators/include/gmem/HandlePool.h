#pragma once

#include "gmem/Alignment.h"
#include "gmem/DebugFill.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <new>
#include <utility>

namespace gmem {

//------------------------------------------------------------------------------
// PoolHandle
//   HandlePool のオブジェクトを指すハンドル。ポインタの代わりに使う。
//   index：スロットの番号、generation：そのスロットが何代目のオブジェクトか。
//   generation が 0 のハンドルは「何も指さない」ハンドル（既定値）。
//------------------------------------------------------------------------------

struct PoolHandle
{
    std::uint32_t index = 0;
    std::uint32_t generation = 0;

    [[nodiscard]] constexpr bool IsNull() const noexcept
    {
        return generation == 0;
    }

    friend constexpr bool operator==(const PoolHandle&, const PoolHandle&) noexcept = default;
};

static_assert(sizeof(PoolHandle) == 8);

//------------------------------------------------------------------------------
// HandlePool<T>
//   T を固定長のスロットに置き、世代付きのハンドルで参照するプール。
//   - 壊したオブジェクトのハンドルで Get すると nullptr が返る（ぶら下がりポインタを防ぐ）
//   - 空きスロットは、ポインタではなく 32 ビットのインデックスでつなぐ
//   オブジェクトの持ち主はプール。プールを壊すと、生きているオブジェクトもすべて壊す。
//   スレッドセーフではない。
//------------------------------------------------------------------------------

template <class T>
class HandlePool
{
    struct Slot
    {
        alignas(T) std::byte storage[sizeof(T)];
        std::uint32_t generation; // 1 から始まり、オブジェクトを壊すたびに増える
        std::uint32_t nextFree;   // 空きなら次の空きスロットの番号、使用中なら kAlive
    };

public:
    // 1 スロットの大きさ。容量の見積もりに使う
    static constexpr std::size_t kSlotSize = sizeof(Slot);

    HandlePool(void* buffer, std::size_t bufferSize) noexcept
    {
        GMEM_ASSERT(buffer != nullptr || bufferSize == 0, "バッファが nullptr です");
        auto* begin = static_cast<std::byte*>(buffer);
        auto* aligned = AlignUp(begin, alignof(Slot));
        const auto padding = static_cast<std::size_t>(aligned - begin);
        const std::size_t usable = bufferSize > padding ? bufferSize - padding : 0;
        const std::size_t count = usable / sizeof(Slot);

        m_slots = reinterpret_cast<Slot*>(aligned); // スロットのオブジェクトは使うときに作る
        m_capacity = static_cast<std::uint32_t>(count < kMaxSlots ? count : kMaxSlots);
    }

    ~HandlePool()
    {
        Clear();
    }

    HandlePool(const HandlePool&) = delete;
    HandlePool& operator=(const HandlePool&) = delete;

    // T を作り、そのハンドルを返す。空きがなければ null のハンドル
    template <class... Args>
    [[nodiscard]] PoolHandle Create(Args&&... args)
    {
        std::uint32_t index = 0;
        if (m_freeHead != kEnd)
        {
            index = m_freeHead; // 1. 空きスロットのリストから取り出す
            m_freeHead = m_slots[index].nextFree;
        }
        else if (m_untouched < m_capacity)
        {
            index = m_untouched++; // 2. まだ使っていないスロットを使う
            std::construct_at(&m_slots[index]);
            m_slots[index].generation = 1;
        }
        else
        {
            return {}; // 空きがない
        }

        Slot& slot = m_slots[index];
        slot.nextFree = kAlive;
        std::construct_at(reinterpret_cast<T*>(slot.storage), std::forward<Args>(args)...);
        ++m_size;
        return {index, slot.generation};
    }

    // ハンドルが指すオブジェクトを壊す。すでに壊れていれば false
    bool Destroy(PoolHandle handle) noexcept
    {
        T* object = Get(handle);
        if (object == nullptr)
        {
            return false;
        }
        std::destroy_at(object);

        Slot& slot = m_slots[handle.index];
        DebugFill(slot.storage, sizeof(slot.storage), kFreedFill);
        // 世代を進めて、古いハンドルを無効にする。0 は null のハンドル用なので飛ばす
        if (++slot.generation == 0)
        {
            slot.generation = 1;
        }
        slot.nextFree = m_freeHead;
        m_freeHead = handle.index;
        --m_size;
        return true;
    }

    // ハンドルが指すオブジェクト。壊れている、または null のハンドルなら nullptr
    [[nodiscard]] T* Get(PoolHandle handle) noexcept
    {
        if (handle.index >= m_untouched)
        {
            return nullptr;
        }
        Slot& slot = m_slots[handle.index];
        if (slot.generation != handle.generation || slot.nextFree != kAlive)
        {
            return nullptr;
        }
        // storage のバイト列から作ったポインタで、construct_at で作ったオブジェクトに触るので launder する
        return std::launder(reinterpret_cast<T*>(slot.storage));
    }

    [[nodiscard]] const T* Get(PoolHandle handle) const noexcept
    {
        return const_cast<HandlePool*>(this)->Get(handle);
    }

    [[nodiscard]] bool IsValid(PoolHandle handle) const noexcept
    {
        return Get(handle) != nullptr;
    }

    // 生きているすべてのオブジェクトについて function(handle, object) を呼ぶ
    template <class Function>
    void ForEach(Function&& function)
    {
        for (std::uint32_t index = 0; index < m_untouched; ++index)
        {
            Slot& slot = m_slots[index];
            if (slot.nextFree == kAlive)
            {
                function(PoolHandle{index, slot.generation}, *std::launder(reinterpret_cast<T*>(slot.storage)));
            }
        }
    }

    // 生きているすべてのオブジェクトを壊す。古いハンドルはすべて無効になる
    void Clear() noexcept
    {
        for (std::uint32_t index = 0; index < m_untouched; ++index)
        {
            if (m_slots[index].nextFree == kAlive)
            {
                Destroy(PoolHandle{index, m_slots[index].generation});
            }
        }
    }

    [[nodiscard]] std::uint32_t Size() const noexcept
    {
        return m_size;
    }

    [[nodiscard]] std::uint32_t Capacity() const noexcept
    {
        return m_capacity;
    }

private:
    static constexpr std::uint32_t kEnd = 0xFFFF'FFFF;   // 空きスロットのリストの終わり
    static constexpr std::uint32_t kAlive = 0xFFFF'FFFE; // 使用中のスロットの印
    static constexpr std::size_t kMaxSlots = kAlive;     // 番号に使えるのは kAlive 未満

    Slot* m_slots = nullptr;
    std::uint32_t m_capacity = 0;
    std::uint32_t m_untouched = 0; // まだ一度も使っていないスロットの先頭
    std::uint32_t m_freeHead = kEnd;
    std::uint32_t m_size = 0;
};

} // namespace gmem
