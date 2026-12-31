#pragma once

#include <memory>
#include <span>
#include <string_view>

#include "minilink_core/layout.h"
#include "minilink_core/object_file.h"
#include "minilink_core/pe.h"
#include "minilink_core/symbol_table.h"

namespace minilink {

// リンカーが定義することになっている名前か。
bool is_linker_symbol(std::string_view name);

// "memcpy_$fo$" のような、関数を差し替える機能（function override）のための名前か。
// この機能には対応しないので、ライブラリを探さず、定義がなくてもエラーにしない。
inline bool is_function_override(std::string_view name) {
    return name.ends_with("_$fo$");
}

// names を定義するオブジェクトを作る。どれも is_linker_symbol が true のもの。
std::unique_ptr<ObjectFile> define_linker_symbols(std::span<const std::string_view> names);

// ロード構成の場所。_load_config_used がなければ、どちらも0。
pe::DataDirectory find_load_config(const SymbolTable& symbols, const Layout& layout);

}  // namespace minilink
