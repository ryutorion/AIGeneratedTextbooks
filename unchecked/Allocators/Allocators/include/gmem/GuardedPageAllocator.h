#pragma once

#include "gmem/Alignment.h"
#include "gmem/VirtualMemory.h"

#include <cstddef>
#include <cstdint>

namespace gmem {

//------------------------------------------------------------------------------
// GuardedPageAllocator（ページヒープ）
//   確保ごとに専用のページを使い、範囲外へのアクセスと、解放した後のアクセスを、その場でクラッシュさせる
//   デバッグ用のアロケータ。Windows の「ページヒープ」と同じ考え方。
//   - ブロックを専用のページの末尾に置き、直後のページはコミットしない（ガードページ）
//     → ブロックの末尾を越えて書き込むと、その場でアクセス違反になる
//   - 解放したら、そのページのコミットを解除する
//     → 解放した後に読み書きすると、その場でアクセス違反になる（二重解放も、ヘッダを読んだ時点で止まる）
//   - 解放したページのアドレスは使い回さない（予約したアドレス空間を先頭から順に使う）
//   1回の確保で最低 3 ページ（12KB）のアドレス空間と、2 ページ分の物理メモリを使うので、とても遅く、メモリも多く使う。
//   バグを探すときに、疑わしいサブシステムのアロケータだけを差し替えて使う。
//
//   [ヘッダのページ][データのページ ... |ブロック][ガードページ]
//------------------------------------------------------------------------------

class GuardedPageAllocator
{
public:
    // reserveSize バイトのアドレス空間を予約する（大きめに予約しておく。例：数十 GB）
    explicit GuardedPageAllocator(std::size_t reserveSize) noexcept;

    GuardedPageAllocator(const GuardedPageAllocator&) = delete;
    GuardedPageAllocator& operator=(const GuardedPageAllocator&) = delete;

    // alignment はページサイズ以下。ブロックの末尾は、alignment の切り上げの分だけガードページの手前になる
    [[nodiscard]] void* Allocate(std::size_t size, std::size_t alignment = kDefaultAlignment) noexcept;
    void Deallocate(void* ptr) noexcept;

    [[nodiscard]] bool Owns(const void* ptr) const noexcept
    {
        return m_memory.Contains(ptr);
    }

    [[nodiscard]] std::size_t LiveCount() const noexcept
    {
        return m_liveCount;
    }

    // 使ったアドレス空間（使い回さないので、増え続ける）
    [[nodiscard]] std::size_t UsedAddressSpace() const noexcept
    {
        return m_next;
    }

private:
    struct Header
    {
        std::uint64_t magic;
        std::size_t size;
        std::size_t dataPages;
    };

    VirtualMemory m_memory;
    std::size_t m_pageSize = 0;
    std::size_t m_next = 0; // 次に使うアドレス（予約の先頭からのバイト数）
    std::size_t m_liveCount = 0;
};

} // namespace gmem
