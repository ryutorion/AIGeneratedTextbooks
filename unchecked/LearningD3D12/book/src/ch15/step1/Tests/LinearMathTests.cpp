#include "LinearMath.h"

#include <CppUnitTest.h>

using namespace Microsoft::VisualStudio::CppUnitTestFramework;

namespace
{
constexpr float Tolerance = 1e-5f;

void AreClose(const Float3& expected, const Float3& actual)
{
    Assert::AreEqual(expected.x, actual.x, Tolerance, L"x");
    Assert::AreEqual(expected.y, actual.y, Tolerance, L"y");
    Assert::AreEqual(expected.z, actual.z, Tolerance, L"z");
}
} // namespace

TEST_CLASS(VectorTests)
{
public:
    TEST_METHOD(DotIsZeroForRightAngle)
    {
        Assert::AreEqual(0.0f, Dot({1, 0, 0}, {0, 5, 0}));
        Assert::AreEqual(32.0f, Dot({1, 2, 3}, {4, 5, 6}));
    }

    TEST_METHOD(CrossFollowsAxisOrder)
    {
        AreClose({0, 0, 1}, Cross({1, 0, 0}, {0, 1, 0})); // x × y = z
        AreClose({1, 0, 0}, Cross({0, 1, 0}, {0, 0, 1})); // y × z = x
        AreClose({0, 0, -1}, Cross({0, 1, 0}, {1, 0, 0})); // 順番を逆にすると、向きも逆
    }

    TEST_METHOD(CrossIsPerpendicularToBoth)
    {
        constexpr Float3 a{1, 2, 3};
        constexpr Float3 b{-2, 0.5f, 4};
        Assert::AreEqual(0.0f, Dot(a, Cross(a, b)), Tolerance);
        Assert::AreEqual(0.0f, Dot(b, Cross(a, b)), Tolerance);
    }

    TEST_METHOD(NormalizeMakesUnitLength)
    {
        AreClose({0.6f, 0, 0.8f}, Normalize({3, 0, 4}));
        Assert::AreEqual(1.0f, Length(Normalize({1, 2, 3})), Tolerance);
    }
};
