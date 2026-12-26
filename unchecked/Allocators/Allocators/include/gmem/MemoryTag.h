#pragma once

#include <cstddef>
#include <cstdint>
#include <string_view>

namespace gmem {

//------------------------------------------------------------------------------
// MemoryTag
//   確保したメモリを「何に使ったか」で分類するためのタグ。
//   アロケータ（どこから確保したか）とは別の軸で集計する。
//   たとえば、同じ汎用ヒープから確保したメモリでも、描画のためか、AI のためかを区別できる。
//------------------------------------------------------------------------------

enum class MemoryTag : std::uint8_t
{
    Untagged,  // タグを付けずに確保したもの
    Core,      // エンジンの基盤（コンテナ、文字列、ファイル）
    Rendering, // 描画（メッシュ、テクスチャの管理情報、描画コマンド）
    Physics,
    Audio,
    Animation,
    AI,
    UI,
    Gameplay, // ゲームのロジック（エンティティ、コンポーネント）
    Streaming, // アセットの読み込み
    Count,
};

inline constexpr std::size_t kMemoryTagCount = static_cast<std::size_t>(MemoryTag::Count);

[[nodiscard]] constexpr std::string_view MemoryTagName(MemoryTag tag) noexcept
{
    constexpr std::string_view kNames[] = {
        "Untagged", "Core", "Rendering", "Physics", "Audio", "Animation", "AI", "UI", "Gameplay", "Streaming",
    };
    static_assert(std::size(kNames) == kMemoryTagCount, "タグの名前の数が合っていません");
    const auto index = static_cast<std::size_t>(tag);
    return index < kMemoryTagCount ? kNames[index] : "?";
}

// このスレッドの「今のタグ」。確保のときにタグを指定しなければ、これが使われる
[[nodiscard]] MemoryTag CurrentMemoryTag() noexcept;

//------------------------------------------------------------------------------
// ScopedMemoryTag
//   生きている間だけ、このスレッドの今のタグを切り替える（入れ子にできる）。
//
//   {
//       gmem::ScopedMemoryTag tag(gmem::MemoryTag::AI);
//       navMesh = BuildNavMesh(); // この中の確保はすべて AI に数えられる
//   }
//------------------------------------------------------------------------------

class ScopedMemoryTag
{
public:
    explicit ScopedMemoryTag(MemoryTag tag) noexcept;
    ~ScopedMemoryTag();

    ScopedMemoryTag(const ScopedMemoryTag&) = delete;
    ScopedMemoryTag& operator=(const ScopedMemoryTag&) = delete;

private:
    MemoryTag m_previous;
};

} // namespace gmem
