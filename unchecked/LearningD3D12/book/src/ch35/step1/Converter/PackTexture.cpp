#include "PackTexture.h"

#include "Error.h"
#include "Files.h"

#include <windows.h>
#include <dstorage.h>
#include <wrl/client.h>

#include <cstring>
#include <stdexcept>
#include <vector>

using Microsoft::WRL::ComPtr;

namespace
{
std::vector<std::byte> Compress(IDStorageCompressionCodec* codec, std::span<const std::byte> source)
{
    std::vector<std::byte> packed(codec->CompressBufferBound(source.size()));
    std::size_t size = 0;
    ThrowIfFailed(codec->CompressBuffer(source.data(), source.size(), DSTORAGE_COMPRESSION_BEST_RATIO, packed.data(),
                                        packed.size(), &size),
                  "IDStorageCompressionCodec::CompressBuffer");
    packed.resize(size);

    std::vector<std::byte> unpacked(source.size());
    ThrowIfFailed(codec->DecompressBuffer(packed.data(), packed.size(), unpacked.data(), unpacked.size(), &size),
                  "IDStorageCompressionCodec::DecompressBuffer");
    if (size != source.size() || std::memcmp(unpacked.data(), source.data(), size) != 0)
    {
        throw std::runtime_error("圧縮した画像を展開したら、元と違いました");
    }
    return packed;
}
} // namespace

void PackTexture(const std::filesystem::path& input, const std::filesystem::path& output, Compression compression)
{
    // 1つのcodecを、複数のスレッドから使うことはできない。ここでは、呼び出しごとに作る。
    ComPtr<IDStorageCompressionCodec> codec;
    const DSTORAGE_COMPRESSION_FORMAT format =
        compression == Compression::Zstd ? DSTORAGE_COMPRESSION_FORMAT_ZSTD : DSTORAGE_COMPRESSION_FORMAT_GDEFLATE;
    ThrowIfFailed(DStorageCreateCompressionCodec(format, 1, IID_PPV_ARGS(&codec)), "DStorageCreateCompressionCodec");

    const std::vector<std::byte> source = ReadFileBytes(input);
    PackedTexture texture{.info = TextureFile(input).Info()};
    std::vector<std::vector<std::byte>> data;
    for (const TextureChunk& range : SplitTexture(texture.info, TextureChunkSize))
    {
        const std::span<const std::byte> bytes = std::span(source).subspan(range.offset, range.size);
        std::vector<std::byte> packed = Compress(codec.Get(), bytes);
        const bool isSmaller = packed.size() < bytes.size();
        texture.chunks.push_back({.range = range, .compression = isSmaller ? compression : Compression::None});
        data.push_back(isSmaller ? std::move(packed) : std::vector<std::byte>(bytes.begin(), bytes.end()));
    }
    SavePackedTexture(output, std::move(texture), data);
}
