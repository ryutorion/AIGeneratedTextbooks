#pragma once

#include <cstddef>
#include <span>
#include <string>
#include <vector>

#include "minilink_core/export.h"

namespace minilink {

// dll が公開するもののインポートライブラリを作る。link.exe でも使える。
std::vector<std::byte> make_import_library(const std::string& dll, std::span<const Export> exports);

}  // namespace minilink
