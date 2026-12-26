#pragma once

#include "gmem/Allocator.h"
#include "gmem/MemoryTag.h"

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <new>
#include <string_view>
#include <utility>

namespace gmem {

//------------------------------------------------------------------------------
// MemoryStats
//   ある時点の集計（MemoryNode::Stats などが返す値）
//------------------------------------------------------------------------------

struct MemoryStats
{
    std::size_t currentBytes = 0;          // 今、使っているバイト数（利用者が求めた大きさの合計）
    std::size_t peakBytes = 0;             // currentBytes の最大値
    std::size_t currentAllocations = 0;    // 今、生きているブロックの数
    std::uint64_t totalAllocations = 0;    // これまでの確保の回数
    std::uint64_t totalDeallocations = 0;  // これまでの解放の回数
    std::uint64_t failedAllocations = 0;   // 確保に失敗した回数

    MemoryStats& operator+=(const MemoryStats& other) noexcept
    {
        currentBytes += other.currentBytes;
        peakBytes += other.peakBytes; // 子の最大値の合計（同時に最大になったとは限らないので、上限の目安）
        currentAllocations += other.currentAllocations;
        totalAllocations += other.totalAllocations;
        totalDeallocations += other.totalDeallocations;
        failedAllocations += other.failedAllocations;
        return *this;
    }
};

// タグごとの集計
struct TagStats
{
    std::size_t currentBytes = 0;
    std::uint64_t totalAllocations = 0;
};

class MemoryNode;

// ノードのカウンタを、どのスレッドから更新するか
enum class NodeThreading : std::uint8_t
{
    MultiThread,  // 複数のスレッドから更新する（アトミックな加算を使う）
    SingleThread, // 1 つのスレッドだけが更新する（読み出しと書き込みに分けた、安い更新を使う）
};

// 予算を超えたときに呼ばれる関数。currentBytes は超えた時点の使用量
using BudgetHandler = void (*)(const MemoryNode& node, std::size_t currentBytes, std::size_t budget);

// 予算の超過を知らせる関数を差し替える。前の関数を返す。nullptr なら標準の関数（標準エラー出力に書く）
BudgetHandler SetBudgetHandler(BudgetHandler handler) noexcept;

//------------------------------------------------------------------------------
// MemoryNode
//   メモリの使用量を集計する単位。親子でつながり、ツリー（アロケータ階層）を作る。
//
//   Root ── Rendering ── RenderFrame
//        │            └─ MeshHeap
//        └─ Gameplay ── EntityPool
//
//   - 確保と解放のたびに、そのノード自身のカウンタだけを更新する（親へは伝えない）。
//     すべての確保で根のカウンタを更新すると、複数のスレッドが同じキャッシュラインを奪い合うから
//   - 子を含めた合計（Stats）は、読むときに子をたどって足す
//   - 自分の予算（selfBudget の確認は確保のたび）と、子を含めた予算（CheckBudgets で確認）を持てる
//   ツリーの組み立て（コンストラクタとデストラクタ）は、起動時と終了時にメインスレッドで行うこと。
//   カウンタの更新（OnAllocate など）は、MultiThread ならどのスレッドからでもよい。
//   SingleThread なら 1 つのスレッドだけから行うこと（読み出し（Stats など）は、どのスレッドからでもよい）。
//------------------------------------------------------------------------------

class MemoryNode
{
public:
    // budget は子を含めた予算（0 なら予算なし）
    explicit MemoryNode(std::string_view name, MemoryNode* parent = nullptr, std::size_t budget = 0,
                        NodeThreading threading = NodeThreading::MultiThread) noexcept;
    ~MemoryNode();

    MemoryNode(const MemoryNode&) = delete;
    MemoryNode& operator=(const MemoryNode&) = delete;

    // カウンタの更新（TrackedAllocator が呼ぶ）
    void OnAllocate(std::size_t bytes, MemoryTag tag) noexcept;
    void OnDeallocate(std::size_t bytes, MemoryTag tag) noexcept;
    void OnFailure() noexcept;

    // このノードだけの集計
    [[nodiscard]] MemoryStats SelfStats() const noexcept;
    // 子を含めた集計
    [[nodiscard]] MemoryStats Stats() const noexcept;
    // 子を含めたタグごとの集計
    [[nodiscard]] std::array<TagStats, kMemoryTagCount> TagBreakdown() const noexcept;

    // 子を含めて予算を超えているノードを探し、BudgetHandler で知らせる。超えていたノードの数を返す。
    // 1 フレームに 1 回など、定期的に呼ぶ
    std::size_t CheckBudgets() const noexcept;

    [[nodiscard]] std::string_view Name() const noexcept
    {
        return m_name;
    }

    [[nodiscard]] std::size_t Budget() const noexcept
    {
        return m_budget;
    }

    void SetBudget(std::size_t budget) noexcept
    {
        m_budget = budget;
    }

    // 自分だけの予算。確保のたびに確かめ、超えた瞬間に BudgetHandler を呼ぶ（0 なら予算なし）
    void SetSelfBudget(std::size_t budget) noexcept
    {
        m_selfBudget = budget;
    }

    [[nodiscard]] MemoryNode* Parent() const noexcept
    {
        return m_parent;
    }

