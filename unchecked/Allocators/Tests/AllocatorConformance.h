#pragma once

//------------------------------------------------------------------------------
// すべてのアロケータが守るべき契約（第4章）を確かめる、型パラメータ化テスト。
//
// 使い方：アロケータごとに「環境」クラスを作り、テストを実体化する。
//
//   struct LinearEnv
//   {
//       static constexpr bool kCanDeallocate = false;    // 個別に解放して再利用できるか
//       static constexpr std::size_t kMaxAlignment = 256; // 対応する最大のアライメント
//       static constexpr std::size_t kCapacity = 1 << 20; // 容量（上限がなければ 0）
//
//       LinearEnv();                       // アロケータを準備する
//       gmem::LinearAllocator& Get();      // テストするアロケータを返す
//   };
//
//   INSTANTIATE_TYPED_TEST_SUITE_P(Linear, AllocatorConformanceTest, ::testing::Types<LinearEnv>);
//------------------------------------------------------------------------------

#include "TestUtil.h"

#include "gmem/Allocator.h"

#include <gtest/gtest.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <type_traits>
#include <vector>

namespace gmem::test {

template <class Env>
class AllocatorConformanceTest : public ::testing::Test
{
protected:
    auto& Allocator()
    {
        return m_env.Get();
    }

    Env m_env;
};

TYPED_TEST_SUITE_P(AllocatorConformanceTest);

// 返されたメモリは、要求したアライメントにそろっていて、要求した大きさだけ書き込める
TYPED_TEST_P(AllocatorConformanceTest, ReturnsAlignedWritableMemory)
{
    constexpr std::array<std::size_t, 6> kSizes = {1, 7, 16, 33, 100, 1000};

    for (std::size_t alignment = 1; alignment <= TypeParam::kMaxAlignment; alignment *= 2)
    {
        for (const std::size_t size : kSizes)
        {
            void* p = this->Allocator().Allocate(size, alignment);
            ASSERT_NE(p, nullptr) << "size=" << size << " alignment=" << alignment;
            EXPECT_TRUE(IsAligned(p, alignment)) << "size=" << size << " alignment=" << alignment;

            FillPattern(p, size, static_cast<std::uint32_t>(size));
            EXPECT_TRUE(CheckPattern(p, size, static_cast<std::uint32_t>(size)));
            this->Allocator().Deallocate(p);
        }
    }
}

// 同時に生きているブロックどうしは重ならない
TYPED_TEST_P(AllocatorConformanceTest, LiveBlocksDoNotOverlap)
{
    struct Block
    {
        void* ptr;
        std::size_t size;
    };
    std::vector<Block> blocks;

    for (std::uint32_t i = 0; i < 64; ++i)
    {
        const std::size_t size = 8 + (i * 37) % 200;
        void* p = this->Allocator().Allocate(size, kDefaultAlignment);
        ASSERT_NE(p, nullptr);
        FillPattern(p, size, i);
        blocks.push_back({p, size});
    }

    for (std::uint32_t i = 0; i < blocks.size(); ++i)
    {
        EXPECT_TRUE(CheckPattern(blocks[i].ptr, blocks[i].size, i)) << "block " << i << " が壊れています";
    }

    // 確保と逆の順番で解放する（スタックアロケータでも正しい順番）
    for (auto it = blocks.rbegin(); it != blocks.rend(); ++it)
    {
        this->Allocator().Deallocate(it->ptr);
    }
}

// nullptr の解放は何もしない
TYPED_TEST_P(AllocatorConformanceTest, DeallocateNullIsNoOp)
{
    this->Allocator().Deallocate(nullptr);

    void* p = this->Allocator().Allocate(16, kDefaultAlignment);
    EXPECT_NE(p, nullptr);
    this->Allocator().Deallocate(p);
}

// 確保と解放を何度繰り返しても、メモリが減っていかない（個別に解放できるアロケータのみ）
TYPED_TEST_P(AllocatorConformanceTest, RepeatedAllocateDeallocateDoesNotLeak)
{
    if constexpr (!TypeParam::kCanDeallocate)
    {
        GTEST_SKIP() << "個別の解放でメモリを再利用しないアロケータです";
    }
    else
    {
        for (int i = 0; i < 100'000; ++i)
        {
            void* p = this->Allocator().Allocate(64, kDefaultAlignment);
            ASSERT_NE(p, nullptr) << i << " 回目で失敗しました";
            this->Allocator().Deallocate(p);
        }
    }
}

// 容量を使い切ると nullptr を返す（クラッシュしない）
TYPED_TEST_P(AllocatorConformanceTest, ReturnsNullWhenExhausted)
{
    if constexpr (TypeParam::kCapacity == 0)
    {
        GTEST_SKIP() << "容量の上限がないアロケータです";
    }
    else
    {
        constexpr std::size_t kBlockSize = 1024;
        constexpr std::size_t kMaxAttempts = TypeParam::kCapacity / kBlockSize + 16;

        bool exhausted = false;
        for (std::size_t i = 0; i < kMaxAttempts; ++i)
        {
            if (this->Allocator().Allocate(kBlockSize, kDefaultAlignment) == nullptr)
            {
                exhausted = true;
                break;
            }
        }
        EXPECT_TRUE(exhausted);
        EXPECT_EQ(this->Allocator().Allocate(kBlockSize, kDefaultAlignment), nullptr);
    }
}

// Owns は自分が返したポインタにだけ true を返す（OwningAllocator のみ）
TYPED_TEST_P(AllocatorConformanceTest, OwnsOnlyItsOwnMemory)
{
    using A = std::remove_reference_t<decltype(this->Allocator())>;
    if constexpr (!OwningAllocator<A>)
    {
        GTEST_SKIP() << "Owns を持たないアロケータです";
    }
    else
    {
        void* p = this->Allocator().Allocate(32, kDefaultAlignment);
        ASSERT_NE(p, nullptr);
        EXPECT_TRUE(this->Allocator().Owns(p));

        int local = 0;
        EXPECT_FALSE(this->Allocator().Owns(&local));
        this->Allocator().Deallocate(p);
    }
}

// Reset の後は、また確保できる（ResettableAllocator のみ）
TYPED_TEST_P(AllocatorConformanceTest, CanAllocateAfterReset)
{
    using A = std::remove_reference_t<decltype(this->Allocator())>;
    if constexpr (!ResettableAllocator<A>)
    {
        GTEST_SKIP() << "Reset を持たないアロケータです";
    }
    else
    {
        for (int i = 0; i < 100; ++i)
        {
            ASSERT_NE(this->Allocator().Allocate(64, kDefaultAlignment), nullptr);
        }
        this->Allocator().Reset();

        void* p = this->Allocator().Allocate(64, kDefaultAlignment);
        ASSERT_NE(p, nullptr);
        FillPattern(p, 64, 1);
        EXPECT_TRUE(CheckPattern(p, 64, 1));
    }
}

REGISTER_TYPED_TEST_SUITE_P(AllocatorConformanceTest,
                            ReturnsAlignedWritableMemory,
                            LiveBlocksDoNotOverlap,
                            DeallocateNullIsNoOp,
                            RepeatedAllocateDeallocateDoesNotLeak,
                            ReturnsNullWhenExhausted,
                            OwnsOnlyItsOwnMemory,
                            CanAllocateAfterReset);

} // namespace gmem::test
