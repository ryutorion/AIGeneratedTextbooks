#include "minilink_core/archive.h"

#include <algorithm>
#include <charconv>
#include <format>
#include <utility>

#include "minilink_core/byte_reader.h"
#include "minilink_core/bytes.h"

namespace minilink {
namespace {

constexpr std::size_t kMagicSize = 8;  // "!<arch>\n"

// メンバーの前に付くヘッダー。すべての欄が文字で、余りは空白で埋める。
struct MemberHeader {
    char name[16];
    char date[12];
    char user_id[6];
    char group_id[6];
    char mode[8];
    char size[10];  // 10進数。ヘッダーを含まない
    char end[2];    // "`\n"
};
static_assert(sizeof(MemberHeader) == 60);
static_assert(offsetof(MemberHeader, size) == 48);

std::string_view trim_right(std::string_view text) {
    const std::size_t last = text.find_last_not_of(' ');
    return last == std::string_view::npos ? std::string_view{} : text.substr(0, last + 1);
}

std::optional<std::uint32_t> parse_decimal(std::string_view text) {
    std::uint32_t value = 0;
    const char* const end = text.data() + text.size();
    const auto [last, error] = std::from_chars(text.data(), end, value);
    if (error != std::errc{} || last != end) return std::nullopt;
    return value;
}

class ArchiveParser {
public:
    ArchiveParser(Archive& archive, Diagnostics& diagnostics)
        : archive_(archive), reader_(archive.bytes), diagnostics_(diagnostics) {}

    bool parse() {
        std::uint64_t offset = kMagicSize;
        while (offset < reader_.size()) {
            const auto next = parse_member(offset);
            if (!next) return false;
            offset = *next;
        }
        // 第2リンカーメンバーがあれば、そちらを使う。
        const bool ok = second_index_ ? parse_second_index(*second_index_)
                                      : !first_index_ || parse_first_index(*first_index_);
        // ファイルが約束どおりに並んでいるとは限らないので、自分で並べ直す。
        std::ranges::stable_sort(archive_.symbols, {}, &ArchiveSymbol::name);
        return ok;
    }

private:
    // 次のメンバーの位置を返す。
    std::optional<std::uint64_t> parse_member(std::uint64_t offset) {
        const auto header = read(offset, sizeof(MemberHeader), "member header");
        if (!header) return std::nullopt;
        const std::string_view text = as_text(*header);
        const std::string_view name =
            trim_right(text.substr(offsetof(MemberHeader, name), sizeof(MemberHeader::name)));
        const auto size = parse_decimal(
            trim_right(text.substr(offsetof(MemberHeader, size), sizeof(MemberHeader::size))));
        if (!size || !text.ends_with("`\n")) {
            malformed(std::format("member at 0x{:X} has an invalid header", offset));
            return std::nullopt;
        }
        const auto data = read(offset + sizeof(MemberHeader), *size, "archive member");
        if (!data || !add_member(static_cast<std::uint32_t>(offset), name, *data)) {
            return std::nullopt;
        }
        const std::uint64_t end = offset + sizeof(MemberHeader) + *size;
        return end + end % 2;  // メンバーは偶数の位置から始まる
    }

    bool add_member(std::uint32_t offset, std::string_view name, std::span<const std::byte> data) {
        if (name == "/") {
            // 同じ名前で2つある。1つ目と2つ目で形式が違う。
            (first_index_ ? second_index_ : first_index_) = data;
            return true;
        }
        if (name == "//") {
            long_names_ = as_text(data);
            return true;
        }
        if (name.starts_with("/<")) return true;  // 知らない特別なメンバーは読み飛ばす

        ArchiveMember member{.offset = offset, .data = data};
        if (name.starts_with('/')) {
            const auto position = parse_decimal(name.substr(1));
            if (!position || *position >= long_names_.size()) {
                return malformed(std::format("member at 0x{:X} has an invalid name", offset));
            }
            const std::string_view rest = long_names_.substr(*position);
            member.name = rest.substr(0, rest.find_first_of(std::string_view("\0\n", 2)));
        } else {
            member.name = name;
        }
        if (member.name.ends_with('/')) member.name.pop_back();
        archive_.members.push_back(std::move(member));
        return true;
    }

