#include "CompareFormats.h"

#include "BlockCompress.h"
#include "ImageQuality.h"
#include "PackTexture.h"
#include "Picture.h"

#pragma warning(push, 0) // 外部のソースコードの警告は、直せない
#include <gacl.h>
#pragma warning(pop)

#include <algorithm>
#include <array>
#include <cstddef>
#include <limits>
#include <print>
#include <vector>

namespace
{
constexpr UINT Size = 2048;
constexpr std::array Numbers{0, 7, 14, 21}; // 模様の違う絵を選ぶ

struct Method
{
    const char* name = "";
    DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;
    float reduce = 0.0f; // 見た目の近いブロックをまとめる割合。0なら、まとめない
};
constexpr std::array Methods{Method{"RGBA8", DXGI_FORMAT_R8G8B8A8_UNORM_SRGB}, Method{"BC1", DXGI_FORMAT_BC1_UNORM_SRGB},
                             Method{"BC7", DXGI_FORMAT_BC7_UNORM_SRGB}, Method{"BC7 + BLER 25%", DXGI_FORMAT_BC7_UNORM_SRGB, 0.25f},
                             Method{"BC7 + BLER 50%", DXGI_FORMAT_BC7_UNORM_SRGB, 0.5f}};

// 見た目の近いブロックを、同じ内容にそろえる。同じ並びが増え、後の圧縮が効くようになる。元には戻せない。
void ReduceBlocks(Image& blocks, const Image& decoded, float reduce)
{
    std::vector<std::uint8_t> grouped(decoded.pixels.size()); // 4×4画素ずつ、まとめて並べた物
    GACL_RDO_R8G8B8A8LinearToBlockGrouped(grouped.data(), reinterpret_cast<const std::uint8_t*>(decoded.pixels.data()),
                                          std::size_t{decoded.width} * Image::BytesPerPixel, decoded.width, decoded.height);
    const UINT blockCount = (decoded.width / 4) * (decoded.height / 4);
    GACL_RDO_BlockLevelEntropyReduce(blockCount, blocks.pixels.data(), 16, grouped.data(), reduce);
}
} // namespace

void CompareFormats(const std::filesystem::path& work, const std::filesystem::path& texconv)
{
    constexpr DXGI_FORMAT Source = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
    constexpr double Megabyte = 1024.0 * 1024.0;
    std::println("{}枚の平均（{}×{}、段は1つ）", Numbers.size(), Size, Size);
    for (const auto& [name, format, reduce] : Methods)
    {
        double gpuSize = 0.0;
        double packedSize = 0.0;
        double quality = 0.0;
        double worst = std::numeric_limits<double>::infinity();
        for (const int number : Numbers)
        {
            const std::vector<Image> original{MakePicture(number, Size)};
            std::vector<Image> converted = original;
            std::vector<Image> decoded = original;
            if (format != Source)
            {
                converted = ConvertFormat(texconv, work, original, Source, format);
                decoded = ConvertFormat(texconv, work, converted, format, Source);
            }
            if (reduce > 0.0f)
            {
                ReduceBlocks(converted[0], decoded[0], reduce);
                decoded = ConvertFormat(texconv, work, converted, format, Source);
            }
            const double psnr = Psnr(original[0], decoded[0]);
            gpuSize += static_cast<double>(converted[0].pixels.size());
            packedSize += static_cast<double>(PackedSize(converted[0].pixels, format));
            quality += psnr;
            worst = std::min(worst, psnr);
        }
        constexpr double Count = static_cast<double>(Numbers.size());
        std::println("{:<15} VRAM {:5.2f}MB  ディスク {:5.2f}MB  PSNR 平均 {:4.1f} 最低 {:4.1f}", name,
                     gpuSize / Count / Megabyte, packedSize / Count / Megabyte, quality / Count, worst);
    }
}
