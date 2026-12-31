#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

namespace minilink {

// PDBの中のハッシュ表で使う、文字列のハッシュ値。計算方法は形式の一部として決まっている。
std::uint32_t hash_pdb_string(std::string_view text);

// 名前から、シンボルのレコードを探すための表。
struct SymbolName {
    std::string_view name;
    std::uint32_t offset = 0;  // レコードのストリームの中での位置
};
std::vector<std::byte> make_symbol_hash(std::span<const SymbolName> symbols);

// ストリームの名前から、番号を探すための表。
struct NamedStream {
    std::string_view name;
    std::uint32_t number = 0;
};
std::vector<std::byte> make_named_stream_map(std::span<const NamedStream> streams);

}  // namespace minilink
