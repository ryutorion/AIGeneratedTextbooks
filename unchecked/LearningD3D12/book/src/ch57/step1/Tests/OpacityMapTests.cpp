#include "Leaves.h"
#include "OpacityMap.h"

#include <CppUnitTest.h>

#include <array>
#include <cmath>

using namespace Microsoft::VisualStudio::CppUnitTestFramework;

namespace
{
constexpr UvTriangle Corner{{{0.0f, 0.0f}, {1.0f, 0.0f}, {0.0f, 1.0f}}};

float Area(const UvTriangle& t)
{
    return std::abs((t[1][0] - t[0][0]) * (t[2][1] - t[0][1]) - (t[2][0] - t[0][0]) * (t[1][1] - t[0][1])) / 2.0f;
}

// GPUの線形補間と同じ計算。
float SampleAlpha(const Image& image, float u, float v)
{
    const float x = u * static_cast<float>(image.width) - 0.5f;
    const float y = v * static_cast<float>(image.height) - 0.5f;
    const float fx = x - std::floor(x);
    const float fy = y - std::floor(y);
    const auto at = [&](int dx, int dy)
    {
        const int column = (static_cast<int>(std::floor(x)) + dx + static_cast<int>(image.width)) % static_cast<int>(image.width);
        const int row = (static_cast<int>(std::floor(y)) + dy + static_cast<int>(image.height)) % static_cast<int>(image.height);
        return static_cast<float>(image.pixels[(std::size_t{image.width} * row + column) * 4 + 3]) / 255.0f;
    };
    return (at(0, 0) * (1 - fx) + at(1, 0) * fx) * (1 - fy) + (at(0, 1) * (1 - fx) + at(1, 1) * fx) * fy;
}
} // namespace

TEST_CLASS(OpacityMapTests)
{
public:
    TEST_METHOD(FollowsOrderOfSpecification)
    {
        // 1回分けたときの、4つの重心。
        constexpr std::array<Uv, 4> expected{{{1 / 6.0f, 1 / 6.0f}, {1 / 3.0f, 1 / 3.0f}, {2 / 3.0f, 1 / 6.0f},
                                              {1 / 6.0f, 2 / 3.0f}}};
        std::size_t i = 0;
        Subdivide(Corner, 1,
                  [&](const UvTriangle& t)
                  {
                      Assert::AreEqual(expected[i][0], (t[0][0] + t[1][0] + t[2][0]) / 3.0f, 1.0e-5f);
                      Assert::AreEqual(expected[i][1], (t[0][1] + t[1][1] + t[2][1]) / 3.0f, 1.0e-5f);
                      ++i;
                  });
        Assert::AreEqual(expected.size(), i);
    }

    TEST_METHOD(SplitsIntoEqualNeighbors)
    {
        std::size_t count = 0;
        UvTriangle previous{};
        Subdivide(Corner, 4,
                  [&](const UvTriangle& t)
                  {
                      Assert::AreEqual(0.5f / 256.0f, Area(t), 1.0e-6f);
                      int shared = 0;
                      for (const Uv& a : t)
                      {
                          for (const Uv& b : previous)
                          {
                              shared += a == b ? 1 : 0;
                          }
                      }
                      Assert::IsTrue(count == 0 || shared >= 1); // 1つ前の三角形と、辺か角でつながる
                      previous = t;
                      ++count;
                  });
        Assert::AreEqual(std::size_t{256}, count);
    }

    TEST_METHOD(PacksTwoBitsFromLowEnd)
    {
        Image image{.width = 2, .height = 2, .pixels = std::vector<std::byte>(16, std::byte{255})};
        const OpacityMap solid = BakeOpacity(image, Corner, 2);
        Assert::AreEqual(std::size_t{4}, solid.bits.size());
        Assert::AreEqual(0x55, static_cast<int>(solid.bits[0])); // 01が4つ
        Assert::AreEqual(16u, solid.counts[static_cast<std::size_t>(MicroState::Opaque)]);
        image.pixels.assign(16, std::byte{0});
        Assert::AreEqual(0, static_cast<int>(BakeOpacity(image, Corner, 2).bits[0]));
    }

    TEST_METHOD(NeverLiesAboutLeaf)
    {
        // 「透明」「不透明」と言い切った所で、画像を読んで確かめる。
        const Image image = MakeLeafImage();
        Subdivide({{{0.0f, 0.0f}, {1.0f, 0.0f}, {1.0f, 1.0f}}}, 5,
                  [&](const UvTriangle& t)
                  {
                      const MicroState state = Classify(image, t);
                      if (state == MicroState::UnknownOpaque || state == MicroState::UnknownTransparent)
                      {
                          return;
                      }
                      for (int i = 0; i <= 8; ++i)
                      {
                          for (int j = 0; i + j <= 8; ++j)
                          {
                              const float b = static_cast<float>(i) / 8.0f;
                              const float c = static_cast<float>(j) / 8.0f;
                              const float a = 1.0f - b - c;
                              const float alpha = SampleAlpha(image, t[0][0] * a + t[1][0] * b + t[2][0] * c,
                                                              t[0][1] * a + t[1][1] * b + t[2][1] * c);
                              Assert::AreEqual(state == MicroState::Opaque, alpha >= 0.5f);
                          }
                      }
                  });
    }
};
