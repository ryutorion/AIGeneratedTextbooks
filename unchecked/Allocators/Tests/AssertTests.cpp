#include "gmem/Alignment.h"
#include "gmem/Assert.h"

#include <gtest/gtest.h>

#include <string>

namespace {

// アサートの失敗を記録するだけのハンドラ
struct RecordedAssert
{
    int count = 0;
    std::string expression;
    std::string message;
    unsigned line = 0;
};

RecordedAssert g_recorded;

gmem::AssertAction RecordingHandler(const gmem::AssertInfo& info)
{
    ++g_recorded.count;
    g_recorded.expression = info.expression;
    g_recorded.message = info.message != nullptr ? info.message : "";
    g_recorded.line = static_cast<unsigned>(info.location.line());
    return gmem::AssertAction::Continue;
}

// テストの間だけハンドラを差し替える
class AssertTest : public ::testing::Test
{
protected:
    void SetUp() override
    {
#if !GMEM_ENABLE_ASSERTS
        GTEST_SKIP() << "この構成ではアサートが無効です";
#endif
        g_recorded = {};
        m_previous = gmem::SetAssertHandler(&RecordingHandler);
    }

    void TearDown() override
    {
        gmem::SetAssertHandler(m_previous);
    }

private:
    gmem::AssertHandler m_previous = nullptr;
};

} // namespace

TEST_F(AssertTest, PassingAssertDoesNothing)
{
    GMEM_ASSERT(1 + 1 == 2);
    EXPECT_EQ(g_recorded.count, 0);
}

TEST_F(AssertTest, FailingAssertCallsHandler)
{
    const unsigned expectedLine = __LINE__ + 1;
    GMEM_ASSERT(1 + 1 == 3);

    EXPECT_EQ(g_recorded.count, 1);
    EXPECT_EQ(g_recorded.expression, "1 + 1 == 3");
    EXPECT_EQ(g_recorded.message, "");
    EXPECT_EQ(g_recorded.line, expectedLine);
}

TEST_F(AssertTest, FailingAssertWithMessage)
{
    GMEM_ASSERT(false, "メッセージ付き");

    EXPECT_EQ(g_recorded.count, 1);
    EXPECT_EQ(g_recorded.message, "メッセージ付き");
}

TEST_F(AssertTest, AlignUpAssertsOnNonPowerOfTwo)
{
    [[maybe_unused]] const auto result = gmem::AlignUp(10, 3);
    EXPECT_EQ(g_recorded.count, 1);
}

namespace {

int DivideByPositive(int value, int divisor)
{
    GMEM_ASSUME(divisor > 0);
    return value / divisor;
}

enum class Shape
{
    Circle,
    Square,
};

const char* ShapeName(Shape shape)
{
    switch (shape)
    {
    case Shape::Circle:
        return "Circle";
    case Shape::Square:
        return "Square";
    }
    GMEM_UNREACHABLE();
}

} // namespace

TEST(AssumeTest, AssumeAndUnreachableCompileInEveryConfiguration)
{
    EXPECT_EQ(DivideByPositive(10, 2), 5);
    EXPECT_STREQ(ShapeName(Shape::Square), "Square");
}

TEST(AssertHandlerTest, SetNullRestoresDefaultHandler)
{
    const gmem::AssertHandler previous = gmem::SetAssertHandler(&RecordingHandler);
    EXPECT_EQ(gmem::GetAssertHandler(), &RecordingHandler);

    gmem::SetAssertHandler(nullptr);
    EXPECT_EQ(gmem::GetAssertHandler(), &gmem::DefaultAssertHandler);

    gmem::SetAssertHandler(previous);
}