    template <class Function>
    void ForEachChild(Function&& function) const
    {
        for (const MemoryNode* child = m_firstChild; child != nullptr; child = child->m_nextSibling)
        {
            function(*child);
        }
    }

private:
    // 確保のたびに書き換えるカウンタ。ほかのメンバと同じキャッシュラインに置かない
    struct alignas(kCacheLineSize) Counters
    {
        std::atomic<std::size_t> currentBytes{0};
        std::atomic<std::size_t> peakBytes{0};
        std::atomic<std::uint64_t> totalAllocations{0};
        std::atomic<std::uint64_t> totalDeallocations{0};
        std::atomic<std::uint64_t> failedAllocations{0};
        std::array<std::atomic<std::size_t>, kMemoryTagCount> tagBytes{};
        std::array<std::atomic<std::uint64_t>, kMemoryTagCount> tagAllocations{};
    };

    // カウンタに value を足す。SingleThread なら、アトミックな加算（lock 付きの命令）を使わない
    template <class T>
    void Add(std::atomic<T>& counter, T value) noexcept
    {
        if (m_threading == NodeThreading::SingleThread)
        {
            counter.store(counter.load(std::memory_order_relaxed) + value, std::memory_order_relaxed);
        }
        else
        {
            counter.fetch_add(value, std::memory_order_relaxed);
        }
    }

    void AddTagBreakdown(std::array<TagStats, kMemoryTagCount>& out) const noexcept;
    std::size_t CheckBudgetsRecursive(std::size_t& inclusiveBytes) const noexcept;

    Counters m_counters;
    std::string_view m_name;
    std::size_t m_budget = 0;
    std::size_t m_selfBudget = 0;
    MemoryNode* m_parent = nullptr;
    MemoryNode* m_firstChild = nullptr;
    MemoryNode* m_nextSibling = nullptr;
    NodeThreading m_threading = NodeThreading::MultiThread;
};

// ツリーを、子を含めた使用量・ピーク・予算とともに書き出す
void DumpMemoryTree(const MemoryNode& root, std::FILE* out);

// タグごとの使用量を書き出す（root の子を含めた集計）
void DumpTagBreakdown(const MemoryNode& root, std::FILE* out);

//------------------------------------------------------------------------------
// TrackedAllocator<A>
//   アロケータを包み、確保と解放を MemoryNode に数える。
//   ブロックの直前に 16 バイトのヘッダ（大きさ、タグ）を置いて、解放のときに大きさとタグを知る。
//   GMEM_ENABLE_MEMORY_TRACKING が 0 の構成では、ヘッダも集計もなくなり、そのまま内側に渡す。
//   内側のアロケータがスレッドセーフなら、TrackedAllocator もスレッドセーフ（カウンタはアトミック）。
//   Reset は提供しない。一括解放ではブロックごとの大きさとタグが分からず、集計が狂うからである。
//   リニアやフレームのアロケータは、ブロックごとではなく、アロケータ自身の使用量で監視する。
//------------------------------------------------------------------------------

inline constexpr bool kMemoryTrackingEnabled = GMEM_ENABLE_MEMORY_TRACKING != 0;

template <Allocator A>
class TrackedAllocator
{
public:
    template <class... Args>
    explicit TrackedAllocator(MemoryNode& node, Args&&... args)
        : m_node(&node), m_allocator(std::forward<Args>(args)...)
    {
    }

    TrackedAllocator(const TrackedAllocator&) = delete;
    TrackedAllocator& operator=(const TrackedAllocator&) = delete;

    [[nodiscard]] void* Allocate(std::size_t size, std::size_t alignment = kDefaultAlignment) noexcept
    {
        return Allocate(size, alignment, CurrentMemoryTag());
    }

    [[nodiscard]] void* Allocate(std::size_t size, std::size_t alignment, MemoryTag tag) noexcept
    {
        if constexpr (!kMemoryTrackingEnabled)
        {
            return m_allocator.Allocate(size, alignment);
        }
        else
        {
            const std::size_t align = alignment > alignof(Header) ? alignment : alignof(Header);
            const std::size_t prefix = AlignUp(sizeof(Header), align);
            void* base = size <= SIZE_MAX - prefix ? m_allocator.Allocate(prefix + size, align) : nullptr;
            if (base == nullptr)
            {
                m_node->OnFailure();
                return nullptr;
            }
            std::byte* user = static_cast<std::byte*>(base) + prefix;
            ::new (user - sizeof(Header)) Header{size, static_cast<std::uint32_t>(prefix), tag};
            m_node->OnAllocate(size, tag);
            return user;
        }
    }

    void Deallocate(void* ptr) noexcept
    {
        if constexpr (!kMemoryTrackingEnabled)
        {
            m_allocator.Deallocate(ptr);
        }
        else
        {
            if (ptr == nullptr)
            {
                return;
            }
            auto* user = static_cast<std::byte*>(ptr);
            const Header header = *std::launder(reinterpret_cast<const Header*>(user - sizeof(Header)));
            m_node->OnDeallocate(header.size, header.tag);
            m_allocator.Deallocate(user - header.prefix);
        }
    }

    [[nodiscard]] bool Owns(const void* ptr) const noexcept
        requires OwningAllocator<A>
    {
        return m_allocator.Owns(ptr);
    }

    [[nodiscard]] MemoryNode& Node() const noexcept
    {
        return *m_node;
    }

    [[nodiscard]] A& Inner() noexcept
    {
        return m_allocator;
    }

private:
    struct Header
    {
        std::size_t size;
        std::uint32_t prefix; // ブロックの先頭から利用者のメモリまでのバイト数
        MemoryTag tag;
    };
    static_assert(sizeof(Header) == 16);

    MemoryNode* m_node;
    A m_allocator;
};

} // namespace gmem
