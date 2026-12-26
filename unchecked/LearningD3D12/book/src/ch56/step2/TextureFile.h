#pragma once

#include "Image.h"

#include <windows.h>
#include <dxgiformat.h>

#include <array>
#include <cstdint>
#include <filesystem>
#include <span>
#include <vector>

// 本書の独自形式の画像。段ごとに、GPUへそのまま渡せる並びで入っている。

// 形式の最小単位。圧縮していない形式では1画素、BC1やBC7では4×4画素のブロック。
struct FormatBlock
{
    std::uint32_t pixels = 0; // 縦と横の画素数
    std::uint32_t bytes = 0;
};
FormatBlock GetFormatBlock(DXGI_FORMAT format);

// 1つの段の、大きさと置き場所。
struct TextureMip
{
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    std::uint32_t rowPitch = 0; // 行の間隔。256の倍数
    std::uint32_t rowCount = 0; // 単位を並べた行の数。BC7なら、高さの4分の1
    std::uint64_t offset = 0; // ファイルの先頭から。512の倍数
    std::uint64_t size = 0;
};

struct TextureInfo
{
    std::uint32_t magic = 0;
    std::uint32_t version = 0;
    DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;
    std::uint32_t mipCount = 0;
    std::uint64_t fileSize = 0; // 4096の倍数
    std::array<TextureMip, 16> mips{}; // 大きい段から。使うのはmipCount個
};

// 値の範囲と、段の並びを調べる。
bool IsValid(const TextureInfo& info);

// 1回で読む範囲。大きな段は、行の束に分ける。小さな段は、残りをすべてまとめる。
struct TextureChunk
{
    std::uint32_t firstMip = 0;
    std::uint32_t mipCount = 0;
    std::uint32_t firstRow = 0; // 段を分けたときの、最初の行
    std::uint32_t rowCount = 0;
    std::uint64_t offset = 0; // ファイルの先頭から
    std::uint64_t size = 0;
};

// 1回で読む量の上限。圧縮も、この単位で行う。
inline constexpr std::uint64_t TextureChunkSize = 256 * 1024;

// すべての段を、maxSize以下の範囲に分ける。ただし、1行より小さくはしない。
std::vector<TextureChunk> SplitTexture(const TextureInfo& info, std::uint64_t maxSize);

// 開いた画像のファイル。壊れるときに閉じる。
class TextureFile
{
public:
    // 中身の始まりと、ファイルの長さは、この倍数。キャッシュを通さずに読むときの単位でもある。
    static constexpr std::uint32_t Alignment = 4096;

    // useCacheがfalseなら、OSのキャッシュを通さずに、毎回ディスクから読む。
    explicit TextureFile(const std::filesystem::path& path, bool useCache = true);
    ~TextureFile() { CloseHandle(file_); }

    TextureFile(const TextureFile&) = delete;
    TextureFile& operator=(const TextureFile&) = delete;

    const TextureInfo& Info() const { return info_; }

    // offsetから、destinationを埋めるまで読む。どちらも、Alignmentの倍数にそろえること。終わるまで戻らない。
    void Read(std::uint64_t offset, std::span<std::byte> destination) const;

private:
    HANDLE file_ = INVALID_HANDLE_VALUE;
    TextureInfo info_;
};

// すべての段を書く。mipsは大きい順で、pixelsには、formatの単位を隙間なく並べておく。
void SaveTextureFile(const std::filesystem::path& path, std::span<const Image> mips,
                     DXGI_FORMAT format = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB);
