#include "BlockCompress.h"

#include "Error.h"
#include "Files.h"
#include "TextureFile.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstring>
#include <format>
#include <fstream>
#include <stdexcept>
#include <string>

namespace
{
// DDSファイルの見出し。先頭の4文字と、形式を書くDX10の拡張も含む。使わない値は0にする。
struct DdsHeader
{
    std::array<char, 4> magic{'D', 'D', 'S', ' '};
    std::uint32_t size = 124;
    std::uint32_t flags = 0x21007; // 高さ、幅、画素の形式、段の数が有効
    std::uint32_t height = 0;
    std::uint32_t width = 0;
    std::uint32_t pitch = 0;
    std::uint32_t depth = 0;
    std::uint32_t mipCount = 0;
    std::array<std::uint32_t, 11> reserved{};
    std::uint32_t pixelFormatSize = 32;
    std::uint32_t pixelFormatFlags = 4; // 形式は、次の4文字で示す
    std::array<char, 4> fourCC{'D', 'X', '1', '0'};
    std::array<std::uint32_t, 5> bitMasks{};
    std::uint32_t caps = 0x401008; // 段を持つテクスチャ
    std::array<std::uint32_t, 4> reserved2{};
    DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;
    std::uint32_t dimension = 3; // 2次元
    std::uint32_t miscFlags = 0;
    std::uint32_t arraySize = 1;
    std::uint32_t miscFlags2 = 0;
};
static_assert(sizeof(DdsHeader) == 148);

const wchar_t* FormatName(DXGI_FORMAT format)
{
    switch (format)
    {
    case DXGI_FORMAT_R8G8B8A8_UNORM_SRGB:
        return L"R8G8B8A8_UNORM_SRGB";
    case DXGI_FORMAT_BC1_UNORM_SRGB:
        return L"BC1_UNORM_SRGB";
    case DXGI_FORMAT_BC7_UNORM_SRGB:
        return L"BC7_UNORM_SRGB";
    default:
        throw std::runtime_error("texconvに渡せない形式です");
    }
}

// 終わるまで待つ。終了コードが0でなければ、例外を投げる。
void Run(std::wstring command)
{
    STARTUPINFOW startup{.cb = sizeof(startup)};
    PROCESS_INFORMATION process{};
    if (!CreateProcessW(nullptr, command.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &startup,
                        &process))
    {
        ThrowLastError("CreateProcessW(texconv.exe)");
    }
    WaitForSingleObject(process.hProcess, INFINITE);
    DWORD exitCode = 0;
    GetExitCodeProcess(process.hProcess, &exitCode);
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    if (exitCode != 0)
    {
        throw std::runtime_error(std::format("texconv.exeが失敗しました（終了コード {}）", exitCode));
    }
}
} // namespace

std::vector<Image> ConvertFormat(const std::filesystem::path& texconv, const std::filesystem::path& work,
                                 std::span<const Image> mips, DXGI_FORMAT from, DXGI_FORMAT to)
{
    std::filesystem::create_directories(work / "out");
    const DdsHeader header{.height = mips[0].height,
                           .width = mips[0].width,
                           .mipCount = static_cast<std::uint32_t>(mips.size()),
                           .format = from};
    {
        std::ofstream file(work / "in.dds", std::ios::binary);
        file.exceptions(std::ios::failbit | std::ios::badbit);
        file.write(reinterpret_cast<const char*>(&header), sizeof(header));
        for (const Image& mip : mips)
        {
            file.write(reinterpret_cast<const char*>(mip.pixels.data()), static_cast<std::streamsize>(mip.pixels.size()));
        }
    }
    // -mで段の数を示す。省くと、texconvが足りない段を作り足す。
    Run(std::format(L"\"{}\" -nologo -y -m {} -f {} -o \"{}\" \"{}\"", texconv.c_str(), mips.size(),
                    FormatName(to), (work / "out").c_str(), (work / "in.dds").c_str()));

    const std::vector<std::byte> bytes = ReadFileBytes(work / "out" / "in.dds");
    std::filesystem::remove_all(work);
    DdsHeader result;
    if (bytes.size() < sizeof(result))
    {
        throw std::runtime_error("texconv.exeが作ったファイルが短すぎます");
    }
    std::memcpy(&result, bytes.data(), sizeof(result));
    if (result.fourCC != header.fourCC || result.format != to || result.mipCount != header.mipCount)
    {
        throw std::runtime_error("texconv.exeが、頼んだ形式で書いていません");
    }
    const FormatBlock block = GetFormatBlock(to);
    std::vector<Image> converted;
    std::size_t offset = sizeof(result);
    for (const Image& mip : mips)
    {
        const std::size_t size = std::size_t{(mip.width + block.pixels - 1) / block.pixels} *
                                 ((mip.height + block.pixels - 1) / block.pixels) * block.bytes;
        if (size > bytes.size() - offset)
        {
            throw std::runtime_error("texconv.exeが作ったファイルが途中で切れています");
        }
        const auto begin = bytes.begin() + static_cast<std::ptrdiff_t>(offset);
        converted.push_back({mip.width, mip.height, {begin, begin + static_cast<std::ptrdiff_t>(size)}});
        offset += size;
    }
    return converted;
}
