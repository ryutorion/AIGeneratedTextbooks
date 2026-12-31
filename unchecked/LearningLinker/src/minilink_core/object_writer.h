#pragma once

#include <cstddef>
#include <vector>

#include "minilink_core/object_file.h"

namespace minilink {

// object をCOFFオブジェクトのバイト列にする。
// 対象は、補助レコードを持たない小さなオブジェクト（SyntheticObject で作ったもの）だけ。
std::vector<std::byte> write_object(const ObjectFile& object);

}  // namespace minilink
