#include "minilink_core/file_kind.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <string_view>

#include "minilink_core/byte_reader.h"
#include "minilink_core/coff.h"

namespace minilink {
namespace {

bool starts_with(std::span<const std::byte> bytes, std::string_view prefix) {
    return bytes.size() >= prefix.size() &&
           std::ranges::equal(bytes.first(prefix.size()), prefix, {}, {},
                              [](char c) { return static_cast<std::byte>(c); });
}

// machine が0、number_of_sections が0xFFFFに見える、匿名ヘッダーを持つファイル。
FileKind identify_anonymous(std::span<const std::byte> bytes) {
    using Header = coff::AnonymousHeader;
    if (bytes.size() < offsetof(Header, version) + sizeof(Header::version)) {
        return FileKind::UnknownAnonymous;
    }
    const auto version = load_le<std::uint16_t>(bytes, offsetof(Header, version));
    if (version == 0) return FileKind::ShortImport;
    if (bytes.size() < sizeof(Header)) return FileKind::UnknownAnonymous;

    const auto class_id = bytes.subspan(offsetof(Header, class_id), sizeof(Header::class_id));
    if (version >= 2 && std::ranges::equal(class_id, coff::kBigObjectClassId)) {
        return FileKind::BigObject;
    }
    if (std::ranges::equal(class_id, coff::kLtcgClassId)) return FileKind::LtcgObject;
    return FileKind::UnknownAnonymous;
}

}  // namespace

FileKind identify_file(std::span<const std::byte> bytes) {
    using namespace std::string_view_literals;
    if (starts_with(bytes, "!<arch>\n")) return FileKind::Archive;
    if (starts_with(bytes, "MZ")) return FileKind::Image;
    if (starts_with(bytes, "\0\0\0\0\x20\0\0\0\xFF\xFF\0\0\xFF\xFF\0\0"sv)) {
        return FileKind::Resource;
    }
    if (starts_with(bytes, "\0\0\xFF\xFF"sv)) return identify_anonymous(bytes);
    return FileKind::Object;
}

}  // namespace minilink
