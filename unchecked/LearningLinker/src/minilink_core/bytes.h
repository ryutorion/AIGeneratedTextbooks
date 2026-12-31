#pragma once

#include <bit>
#include <cstddef>
#include <span>
#include <string_view>
#include <type_traits>
#include <vector>

namespace minilink {

// 構造体の内容を、そのまま末尾に加える。
template <typename T>
void append(std::vector<std::byte>& out, const T& value) {
    static_assert(std::endian::native == std::endian::little);
    static_assert(std::has_unique_object_representations_v<T>);  // 詰め物がない
    out.append_range(std::as_bytes(std::span(&value, 1)));
}

// 文字列と、終わりのNULを加える。
inline void append_string(std::vector<std::byte>& out, std::string_view text) {
    out.append_range(std::as_bytes(std::span(text)));
    out.push_back(std::byte{0});
}

// 複製せずに、バイト列を文字列として見る。
inline std::string_view as_text(std::span<const std::byte> bytes) {
    return {reinterpret_cast<const char*>(bytes.data()), bytes.size()};
}

}  // namespace minilink
