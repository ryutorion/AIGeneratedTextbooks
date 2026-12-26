#pragma once

#include "gmem/Alignment.h"
#include "gmem/MemoryError.h"

#include <cstddef>

namespace gmem {

// OS のページサイズ（x64 Windows では 4KB）
[[nodiscard]] std::size_t GetPageSize() noexcept;

// アドレス空間を予約する単位（x64 Windows では 64KB）
[[nodiscard]] std::size_t GetAllocationGranularity() noexcept;

//------------------------------------------------------------------------------
// VirtualMemory
//   OS から予約したアドレス空間を所有する RAII クラス。
//   予約・コミット・デコミット・解放を、OS の API を直接使わずに行えるようにする。
//   ムーブはできるがコピーはできない（予約の持ち主は常に1つ）。
//------------------------------------------------------------------------------

class VirtualMemory
{
public:
    // 何も予約していない空の状態
    VirtualMemory() noexcept = default;
    ~VirtualMemory();

    VirtualMemory(VirtualMemory&& other) noexcept;
    VirtualMemory& operator=(VirtualMemory&& other) noexcept;
    VirtualMemory(const VirtualMemory&) = delete;
    VirtualMemory& operator=(const VirtualMemory&) = delete;

    // size バイトのアドレス空間を予約する。size は予約の単位（64KB）に切り上げる。
    // 予約しただけのメモリにはアクセスできない。使う前に Commit すること。
    [[nodiscard]] static MemoryResult<VirtualMemory> Reserve(std::size_t size) noexcept;

    // [offset, offset + size) をコミットして読み書きできるようにする。
    // offset と size はページサイズの倍数であること。すでにコミット済みのページを含んでもよい。
    [[nodiscard]] MemoryResult<void> Commit(std::size_t offset, std::size_t size) noexcept;

    // [offset, offset + size) のコミットを解除して物理メモリを返す。予約は残る。
    // offset と size はページサイズの倍数であること。
    void Decommit(std::size_t offset, std::size_t size) noexcept;

    // 予約ごと解放して空の状態に戻す。
    void Release() noexcept;

    [[nodiscard]] std::byte* Base() const noexcept
    {
        return m_base;
    }

    // 予約した大きさ（予約の単位に切り上げた後の値）
    [[nodiscard]] std::size_t Size() const noexcept
    {
        return m_size;
    }

    [[nodiscard]] bool IsReserved() const noexcept
    {
        return m_base != nullptr;
    }

    [[nodiscard]] bool Contains(const void* ptr) const noexcept
    {
        return IsInRange(ptr, m_base, m_size);
    }

private:
    VirtualMemory(std::byte* base, std::size_t size) noexcept : m_base(base), m_size(size) {}

    // [offset, offset + size) がページ境界にそろっていて、予約の範囲内なら true
    [[nodiscard]] bool IsValidPageRange(std::size_t offset, std::size_t size) const noexcept;

    std::byte* m_base = nullptr;
    std::size_t m_size = 0;
};

} // namespace gmem
