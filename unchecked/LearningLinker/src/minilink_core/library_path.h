#pragma once

#include <cstddef>
#include <expected>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "minilink_core/file_system.h"

namespace minilink {

struct FoundFile {
    std::string path;
    FileData bytes;
};

// name をそのまま開き、なければ folders の中を順に探す。
// name にフォルダーが書いてあれば、folders は探さない。
std::expected<FoundFile, FileError> find_file(FileSystem& files,
                                              std::span<const std::string> folders,
                                              const std::string& name);

// 環境変数 LIB の値を、フォルダーの一覧にする。
std::vector<std::string> split_folders(std::string_view text);

}  // namespace minilink
