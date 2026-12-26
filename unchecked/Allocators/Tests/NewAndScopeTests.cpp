#include "TestUtil.h"

#include "gmem/GlobalNewHook.h"
#include "gmem/LinearAllocator.h"
#include "gmem/New.h"
#include "gmem/ScopeStack.h"
#include "gmem/SizeLiterals.h"
#include "gmem/TlsfAllocator.h"

#include <gtest/gtest.h>

#include <string>
#include <vector>

// テストの実行ファイル全体で、グローバルな new / delete を置き換える（この行はプログラムに1つだけ）
GMEM_DEFINE_GLOBAL_NEW_HOOKS()

using namespace gmem::literals;

namespace {

// 生きているオブジェクトの数を数える
struct Tracked
{
    static inline int s_alive = 0;
    static inline std::vector<int>* s_destroyOrder = nullptr;

    int id;
    std::string name; // デストラクタが必要な型にするため

    explicit Tracked(int i) : id(i), name("tracked object with a long name " + std::to_string(i)) { ++s_alive; }
    ~Tracked()
    {
        --s_alive;
        if (s_destroyOrder != nullptr)
        {
            s_destroyOrder->push_back(id);
        }
    }
};

struct Base
{
    virtual ~Base() = default;
    int baseValue = 1;
};

struct Mixin
{
    virtual ~Mixin() = default;
    double mixinValue = 2.0;
};

// 多重継承：Mixin の部分は、オブジェクトの先頭ではない位置にある
struct Derived : Base, Mixin
{
    static inline int s_destroyed = 0;
    ~Derived() override { ++s_destroyed; }
    char payload[64]{};
};

class NewTest : public ::testing::Test
{
protected:
    NewTest() : m_buffer(1_MiB), m_heap(m_buffer.data(), m_buffer.size()) {}

    std::vector<std::byte> m_buffer;
    gmem::TlsfAllocator m_heap;
};

} // namespace

//------------------------------------------------------------------------------
// New / Delete
//------------------------------------------------------------------------------

TEST_F(NewTest, NewAndDelete)
{
    Tracked* t = gmem::New<Tracked>(m_heap, 7);
    ASSERT_NE(t, nullptr);
    EXPECT_EQ(t->id, 7);
    EXPECT_EQ(Tracked::s_alive, 1);
    gmem::Delete(m_heap, t);
    EXPECT_EQ(Tracked::s_alive, 0);
    EXPECT_EQ(m_heap.GetStats().usedBlocks, 0u);
}

TEST_F(NewTest, DeleteThroughSecondaryBaseFreesWholeObject)
{
    Derived* derived = gmem::New<Derived>(m_heap);
    Mixin* mixin = derived; // 多重継承の2番目の基底クラス：アドレスがずれる
    ASSERT_NE(static_cast<void*>(mixin), static_cast<void*>(derived));

    gmem::Delete(m_heap, mixin); // オブジェクト全体の先頭を求めて解放する
    EXPECT_EQ(Derived::s_destroyed, 1);
    EXPECT_EQ(m_heap.GetStats().usedBlocks, 0u);
    EXPECT_TRUE(m_heap.Validate());
}

TEST_F(NewTest, ArraysRememberTheirCount)
{
    Tracked::s_alive = 0;
    // Tracked は既定のコンストラクタを持たないので、ここでは int と string の配列で確かめる
    int* numbers = gmem::NewArray<int>(m_heap, 100);
    ASSERT_NE(numbers, nullptr);
    EXPECT_EQ(gmem::ArrayCount(numbers), 100u);
    EXPECT_EQ(numbers[99], 0); // 値初期化される
    gmem::DeleteArray(m_heap, numbers);

    std::string* strings = gmem::NewArray<std::string>(m_heap, 10);
    for (int i = 0; i < 10; ++i)
    {
        strings[i] = "string number " + std::to_string(i) + " which is long enough to allocate";
    }
    gmem::DeleteArray(m_heap, strings); // 要素ごとにデストラクタが呼ばれる
    EXPECT_EQ(m_heap.GetStats().usedBlocks, 0u);
}

TEST_F(NewTest, OverAlignedArray)
{
    struct alignas(64) Vec4
    {
        float v[16];
    };
    Vec4* vectors = gmem::NewArray<Vec4>(m_heap, 8);
    ASSERT_NE(vectors, nullptr);
    EXPECT_TRUE(gmem::IsAligned(vectors, 64));
    EXPECT_EQ(gmem::ArrayCount(vectors), 8u);
    gmem::DeleteArray(m_heap, vectors);
    EXPECT_EQ(m_heap.GetStats().usedBlocks, 0u);
}

