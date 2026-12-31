#pragma once

#include "minilink_core/image.h"
#include "minilink_core/layout.h"
#include "minilink_core/symbol_table.h"

namespace minilink {

// CRTの _tls_used があれば、TLSディレクトリーとしてヘッダーに登録する。
// 再配置を適用した後に呼ぶ。
void set_tls_directory(const SymbolTable& symbols, const Layout& layout, Image& image);

}  // namespace minilink
