#pragma once

#include "minilink_core/diagnostics.h"
#include "minilink_core/object_file.h"
#include "minilink_core/symbol_table.h"

namespace minilink {

// どこにも定義のない外部シンボルを、名前ごとにまとめて報告する。
void report_undefined(const ObjectList& objects, const SymbolTable& symbols,
                      Diagnostics& diagnostics);

}  // namespace minilink
