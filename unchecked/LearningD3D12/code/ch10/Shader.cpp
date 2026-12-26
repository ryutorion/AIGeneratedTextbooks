#include "Shader.h"

#include "Error.h"
#include "Log.h"
#include "Text.h"

#include <windows.h>

#include <array>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <format>
#include <fstream>
#include <stdexcept>
#include <string>

namespace
{
// ファイルの先頭にある、DXILコンテナーの見出し。
struct ContainerHeader
{
    std::array<char, 4> magic; // "DXBC"。DXILでも、昔からの名前のまま
    std::array<std::uint8_t, 16> hash;
    std::uint16_t majorVersion;
    std::uint16_t minorVersion;
    std::uint32_t size; // コンテナー全体のバイト数
    std::uint32_t partCount;
};
static_assert(sizeof(ContainerHeader) == 32);

struct PartHeader
{
    std::array<char, 4> name;
    std::uint32_t size; // 見出しを除いたバイト数
};
static_assert(sizeof(PartHeader) == 8);

std::filesystem::path ShaderFolder()
{
    std::array<wchar_t, 1024> path{};
    const DWORD length = GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));
    if (length == 0 || length == path.size())
    {
        ThrowLastError("GetModuleFileNameW");
    }
    return std::filesystem::path(path.data()).parent_path() / L"Shaders";
}

// 範囲を確かめてから、offsetの位置の値を取り出す。
template <typename T> T Read(const std::vector<std::byte>& bytes, std::size_t offset)
{
    if (offset > bytes.size() || bytes.size() - offset < sizeof(T))
    {
        throw std::runtime_error("シェーダーのファイルが途中で切れています");
    }
    T value;
    std::memcpy(&value, bytes.data() + offset, sizeof(T));
    return value;
}

void InspectContainer(const std::vector<std::byte>& bytes, const std::filesystem::path& folder)
{
    const auto header = Read<ContainerHeader>(bytes, 0);
    if (std::string_view(header.magic.data(), header.magic.size()) != "DXBC" || header.size != bytes.size())
    {
        throw std::runtime_error("コンパイル済みのシェーダーではないか、壊れています");
    }

    std::string parts;
    std::string pdbName;
    for (std::uint32_t i = 0; i < header.partCount; ++i)
    {
        const auto offset = Read<std::uint32_t>(bytes, sizeof(header) + i * sizeof(std::uint32_t));
        const auto part = Read<PartHeader>(bytes, offset);
        const std::string_view name(part.name.data(), part.name.size());
        parts += std::format(" {}({})", name, part.size);

        if (name == "ILDN") // PDBの名前。2バイトの予約、2バイトの長さ、文字列の順に並ぶ
        {
            const std::size_t text = offset + sizeof(part) + 2 * sizeof(std::uint16_t);
            const auto length = Read<std::uint16_t>(bytes, text - sizeof(std::uint16_t));
            for (std::size_t c = 0; c < length; ++c)
            {
                pdbName += Read<char>(bytes, text + c);
            }
        }
    }
    Log("  部品        :{}", parts);
    if (pdbName.empty())
    {
        Log("  PDB         : 名前が記録されていません");
        return;
    }
    Log("  PDB         : {} ({})", pdbName, std::filesystem::exists(folder / pdbName) ? "あり" : "見つかりません");
}
} // namespace

std::vector<std::byte> LoadShader(std::wstring_view fileName)
{
    const std::filesystem::path folder = ShaderFolder();
    const std::filesystem::path path = folder / fileName;
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    if (!file)
    {
        throw std::runtime_error("シェーダーを開けません: " + ToUtf8(path.native()));
    }
    std::vector<std::byte> bytes(static_cast<std::size_t>(file.tellg()));
    file.seekg(0);
    if (!file.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size())))
    {
        throw std::runtime_error("シェーダーを読めません: " + ToUtf8(path.native()));
    }

    Log("シェーダー    : {} ({}バイト)", ToUtf8(fileName), bytes.size());
    InspectContainer(bytes, folder);
    return bytes;
}
