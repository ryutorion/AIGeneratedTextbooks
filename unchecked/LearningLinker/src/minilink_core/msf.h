#pragma once

#include <cstddef>
#include <expected>
#include <string>
#include <vector>

namespace minilink {

// MSF形式のファイルを作る。streams の添字が、ストリームの番号になる。
// 大きすぎて書けないときは、理由を返す。
std::expected<std::vector<std::byte>, std::string> write_msf(
    const std::vector<std::vector<std::byte>>& streams);

}  // namespace minilink
