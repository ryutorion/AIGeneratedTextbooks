#include "minilink_core/archive_writer.h"

#include <algorithm>
#include <bit>
#include <cstdint>
#include <format>
#include <string_view>
#include <utility>

#include "minilink_core/bytes.h"

namespace minilink {
namespace {

void append_text(std::vector<std::byte>& out, std::string_view text) {
    out.append_range(std::as_bytes(std::span(text)));
}

// ヘッダーと中身を加える。日付は0にして、同じ入力から同じ出力を作る。
void append_member(std::vector<std::byte>& out, std::string_view name,
                   std::span<const std::byte> data) {
    append_text(
        out, std::format("{:<16}{:<12}{:<6}{:<6}{:<8}{:<10}`\n", name, 0, "", "", 0, data.size()));
    out.append_range(data);
    if (out.size() % 2 != 0) out.push_back(std::byte{'\n'});  // 次は偶数の位置から
}

}  // namespace

std::vector<std::byte> write_archive(std::span<const NewMember> members) {
    // 15文字を超える名前は、長い名前の表に置き、その位置を書く。
    std::vector<std::byte> long_names;
    std::vector<std::string> names;
    for (const NewMember& member : members) {
        if (member.name.size() <= 15) {
            names.push_back(member.name + "/");
        } else {
            names.push_back(std::format("/{}", long_names.size()));
            append_string(long_names, member.name);
        }
    }

    std::vector<std::pair<std::string_view, std::size_t>> symbols;  // 名前と、メンバーの番号
    for (std::size_t i = 0; i < members.size(); ++i) {
        for (const std::string& symbol : members[i].symbols) symbols.emplace_back(symbol, i);
    }
    const auto symbol_count = static_cast<std::uint32_t>(symbols.size());

    // メンバーの位置は索引の大きさで決まる。1回目は位置を0として組み立て、大きさを知る。
    std::vector<std::uint32_t> offsets(members.size());
    auto build = [&] {
        // 第1リンカーメンバー：ビッグエンディアンで、メンバーの順に並べる。
        std::ranges::stable_sort(symbols, {}, [](const auto& s) { return s.second; });
        std::vector<std::byte> first;
        append(first, std::byteswap(symbol_count));
        for (const auto& [name, member] : symbols) append(first, std::byteswap(offsets[member]));
        for (const auto& [name, member] : symbols) append_string(first, name);

        // 第2リンカーメンバー：リトルエンディアンで、名前の順に並べる。
        std::ranges::stable_sort(symbols, {}, [](const auto& s) { return s.first; });
        std::vector<std::byte> second;
        append(second, static_cast<std::uint32_t>(members.size()));
        for (const std::uint32_t offset : offsets) append(second, offset);
        append(second, symbol_count);
        for (const auto& [name, member] : symbols) {
            append(second, static_cast<std::uint16_t>(member + 1));
        }
        for (const auto& [name, member] : symbols) append_string(second, name);

        std::vector<std::byte> out;
        append_text(out, "!<arch>\n");
        append_member(out, "/", first);
        append_member(out, "/", second);
        if (!long_names.empty()) append_member(out, "//", long_names);
        for (std::size_t i = 0; i < members.size(); ++i) {
            offsets[i] = static_cast<std::uint32_t>(out.size());
            append_member(out, names[i], members[i].data);
        }
        return out;
    };
    build();
    return build();
}

}  // namespace minilink
