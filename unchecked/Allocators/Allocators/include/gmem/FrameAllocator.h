#pragma once

#include "gmem/LinearAllocator.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>

namespace gmem {

class ArenaRegion;

//------------------------------------------------------------------------------
// FrameAllocator
//   フレームごとに一括で解放するアロケータ。メモリを frameCount 個のバッファに分け、
//   フレームごとに使うバッファを切り替える。
//   - frameCount = 1：シングルバッファ。BeginFrame で前のフレームのデータが消える
//   - frameCount = 2：ダブルバッファ。前のフレームのデータは、もう1フレーム生き残る
//   - frameCount = N：N フレーム分のデータが同時に生きている（GPU が遅れて読む場合など）
//   スレッドセーフではない。
//------------------------------------------------------------------------------

class FrameAllocator
{
public:
    static constexpr std::uint32_t kMaxFrameCount = 4;

    FrameAllocator() noexcept = default;

    // buffer を frameCount 個に等分して使う。バッファはアロケータより長く生きること
    FrameAllocator(void* buffer, std::size_t size, std::uint32_t frameCount) noexcept;

    // 領域を frameCount 個に等分して使う。全体がコミット済みの領域（Upfront）を渡すこと
    FrameAllocator(ArenaRegion& region, std::uint32_t frameCount) noexcept;

    FrameAllocator(FrameAllocator&&) noexcept = default;
    FrameAllocator& operator=(FrameAllocator&&) noexcept = default;
    FrameAllocator(const FrameAllocator&) = delete;
    FrameAllocator& operator=(const FrameAllocator&) = delete;

    // 今のフレームのバッファから確保する
    [[nodiscard]] void* Allocate(std::size_t size, std::size_t alignment = kDefaultAlignment) noexcept
    {
        return m_buffers[m_current].Allocate(size, alignment);
    }

    // 個別の解放はできないので何もしない。他のアロケータのポインタを渡すとアサートに失敗する
    void Deallocate([[maybe_unused]] void* ptr) noexcept
    {
        GMEM_ASSERT(ptr == nullptr || Owns(ptr), "このアロケータが確保した、生きているメモリではありません");
    }

    // ptr が、まだ生きているフレームのデータなら true
    [[nodiscard]] bool Owns(const void* ptr) const noexcept;

    // 新しいフレームを始める。次のバッファに切り替え、その中身（frameCount フレーム前のデータ）を捨てる。
    // GPU などが古いフレームのデータを読んでいるなら、呼ぶ前に RecycledFrameNumber() の
    // フレームの処理が終わっていることを確かめること。
    void BeginFrame() noexcept;

    // 次の BeginFrame で捨てられるデータが、何番目のフレームのものか。
    // 次に使うバッファがまだ一度も使われていなければ std::nullopt（待つ必要がない）
    [[nodiscard]] std::optional<std::uint64_t> RecycledFrameNumber() const noexcept
    {
        const std::uint64_t nextFrame = m_frameNumber + 1;
        if (nextFrame < m_frameCount)
        {
            return std::nullopt;
        }
        return nextFrame - m_frameCount;
    }

    // すべてのバッファを空にする（ロード画面への切り替えなど）。フレーム番号は変えない
    void Reset() noexcept;

    // 0 から始まり、BeginFrame のたびに 1 増える
    [[nodiscard]] std::uint64_t FrameNumber() const noexcept
    {
        return m_frameNumber;
    }

    [[nodiscard]] std::uint32_t FrameCount() const noexcept
    {
        return m_frameCount;
    }

    // 1フレームで使える容量
    [[nodiscard]] std::size_t CapacityPerFrame() const noexcept
    {
        return m_buffers[0].Capacity();
    }

    // 今のフレームで使っているバイト数
    [[nodiscard]] std::size_t UsedThisFrame() const noexcept
    {
        return m_buffers[m_current].Used();
    }

    // これまでのフレームで最も多く使ったバイト数。1フレームの予算を決める目安
    [[nodiscard]] std::size_t PeakPerFrame() const noexcept;

private:
    std::array<LinearAllocator, kMaxFrameCount> m_buffers{};
    std::uint32_t m_frameCount = 1;
    std::uint32_t m_current = 0;   // 今のフレームのバッファの番号
    std::uint64_t m_frameNumber = 0;
};

} // namespace gmem
