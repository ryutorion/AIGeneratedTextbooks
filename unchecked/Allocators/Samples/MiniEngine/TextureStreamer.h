#pragma once

// 第28章 ケーススタディ：アセットのストリーミング（再配置可能ヒープ + 少しずつのデフラグ）
//   テクスチャは、カメラが近づくと読み込み、離れると捨てる。大きさはばらばら（64KB〜4MB）で、
//   読み込みと破棄の順番も予測できない。何時間も遊ぶと、普通のヒープは断片化する。
//   → ハンドルで参照する再配置可能ヒープ（第16章）に置き、毎フレーム少しずつ詰め直す。
//     空きが足りなければ、一番長く使っていないテクスチャを追い出す（LRU）。

#include "gmem/RelocatableHeap.h"

#include <array>
#include <cstddef>
#include <cstdint>

namespace mini {

class TextureStreamer
{
public:
    static constexpr std::uint32_t kTextureCount = 512; // ゲームの中のテクスチャの種類

    explicit TextureStreamer(gmem::RelocatableHeap& heap) noexcept : m_heap(heap) {}

    // このフレームで textureId が必要になった。読み込まれていなければ読み込む。
    // 空きがなければ、古いものを追い出してから読み込む。読み込めなければ false（低解像度の代わりを使う）
    bool Request(std::uint32_t textureId, std::uint64_t frame) noexcept;

    // 毎フレームの終わりに呼ぶ。
    //   1. maxIdleFrames フレーム以上使っていないテクスチャを捨てる（カメラから離れた）
    //   2. 最大 maxDefragBytes だけブロックを動かして、捨てた跡の隙間を少しずつ詰める
    void Update(std::uint64_t frame, std::uint64_t maxIdleFrames, std::size_t maxDefragBytes) noexcept;

    // テクスチャのデータ（描画のときに使う。次の Update まで有効）
    [[nodiscard]] const void* Data(std::uint32_t textureId) const noexcept;

    [[nodiscard]] static std::size_t TextureSize(std::uint32_t textureId) noexcept;

    struct Stats
    {
        std::uint64_t loads = 0;
        std::uint64_t evictions = 0;  // 空きが足りずに、使用中に近いものを追い出した回数
        std::uint64_t releases = 0;   // 使わなくなったので捨てた回数
        std::uint64_t failures = 0;
        std::uint64_t bytesMoved = 0;  // 少しずつのデフラグで動かしたバイト数
        std::uint64_t fullDefrags = 0; // 全体を詰め直した回数（少ないほどよい）
        std::uint32_t resident = 0;
    };

    [[nodiscard]] const Stats& GetStats() const noexcept
    {
        return m_stats;
    }

private:
    bool EvictOldest(std::uint64_t frame) noexcept;

    struct Entry
    {
        gmem::HeapHandle handle;
        std::uint64_t lastUsedFrame = 0;
    };

    gmem::RelocatableHeap& m_heap;
    std::array<Entry, kTextureCount> m_entries{};
    Stats m_stats;
};

} // namespace mini
