#pragma once

#include <memory>
#include <string_view>

#include "minilink_core/content_hash.h"
#include "minilink_core/image.h"
#include "minilink_core/layout.h"
#include "minilink_core/object_file.h"
#include "minilink_core/symbol_table.h"

namespace minilink {

// デバッグディレクトリーと、PDBの名前を書いたRSDSレコードを持つオブジェクトを作る。
std::unique_ptr<ObjectFile> make_debug_directory(std::string_view pdb_path);

// 上のオブジェクトを配置した後に呼び、データディレクトリーとファイル上の位置を設定する。
void set_debug_directory(const SymbolTable& symbols, const Layout& layout, Image& image);

// EXEとPDBの組を表す値を、RSDSレコードに書く。
// 日時の欄も、この値の一部にする。デバッガーは、EXEの版を見分けるために使う。
void set_pdb_guid(Image& image, const Guid& guid);

}  // namespace minilink
