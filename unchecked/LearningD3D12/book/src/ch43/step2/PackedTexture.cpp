#include "PackedTexture.h"

#include <fstream>
#include <stdexcept>

namespace
{
struct Header
{
    std::uint32_t magic = 0;
    std::uint32_t version = 0;
    std::uint64_t fileSize = 0;
    std::uint64_t chunkCount = 0;
    TextureInfo info;
};
constexpr std::uint32_t Magic = 0x4B415054; // メモリ上で「TPAK」と並ぶ
constexpr std::uint32_t Version = 1;
constexpr std::uint64_t MaxChunkCount = 65536;

// 範囲が隙間なく並び、どれもファイルの中にあるか。壊れたデータをGPUに展開させないために、必ず調べる。
bool IsValid(const PackedTexture& texture, std::uint64_t dataBegin, std::uint64_t fileSize)
{
    const TextureInfo& info = texture.info;
    if (!IsValid(info))
    {
        return false;
    }
    std::uint64_t next = info.mips[0].offset;
    for (const PackedChunk& chunk : texture.chunks)
    {
        const TextureChunk& range = chunk.range;
        const bool isUncompressed = chunk.compression == Compression::None;
        if (range.offset < next || range.size == 0 || range.mipCount == 0 || range.firstMip >= info.mipCount ||
            range.mipCount > info.mipCount - range.firstMip ||
            range.firstRow + range.rowCount > info.mips[range.firstMip].rowCount || chunk.offset < dataBegin ||
            chunk.offset > fileSize || chunk.size > fileSize - chunk.offset || chunk.size == 0 ||
            (isUncompressed ? chunk.size != range.size : chunk.size >= range.size))
        {
            return false;
        }
        next = range.offset + range.size;
    }
    const TextureMip& last = info.mips[info.mipCount - 1];
    return next == last.offset + last.size;
}
} // namespace

PackedTexture LoadPackedTexture(const std::filesystem::path& path)
{
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    file.exceptions(std::ios::failbit | std::ios::badbit | std::ios::eofbit);
    const std::uint64_t fileSize = static_cast<std::uint64_t>(file.tellg());
    file.seekg(0);
    Header header;
    file.read(reinterpret_cast<char*>(&header), sizeof(header));
    if (header.magic != Magic || header.version != Version || header.fileSize != fileSize ||
        header.chunkCount > MaxChunkCount)
    {
        throw std::runtime_error("圧縮した画像ではないか、途中で切れています");
    }
    PackedTexture texture{.info = header.info};
    texture.chunks.resize(header.chunkCount);
    const std::uint64_t tableSize = header.chunkCount * sizeof(PackedChunk);
    file.read(reinterpret_cast<char*>(texture.chunks.data()), static_cast<std::streamsize>(tableSize));
    if (!IsValid(texture, sizeof(header) + tableSize, fileSize))
    {
        throw std::runtime_error("圧縮した画像の、範囲の表が壊れています");
    }
    return texture;
}

void SavePackedTexture(const std::filesystem::path& path, PackedTexture texture,
                       std::span<const std::vector<std::byte>> data)
{
    Header header{.magic = Magic, .version = Version, .chunkCount = texture.chunks.size(), .info = texture.info};
    header.fileSize = sizeof(header) + texture.chunks.size() * sizeof(PackedChunk);
    for (std::size_t i = 0; i < texture.chunks.size(); ++i)
    {
        texture.chunks[i].offset = header.fileSize;
        texture.chunks[i].size = static_cast<std::uint32_t>(data[i].size());
        header.fileSize += data[i].size();
    }
    std::ofstream file(path, std::ios::binary);
    file.exceptions(std::ios::failbit | std::ios::badbit);
    const auto write = [&file](const void* bytes, std::size_t size)
    { file.write(static_cast<const char*>(bytes), static_cast<std::streamsize>(size)); };
    write(&header, sizeof(header));
    write(texture.chunks.data(), texture.chunks.size() * sizeof(PackedChunk));
    for (const std::vector<std::byte>& chunk : data)
    {
        write(chunk.data(), chunk.size());
    }
}
