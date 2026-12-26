#include "ImageQuality.h"

#include <CppUnitTest.h>

#include <cmath>
#include <cstddef>
#include <vector>

using namespace Microsoft::VisualStudio::CppUnitTestFramework;

TEST_CLASS(ImageQualityTests)
{
public:
    TEST_METHOD(SameImagesAreInfinitelyClose)
    {
        const Image image{2, 1, std::vector<std::byte>(8, std::byte{100})};
        Assert::IsTrue(std::isinf(Psnr(image, image)));
    }

    TEST_METHOD(LargestDifferenceIsZeroDecibels)
    {
        const Image black{2, 1, std::vector<std::byte>(8, std::byte{0})};
        const Image white{2, 1, std::vector<std::byte>(8, std::byte{255})};
        Assert::AreEqual(0.0, Psnr(black, white), 1e-9);
    }

    TEST_METHOD(IgnoresOpacity)
    {
        const Image first{1, 1, {std::byte{1}, std::byte{2}, std::byte{3}, std::byte{0}}};
        const Image second{1, 1, {std::byte{1}, std::byte{2}, std::byte{3}, std::byte{255}}};
        Assert::IsTrue(std::isinf(Psnr(first, second)));
    }
};
