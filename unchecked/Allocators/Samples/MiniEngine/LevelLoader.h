#pragma once

// 第28章 ケーススタディ：レベルのロードとアンロード（スタック）
//   レベルのデータは、ロードのときにまとめて作り、アンロードのときにまとめて捨てる。
//   寿命の短いデータほど後から作る（常駐データ → レベル → サブレベル）。
//   → スタックアロケータが最適：アンロードはマーカーまで巻き戻すだけで O(1)、断片化しない。

#include "RenderQueue.h"

#include "gmem/StackAllocator.h"

#include <cstddef>
#include <cstdint>
#include <span>

namespace mini {

struct LevelData
{
    std::uint32_t levelId = 0;
    std::span<SceneObject> objects;
    std::span<std::byte> navMesh;   // AI の経路探索用のデータ（ここでは中身のないバイト列）
    std::span<std::byte> collision; // 衝突判定用のデータ
};

class LevelLoader
{
public:
    explicit LevelLoader(gmem::StackAllocator& stack) noexcept : m_stack(stack) {}

    // 常駐データ（ゲームの最初から最後まで使うもの）を、スタックの一番下に作る。最初に 1 回だけ呼ぶ
    bool LoadPersistent(std::size_t bytes) noexcept;

    // レベルをロードする。今のレベルがあれば、先にアンロードする
    [[nodiscard]] const LevelData* Load(std::uint32_t levelId, std::size_t objectCount) noexcept;

    // 今のレベルをアンロードする：常駐データの直後まで巻き戻すだけ
    void Unload() noexcept;

    [[nodiscard]] const LevelData* Current() const noexcept
    {
        return m_loaded ? &m_level : nullptr;
    }

    [[nodiscard]] std::uint32_t LoadCount() const noexcept
    {
        return m_loadCount;
    }

private:
    gmem::StackAllocator& m_stack;
    gmem::StackAllocator::Marker m_levelMarker{}; // 常駐データの直後
    LevelData m_level;
    bool m_loaded = false;
    std::uint32_t m_loadCount = 0;
};

} // namespace mini
