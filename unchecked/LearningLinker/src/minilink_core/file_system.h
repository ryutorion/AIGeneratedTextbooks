#pragma once

#include <cstddef>
#include <expected>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "minilink_core/file_data.h"

namespace minilink {

enum class FileError { NotFound, NotAFile, InvalidPath, ReadFailed, WriteFailed };

std::string_view describe(FileError error);

// ファイルの読み書きの窓口。テストではメモリー上の実装に差し替える。
class FileSystem {
public:
    virtual ~FileSystem() = default;

    // path はUTF-8。ファイル全体を読む。複数のスレッドから同時に呼んでもよい。
    virtual std::expected<FileData, FileError> read(const std::string& path) = 0;

    // * を含むパスに一致するファイルを、名前の順に返す。* はファイル名の部分だけに書ける。
    virtual std::vector<std::string> list(const std::string& pattern) = 0;

    // ファイル全体を書く。すでにあれば置き換える。
    virtual std::expected<void, FileError> write(const std::string& path,
                                                 std::span<const std::byte> bytes) = 0;
};

// 実際のディスクを読む実装。
class DiskFileSystem : public FileSystem {
public:
    std::expected<FileData, FileError> read(const std::string& path) override;
    std::vector<std::string> list(const std::string& pattern) override;
    std::expected<void, FileError> write(const std::string& path,
                                         std::span<const std::byte> bytes) override;
};

}  // namespace minilink
