#include "minilink_core/text.h"

#include <bit>
#include <cstdint>
#include <utility>

#include "minilink_core/byte_reader.h"

namespace minilink {
namespace {

// NULも区切りとみなす。オブジェクトに埋め込まれた文字列の末尾にあることがある。
bool is_space(char c) {
    return c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '\0';
}

void append_utf8(std::string& out, std::uint32_t code) {
    if (code < 0x80) {
        out += static_cast<char>(code);
        return;
    }
    // 先頭のバイトは長さを表し、続くバイトは6ビットずつ持つ。
    const int rest = code < 0x800 ? 1 : code < 0x10000 ? 2 : 3;
    constexpr std::uint32_t kLead[] = {0, 0xC0, 0xE0, 0xF0};
    out += static_cast<char>(kLead[rest] | (code >> (6 * rest)));
    for (int i = rest - 1; i >= 0; --i) {
        out += static_cast<char>(0x80 | ((code >> (6 * i)) & 0x3F));
    }
}

}  // namespace

std::optional<std::string> utf16_to_utf8(std::span<const std::byte> bytes) {
    if (bytes.size() < 2 || bytes.size() % 2 != 0) return std::nullopt;
    const bool big_endian = bytes[0] == std::byte{0xFE};
    auto unit = [&](std::size_t i) -> std::uint32_t {
        const auto value = load_le<std::uint16_t>(bytes, i * 2);
        return big_endian ? std::byteswap(value) : value;
    };
    if (unit(0) != 0xFEFF) return std::nullopt;

    std::string out;
    const std::size_t count = bytes.size() / 2;
    for (std::size_t i = 1; i < count; ++i) {
        std::uint32_t code = unit(i);
        if (code >= 0xD800 && code < 0xE000) {  // サロゲート。2つで1文字を表す
            if (code >= 0xDC00 || i + 1 == count) return std::nullopt;
            const std::uint32_t low = unit(++i);
            if (low < 0xDC00 || low >= 0xE000) return std::nullopt;
            code = 0x10000 + ((code - 0xD800) << 10) + (low - 0xDC00);
        }
        append_utf8(out, code);
    }
    return out;
}

bool matches_wildcard(std::string_view name, std::string_view pattern) {
    const std::size_t star = pattern.find('*');
    if (star == std::string_view::npos) return equals_ignore_case(name, pattern);
    const std::string_view head = pattern.substr(0, star);
    if (name.size() < head.size() || !equals_ignore_case(name.substr(0, head.size()), head)) {
        return false;
    }
    // * が何文字に当たるかを、短いほうから試す。
    for (std::size_t i = head.size(); i <= name.size(); ++i) {
        if (matches_wildcard(name.substr(i), pattern.substr(star + 1))) return true;
    }
    return false;
}

std::optional<std::vector<std::string>> split_arguments(std::string_view text) {
    if (text.starts_with("\xEF\xBB\xBF")) text.remove_prefix(3);  // UTF-8の印
    std::vector<std::string> args;
    std::string current;
    bool in_token = false;
    bool in_quote = false;
    for (const char c : text) {
        if (c == '"') {
            in_quote = !in_quote;
            in_token = true;
        } else if (is_space(c) && !in_quote) {
            if (in_token) args.push_back(std::exchange(current, {}));
            in_token = false;
        } else {
            current.push_back(c);
            in_token = true;
        }
    }
    if (in_quote) return std::nullopt;
    if (in_token) args.push_back(std::move(current));
    return args;
}

OptionText split_option(std::string_view arg) {
    // .drectve には、オプションでない引数や、空の引数も書ける。
    if (arg.starts_with("--")) {
        arg.remove_prefix(2);
    } else if (arg.starts_with('/') || arg.starts_with('-')) {
        arg.remove_prefix(1);
    }
    const std::size_t colon = arg.find(':');
    if (colon == std::string_view::npos) return {.name = arg};
    return {.name = arg.substr(0, colon), .value = arg.substr(colon + 1)};
}

}  // namespace minilink
