#pragma once

#include <cstddef>
#include <span>
#include <string>
#include <vector>

namespace minilink {

// ライブラリに入れる1つのファイル。
struct NewMember {
    std::string name;
    std::vector<std::byte> data;
    std::vector<std::string> symbols;  // 索引に載せる名前
};

std::vector<std::byte> write_archive(std::span<const NewMember> members);

}  // namespace minilink
