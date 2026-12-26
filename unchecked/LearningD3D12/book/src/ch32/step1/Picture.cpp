#include "Picture.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>

namespace
{
// 3×5のマス目で表した数字。上の行から3ビットずつ、左が上の桁。
constexpr std::array<std::uint32_t, 10> Digits{0b111'101'101'101'111, 0b010'110'010'010'111, 0b111'001'111'100'111,
                                               0b111'001'111'001'111, 0b101'101'111'001'001, 0b111'100'111'001'111,
                                               0b111'100'111'101'111, 0b111'001'001'001'001, 0b111'101'111'101'111,
                                               0b111'101'111'001'111};

// 絵の中を0から1で表した位置が、2桁の数字の上にあるか。
bool IsOnDigit(int number, float u, float v)
{
    const int column = static_cast<int>(std::floor((u - 0.29f) / 0.06f)); // 2桁と間の1列で、7列
    const int row = static_cast<int>(std::floor((v - 0.35f) / 0.06f));
    if (column < 0 || column >= 7 || column == 3 || row < 0 || row >= 5)
    {
        return false;
    }
    const int digit = column < 3 ? number / 10 % 10 : number % 10;
    const int bit = 14 - (row * 3 + column % 4);
    return (Digits[static_cast<std::size_t>(digit)] >> bit & 1) != 0;
}
} // namespace

Image MakePicture(int number, UINT size, WorkerPool& workers)
{
    // 中心からの距離で色が変わる、256色の表。
    std::array<std::uint32_t, 256> colors{};
    for (std::size_t i = 0; i < colors.size(); ++i)
    {
        const float wave = std::sin(static_cast<float>(i) * 0.1963f); // 256で8周する
        for (std::size_t channel = 0; channel < 3; ++channel)
        {
            const float hue = static_cast<float>(number) * 0.7f + static_cast<float>(channel) * 2.0944f;
            const float value = 0.5f + 0.3f * std::sin(hue) + 0.15f * wave;
            colors[i] |= static_cast<std::uint32_t>(std::clamp(value, 0.0f, 1.0f) * 255.0f) << (channel * 8);
        }
        colors[i] |= 0xFF000000; // 不透明
    }

    Image image{.width = size, .height = size};
    image.pixels.resize(std::size_t{size} * size * Image::BytesPerPixel);
    constexpr std::size_t bands = 32; // 行を32の帯に分けて、手分けする
    workers.Run(bands,
                [&](std::size_t band)
                {
                    const float step = 1.0f / static_cast<float>(size);
                    const std::size_t rowBytes = std::size_t{size} * Image::BytesPerPixel;
                    std::vector<std::uint32_t> row(size);
                    for (std::size_t y = size * band / bands; y < size * (band + 1) / bands; ++y)
                    {
                        const float v = (static_cast<float>(y) + 0.5f) * step;
                        for (UINT x = 0; x < size; ++x)
                        {
                            const float u = (static_cast<float>(x) + 0.5f) * step;
                            const float distance = (u - 0.5f) * (u - 0.5f) + (v - 0.5f) * (v - 0.5f); // 最大で0.5
                            row[x] = colors[static_cast<std::size_t>(distance * 510.0f)];
                            if (distance < 0.1f && IsOnDigit(number, u, v)) // 数字は中央だけにある
                            {
                                row[x] = 0xFFFAFAFA;
                            }
                        }
                        std::memcpy(image.pixels.data() + y * rowBytes, row.data(), rowBytes);
                    }
                });
    return image;
}
