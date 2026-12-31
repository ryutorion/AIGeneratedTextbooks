#include "minilink_core/export.h"

#include <algorithm>
#include <charconv>
#include <cstddef>
#include <format>
#include <ranges>
#include <set>
#include <utility>

#include "minilink_core/byte_reader.h"
#include "minilink_core/bytes.h"
#include "minilink_core/coff.h"
#include "minilink_core/pe.h"
#include "minilink_core/synthetic.h"
#include "minilink_core/text.h"

namespace minilink {
namespace {

// "@123" を読む。番号は1から65535まで。
std::optional<std::uint16_t> parse_ordinal(std::string_view text) {
    std::uint16_t value = 0;
    const char* const end = text.data() + text.size();
    const auto [last, error] = std::from_chars(text.data() + 1, end, value);
    if (error != std::errc{} || last != end || value == 0) return std::nullopt;
    return value;
}

}  // namespace

std::optional<Export> parse_export(std::string_view text) {
    Export result;
    bool first = true;
    for (const auto part : std::views::split(text, ',')) {
        const std::string_view word(part);
        if (first) {
            first = false;
            const std::size_t equal = word.find('=');
            result.name = word.substr(0, equal);
            const std::string_view target =
                equal == std::string_view::npos ? word : word.substr(equal + 1);
            if (result.name.empty() || target.empty()) return std::nullopt;
            // C++の修飾名は ? で始まる。それ以外で . を含むなら、ほかのDLLへの転送とみなす。
            const bool forward =
                equal != std::string_view::npos && !target.starts_with('?') && target.contains('.');
            (forward ? result.forward : result.symbol) = target;
        } else if (word.starts_with('@')) {
            const auto ordinal = parse_ordinal(word);
            if (!ordinal) return std::nullopt;
            result.ordinal = *ordinal;
        } else if (equals_ignore_case(word, "NONAME")) {
            result.no_name = true;
        } else if (equals_ignore_case(word, "DATA")) {
            result.is_data = true;
        } else if (equals_ignore_case(word, "PRIVATE")) {
            result.is_private = true;
        } else {
            return std::nullopt;
        }
    }
    if (result.name.empty() || (result.no_name && result.ordinal == 0)) return std::nullopt;
    return result;
}

std::vector<Export> assign_ordinals(std::vector<Export> exports, Diagnostics& diagnostics) {
    // 名前の順に番号を付けるので、入力の順番が変わっても結果は同じになる。
    std::ranges::stable_sort(exports, {}, &Export::name);
    const auto same = std::ranges::unique(exports, {}, &Export::name);
    exports.erase(same.begin(), same.end());

    std::set<std::uint16_t> used;
    for (const Export& e : exports) {
        if (e.ordinal != 0 && !used.insert(e.ordinal).second) {
            diagnostics.error(DiagCode::InvalidExport,
                              std::format("ordinal {} is used more than once", e.ordinal));
        }
    }
    // 指定された番号のうち最小のものから始めると、番地の表が短くなる。
    std::uint32_t next = used.empty() ? 1 : *used.begin();
    for (Export& e : exports) {
        if (e.ordinal != 0) continue;
        while (next <= UINT16_MAX && used.contains(static_cast<std::uint16_t>(next))) ++next;
        if (next > UINT16_MAX) {
            diagnostics.error(DiagCode::InvalidExport, "too many exports; the limit is 65535");
            break;
        }
        e.ordinal = static_cast<std::uint16_t>(next++);
    }
    std::ranges::sort(exports, {}, &Export::ordinal);
    return exports;
}

std::unique_ptr<ObjectFile> make_export_table(const std::string& dll,
                                              std::span<const Export> exports) {
    using Directory = pe::ExportDirectory;
    std::vector<const Export*> named;
    for (const Export& e : exports) {
        if (!e.no_name) named.push_back(&e);
    }
    std::ranges::sort(named, {}, &Export::name);  // ローダーが二分探索する

    // ディレクトリー、番地の表、名前の表、番号の表、文字列の順に並べる。
    const std::uint32_t base = exports.front().ordinal;
    const std::uint32_t address_count = exports.back().ordinal - base + 1;
    const auto name_count = static_cast<std::uint32_t>(named.size());
    const std::uint32_t addresses = sizeof(Directory);
    const std::uint32_t names = addresses + address_count * 4;
    const std::uint32_t ordinals = names + name_count * 4;
    std::vector<std::byte> data(ordinals + name_count * 2);

    SyntheticObject object("export table");
    std::vector<std::pair<std::uint32_t, std::uint32_t>> relocations;  // 位置とシンボル
    auto add_string = [&](const std::string& text) {
        const auto offset = static_cast<std::uint32_t>(data.size());
        append_string(data, text);
        return object.add_symbol("text", 1, offset, coff::kClassStatic);
    };
    auto add_table = [&](std::size_t field, std::uint32_t offset) {
        relocations.emplace_back(static_cast<std::uint32_t>(field),
                                 object.add_symbol("table", 1, offset, coff::kClassStatic));
    };

    store_le(std::span(data), offsetof(Directory, ordinal_base), base);
    store_le(std::span(data), offsetof(Directory, address_count), address_count);
    store_le(std::span(data), offsetof(Directory, name_count), name_count);
    relocations.emplace_back(static_cast<std::uint32_t>(offsetof(Directory, name)),
                             add_string(dll));
    add_table(offsetof(Directory, addresses), addresses);
    if (name_count != 0) {
        add_table(offsetof(Directory, names), names);
        add_table(offsetof(Directory, name_ordinals), ordinals);
    }
    for (const Export& e : exports) {
        // 転送では、関数の番地の代わりに、転送先を書いた文字列を指す。
        const std::uint32_t target =
            e.forward.empty() ? object.add_symbol(e.symbol, 0, 0) : add_string(e.forward);
        relocations.emplace_back(addresses + (e.ordinal - base) * 4, target);
    }
    for (std::uint32_t i = 0; i < name_count; ++i) {
        relocations.emplace_back(names + i * 4, add_string(named[i]->name));
        store_le(std::span(data), ordinals + i * 2,
                 static_cast<std::uint16_t>(named[i]->ordinal - base));
    }

    const int section = object.add_section(
        ".edata", coff::kSectionInitializedData | coff::kSectionRead | alignment_flag(4),
        std::move(data));
    for (const auto& [offset, symbol] : relocations) {
        object.add_relocation(section, offset, symbol, coff::kRelAddr32Nb);
    }
    return object.finish();
}

}  // namespace minilink
