#pragma once

#include <memory>

#include "minilink_core/object_file.h"
#include "minilink_core/symbol_table.h"

namespace minilink {

// 定義が見つからなかったCOMMONシンボルに、.bss の領域を割り当てるオブジェクトを作る。
// 1つもなければ nullptr。
std::unique_ptr<ObjectFile> allocate_commons(const SymbolTable& symbols);

}  // namespace minilink
