#pragma once

#include <cstdint>
#include <optional>
#include <string>

#include "minilink_core/command_line.h"
#include "minilink_core/diagnostics.h"
#include "minilink_core/symbol_table.h"

namespace minilink {

struct EntryPoint {
    std::string name;  // 最初に実行する関数。/NOENTRY なら空
    std::uint16_t subsystem;
};

// /ENTRY と /SUBSYSTEM のうち、指定されていないものを決める。
// main や WinMain のどれが定義されているかで判断する。決められなければ値を返さない。
std::optional<EntryPoint> choose_entry_point(const Options& options, const SymbolTable& symbols,
                                             Diagnostics& diagnostics);

}  // namespace minilink
