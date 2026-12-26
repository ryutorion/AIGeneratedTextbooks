#include "Visibility.h"

#include <CppUnitTest.h>

#include <numbers>

using namespace Microsoft::VisualStudio::CppUnitTestFramework;

TEST_CLASS(VisibilityTests)
{
public:
    TEST_METHOD(SphereAgainstView)
    {
        // 原点から+zを見る。視野は縦も横も90度なので、z=10では上下左右に10まで写る。
        const Float4x4 view = Perspective(std::numbers::pi_v<float> / 2.0f, 1.0f, 0.5f);
        Assert::IsTrue(IsSphereVisible(view, {0, 0, 10}, 1.0f));
        Assert::IsTrue(IsSphereVisible(view, {11, 0, 10}, 1.0f)); // 中心は外でも、端が入る
        Assert::IsFalse(IsSphereVisible(view, {12, 0, 10}, 1.0f));
        Assert::IsFalse(IsSphereVisible(view, {0, -12, 10}, 1.0f));
        Assert::IsFalse(IsSphereVisible(view, {0, 0, -10}, 1.0f)); // 後ろ
        Assert::IsTrue(IsSphereVisible(view, {0, 0, 0}, 1.0f));    // カメラを囲む
        Assert::IsTrue(IsSphereVisible(view, {0, 0, 5000}, 1.0f)); // どんなに遠くても写る
    }
};
