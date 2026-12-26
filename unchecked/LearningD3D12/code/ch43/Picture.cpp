#include "Picture.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <utility>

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

// 位置ごとに決まる、-1から1の乱数。
float Random(std::uint32_t x, std::uint32_t y, std::uint32_t seed)
{
    std::uint32_t value = x * 0x8DA6B343u ^ y * 0xD8163841u ^ seed * 0xCB1AB31Fu;
    value = (value ^ value >> 15) * 0x2C1B3C6Du;
    value = (value ^ value >> 12) * 0x297A2D39u;
    return static_cast<float>(value >> 8) / 8388608.0f - 1.0f;
}

// 格子の点の乱数を、なめらかにつないだむら。1マスはcell画素。
float Noise(std::uint32_t x, std::uint32_t y, std::uint32_t cell, std::uint32_t seed)
{
    const auto fade = [cell](std::uint32_t position)
    {
        const float t = static_cast<float>(position % cell) / static_cast<float>(cell);
        return t * t * (3.0f - 2.0f * t);
    };
    const std::uint32_t left = x / cell;
    const std::uint32_t top = y / cell;
    const float u = fade(x);
    const float upper = std::lerp(Random(left, top, seed), Random(left + 1, top, seed), u);
    const float lower = std::lerp(Random(left, top + 1, seed), Random(left + 1, top + 1, seed), u);
    return std::lerp(upper, lower, fade(y));
}

// sRGBの値と、光の量を行き来する。
float ToLinear(std::byte value)
{
    static const std::array<float, 256> table = []
    {
        std::array<float, 256> values{};
        for (std::size_t i = 0; i < values.size(); ++i)
        {
            const float x = static_cast<float>(i) / 255.0f;
            values[i] = x <= 0.04045f ? x / 12.92f : std::pow((x + 0.055f) / 1.055f, 2.4f);
        }
        return values;
    }();
    return table[static_cast<std::size_t>(value)];
}

std::byte ToSrgb(float value)
{
    const float x = value <= 0.0031308f ? value * 12.92f : 1.055f * std::pow(value, 1.0f / 2.4f) - 0.055f;
    return static_cast<std::byte>(std::clamp(x, 0.0f, 1.0f) * 255.0f + 0.5f);
}
} // namespace

Image MakePicture(int number, UINT size)
{
    Image image{.width = size, .height = size};
    image.pixels.resize(std::size_t{size} * size * Image::BytesPerPixel);
    const float step = 1.0f / static_cast<float>(size);
    const std::uint32_t seed = static_cast<std::uint32_t>(number);
    std::array<float, 3> base{};
    for (std::size_t channel = 0; channel < base.size(); ++channel)
    {
        base[channel] = 0.5f + 0.3f * std::sin(static_cast<float>(number) * 0.7f + static_cast<float>(channel) * 2.0944f);
    }

    std::byte* pixel = image.pixels.data();
    for (UINT y = 0; y < size; ++y)
    {
        const float v = (static_cast<float>(y) + 0.5f) * step;
        for (UINT x = 0; x < size; ++x)
        {
            const float u = (static_cast<float>(x) + 0.5f) * step;
            const float distance = (u - 0.5f) * (u - 0.5f) + (v - 0.5f) * (v - 0.5f); // 最大で0.5
            const float shade = 0.12f * Noise(x, y, 128, seed) + 0.08f * Noise(x, y, 16, seed) + 0.04f * Noise(x, y, 3, seed);
            const float wave = 0.15f * std::sin(distance * 100.0f) + shade;
            const bool isDigit = distance < 0.1f && IsOnDigit(number, u, v); // 数字は中央だけにある
            for (std::size_t channel = 0; channel < 3; ++channel)
            {
                const float value = isDigit ? 0.95f + 0.2f * shade : base[channel] + wave;
                *pixel++ = static_cast<std::byte>(std::clamp(value, 0.0f, 1.0f) * 255.0f);
            }
            *pixel++ = std::byte{255};
        }
    }
    return image;
}

std::vector<Image> MakeMips(Image image)
{
    std::vector<Image> mips;
    mips.push_back(std::move(image));
    while (mips.back().width > 1)
    {
        const Image& source = mips.back();
        Image half{.width = source.width / 2, .height = source.height / 2};
        half.pixels.reserve(source.pixels.size() / 4);
        const std::size_t rowSize = std::size_t{source.width} * Image::BytesPerPixel;
        for (UINT y = 0; y < half.height; ++y)
        {
            for (UINT x = 0; x < half.width; ++x)
            {
                const std::byte* corner = source.pixels.data() + y * 2 * rowSize + std::size_t{x} * 2 * Image::BytesPerPixel;
                for (std::size_t channel = 0; channel < 3; ++channel)
                {
                    // 平均は、光の量に直してから取る（第19章）。
                    const std::byte* upper = corner + channel;
                    const std::byte* lower = upper + rowSize;
                    half.pixels.push_back(ToSrgb((ToLinear(upper[0]) + ToLinear(upper[4]) + ToLinear(lower[0]) + ToLinear(lower[4])) / 4.0f));
                }
                half.pixels.push_back(std::byte{255});
            }
        }
        mips.push_back(std::move(half));
    }
    return mips;
}
