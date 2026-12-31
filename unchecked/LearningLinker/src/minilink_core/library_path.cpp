#include "minilink_core/library_path.h"

#include <ranges>
#include <utility>

namespace minilink {

std::expected<FoundFile, FileError> find_file(FileSystem& files,
                                              std::span<const std::string> folders,
                                              const std::string& name) {
    auto bytes = files.read(name);
    if (bytes) return FoundFile{name, std::move(*bytes)};
    const FileError error = bytes.error();
    if (error != FileError::NotFound || name.find_first_of("/\\:") != std::string::npos) {
        return std::unexpected(error);
    }
    for (const std::string& folder : folders) {
        std::string path = folder + (folder.ends_with('\\') ? "" : "\\") + name;
        bytes = files.read(path);
        if (bytes) return FoundFile{std::move(path), std::move(*bytes)};
        if (bytes.error() != FileError::NotFound) return std::unexpected(bytes.error());
    }
    return std::unexpected(FileError::NotFound);
}

std::vector<std::string> split_folders(std::string_view text) {
    std::vector<std::string> folders;
    for (const auto part : text | std::views::split(';')) {
        if (!part.empty()) folders.emplace_back(std::string_view(part));
    }
    return folders;
}

}  // namespace minilink
