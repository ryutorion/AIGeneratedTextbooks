#include "PackTexture.h"

#include "Error.h"
#include "Files.h"

#include <windows.h>
#include <dstorage.h>
#include <wrl/client.h>

#pragma warning(push, 0) // 外部のソースコードの警告は、直せない
#include <gacl.h>
#include <Lib/shuffle/bc7.h>
#pragma warning(pop)

#include <algorithm>
#include <cstdint>
#include <span>
#include <stdexcept>
#include <utility>
#include <vector>

using Microsoft::WRL::ComPtr;

namespace
{
std::vector<std::byte> Decompress(IDStorageCompressionCodec* codec, std::span<const std::byte> packed, std::size_t size)
{
    std::vector<std::byte> unpacked(size);
    std::size_t written = 0;
    ThrowIfFailed(codec->DecompressBuffer(packed.data(), packed.size(), unpacked.data(), unpacked.size(), &written),
                  "IDStorageCompressionCodec::DecompressBuffer");
    unpacked.resize(written);
    return unpacked;
}

std::vector<std::byte> Compress(IDStorageCompressionCodec* codec, std::span<const std::byte> source)
{
    std::vector<std::byte> packed(codec->CompressBufferBound(source.size()));
    std::size_t size = 0;
    ThrowIfFailed(codec->CompressBuffer(source.data(), source.size(), DSTORAGE_COMPRESSION_BEST_RATIO, packed.data(),
                                        packed.size(), &size),
                  "IDStorageCompressionCodec::CompressBuffer");
    packed.resize(size);
    return packed;
}

struct Shuffled
{
    std::vector<std::byte> packed;
    bool isShuffled = false; // 並べ替えないほうが小さければ、false
};

// ブロックを並べ替えてから縮める。DirectStorage 1.4が元に戻せる方法だけを使う。
Shuffled ShuffleAndCompress(std::span<const std::byte> source, DXGI_FORMAT format)
{
    Shuffled result{.packed = std::vector<std::byte>(source.size())};
    SHUFFLE_COMPRESS_PARAMETERS parameters{.SizeInBytes = source.size(),
                                           .Format = format,
                                           .TextureData = reinterpret_cast<const std::uint8_t*>(source.data())};
    GACL_SHUFFLE_TRANSFORM transform = GACL_SHUFFLE_TRANSFORM_GROUP_DS_1_4_GA;
    std::size_t size = 0;
    const HRESULT hr =
        GACL_ShuffleCompress_BCn(reinterpret_cast<std::uint8_t*>(result.packed.data()), &transform, &size, parameters);
    ThrowIfFailed(hr, "GACL_ShuffleCompress_BCn");
    if (hr == S_FALSE) // 小さくならなかった
    {
        result.packed.assign(source.begin(), source.end());
        return result;
    }
    result.packed.resize(size);
    result.isShuffled = transform == GACL_SHUFFLE_TRANSFORM_ZSTD_BC7_SPLIT;
    if (!result.isShuffled && transform != GACL_SHUFFLE_TRANSFORM_ZSTD_ONLY)
    {
        throw std::runtime_error("GACLが、元に戻せない並べ替えを選びました");
    }
    return result;
}

// 並べ替えを元に戻す。確かめるためだけに使う。sizeは、並べ替える前の大きさ。
std::vector<std::byte> Unshuffle(std::vector<std::byte> shuffled, std::size_t size)
{
    const std::size_t shuffledSize = shuffled.size();
    shuffled.resize(shuffledSize + sizeof(std::uint64_t)); // 4バイトずつ読むので、終わりを少し越えて読む
    std::vector<std::uint8_t> restored(size);              // 相手は広げてくれない
    BC7_ModeSplit_Reverse(reinterpret_cast<const std::uint8_t*>(shuffled.data()), shuffledSize, restored, size, nullptr);
    const std::span<const std::byte> bytes = std::as_bytes(std::span(restored));
    return {bytes.begin(), bytes.end()};
}
} // namespace

void PackTexture(const std::filesystem::path& input, const std::filesystem::path& output, Compression compression)
{
    // 1つのcodecを、複数のスレッドから使うことはできない。ここでは、呼び出しごとに作る。
    ComPtr<IDStorageCompressionCodec> codec;
    const DSTORAGE_COMPRESSION_FORMAT format =
        compression == Compression::GDeflate ? DSTORAGE_COMPRESSION_FORMAT_GDEFLATE : DSTORAGE_COMPRESSION_FORMAT_ZSTD;
    ThrowIfFailed(DStorageCreateCompressionCodec(format, 1, IID_PPV_ARGS(&codec)), "DStorageCreateCompressionCodec");

    const std::vector<std::byte> source = ReadFileBytes(input);
    PackedTexture texture{.info = TextureFile(input).Info()};
    std::vector<std::vector<std::byte>> data;
    for (const TextureChunk& range : SplitTexture(texture.info, TextureChunkSize))
    {
        const std::span<const std::byte> bytes = std::span(source).subspan(range.offset, range.size);
        Shuffled result;
        if (compression == Compression::ZstdShuffled)
        {
            result = ShuffleAndCompress(bytes, texture.info.format);
        }
        else
        {
            result.packed = Compress(codec.Get(), bytes);
        }
        if (result.packed.size() >= bytes.size()) // 縮まないなら、そのまま入れる
        {
            texture.chunks.push_back({.range = range});
            data.emplace_back(bytes.begin(), bytes.end());
            continue;
        }

        // 並べ替えて元より長くなったデータは、ここで失敗する。GPUに渡す大きさと食い違わせない
        std::vector<std::byte> unpacked = Decompress(codec.Get(), result.packed, bytes.size());
        if (result.isShuffled)
        {
            unpacked = Unshuffle(std::move(unpacked), bytes.size());
        }
        if (!std::ranges::equal(unpacked, bytes))
        {
            throw std::runtime_error("圧縮した画像を展開したら、元と違いました");
        }
        const bool isPlainZstd = compression == Compression::ZstdShuffled && !result.isShuffled;
        texture.chunks.push_back({.range = range, .compression = isPlainZstd ? Compression::Zstd : compression});
        data.push_back(std::move(result.packed));
    }
    SavePackedTexture(output, std::move(texture), data);
}

std::size_t PackedSize(std::span<const std::byte> bytes, DXGI_FORMAT format)
{
    std::size_t sum = 0;
    for (std::size_t offset = 0; offset < bytes.size(); offset += TextureChunkSize)
    {
        const std::span<const std::byte> source = bytes.subspan(offset, std::min<std::size_t>(TextureChunkSize, bytes.size() - offset));
        std::vector<std::byte> packed(source.size());
        const auto* data = reinterpret_cast<const std::uint8_t*>(source.data());
        auto* output = reinterpret_cast<std::uint8_t*>(packed.data());
        std::size_t size = 0;
        HRESULT hr = S_OK;
        if (format == DXGI_FORMAT_R8G8B8A8_UNORM_SRGB) // 並べ替えられるのは、BC形式だけ
        {
            hr = GACL_Compression_CompressBuffer(output, source.size(), &size, data, nullptr);
        }
        else
        {
            SHUFFLE_COMPRESS_PARAMETERS parameters{.SizeInBytes = source.size(), .Format = format, .TextureData = data};
            GACL_SHUFFLE_TRANSFORM transform = GACL_SHUFFLE_TRANSFORM_GROUP_DS_1_4_GA;
            hr = GACL_ShuffleCompress_BCn(output, &transform, &size, parameters);
        }
        ThrowIfFailed(hr, "GACLの圧縮");
        sum += hr == S_FALSE ? source.size() : size;
    }
    return sum;
}
