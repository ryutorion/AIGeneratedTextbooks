#pragma once

#include <expected>
#include <string>

#include "minilink_core/file_system.h"

namespace minilink {

// ファイルを読む代わりに、メモリーに対応付ける。Windowsの機能を使うので、こちらに置く。
class MappedFileSystem : public DiskFileSystem {
public:
    std::expected<FileData, FileError> read(const std::string& path) override;
};

}  // namespace minilink
