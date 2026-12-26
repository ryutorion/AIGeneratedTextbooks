// 第23章：マルチスレッドのアロケータを、同じストレステストで横並びに検証する。
// 乱数の種を変えながら何回も繰り返し、失敗したら種を表示する。

#include "MultiThreadStress.h"

#include "gmem/AtomicLinearAllocator.h"
#include "gmem/Lock.h"
#include "gmem/LockFreePool.h"
#include "gmem/MemoryArena.h"
#include "gmem/SizeClassAllocator.h"
#include "gmem/SizeLiterals.h"
#include "gmem/ThreadCachedPool.h"
#include "gmem/ThreadSafeAllocator.h"
#include "gmem/TlsfAllocator.h"

#include <gtest/gtest.h>

#include <memory>
#include <optional>
#include <vector>

using namespace gmem::literals;

namespace {

//------------------------------------------------------------------------------
// 検証する環境。どれも Get() でアロケータを返し、Check() で後片付けと最後の確認をする
//------------------------------------------------------------------------------

struct LockedTlsfEnv
{
    static constexpr std::size_t kMaxSize = 4096;

    LockedTlsfEnv() : buffer(32_MiB), allocator(buffer.data(), buffer.size()) {}

    auto& Get()
    {
        return allocator;
    }

    void Check()
    {
        EXPECT_TRUE(allocator.WithLock([](gmem::TlsfAllocator& tlsf) { return tlsf.Validate(); }));
        EXPECT_EQ(allocator.UnsafeGet().GetStats().usedBlocks, 0u);
    }

    std::vector<std::byte> buffer;
    gmem::ThreadSafeAllocator<gmem::TlsfAllocator, gmem::SrwLock> allocator;
};

struct ShardedTlsfEnv
{
    static constexpr std::size_t kMaxSize = 4096;
    static constexpr std::size_t kShards = 8;

    ShardedTlsfEnv()
        : buffers(kShards, std::vector<std::byte>(8_MiB)),
          allocator([this](std::size_t i) { return gmem::TlsfAllocator(buffers[i].data(), buffers[i].size()); })
    {
    }

    auto& Get()
    {
        return allocator;
    }

    void Check()
    {
        for (std::size_t i = 0; i < kShards; ++i)
        {
            EXPECT_TRUE(allocator.UnsafeShard(i).Validate());
            EXPECT_EQ(allocator.UnsafeShard(i).GetStats().usedBlocks, 0u);
        }
    }

    std::vector<std::vector<std::byte>> buffers;
    gmem::ShardedAllocator<gmem::TlsfAllocator, gmem::SrwLock, kShards> allocator;
};

struct LockedSizeClassEnv
{
    static constexpr std::size_t kMaxSize = 8192;

    LockedSizeClassEnv() : regions(MakeRegions(arena)), allocator(*regions.first, *regions.second) {}

    static std::pair<gmem::ArenaRegion*, gmem::ArenaRegion*> MakeRegions(gmem::MemoryArena& arena)
    {
        (void)arena.Initialize({.reserveSize = 128_MiB});
        auto* small = *arena.CreateRegion({.name = "Small", .size = 32_MiB, .commitPolicy = gmem::CommitPolicy::OnDemand});
        auto* large = *arena.CreateRegion({.name = "Large", .size = 32_MiB});
        return {small, large};
    }

    auto& Get()
    {
        return allocator;
    }

    void Check()
    {
        EXPECT_TRUE(allocator.WithLock([](gmem::SizeClassAllocator& a) { return a.LargeAllocator().Validate(); }));
    }

    gmem::MemoryArena arena;
    std::pair<gmem::ArenaRegion*, gmem::ArenaRegion*> regions;
    gmem::ThreadSafeAllocator<gmem::SizeClassAllocator, gmem::SrwLock> allocator;
};

struct LockFreePoolEnv
{
    static constexpr std::size_t kMaxSize = 256;

    LockFreePoolEnv()
        : buffer(8_MiB), metadata(gmem::LockFreePool::MetadataSize(8_MiB / 256)),
          allocator(buffer.data(), buffer.size(), 256, 16, metadata.data(), metadata.size())
    {
    }

    auto& Get()
    {
        return allocator;
    }

    void Check()
    {
        EXPECT_EQ(allocator.CountFreeBlocksUnsafe(), allocator.BlockCount());
    }

    std::vector<std::byte> buffer;
    std::vector<std::byte> metadata;
    gmem::LockFreePool allocator;
};

struct ThreadCachedPoolEnv
{
    static constexpr std::size_t kMaxSize = 256;

    ThreadCachedPoolEnv() : buffer(8_MiB), metadata(gmem::ThreadCachedPool::MetadataSize(8_MiB / 256))
    {
        allocator.emplace(buffer.data(), buffer.size(), 256, 16, metadata.data(), metadata.size());
    }

    auto& Get()
    {
        return *allocator;
    }

    void Check()
    {
        allocator->FlushAllUnsafe();
        EXPECT_EQ(allocator->DepotFreeCount(), allocator->BlockCount());
    }

    std::vector<std::byte> buffer;
    std::vector<std::byte> metadata;
    std::optional<gmem::ThreadCachedPool> allocator;
};

struct AtomicLinearEnv
{
    static constexpr std::size_t kMaxSize = 512;

    AtomicLinearEnv() : buffer(256_MiB), allocator(buffer.data(), buffer.size()) {}

    auto& Get()
    {
        return allocator;
    }

    void Check()
    {
        allocator.Reset(); // 個別の解放はできないので、最後にまとめて解放する
        EXPECT_EQ(allocator.Used(), 0u);
    }

    std::vector<std::byte> buffer;
    gmem::AtomicLinearAllocator allocator;
};

template <class Env>
class MultiThreadVerificationTest : public ::testing::Test
{
};

using Environments = ::testing::Types<LockedTlsfEnv, ShardedTlsfEnv, LockedSizeClassEnv, LockFreePoolEnv,
                                      ThreadCachedPoolEnv, AtomicLinearEnv>;

} // namespace

TYPED_TEST_SUITE(MultiThreadVerificationTest, Environments);

TYPED_TEST(MultiThreadVerificationTest, StressWithManySeeds)
{
    const int rounds = gmem::test::StressRounds();
    const std::uint32_t firstSeed = gmem::test::StressSeed();

    for (int round = 0; round < rounds; ++round)
    {
        const std::uint32_t seed = firstSeed + static_cast<std::uint32_t>(round) * 100;
        // 失敗したときに、どの種だったかが表示される
        SCOPED_TRACE(::testing::Message() << "GMEM_STRESS_SEED=" << seed);

        auto env = std::make_unique<TypeParam>();
        const auto result = gmem::test::RunMultiThreadStress(
            env->Get(), {.maxSize = TypeParam::kMaxSize, .crossThreadPercent = 20, .seed = seed});

        EXPECT_EQ(result.corruptions, 0u);
        EXPECT_EQ(result.failures, 0u);
        EXPECT_GT(result.crossThreadFrees, 0u);
        env->Check();
        if (::testing::Test::HasFailure())
        {
            break; // 最初に失敗した種で止める
        }
    }
}
