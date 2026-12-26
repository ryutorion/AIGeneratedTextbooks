#include "TextureFile.h"

#include "Error.h"

#include <algorithm>
#include <cstddef>
#include <cstring>
#include <fstream>
#include <limits>
#include <stdexcept>

namespace
{
constexpr std::uint32_t Magic = 0x58455444; // メモリ上で「DTEX」と並ぶ
constexpr std::uint32_t Version = 1;
constexpr std::uint32_t RowAlignment = 256; // D3D12_TEXTURE_DATA_PITCH_ALIGNMENTと同じ
constexpr std::uint64_t MipAlignment = 512; // D3D12_TEXTURE_DATA_PLACEMENT_ALIGNMENTと同じ

template <typename T> constexpr T AlignUp(T value, T alignment)
{
    return (value + alignment - 1) / alignment * alignment;
}
} // namespace

FormatBlock GetFormatBlock(DXGI_FORMAT format)
{
    switch (format)
    {
    case DXGI_FORMAT_R8G8B8A8_UNORM_SRGB:
        return {1, 4};
    case DXGI_FORMAT_BC1_UNORM_SRGB:
        return {4, 8};
    case DXGI_FORMAT_BC7_UNORM_SRGB:
        return {4, 16};
    default:
        throw std::runtime_error("画像のファイルで使えない形式です");
    }
}

// 後の処理が、値を疑わなくて済むようにする。
bool IsValid(const TextureInfo& info)
{
    if (info.magic != Magic || info.version != Version || info.mipCount == 0 || info.mipCount > info.mips.size())
    {
        return false;
    }
    std::uint64_t end = TextureFile::Alignment; // 前の段の終わり
    for (const TextureMip& mip : std::span(info.mips).first(info.mipCount))
    {
        const bool isPlaced = mip.offset >= end && mip.offset % MipAlignment == 0 &&
                              mip.offset <= info.fileSize && mip.size <= info.fileSize - mip.offset;
        if (!isPlaced || mip.width == 0 || mip.height == 0 || mip.rowPitch % RowAlignment != 0 ||
            mip.size != std::uint64_t{mip.rowPitch} * mip.rowCount)
        {
            return false;
        }
        end = mip.offset + mip.size;
    }
    return true;
}

std::vector<TextureChunk> SplitTexture(const TextureInfo& info, std::uint64_t maxSize)
{
    const TextureMip& last = info.mips[info.mipCount - 1];
    const std::uint64_t end = last.offset + last.size;
    std::vector<TextureChunk> chunks;
    for (std::uint32_t i = 0; i < info.mipCount; ++i)
    {
        const TextureMip& mip = info.mips[i];
        if (end - mip.offset <= maxSize)
        {
            chunks.push_back({.firstMip = i,
                              .mipCount = info.mipCount - i,
                              .rowCount = mip.rowCount,
                              .offset = mip.offset,
                              .size = end - mip.offset});
            break;
        }
        const std::uint32_t step = static_cast<std::uint32_t>(std::max<std::uint64_t>(maxSize / mip.rowPitch, 1));
        for (std::uint32_t row = 0; row < mip.rowCount; row += step)
        {
            const std::uint32_t rowCount = std::min(step, mip.rowCount - row);
            chunks.push_back({.firstMip = i,
                              .mipCount = 1,
                              .firstRow = row,
                              .rowCount = rowCount,
                              .offset = mip.offset + std::uint64_t{row} * mip.rowPitch,
                              .size = std::uint64_t{rowCount} * mip.rowPitch});
        }
    }
    return chunks;
}

TextureFile::TextureFile(const std::filesystem::path& path, bool useCache)
{
    const DWORD flags = useCache ? FILE_FLAG_SEQUENTIAL_SCAN : FILE_FLAG_NO_BUFFERING;
    file_ = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, flags, nullptr);
    if (file_ == INVALID_HANDLE_VALUE)
    {
        ThrowLastError("CreateFileW(画像のファイル)");
    }
    try
    {
        LARGE_INTEGER size{};
        if (!GetFileSizeEx(file_, &size))
        {
            ThrowLastError("GetFileSizeEx");
        }
        alignas(Alignment) std::array<std::byte, Alignment> header{};
        Read(0, header);
        static_assert(sizeof(TextureInfo) <= Alignment);
        std::memcpy(&info_, header.data(), sizeof(info_));
        if (!IsValid(info_) || info_.fileSize != static_cast<std::uint64_t>(size.QuadPart))
        {
            throw std::runtime_error("本書の画像ではないか、壊れています。形式のバージョンが違うかもしれません");
        }
    }
    catch (...)
    {
        CloseHandle(file_); // コンストラクターから例外を投げると、デストラクターは呼ばれない
        throw;
    }
}

void TextureFile::Read(std::uint64_t offset, std::span<std::byte> destination) const
{
    if (destination.size() > std::numeric_limits<DWORD>::max())
    {
        throw std::length_error("1回で読む量が大きすぎます");
    }
    OVERLAPPED position{}; // 同期の読み込みでは、位置を渡すためだけに使う
    position.Offset = static_cast<DWORD>(offset);
    position.OffsetHigh = static_cast<DWORD>(offset >> 32);
    DWORD read = 0;
    if (!ReadFile(file_, destination.data(), static_cast<DWORD>(destination.size()), &read, &position))
    {
        ThrowLastError("ReadFile");
    }
    if (read != destination.size())
    {
        throw std::runtime_error("画像のファイルが途中で切れています");
    }
}

void SaveTextureFile(const std::filesystem::path& path, std::span<const Image> mips, DXGI_FORMAT format)
{
    const FormatBlock block = GetFormatBlock(format);
    const auto rowSize = [block](const Image& image) { return (image.width + block.pixels - 1) / block.pixels * block.bytes; };
    TextureInfo info{.magic = Magic,
                     .version = Version,
                     .format = format,
                     .mipCount = static_cast<std::uint32_t>(mips.size()),
                     .fileSize = TextureFile::Alignment};
    for (std::size_t i = 0; i < mips.size(); ++i)
    {
        const Image& image = mips[i];
        TextureMip& mip = info.mips.at(i);
        mip = {.width = image.width,
               .height = image.height,
               .rowPitch = AlignUp(rowSize(image), RowAlignment),
               .rowCount = (image.height + block.pixels - 1) / block.pixels,
               .offset = info.fileSize};
        mip.size = std::uint64_t{mip.rowPitch} * mip.rowCount;
        info.fileSize = AlignUp(mip.offset + mip.size, MipAlignment); // 次の段の先頭
    }
    info.fileSize = AlignUp<std::uint64_t>(info.fileSize, TextureFile::Alignment);

    std::vector<std::byte> bytes(info.fileSize); // 隙間は0になる
    std::memcpy(bytes.data(), &info, sizeof(info));
    for (std::size_t i = 0; i < mips.size(); ++i)
    {
        const TextureMip& mip = info.mips[i];
        const std::size_t size = rowSize(mips[i]);
        for (std::size_t row = 0; row < mip.rowCount; ++row)
        {
            std::memcpy(bytes.data() + mip.offset + row * mip.rowPitch, mips[i].pixels.data() + row * size, size);
        }
    }
    std::ofstream file(path, std::ios::binary);
    file.exceptions(std::ios::failbit | std::ios::badbit); // 書けなかったら、例外にする
    file.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
}
