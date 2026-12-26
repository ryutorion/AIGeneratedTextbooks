#pragma once

#include "gmem/MemoryError.h"
#include "gmem/VirtualMemory.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>

namespace gmem {

// 領域のメモリをいつコミットするか
enum class CommitPolicy : std::uint8_t
{
    Upfront,  // 領域を作るときに全体をコミットする。実行中にコミットは起きない
    OnDemand, // EnsureCommitted で、使う分だけ後からコミットする
};

// 領域を作るときの指定
struct RegionDesc
{
    std::string_view name;                     // 領域の名前（文字列リテラルなど、アリーナより長く生きる文字列）
    std::size_t size = 0;                      // 領域の大きさ（予算）。ページサイズに切り上げる
    CommitPolicy commitPolicy = CommitPolicy::Upfront;
    bool prefault = false;                     // Upfront のとき、全ページに触れてファーストタッチを済ませる
    std::size_t commitGranularity = 64 * 1024; // OnDemand のとき、一度にコミットする単位（ページサイズの倍数）
};

//------------------------------------------------------------------------------
// ArenaRegion
//   MemoryArena から切り出した、1つのサブシステム用の連続した領域。
//   領域の大きさがそのサブシステムの予算になる。
//   MemoryArena が所有し、利用者はポインタで参照する。スレッドセーフではない。
//------------------------------------------------------------------------------

class ArenaRegion
{
public:
    ArenaRegion() noexcept = default;

    [[nodiscard]] std::string_view Name() const noexcept
    {
        return m_name;
    }

    [[nodiscard]] std::byte* Base() const noexcept
    {
        return m_base;
    }

    // 領域の大きさ（予算）
    [[nodiscard]] std::size_t Size() const noexcept
    {
        return m_size;
    }

    // 先頭からコミット済みのバイト数
    [[nodiscard]] std::size_t CommittedSize() const noexcept
    {
        return m_committedSize;
    }

    [[nodiscard]] CommitPolicy GetCommitPolicy() const noexcept
    {
        return m_commitPolicy;
    }

    [[nodiscard]] bool Contains(const void* ptr) const noexcept
    {
        return IsInRange(ptr, m_base, m_size);
    }

    // 先頭から bytes バイトがコミット済みであることを保証する。
    // 足りなければ commitGranularity 単位でコミットする。予算を超えると LimitExceeded。
    [[nodiscard]] MemoryResult<void> EnsureCommitted(std::size_t bytes) noexcept
    {
        if (bytes <= m_committedSize) [[likely]]
        {
            return {};
        }
        return Grow(bytes);
    }

    // 先頭から bytes バイト（ページサイズに切り上げ）だけを残し、それより後ろのコミットを解除する。
    void Shrink(std::size_t bytes) noexcept;

private:
    friend class MemoryArena;

    [[nodiscard]] MemoryResult<void> Grow(std::size_t bytes) noexcept;

    VirtualMemory* m_memory = nullptr; // 予約の持ち主（MemoryArena の中にある）
    std::byte* m_base = nullptr;
    std::size_t m_offset = 0;          // 予約の先頭から領域の先頭までのバイト数
    std::size_t m_size = 0;
    std::size_t m_committedSize = 0;
    std::size_t m_commitGranularity = 0;
    std::string_view m_name;
    CommitPolicy m_commitPolicy = CommitPolicy::Upfront;
};

// アリーナを作るときの指定
struct ArenaDesc
{
    std::size_t reserveSize = 0; // 予約するアドレス空間の大きさ
    bool guardPages = true;      // 各領域の後ろに、アクセスするとクラッシュするページを置く
};

//------------------------------------------------------------------------------
// MemoryArena
//   起動時に OS からアドレス空間を一度だけ予約し、それを名前付きの領域に切り分ける。
//   領域へのポインタを渡すため、MemoryArena はコピーもムーブもできない。
//   スレッドセーフではない。起動時にメインスレッドで領域を作ること。
//------------------------------------------------------------------------------

class MemoryArena
{
public:
    static constexpr std::size_t kMaxRegions = 32;

    MemoryArena() noexcept = default;
    ~MemoryArena();

    MemoryArena(const MemoryArena&) = delete;
    MemoryArena& operator=(const MemoryArena&) = delete;

    // アドレス空間を予約する。2回目の呼び出しは InvalidArgument。
    [[nodiscard]] MemoryResult<void> Initialize(const ArenaDesc& desc) noexcept;

    // すべての領域と予約を解放する。以前に返した ArenaRegion* はすべて無効になる。
    void Shutdown() noexcept;

    [[nodiscard]] bool IsInitialized() const noexcept
    {
        return m_memory.IsReserved();
    }

    // 予約したアドレス空間から、新しい領域を切り出す。
    [[nodiscard]] MemoryResult<ArenaRegion*> CreateRegion(const RegionDesc& desc) noexcept;

    // 名前で領域を探す。見つからなければ nullptr。
    [[nodiscard]] ArenaRegion* FindRegion(std::string_view name) noexcept;

    // ptr を含む領域を探す（デバッグ用）。見つからなければ nullptr。
    // FindRegion という同じ名前のオーバーロードにすると、FindRegion("Engine") の文字列リテラルが
    // string_view ではなく const void* に変換されてしまうので、名前を分けている。
    [[nodiscard]] ArenaRegion* FindRegionContaining(const void* ptr) noexcept;

    [[nodiscard]] std::span<const ArenaRegion> Regions() const noexcept
    {
        return {m_regions.data(), m_regionCount};
    }

    // 予約したアドレス空間の大きさ
    [[nodiscard]] std::size_t ReservedSize() const noexcept
    {
        return m_memory.Size();
    }

    // まだ領域に割り当てていないアドレス空間の大きさ
    [[nodiscard]] std::size_t RemainingSize() const noexcept
    {
        return m_memory.Size() - m_nextOffset;
    }

    // すべての領域のコミット済みバイト数の合計
    [[nodiscard]] std::size_t TotalCommittedSize() const noexcept;

    [[nodiscard]] bool Contains(const void* ptr) const noexcept
    {
        return m_memory.Contains(ptr);
    }

private:
    VirtualMemory m_memory;
    std::array<ArenaRegion, kMaxRegions> m_regions{};
    std::size_t m_regionCount = 0;
    std::size_t m_nextOffset = 0; // 次の領域を置く位置（予約の先頭からのバイト数）
    bool m_guardPages = true;
};

} // namespace gmem
