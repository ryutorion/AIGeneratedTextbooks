#pragma once

#include <string>

#include "minilink_core/image.h"
#include "minilink_core/layout.h"
#include "minilink_core/object_file.h"
#include "minilink_core/symbol_table.h"

namespace minilink {

// 出力の内訳を、人が読むための文章にする。link.exe の /MAP に似た形にする。
std::string make_map(const std::string& name, const Image& image, const Layout& layout,
                     const ObjectList& objects, const SymbolTable& symbols);

}  // namespace minilink
