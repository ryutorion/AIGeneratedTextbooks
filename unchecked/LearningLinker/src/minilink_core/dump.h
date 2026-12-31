#pragma once

#include <string>

#include "minilink_core/archive.h"
#include "minilink_core/object_file.h"

namespace minilink {

// /DUMP の表示を作る。
std::string dump_object(const ObjectFile& object);

// ライブラリのメンバーと索引を、人が読める形にする。
std::string dump_archive(const Archive& archive);

}  // namespace minilink
