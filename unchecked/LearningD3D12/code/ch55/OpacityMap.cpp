#include "OpacityMap.h"

#include <algorithm>
#include <cmath>

namespace
{
Uv Middle(const Uv& a, const Uv& b)
{
    return {(a[0] + b[0]) / 2.0f, (a[1] + b[1]) / 2.0f};
}

int Alpha(const Image& image, int x, int y)
{
    const int width = static_cast<int>(image.width);
    const int height = static_cast<int>(image.height);
    const int wrappedX = (x % width + width) % width; // サンプラーのWRAPと同じ
    const int wrappedY = (y % height + height) % height;
    return static_cast<int>(image.pixels[(std::size_t{image.width} * wrappedY + wrappedX) * Image::BytesPerPixel + 3]);
}

constexpr int HalfAlpha = 128; // 0.5以上になる、いちばん小さい値
} // namespace

void Subdivide(const UvTriangle& triangle, std::uint32_t level, const std::function<void(const UvTriangle&)>& visit)
{
    if (level == 0)
    {
        visit(triangle);
        return;
    }
    const auto& [a, b, c] = triangle;
    const Uv ab = Middle(a, b);
    const Uv bc = Middle(b, c);
    const Uv ca = Middle(c, a);
    // 次の三角形と必ずつながるように、角の順番も入れ替える。順番は、仕様の図で決まっている。
    for (const UvTriangle& child : {UvTriangle{a, ab, ca}, UvTriangle{ca, bc, ab}, UvTriangle{ab, b, bc},
                                    UvTriangle{bc, ca, c}})
    {
        Subdivide(child, level - 1, visit);
    }
}

MicroState Classify(const Image& image, const UvTriangle& triangle)
{
    // 三角形を囲む長方形の中で、混ぜ合わせに使われるすべての画素を調べる。
    const auto [left, right] = std::minmax({triangle[0][0], triangle[1][0], triangle[2][0]});
    const auto [top, bottom] = std::minmax({triangle[0][1], triangle[1][1], triangle[2][1]});
    constexpr float margin = 1.0f / 64.0f; // GPUが位置を丸める分の余裕。画素の幅が単位
    const auto low = [](float uv, UINT size)
    { return static_cast<int>(std::floor(uv * static_cast<float>(size) - 0.5f - margin)); };
    const auto high = [](float uv, UINT size)
    { return static_cast<int>(std::floor(uv * static_cast<float>(size) - 0.5f + margin)) + 1; };

    bool anyOpaque = false;
    bool anyTransparent = false;
    for (int y = low(top, image.height); y <= high(bottom, image.height); ++y)
    {
        for (int x = low(left, image.width); x <= high(right, image.width); ++x)
        {
            (Alpha(image, x, y) >= HalfAlpha ? anyOpaque : anyTransparent) = true;
        }
    }
    if (!anyTransparent)
    {
        return MicroState::Opaque;
    }
    if (!anyOpaque)
    {
        return MicroState::Transparent;
    }
    const float u = (triangle[0][0] + triangle[1][0] + triangle[2][0]) / 3.0f;
    const float v = (triangle[0][1] + triangle[1][1] + triangle[2][1]) / 3.0f;
    const int center = Alpha(image, static_cast<int>(std::floor(u * static_cast<float>(image.width))),
                             static_cast<int>(std::floor(v * static_cast<float>(image.height))));
    return center >= HalfAlpha ? MicroState::UnknownOpaque : MicroState::UnknownTransparent;
}

OpacityMap BakeOpacity(const Image& image, const UvTriangle& triangle, std::uint32_t level)
{
    const std::size_t count = std::size_t{1} << (2 * level); // 4のlevel乗
    OpacityMap map;
    map.bits.resize((count + 3) / 4);
    std::size_t i = 0;
    Subdivide(triangle, level,
              [&](const UvTriangle& micro)
              {
                  const auto state = static_cast<std::size_t>(Classify(image, micro));
                  ++map.counts[state];
                  map.bits[i / 4] |= static_cast<std::byte>(state << (i % 4 * 2));
                  ++i;
              });
    return map;
}