    // 第1リンカーメンバー。整数はビッグエンディアンで、位置と名前が1対1に並ぶ。
    bool parse_first_index(std::span<const std::byte> data) {
        auto u32 = [&](std::size_t offset) {
            return std::byteswap(load_le<std::uint32_t>(data, offset));
        };
        if (data.size() < 4) return bad_index();
        const std::uint32_t count = u32(0);
        if (count > (data.size() - 4) / 4) return bad_index();
        std::string_view names = as_text(data.subspan(4 + std::size_t{count} * 4));
        for (std::size_t i = 0; i < count; ++i) {
            if (!add_symbol(names, u32(4 + i * 4))) return bad_index();
        }
        return true;
    }

    // 第2リンカーメンバー。リトルエンディアンで、名前は辞書順に並ぶ。
    bool parse_second_index(std::span<const std::byte> data) {
        if (data.size() < 4) return bad_index();
        const std::uint32_t member_count = load_le<std::uint32_t>(data, 0);
        if (member_count > (data.size() - 4) / 4) return bad_index();
        const auto offsets = data.subspan(4, std::size_t{member_count} * 4);
        const auto rest = data.subspan(4 + offsets.size());
        if (rest.size() < 4) return bad_index();
        const std::uint32_t symbol_count = load_le<std::uint32_t>(rest, 0);
        if (symbol_count > (rest.size() - 4) / 2) return bad_index();
        std::string_view names = as_text(rest.subspan(4 + std::size_t{symbol_count} * 2));
        for (std::size_t i = 0; i < symbol_count; ++i) {
            const auto number = load_le<std::uint16_t>(rest, 4 + i * 2);  // 1から始まる
            if (number == 0 || number > member_count) return bad_index();
            if (!add_symbol(names, load_le<std::uint32_t>(offsets, (number - 1) * 4u))) {
                return bad_index();
            }
        }
        return true;
    }

    // names の先頭から名前を1つ取り出し、offset にあるメンバーと結び付ける。
    bool add_symbol(std::string_view& names, std::uint32_t offset) {
        const std::size_t end = names.find('\0');
        const auto member =
            std::ranges::lower_bound(archive_.members, offset, {}, &ArchiveMember::offset);
        if (end == std::string_view::npos || member == archive_.members.end() ||
            member->offset != offset) {
            return false;
        }
        archive_.symbols.push_back(
            {.name = names.substr(0, end),
             .member_index = static_cast<std::size_t>(member - archive_.members.begin())});
        names.remove_prefix(end + 1);
        return true;
    }

    bool bad_index() { return malformed("the symbol index is broken"); }

    bool malformed(std::string_view message) {
        diagnostics_.error(DiagCode::MalformedArchive,
                           std::format("{}: {}", archive_.path, message));
        return false;
    }

    std::optional<std::span<const std::byte>> read(std::uint64_t offset, std::uint64_t size,
                                                   std::string_view what) {
        const auto bytes = reader_.slice(offset, size);
        if (bytes) return *bytes;
        malformed(std::format("{} is outside the file (offset 0x{:X}, size 0x{:X})", what,
                              bytes.error().offset, bytes.error().size));
        return std::nullopt;
    }

    Archive& archive_;
    ByteReader reader_;
    Diagnostics& diagnostics_;
    std::optional<std::span<const std::byte>> first_index_;
    std::optional<std::span<const std::byte>> second_index_;
    std::string_view long_names_;
};

}  // namespace

const ArchiveSymbol* Archive::find(std::string_view name) const {
    const auto it = std::ranges::lower_bound(symbols, name, {}, &ArchiveSymbol::name);
    return it != symbols.end() && it->name == name ? &*it : nullptr;
}

std::optional<Archive> parse_archive(std::string path, FileData bytes, Diagnostics& diagnostics) {
    Archive archive;
    archive.path = std::move(path);
    archive.bytes = std::move(bytes);
    if (!ArchiveParser(archive, diagnostics).parse()) return std::nullopt;
    return archive;
}

}  // namespace minilink
