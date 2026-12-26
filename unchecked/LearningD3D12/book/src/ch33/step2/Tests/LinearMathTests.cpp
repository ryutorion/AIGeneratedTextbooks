#include "Camera.h"
#include "LinearMath.h"

#include <CppUnitTest.h>

#include <cstddef>
#include <numbers>

using namespace Microsoft::VisualStudio::CppUnitTestFramework;

namespace
{
constexpr float Tolerance = 1e-5f;
constexpr float RightAngle = std::numbers::pi_v<float> / 2.0f;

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

TEST_CLASS(MatrixTests)
{
public:
    TEST_METHOD(QuaternionMatchesAxisRotation)
    {
        // y軸の周りに90度。クォータニオンには、半分の角度を使う。
        const float s = std::sin(RightAngle / 2.0f);
        const float c = std::cos(RightAngle / 2.0f);
        AreClose(TransformPoint({1, 2, 3}, RotationY(RightAngle)),
                 TransformPoint({1, 2, 3}, RotationQuaternion({0, s, 0, c})));
        AreClose({0, 1, 0}, TransformPoint({1, 0, 0}, RotationQuaternion({0, 0, s, c})));
    }

    TEST_METHOD(IdentityChangesNothing)
    {
        AreClose({1, 2, 3}, TransformPoint({1, 2, 3}, Identity()));
        const Float4x4 m = Translation({4, 5, 6}) * Identity();
        AreClose({5, 7, 9}, TransformPoint({1, 2, 3}, m));
    }

    TEST_METHOD(TranslationMovesPointsOnly)
    {
        AreClose({11, 22, 33}, TransformPoint({1, 2, 3}, Translation({10, 20, 30})));
        AreClose({1, 2, 3}, TransformDirection({1, 2, 3}, Translation({10, 20, 30})));
    }

    TEST_METHOD(RotationTurnsTowardNextAxis)
    {
        AreClose({0, 1, 0}, TransformPoint({1, 0, 0}, RotationZ(RightAngle))); // xからyへ
        AreClose({0, 0, 1}, TransformPoint({0, 1, 0}, RotationX(RightAngle))); // yからzへ
        AreClose({1, 0, 0}, TransformPoint({0, 0, 1}, RotationY(RightAngle))); // zからxへ
    }

    TEST_METHOD(ProductAppliesLeftFirst)
    {
        // 回してから動かすのと、動かしてから回すのは、別の結果になる。
        AreClose({10, 1, 0}, TransformPoint({1, 0, 0}, RotationZ(RightAngle) * Translation({10, 0, 0})));
        AreClose({0, 11, 0}, TransformPoint({1, 0, 0}, Translation({10, 0, 0}) * RotationZ(RightAngle)));
    }

    TEST_METHOD(ProductMatchesStepByStep)
    {
        const Float4x4 a = Scaling({2, 3, 4});
        const Float4x4 b = RotationY(0.7f);
        const Float4x4 c = Translation({-1, 5, 2});
        const Float3 step = TransformPoint(TransformPoint(TransformPoint({1, 2, 3}, a), b), c);
        AreClose(step, TransformPoint({1, 2, 3}, a * b * c));
        AreClose(step, TransformPoint({1, 2, 3}, a * (b * c)));
    }

    TEST_METHOD(MemoryIsRowMajor)
    {
        // 平行移動は、4行目。メモリでは12番目から並ぶ。
        const Float4x4 m = Translation({7, 8, 9});
        const float* values = &m.m[0][0];
        Assert::AreEqual(7.0f, values[12]);
        Assert::AreEqual(8.0f, values[13]);
        Assert::AreEqual(9.0f, values[14]);
        Assert::AreEqual(std::size_t{64}, sizeof(Float4x4));
    }
};

TEST_CLASS(ProjectionTests)
{
public:
    TEST_METHOD(OrthographicKeepsSize)
    {
        const Float4x4 projection = Orthographic(20, 10, 50);
        AreClose({1, 1, 1}, ProjectPoint({10, 5, 0}, projection));
        AreClose({1, 1, 0}, ProjectPoint({10, 5, 50}, projection)); // 遠くても、同じ大きさ
    }

    TEST_METHOD(LookToFacesForward)
    {
        const Float3 forward = Normalize({1, -2, 3});
        AreClose({0, 0, 1}, TransformDirection(forward, LookTo(forward)));
        AreClose({0, 0, 1}, TransformDirection({0, 0, 1}, LookTo({0, 0, 1})));
        AreClose({1, 0, 0}, TransformDirection({1, 0, 0}, LookTo({0, 0, 1})));
    }

    TEST_METHOD(DepthIsReversed)
    {
        const Float4x4 m = Perspective(RightAngle, 1.0f, 0.5f);
        AreClose({0, 0, 1}, ProjectPoint({0, 0, 0.5f}, m));
        AreClose({0, 0, 0.005f}, ProjectPoint({0, 0, 100.0f}, m)); // near ÷ 奥行き
    }

    TEST_METHOD(FarPointsStayDistinct)
    {
        // 1万の遠さで、0.01だけ離れた2点を区別できる。
        const Float4x4 m = Perspective(RightAngle, 1.0f, 0.1f);
        Assert::IsTrue(ProjectPoint({0, 0, 10000.0f}, m).z > ProjectPoint({0, 0, 10000.01f}, m).z);
    }

    TEST_METHOD(FieldOfViewReachesEdge)
    {
        // 画角90度なら、奥行き10で、上に10の点が画面の上端に来る。
        const Float4x4 m = Perspective(RightAngle, 2.0f, 0.5f);
        Assert::AreEqual(1.0f, ProjectPoint({0, 10, 10}, m).y, Tolerance);
        Assert::AreEqual(1.0f, ProjectPoint({20, 0, 10}, m).x, Tolerance);
    }

    TEST_METHOD(TwiceAsFarIsHalfAsLarge)
    {
        const Float4x4 m = Perspective(RightAngle, 1.0f, 0.5f);
        Assert::AreEqual(ProjectPoint({1, 0, 5}, m).x / 2.0f, ProjectPoint({1, 0, 10}, m).x, Tolerance);
    }
};

TEST_CLASS(CameraTests)
{
public:
    TEST_METHOD(ViewPutsCameraAtOrigin)
    {
        const Camera camera({3, 4, 5}, 0.7f, 0.3f);
        AreClose({0, 0, 0}, TransformPoint({3, 4, 5}, camera.View()));
    }

    TEST_METHOD(ForwardBecomesPlusZ)
    {
        const Camera camera({3, 4, 5}, 0.7f, 0.3f);
        AreClose({0, 0, 2}, TransformPoint(camera.Position() + camera.Forward() * 2.0f, camera.View()));
    }

    TEST_METHOD(TurnRightLooksTowardPlusX)
    {
        Camera camera({0, 0, 0}, 0.0f, 0.0f);
        camera.Turn(RightAngle, 0.0f);
        AreClose({1, 0, 0}, camera.Forward());
        camera.Move({0, 0, 2}); // 前へ2
        AreClose({2, 0, 0}, camera.Position());
    }

    TEST_METHOD(PitchStopsBeforeVertical)
    {
        Camera camera({0, 0, 0}, 0.0f, 0.0f);
        camera.Turn(0.0f, 100.0f);
        Assert::IsTrue(camera.Forward().y > -1.0f && camera.Forward().z > 0.0f);
    }
};
