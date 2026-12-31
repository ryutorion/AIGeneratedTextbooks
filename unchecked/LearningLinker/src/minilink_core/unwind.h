#pragma once

#include "minilink_core/diagnostics.h"
#include "minilink_core/image.h"
#include "minilink_core/layout.h"

namespace minilink {

// .pdata の項目を関数の番地の順に並べ、例外ディレクトリーとしてヘッダーに登録する。
// 再配置を適用した後に呼ぶ。
void set_exception_directory(const Layout& layout, Image& image, Diagnostics& diagnostics);

}  // namespace minilink
