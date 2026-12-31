#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include "mapped_file_system.h"

#include <windows.h>

#include <cstddef>
#include <filesystem>
#include <memory>
#include <optional>
#include <span>
#include <system_error>

namespace minilink {
namespace {

struct CloseHandleDeleter {
    void operator()(HANDLE handle) const { CloseHandle(handle); }
};
using Handle = std::unique_ptr<void, CloseHandleDeleter>;

std::optional<FileData> map_file(const std::filesystem::path& path) {
    // 書き込みの共有を許可しないので、使っている間に中身が変わることはない。
    const HANDLE raw = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                                   OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (raw == INVALID_HANDLE_VALUE) return std::nullopt;
    const Handle file(raw);
    LARGE_INTEGER size;
    if (!GetFileSizeEx(file.get(), &size)) return std::nullopt;

    // 空のファイルは対応付けられない。そのときは nullptr になる。
    const Handle mapping(CreateFileMappingW(file.get(), nullptr, PAGE_READONLY, 0, 0, nullptr));
    if (!mapping) return std::nullopt;
    const void* view = MapViewOfFile(mapping.get(), FILE_MAP_READ, 0, 0, 0);
    if (!view) return std::nullopt;

    // ハンドルは閉じてよい。view を解除するまで、対応付けは残る。
    const std::shared_ptr<const void> owner(view, [](const void* p) { UnmapViewOfFile(p); });
    return FileData(owner, std::span(static_cast<const std::byte*>(view),
                                     static_cast<std::size_t>(size.QuadPart)));
}

}  // namespace

std::expected<FileData, FileError> MappedFileSystem::read(const std::string& path) {
    try {
        const std::filesystem::path native(std::u8string(path.begin(), path.end()));
        if (auto data = map_file(native)) return std::move(*data);
    } catch (const std::system_error&) {
        // 正しくないUTF-8。下の処理が、理由を付けて報告する。
    }
    // 対応付けられないときは、普通に読む。誤りの理由も、そちらで調べる。
    return DiskFileSystem::read(path);
}

}  // namespace minilink
