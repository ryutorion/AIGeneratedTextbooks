#include "Leaves.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <random>

namespace
{
// 点が、葉か茎の内側にどれだけ入っているか。0より大きければ内側。単位は、画像の半分の幅が1。
float InsideSprig(float x, float y)
{
    float inside = std::min(0.018f - std::abs(x), 0.85f - std::abs(y)); // 茎
    const auto addLeaf = [&](float baseY, float angle)
    {
        constexpr float length = 0.62f;
        const float dx = x;
        const float dy = y - baseY;
        const float along = (dx * std::sin(angle) + dy * std::cos(angle)) / length; // 付け根が0、先が1
        const float across = dx * std::cos(angle) - dy * std::sin(angle);
        if (along > 0.0f && along < 1.0f)
        {
            const float width = 0.15f * std::sin(std::numbers::pi_v<float> * std::pow(along, 0.7f));
            inside = std::max(inside, width - std::abs(across));
        }
    };
    for (int i = 0; i < 4; ++i)
    {
        const float baseY = -0.6f + 0.32f * static_cast<float>(i);
        addLeaf(baseY, 0.95f);
        addLeaf(baseY + 0.12f, -0.95f);
    }
    addLeaf(0.3f, 0.0f);
    return inside;
}
} // namespace

Image MakeLeafImage()
{
    constexpr UINT size = 512;
    Image image{.width = size, .height = size, .pixels = std::vector<std::byte>(std::size_t{size} * size * 4)};
    for (UINT row = 0; row < size; ++row)
    {
        for (UINT column = 0; column < size; ++column)
        {
            const float x = (static_cast<float>(column) + 0.5f) / size * 2.0f - 1.0f;
            const float y = 1.0f - (static_cast<float>(row) + 0.5f) / size * 2.0f;
            const float inside = InsideSprig(x, y);
            const float alpha = std::clamp(inside * size / 2.0f + 0.5f, 0.0f, 1.0f); // 縁の1画素だけ、中間の値
            const float shade = 0.75f + std::clamp(inside * 3.0f, 0.0f, 0.25f);
            std::byte* const pixel = &image.pixels[(std::size_t{row} * size + column) * 4];
            pixel[0] = static_cast<std::byte>(70.0f * shade); // 透明な所にも色を入れる。縮めたとき、縁が黒くならない
            pixel[1] = static_cast<std::byte>(135.0f * shade);
            pixel[2] = static_cast<std::byte>(45.0f * shade);
            pixel[3] = static_cast<std::byte>(alpha * 255.0f + 0.5f);
        }
    }
    return image;
}

MeshData MakeBush(int count)
{
    std::minstd_rand random(1); // いつも同じ形にする
    const auto next = [&random] { return static_cast<float>(random()) / static_cast<float>(random.max()) * 2.0f - 1.0f; };
    const auto direction = [&next]
    {
        Float3 d;
        do
        {
            d = {next(), next(), next()};
        } while (Length(d) < 0.1f || Length(d) > 1.0f);
        return Normalize(d);
    };
    MeshData mesh;
    for (int i = 0; i < count; ++i)
    {
        constexpr float halfSize = 0.2f;
        const Float3 normal = direction();
        Float3 right = Cross(direction(), normal);
        while (Length(right) < 0.1f)
        {
            right = Cross(direction(), normal);
        }
        right = Normalize(right) * halfSize;
        const Float3 up = Cross(normal, right);
        const Float3 center = direction() * (0.3f * std::cbrt((next() + 1.0f) / 2.0f));
        const auto first = static_cast<std::uint32_t>(mesh.vertices.size());
        mesh.vertices.push_back({center - right + up, normal, {0.0f, 0.0f}});
        mesh.vertices.push_back({center + right + up, normal, {1.0f, 0.0f}});
        mesh.vertices.push_back({center + right - up, normal, {1.0f, 1.0f}});
        mesh.vertices.push_back({center - right - up, normal, {0.0f, 1.0f}});
        for (const std::uint32_t corner : {0u, 1u, 2u, 0u, 2u, 3u})
        {
            mesh.indices.push_back(first + corner);
        }
    }
    return mesh;
}
