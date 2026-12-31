#include "minilink_core/file_system.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <system_error>

#include "minilink_core/text.h"

namespace minilink {

std::string_view describe(FileError error) {
    switch (error) {
        case FileError::NotFound:
            return "file not found";
        case FileError::NotAFile:
            return "not a regular file";
        case FileError::InvalidPath:
            return "path is not valid UTF-8";
        case FileError::ReadFailed:
            return "read failed";
        case FileError::WriteFailed:
            return "write failed";
    }
    return "unknown error";
}

namespace {

std::expected<std::filesystem::path, FileError> to_native(const std::string& path) {
    try {
        return std::filesystem::path(std::u8string(path.begin(), path.end()));
    } catch (const std::system_error&) {
        return std::unexpected(FileError::InvalidPath);
    }
}

}  // namespace

std::expected<FileData, FileError> DiskFileSystem::read(const std::string& path) {
    const auto converted = to_native(path);
    if (!converted) return std::unexpected(converted.error());
    const std::filesystem::path& native = *converted;

    std::error_code ec;
    const std::filesystem::file_status status = std::filesystem::status(native, ec);
    if (status.type() == std::filesystem::file_type::not_found) {
        return std::unexpected(FileError::NotFound);
    }
    if (ec) return std::unexpected(FileError::ReadFailed);
    if (!std::filesystem::is_regular_file(status)) return std::unexpected(FileError::NotAFile);

    const std::uintmax_t size = std::filesystem::file_size(native, ec);
    if (ec) return std::unexpected(FileError::ReadFailed);

    std::ifstream file(native, std::ios::binary);
    std::vector<std::byte> bytes(static_cast<std::size_t>(size));
    if (!file.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(size))) {
        return std::unexpected(FileError::ReadFailed);
    }
    return bytes;
}

std::vector<std::string> DiskFileSystem::list(const std::string& pattern) {
    const std::string_view name = file_name(pattern);
    const std::string folder = pattern.substr(0, pattern.size() - name.size());
    const auto native = to_native(folder.empty() ? "." : folder);
    std::vector<std::string> result;
    if (!native) return result;
    std::error_code ec;
    for (std::filesystem::directory_iterator it(*native, ec), end; !ec && it != end;
         it.increment(ec)) {
        const std::u8string text = it->path().filename().u8string();
        const std::string found(text.begin(), text.end());
        if (matches_wildcard(found, name)) result.push_back(folder + found);
    }
    // OSが返す順は決まっていない。並べ替えて、いつも同じ結果にする。
    std::ranges::sort(result);
    return result;
}

std::expected<void, FileError> DiskFileSystem::write(const std::string& path,
                                                     std::span<const std::byte> bytes) {
    const auto native = to_native(path);
    if (!native) return std::unexpected(native.error());

    std::ofstream file(*native, std::ios::binary | std::ios::trunc);
    file.write(reinterpret_cast<const char*>(bytes.data()),
               static_cast<std::streamsize>(bytes.size()));
    file.close();  // 閉じるときに初めて分かる失敗もある
    if (!file) return std::unexpected(FileError::WriteFailed);
    return {};
}

}  // namespace minilink
