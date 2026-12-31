#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "minilink_core/diagnostics.h"
#include "minilink_core/file_data.h"

namespace minilink {

// ライブラリに入っている1つのファイル。
struct ArchiveMember {
    std::uint32_t offset = 0;  // メンバーヘッダーの位置。索引はこの値で指す
    std::string name;
    std::span<const std::byte> data;
};

// 索引の1項目：「この名前の定義は、このメンバーにある」。
struct ArchiveSymbol {
    std::string_view name;
    std::size_t member_index = 0;
};

// 解析済みのライブラリ。
struct Archive {
    std::string path;
    FileData bytes;
    std::vector<ArchiveMember> members;  // 索引などの特別なメンバーを除く。offset の小さい順
    std::vector<ArchiveSymbol> symbols;  // 名前の順

    Archive() = default;
    // data と name は bytes の中を指すので、複製を禁止する。
    Archive(Archive&&) = default;
    Archive& operator=(Archive&&) = default;

    // 索引から探す。なければ nullptr。
    const ArchiveSymbol* find(std::string_view name) const;
};

// 形式に誤りがあれば diagnostics に加え、値を返さない。
std::optional<Archive> parse_archive(std::string path, FileData bytes, Diagnostics& diagnostics);

}  // namespace minilink
