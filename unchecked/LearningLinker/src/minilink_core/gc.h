#pragma once

#include <span>
#include <string>

#include "minilink_core/diagnostics.h"
#include "minilink_core/object_file.h"
#include "minilink_core/symbol_table.h"

namespace minilink {

// COMDATのセクションのうち、どこからも参照されないものの live を false にする。
// COMDATではないセクションと、roots のシンボルから、再配置をたどって調べる。
void discard_unreferenced(const ObjectList& objects, const SymbolTable& symbols,
                          const DefinitionTable& definitions, std::span<const std::string> roots,
                          Diagnostics& diagnostics);

}  // namespace minilink
