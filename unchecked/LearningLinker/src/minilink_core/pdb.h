#pragma once

#include <cstddef>
#include <vector>

#include "minilink_core/content_hash.h"
#include "minilink_core/diagnostics.h"
#include "minilink_core/image.h"
#include "minilink_core/layout.h"
#include "minilink_core/object_file.h"
#include "minilink_core/symbol_table.h"

namespace minilink {

// PDBの中身。書き出す前に、GUIDを決める。
struct Pdb {
    std::vector<std::vector<std::byte>> streams;

    // EXEのRSDSレコードと同じ値を書く。
    void set_guid(const Guid& guid);
};

// デバッグ情報を読めないオブジェクトがあれば警告し、その分を除いて作る。
Pdb make_pdb(const Image& image, const Layout& layout, const ObjectList& objects,
             const SymbolTable& symbols, Diagnostics& diagnostics);

}  // namespace minilink
