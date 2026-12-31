#include "minilink_core/undefined.h"

#include <cstdint>
#include <format>
#include <map>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "minilink_core/coff.h"
#include "minilink_core/linker_symbols.h"

namespace minilink {
namespace {

constexpr std::size_t kMaxReferences = 3;  // 1つのシンボルについて表示する参照元の数

struct Undefined {
    std::string_view name;
    const ObjectFile* object = nullptr;  // 最初に参照していたオブジェクト
    std::vector<std::string> references;
};

// section の offset を含む関数を探す。直前にある、関数型のシンボルとする。
const Symbol* find_function(const ObjectFile& object, std::size_t section, std::uint32_t offset) {
    constexpr std::uint16_t kFunctionType = 0x20;
    const Symbol* best = nullptr;
    for (const Symbol& symbol : object.symbols) {
        if (symbol.type != kFunctionType || symbol.value > offset ||
            symbol.section_number != static_cast<std::int64_t>(section) + 1) {
            continue;
        }
        if (!best || symbol.value >= best->value) best = &symbol;
    }
    return best;
}

std::string describe_reference(const ObjectFile& object, std::size_t section, std::uint32_t offset,
                               const Diagnostics& diagnostics) {
    if (const Symbol* function = find_function(object, section, offset)) {
        return std::format("{} in {}", object.path, diagnostics.display_name(function->name));
    }
    return std::format("{} at {}+0x{:X}", object.path, object.sections[section].name, offset);
}

}  // namespace

void report_undefined(const ObjectList& objects, const SymbolTable& symbols,
                      Diagnostics& diagnostics) {
    std::vector<Undefined> list;  // 見つけた順
    std::map<std::string_view, std::size_t> index_of;

    for (const auto& pointer : objects) {
        const ObjectFile& object = *pointer;
        std::map<std::uint32_t, std::size_t> undefined;  // シンボルの番号から、list の添字へ
        for (const Symbol& symbol : object.symbols) {
            if (!symbol.is_global() || symbol.section_number != 0 || symbols.find(symbol.name)) {
                continue;
            }
            const auto [it, added] = index_of.try_emplace(symbol.name, list.size());
            if (added) list.push_back({.name = symbol.name, .object = &object});
            undefined.emplace(symbol.index, it->second);
        }
        if (undefined.empty()) continue;

        for (std::size_t i = 0; i < object.sections.size(); ++i) {
            // デバッグ情報からの参照は、利用者の役に立たないので示さない。
            const Section& section = object.sections[i];
            if (!section.live || section.name.starts_with(".debug$")) continue;
            for (const Relocation& relocation : section.relocations) {
                const auto it = undefined.find(relocation.symbol_index);
                if (it == undefined.end()) continue;
                std::string text = describe_reference(object, i, relocation.offset, diagnostics);
                auto& references = list[it->second].references;
                // 同じ関数からの参照は、1回だけ示す。
                if (references.empty() || references.back() != text) {
                    references.push_back(std::move(text));
                }
            }
        }
    }

    for (const Undefined& undefined : list) {
        if (undefined.references.empty() && is_function_override(undefined.name)) continue;
        std::string message =
            std::format("undefined symbol {}", diagnostics.display_name(undefined.name));
        const std::size_t count = undefined.references.size();
        // シンボル表にあるだけで、再配置からは使われていない場合。
        if (count == 0) message += "\n    referenced by " + undefined.object->path;
        for (std::size_t i = 0; i < count && i < kMaxReferences; ++i) {
            message += std::format("\n    referenced by {}", undefined.references[i]);
        }
        if (count > kMaxReferences) {
            message += std::format("\n    and {} more", count - kMaxReferences);
        }
        diagnostics.error(DiagCode::UndefinedSymbol, std::move(message));
    }
}

}  // namespace minilink