TEST_F(NewTest, UniquePtrReturnsToAllocator)
{
    {
        auto t = gmem::MakeUnique<Tracked>(m_heap, 3);
        ASSERT_NE(t, nullptr);
        EXPECT_EQ(Tracked::s_alive, 1);
        EXPECT_EQ(m_heap.GetStats().usedBlocks, 1u);
    }
    EXPECT_EQ(Tracked::s_alive, 0);
    EXPECT_EQ(m_heap.GetStats().usedBlocks, 0u);
}

//------------------------------------------------------------------------------
// ScopeStack
//------------------------------------------------------------------------------

TEST(ScopeStackTest, DestroysObjectsInReverseOrderAndRewinds)
{
    std::vector<std::byte> buffer(64_KiB);
    gmem::LinearAllocator linear(buffer.data(), buffer.size());
    std::vector<int> order;
    Tracked::s_destroyOrder = &order;
    {
        gmem::ScopeStack scope(linear);
        (void)scope.New<Tracked>(1);
        (void)scope.New<Tracked>(2);
        (void)scope.New<Tracked>(3);
        EXPECT_EQ(Tracked::s_alive, 3);
        EXPECT_GT(linear.Used(), 0u);
    }
    Tracked::s_destroyOrder = nullptr;
    EXPECT_EQ(Tracked::s_alive, 0);
    EXPECT_EQ(order, (std::vector<int>{3, 2, 1})); // 作ったのと逆の順番で壊される
    EXPECT_EQ(linear.Used(), 0u);
}

TEST(ScopeStackTest, TrivialTypesNeedNoFinalizer)
{
    std::vector<std::byte> buffer(64_KiB);
    gmem::LinearAllocator linear(buffer.data(), buffer.size());
    gmem::ScopeStack scope(linear);
    (void)scope.New<int>(5);
    EXPECT_EQ(linear.Used(), sizeof(int)); // 後片付けの記録がない
}

TEST(ScopeStackTest, NestedScopes)
{
    std::vector<std::byte> buffer(64_KiB);
    gmem::LinearAllocator linear(buffer.data(), buffer.size());
    {
        gmem::ScopeStack outer(linear);
        (void)outer.New<Tracked>(1);
        {
            gmem::ScopeStack inner(linear); // 外側のスコープの続きから始まる
            (void)inner.New<Tracked>(2);
            EXPECT_EQ(Tracked::s_alive, 2);
        }
        EXPECT_EQ(Tracked::s_alive, 1); // 内側のスコープの分だけ壊された
    }
    EXPECT_EQ(Tracked::s_alive, 0);
}

//------------------------------------------------------------------------------
// グローバルな new の検出
//------------------------------------------------------------------------------

TEST(GlobalNewHookTest, CountsGlobalNew)
{
    const auto before = gmem::GlobalNewCount();
    auto* p = new int(42);
    delete p;
    EXPECT_GT(gmem::GlobalNewCount(), before);
}

TEST(GlobalNewHookTest, ForbiddenScopeReportsGlobalNew)
{
    GMEM_SKIP_IF_ASSERTS_DISABLED();
    gmem::test::ScopedAssertCatcher catcher;
    {
        gmem::ScopedForbidGlobalNew forbid;
        std::vector<int> values; // std::vector は既定で new を使う
        values.push_back(1);
    }
    EXPECT_GE(catcher.Count(), 1);
}

TEST(GlobalNewHookTest, OwnAllocatorsAreAllowedInForbiddenScope)
{
    GMEM_SKIP_IF_ASSERTS_DISABLED();
    std::vector<std::byte> buffer(64_KiB); // 禁止の範囲の外で用意する
    gmem::LinearAllocator linear(buffer.data(), buffer.size());

    gmem::test::ScopedAssertCatcher catcher;
    {
        gmem::ScopedForbidGlobalNew forbid;
        gmem::ScopeStack scope(linear);
        (void)scope.New<int>(1); // 本書のアロケータは new を使わない
        (void)gmem::NewArray<float>(linear, 100);
    }
    EXPECT_EQ(catcher.Count(), 0);
}
