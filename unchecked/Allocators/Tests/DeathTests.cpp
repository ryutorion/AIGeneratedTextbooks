// アサートが失敗してプログラムが止まること（Death Test）の確認。
// Death Test は文を子プロセスで実行し、子プロセスが異常終了することと、
// 標準エラー出力が正規表現に一致することを確かめる。

#include "TestUtil.h"

#include "gmem/Alignment.h"
#include "gmem/SizeLiterals.h"
#include "gmem/VirtualMemory.h"

#include <gtest/gtest.h>

using namespace gmem::literals;

// 慣習として、Death Test のテストスイート名は "DeathTest" で終える。
// GoogleTest は、名前が DeathTest で終わるスイートを他のテストより先に実行する。

TEST(AssertDeathTest, FailedAssertAbortsWithMessage)
{
    GMEM_SKIP_IF_ASSERTS_DISABLED();
    EXPECT_DEATH(GMEM_ASSERT(1 + 1 == 3, "custom message"), "1 \\+ 1 == 3");
    EXPECT_DEATH(GMEM_ASSERT(false, "custom message"), "custom message");
}

TEST(AssertDeathTest, AlignUpWithNonPowerOfTwo)
{
    GMEM_SKIP_IF_ASSERTS_DISABLED();
    EXPECT_DEATH((void)gmem::AlignUp(std::size_t{100}, 3), "IsPowerOfTwo\\(alignment\\)");
}

TEST(AssertDeathTest, UnreachableAborts)
{
    // GMEM_UNREACHABLE はアサートが無効でも未定義動作になるので、有効なときだけ確かめる
    GMEM_SKIP_IF_ASSERTS_DISABLED();
    EXPECT_DEATH(GMEM_UNREACHABLE(), "");
}

TEST(VirtualMemoryDeathTest, DecommitOutOfRange)
{
    GMEM_SKIP_IF_ASSERTS_DISABLED();
    auto memory = gmem::VirtualMemory::Reserve(64_KiB);
    ASSERT_TRUE(memory.has_value());
    EXPECT_DEATH(memory->Decommit(0, 128_KiB), "Decommit");
}

TEST(VirtualMemoryDeathTest, AccessToReservedPageCrashes)
{
    // アサートではなく、OS のアクセス違反で止まる。すべての構成で確かめられる
    auto memory = gmem::VirtualMemory::Reserve(64_KiB);
    ASSERT_TRUE(memory.has_value());
    volatile std::byte* p = memory->Base();
    EXPECT_DEATH(*p = std::byte{1}, "");
}

//------------------------------------------------------------------------------
// ScopedAssertCatcher を使うと、プロセスを止めずにアサートの失敗を数えられる
//------------------------------------------------------------------------------

TEST(ScopedAssertCatcherTest, CountsFailures)
{
    GMEM_SKIP_IF_ASSERTS_DISABLED();
    gmem::test::ScopedAssertCatcher catcher;

    GMEM_ASSERT(true);
    EXPECT_EQ(catcher.Count(), 0);

    [[maybe_unused]] const auto aligned = gmem::AlignUp(std::size_t{100}, 3);
    EXPECT_EQ(catcher.Count(), 1);
}
