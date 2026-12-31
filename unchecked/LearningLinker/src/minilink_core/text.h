#pragma once

#include <algorithm>
#include <cstddef>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace minilink {

inline char to_upper_ascii(char c) {
    return c >= 'a' && c <= 'z' ? static_cast<char>(c - 'a' + 'A') : c;
}

// 英字の大文字と小文字を区別せずに比べる。
inline bool equals_ignore_case(std::string_view a, std::string_view b) {
    return std::ranges::equal(a, b, {}, to_upper_ascii, to_upper_ascii);
}

// パスから、フォルダーを除く。
inline std::string_view file_name(std::string_view path) {
    return path.substr(path.find_last_of("/\\") + 1);
}

// UTF-16のバイト列を、UTF-8にする。先頭にある印（BOM）で、バイトの順を見分ける。
// 印がないか、途中で切れているか、組にならないサロゲートがあれば、値を返さない。
std::optional<std::string> utf16_to_utf8(std::span<const std::byte> bytes);

// * を含むパターンに、名前が一致するか。英字の大文字と小文字は区別しない。
bool matches_wildcard(std::string_view name, std::string_view pattern);

// 空白で区切って引数に分ける。" で囲んだ部分の空白は残す。" が閉じていなければ値を返さない。
std::optional<std::vector<std::string>> split_arguments(std::string_view text);

// "/NAME:value" を分けたもの。
struct OptionText {
    std::string_view name;
    std::string_view value;  // : がなければ空
};
OptionText split_option(std::string_view arg);

}  // namespace minilink
