#pragma once

#include "gmem/FreeListAllocator.h"

#include <array>
#include <cstddef>
#include <span>
#include <string>
#include <vector>

namespace gmem {

// ブロックをたどれるヒープ（FreeListAllocator、TlsfAllocator）
template <class Heap>
concept BlockVisitableHeap = requires(const Heap& heap, BlockVisitor visitor, void* context) {
    { heap.VisitBlocks(visitor, context) } noexcept;
    { heap.Capacity() } noexcept -> std::convertible_to<std::size_t>;
};

struct MemoryMapBlock
{
    std::size_t offset;
    std::size_t size;
    bool used;
};

//------------------------------------------------------------------------------
// MemoryMap
//   ヒープの、ある時点のブロックの並びを写し取ったもの（メモリマップ）。
//   文字や画像にして、断片化の様子を目で見られるようにする。
//   開発用の道具なので、写し取ったブロックの記録には std::vector（グローバルな new）を使う。
//   ゲームのループの外（ポーズ中や、デバッグ用のコマンド）で使うこと。
//------------------------------------------------------------------------------

class MemoryMap
{
public:
    template <BlockVisitableHeap Heap>
    [[nodiscard]] static MemoryMap Capture(const Heap& heap)
    {
        MemoryMap map;
        map.m_capacity = heap.Capacity();
        heap.VisitBlocks(
            [](void* context, std::size_t offset, std::size_t size, bool used) {
                static_cast<MemoryMap*>(context)->m_blocks.push_back({offset, size, used});
            },
            &map);
        return map;
    }

    [[nodiscard]] std::span<const MemoryMapBlock> Blocks() const noexcept
    {
        return m_blocks;
    }

    [[nodiscard]] std::size_t Capacity() const noexcept
    {
        return m_capacity;
    }

    [[nodiscard]] std::size_t UsedBytes() const noexcept;
    [[nodiscard]] std::size_t FreeBytes() const noexcept;
    [[nodiscard]] std::size_t FreeBlockCount() const noexcept;
    [[nodiscard]] std::size_t LargestFreeBlock() const noexcept;

    // 外部断片化の度合い（FreeListStats::Fragmentation と同じ定義）
    [[nodiscard]] double Fragmentation() const noexcept;

    // 領域を cells 個に等分し、それぞれのうち使用中のブロックが占める割合（0〜1）を返す
    [[nodiscard]] std::vector<float> Occupancy(std::size_t cells) const;

    // 1 文字を 1 区画にした、columns × rows の文字の地図。
    //   '#' 全部使用中、'+' 半分以上、':' 半分未満、'.' 全部空き
    [[nodiscard]] std::string RenderText(std::size_t columns, std::size_t rows) const;

    // 1 ピクセルを 1 区画にした画像を、24 ビットの BMP ファイルに書く（Windows の標準のビューアで見られる）
    bool WriteBmp(const char* path, std::size_t width, std::size_t height) const;

    // 空きブロックの大きさの分布。要素 i は、大きさが [2^i, 2^(i+1)) の空きブロックの数
    [[nodiscard]] std::array<std::size_t, 64> FreeSizeHistogram() const noexcept;

private:
    std::vector<MemoryMapBlock> m_blocks;
    std::size_t m_capacity = 0;
};

} // namespace gmem
