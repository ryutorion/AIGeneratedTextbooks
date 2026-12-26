#include "AllocatorConformance.h"
#include "TestUtil.h"

#include "gmem/HandlePool.h"
#include "gmem/MemoryArena.h"
#include "gmem/PoolAllocator.h"
#include "gmem/SizeLiterals.h"
#include "gmem/TypedPool.h"

#include <gtest/gtest.h>

#include <set>
#include <string>
#include <utility>
#include <vector>

using namespace gmem::literals;

static_assert(gmem::Allocator<gmem::PoolAllocator>);
static_assert(gmem::OwningAllocator<gmem::PoolAllocator>);
static_assert(gmem::ResettableAllocator<gmem::PoolAllocator>);

//------------------------------------------------------------------------------
// 共通テスト
//------------------------------------------------------------------------------

namespace {

template <gmem::CommitPolicy Policy>
struct PoolEnv
{
    // 共通テストは 1000 バイトまでの確保と、kMaxAlignment までのアライメントを要求する
    static constexpr std::size_t kBlockSize = 1024;
    static constexpr bool kCanDeallocate = true;
    static constexpr std::size_t kMaxAlignment = 64;
    static constexpr std::size_t kCapacity = 1_MiB;

    PoolEnv()
    {
        (void)arena.Initialize({.reserveSize = 4_MiB});
        region = *arena.CreateRegion({.name = "Pool", .size = kCapacity, .commitPolicy = Policy});
        allocator = gmem::PoolAllocator(*region, kBlockSize, kMaxAlignment);
    }

    gmem::PoolAllocator& Get()
    {
        return allocator;
    }

    gmem::MemoryArena arena;
    gmem::ArenaRegion* region = nullptr;
    gmem::PoolAllocator allocator;
};

using PoolEnvs = ::testing::Types<PoolEnv<gmem::CommitPolicy::Upfront>, PoolEnv<gmem::CommitPolicy::OnDemand>>;

} // namespace

namespace gmem::test {
INSTANTIATE_TYPED_TEST_SUITE_P(Pool, AllocatorConformanceTest, PoolEnvs);
} // namespace gmem::test

//------------------------------------------------------------------------------
// PoolAllocator
//------------------------------------------------------------------------------

static_assert(gmem::PoolAllocator::ComputeBlockSize(1, 1) == 8);   // ポインタを埋め込めるように 8 バイト以上
static_assert(gmem::PoolAllocator::ComputeBlockSize(20, 4) == 24); // アライメント（8 以上）の倍数
static_assert(gmem::PoolAllocator::ComputeBlockSize(20, 16) == 32);
static_assert(gmem::PoolAllocator::ComputeBlockSize(64, 64) == 64);

namespace {

class PoolAllocatorTest : public ::testing::Test
{
protected:
    alignas(64) std::byte m_buffer[1024]{};
    gmem::PoolAllocator m_pool{m_buffer, sizeof(m_buffer), 48, 16};
};

} // namespace

TEST_F(PoolAllocatorTest, BlockGeometry)
{
    EXPECT_EQ(m_pool.BlockSize(), 48u);
    EXPECT_EQ(m_pool.BlockAlignment(), 16u);
    EXPECT_EQ(m_pool.BlockCount(), 1024u / 48u); // 21 個
}

TEST_F(PoolAllocatorTest, FreshBlocksAreHandedOutInOrder)
{
    auto* a = static_cast<std::byte*>(m_pool.AllocateBlock());
    auto* b = static_cast<std::byte*>(m_pool.AllocateBlock());
    EXPECT_EQ(a, m_buffer);
    EXPECT_EQ(b, a + 48); // 最初は先頭から順に切り出す
}

TEST_F(PoolAllocatorTest, FreedBlockIsReusedFirst)
{
    void* a = m_pool.AllocateBlock();
    void* b = m_pool.AllocateBlock();
    ASSERT_NE(m_pool.AllocateBlock(), nullptr);

    m_pool.Deallocate(a);
    m_pool.Deallocate(b);
    // フリーリストはスタックなので、最後に解放したものから使われる
    EXPECT_EQ(m_pool.AllocateBlock(), b);
    EXPECT_EQ(m_pool.AllocateBlock(), a);
}

TEST_F(PoolAllocatorTest, AnyDeallocationOrderWorks)
{
    std::vector<void*> blocks;
    for (std::size_t i = 0; i < m_pool.BlockCount(); ++i)
    {
        blocks.push_back(m_pool.AllocateBlock());
        ASSERT_NE(blocks.back(), nullptr);
    }
    EXPECT_EQ(m_pool.AllocateBlock(), nullptr); // 使い切った

    // 偶数番目、奇数番目の順にばらばらに解放する
    for (std::size_t i = 0; i < blocks.size(); i += 2)
    {
        m_pool.Deallocate(blocks[i]);
    }
    for (std::size_t i = 1; i < blocks.size(); i += 2)
    {
        m_pool.Deallocate(blocks[i]);
    }
    EXPECT_EQ(m_pool.UsedBlocks(), 0u);

    // また全部確保でき、同じブロックの集合が返ってくる
    std::set<void*> original(blocks.begin(), blocks.end());
    std::set<void*> again;
    for (std::size_t i = 0; i < m_pool.BlockCount(); ++i)
    {
        again.insert(m_pool.AllocateBlock());
    }
    EXPECT_EQ(again, original);
}

