#pragma once

// FreeListAllocator（第12章）と TlsfAllocator（第13章）が共有する、ブロックの形式。
// ライブラリの内部だけで使うので、公開ヘッダ（include/gmem）ではなく src に置く。
//
//   使用中: [Header 16][ペイロード ............ ][Footer 8]
//   空き:   [Header 16][FreeListNode 16][未使用  ][Footer 8]
//
//   Header.size と Footer はブロック全体の大きさ（16 の倍数）。
//   Footer があるので、あるブロックの直前のブロックの先頭を、直前の Footer から求められる（境界タグ）。
//
//   アライメントが 16 より大きい確保では、ペイロードの途中にそろった位置を作り、
//   その直前に「本当のペイロードまで何バイト戻るか」を書いた転送用のヘッダを置く。

#include <cstddef>
#include <new>

namespace gmem::detail {

struct FreeListNode
{
    FreeListNode* next;
    FreeListNode* prev;
};

struct BlockHeader
{
    std::size_t size; // ブロック全体の大きさ（転送用のヘッダでは、本当のペイロードまでの距離）
    std::size_t tag;  // ブロックの状態を表す決まった値
};

inline constexpr std::size_t kBlockHeaderSize = sizeof(BlockHeader);
inline constexpr std::size_t kBlockFooterSize = sizeof(std::size_t);
static_assert(kBlockHeaderSize == 16);

// 状態を表す値。0 や 1 ではなく珍しい値にしておくと、壊れたヘッダや無関係なポインタを見分けやすい
inline constexpr std::size_t kFreeTag = 0xF4EE'B10C'F4EE'B10Cull;
inline constexpr std::size_t kUsedTag = 0x05ED'B10C'05ED'B10Cull;
inline constexpr std::size_t kRedirectTag = 0xA119'4ED0'A119'4ED0ull;

// ヘッダなどは、バイト列の上に placement new で作ったオブジェクト。
// 後でアドレスから触るときは std::launder を通す

inline BlockHeader* HeaderAt(std::byte* block) noexcept
{
    return std::launder(reinterpret_cast<BlockHeader*>(block));
}

inline std::size_t& FooterOf(std::byte* blockEnd) noexcept
{
    return *std::launder(reinterpret_cast<std::size_t*>(blockEnd - kBlockFooterSize));
}

inline FreeListNode* NodeAt(std::byte* block) noexcept
{
    return std::launder(reinterpret_cast<FreeListNode*>(block + kBlockHeaderSize));
}

inline std::byte* BlockOf(const FreeListNode* node) noexcept
{
    return const_cast<std::byte*>(reinterpret_cast<const std::byte*>(node)) - kBlockHeaderSize;
}

// ブロックのヘッダとフッタを書く
inline void WriteBoundaryTags(std::byte* block, std::size_t size, std::size_t tag) noexcept
{
    ::new (block) BlockHeader{size, tag};
    ::new (block + size - kBlockFooterSize) std::size_t(size);
}

} // namespace gmem::detail