TEST_F(PoolAllocatorTest, UsedAndPeakBlocks)
{
    void* a = m_pool.AllocateBlock();
    void* b = m_pool.AllocateBlock();
    m_pool.Deallocate(a);

    EXPECT_EQ(m_pool.UsedBlocks(), 1u);
    EXPECT_EQ(m_pool.PeakUsedBlocks(), 2u);
    m_pool.Deallocate(b);
}

TEST_F(PoolAllocatorTest, TooLargeRequestAssertsAndReturnsNull)
{
    GMEM_SKIP_IF_ASSERTS_DISABLED();
    gmem::test::ScopedAssertCatcher catcher;
    EXPECT_EQ(m_pool.Allocate(49, 16), nullptr); // ブロックより大きい
    EXPECT_EQ(m_pool.Allocate(16, 32), nullptr); // アライメントが大きい
    EXPECT_EQ(catcher.Count(), 2);
}

TEST_F(PoolAllocatorTest, DeallocateMisalignedPointerAsserts)
{
    GMEM_SKIP_IF_ASSERTS_DISABLED();
    auto* block = static_cast<std::byte*>(m_pool.AllocateBlock());

    gmem::test::ScopedAssertCatcher catcher;
    m_pool.Deallocate(block + 8); // ブロックの途中
    EXPECT_GE(catcher.Count(), 1);
}

TEST_F(PoolAllocatorTest, ResetMakesAllBlocksFree)
{
    for (int i = 0; i < 10; ++i)
    {
        ASSERT_NE(m_pool.AllocateBlock(), nullptr);
    }
    m_pool.Reset();
    EXPECT_EQ(m_pool.UsedBlocks(), 0u);
    EXPECT_EQ(m_pool.AllocateBlock(), m_buffer);
}

TEST_F(PoolAllocatorTest, DebugFillDoesNotBreakFreeList)
{
#if !GMEM_ENABLE_DEBUG_FILL
    GTEST_SKIP() << "この構成ではデバッグ用の埋め尽くしが無効です";
#else
    auto* a = static_cast<std::byte*>(m_pool.AllocateBlock());
    EXPECT_EQ(a[0], gmem::kAllocatedFill);
    m_pool.Deallocate(a);
    EXPECT_EQ(gmem::test::PeekFreed(a, 8), gmem::kFreedFill);  // つなぎのポインタ（先頭 8 バイト）より後ろは 0xDD
    EXPECT_EQ(m_pool.AllocateBlock(), a); // つなぎは壊れていない
#endif
}

TEST(PoolAllocatorRegionTest, OnDemandRegionIsCommittedLazily)
{
    gmem::MemoryArena arena;
    ASSERT_TRUE(arena.Initialize({.reserveSize = 4_MiB}).has_value());
    gmem::ArenaRegion* region = *arena.CreateRegion({
        .name = "Bullets",
        .size = 1_MiB,
        .commitPolicy = gmem::CommitPolicy::OnDemand,
        .commitGranularity = 64_KiB,
    });
    gmem::PoolAllocator pool(*region, 64, 16);

    EXPECT_EQ(pool.BlockCount(), 1_MiB / 64);
    EXPECT_EQ(region->CommittedSize(), 0u); // 作っただけでは何もコミットしない

    ASSERT_NE(pool.AllocateBlock(), nullptr);
    EXPECT_EQ(region->CommittedSize(), 64_KiB);
}

//------------------------------------------------------------------------------
// TypedPool<T>
//------------------------------------------------------------------------------

namespace {

struct Enemy
{
    static inline int s_alive = 0;

    std::string name;
    float health;

    Enemy(std::string n, float h) : name(std::move(n)), health(h) { ++s_alive; }
    ~Enemy() { --s_alive; }
};

} // namespace

TEST(TypedPoolTest, CreateAndDestroyCallConstructorAndDestructor)
{
    alignas(Enemy) std::byte buffer[sizeof(Enemy) * 4];
    gmem::TypedPool<Enemy> enemies(buffer, sizeof(buffer));
    EXPECT_EQ(enemies.Capacity(), 4u);

    Enemy* goblin = enemies.Create("goblin", 30.0f);
    Enemy* orc = enemies.Create("orc", 80.0f);
    ASSERT_NE(goblin, nullptr);
    ASSERT_NE(orc, nullptr);
    EXPECT_EQ(goblin->name, "goblin");
    EXPECT_EQ(Enemy::s_alive, 2);
    EXPECT_EQ(enemies.Size(), 2u);

    enemies.Destroy(goblin);
    EXPECT_EQ(Enemy::s_alive, 1);
    enemies.Destroy(orc);
    EXPECT_EQ(Enemy::s_alive, 0);
    EXPECT_EQ(enemies.Size(), 0u);
}

TEST(TypedPoolTest, CreateReturnsNullWhenFull)
{
    alignas(Enemy) std::byte buffer[sizeof(Enemy) * 2];
    gmem::TypedPool<Enemy> enemies(buffer, sizeof(buffer));

    Enemy* a = enemies.Create("a", 1.0f);
    Enemy* b = enemies.Create("b", 1.0f);
    EXPECT_EQ(enemies.Create("c", 1.0f), nullptr);
    EXPECT_EQ(Enemy::s_alive, 2); // 失敗したときはコンストラクタを呼ばない

    enemies.Destroy(a);
    enemies.Destroy(b);
}

//------------------------------------------------------------------------------
// HandlePool<T>
//------------------------------------------------------------------------------

namespace {

class HandlePoolTest : public ::testing::Test
{
protected:
    alignas(64) std::byte m_buffer[gmem::HandlePool<Enemy>::kSlotSize * 4]{};
    gmem::HandlePool<Enemy> m_enemies{m_buffer, sizeof(m_buffer)};
};

} // namespace

TEST_F(HandlePoolTest, CreateAndGet)
{
    EXPECT_EQ(m_enemies.Capacity(), 4u);
    const gmem::PoolHandle goblin = m_enemies.Create("goblin", 30.0f);

    ASSERT_FALSE(goblin.IsNull());
    Enemy* enemy = m_enemies.Get(goblin);
    ASSERT_NE(enemy, nullptr);
    EXPECT_EQ(enemy->name, "goblin");
    EXPECT_EQ(m_enemies.Size(), 1u);
}

TEST_F(HandlePoolTest, NullHandleIsNeverValid)
{
    ASSERT_FALSE(m_enemies.Create("a", 1.0f).IsNull());
    EXPECT_FALSE(m_enemies.IsValid(gmem::PoolHandle{}));
    EXPECT_FALSE(m_enemies.IsValid(gmem::PoolHandle{100, 1})); // 範囲外の番号
}

TEST_F(HandlePoolTest, StaleHandleBecomesInvalid)
{
    const gmem::PoolHandle goblin = m_enemies.Create("goblin", 30.0f);
    EXPECT_TRUE(m_enemies.Destroy(goblin));

    // 壊したオブジェクトのハンドルは、ポインタと違って「無効」と分かる
    EXPECT_EQ(m_enemies.Get(goblin), nullptr);
    EXPECT_FALSE(m_enemies.Destroy(goblin)); // 二重の破棄も検出できる
}

TEST_F(HandlePoolTest, ReusedSlotGetsNewGeneration)
{
    const gmem::PoolHandle goblin = m_enemies.Create("goblin", 30.0f);
    m_enemies.Destroy(goblin);
    const gmem::PoolHandle orc = m_enemies.Create("orc", 80.0f);

    EXPECT_EQ(orc.index, goblin.index);           // 同じスロットが使い回された
    EXPECT_EQ(orc.generation, goblin.generation + 1); // 世代は違う
    EXPECT_EQ(m_enemies.Get(goblin), nullptr);    // 古いハンドルで新しいオブジェクトに触れない
    EXPECT_EQ(m_enemies.Get(orc)->name, "orc");
}

TEST_F(HandlePoolTest, ReturnsNullHandleWhenFull)
{
    for (int i = 0; i < 4; ++i)
    {
        ASSERT_FALSE(m_enemies.Create("e", 1.0f).IsNull());
    }
    EXPECT_TRUE(m_enemies.Create("overflow", 1.0f).IsNull());
}

TEST_F(HandlePoolTest, ForEachVisitsOnlyLiveObjects)
{
    const auto a = m_enemies.Create("a", 1.0f);
    const auto b = m_enemies.Create("b", 2.0f);
    const auto c = m_enemies.Create("c", 3.0f);
    m_enemies.Destroy(b);

    std::vector<std::string> names;
    m_enemies.ForEach([&](gmem::PoolHandle handle, Enemy& enemy) {
        EXPECT_EQ(m_enemies.Get(handle), &enemy);
        names.push_back(enemy.name);
    });
    EXPECT_EQ(names, (std::vector<std::string>{"a", "c"}));
    (void)a;
    (void)c;
}

TEST(HandlePoolLifetimeTest, DestructorDestroysLiveObjects)
{
    alignas(64) std::byte buffer[gmem::HandlePool<Enemy>::kSlotSize * 4];
    {
        gmem::HandlePool<Enemy> enemies(buffer, sizeof(buffer));
        (void)enemies.Create("a", 1.0f);
        (void)enemies.Create("b", 1.0f);
        EXPECT_EQ(Enemy::s_alive, 2);
    }
    EXPECT_EQ(Enemy::s_alive, 0); // プールが壊れるときに、残っていたオブジェクトも壊される
}
