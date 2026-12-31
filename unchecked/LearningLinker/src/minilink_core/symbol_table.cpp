#include "minilink_core/symbol_table.h"

#include <algorithm>
#include <format>
#include <optional>
#include <variant>

#include "minilink_core/coff.h"
#include "minilink_core/parallel.h"
#include "minilink_core/synthetic.h"

namespace minilink {

namespace {

bool is_live(const Definition& definition) {
    const std::int32_t number = definition.symbol->section_number;
    return number <= 0 || definition.object->sections[number - 1].live;
}

// 番地ではなく、値そのものを表すシンボルか。
bool is_absolute(const Symbol& symbol) {
    return symbol.section_number == coff::kSymbolAbsolute;
}

// セクションに属さない定義か。
bool is_defined_without_section(const Symbol& symbol) {
    return symbol.is_common() || is_absolute(symbol) || symbol.section_number == kSymbolImage;
}

// 登録済みの current を、新しい next で置き換えるべきか。どちらも残せないなら値を返さない。
std::optional<bool> should_replace(const Definition& current, const Definition& next) {
    if (!is_live(current)) return true;  // LARGEST で、後のほうが選ばれた
    const Symbol& a = *current.symbol;
    const Symbol& b = *next.symbol;
    if (a.is_common() && b.is_common()) return b.value > a.value;
    if (a.is_common()) return true;
    if (b.is_common()) return false;
    if (is_absolute(a) && is_absolute(b) && a.value == b.value) return false;
    return std::nullopt;
}

}  // namespace

void SymbolTable::add_object(std::size_t object_index, ObjectFile& object,
                             Diagnostics& diagnostics) {
    comdats_.add_object(object, diagnostics);
    for (const Symbol& symbol : object.symbols) {
        if (const auto* weak = std::get_if<WeakExternal>(&symbol.aux)) {
            weak_.try_emplace(symbol.name, object_index, &object,
                              object.find_symbol(weak->target_index));
            continue;
        }
        if (symbol.storage_class != coff::kClassExternal) continue;
        if (symbol.section_number <= 0 && !is_defined_without_section(symbol)) continue;
        const Definition definition{object_index, &object, &symbol};
        if (!is_live(definition)) continue;

        const auto [it, added] = definitions_.try_emplace(symbol.name, definition);
        if (added) continue;
        if (const auto replace = should_replace(it->second, definition)) {
            if (*replace) it->second = definition;
        } else {
            diagnostics.error(DiagCode::DuplicateSymbol,
                              std::format("duplicate symbol {}\n    defined in {}\n    and in {}",
                                          diagnostics.display_name(symbol.name),
                                          it->second.object->path, object.path));
        }
    }
}

std::vector<const Symbol*> SymbolTable::commons() const {
    std::vector<const Symbol*> result;
    for (const auto& [name, definition] : definitions_) {
        if (definition.symbol->is_common()) result.push_back(definition.symbol);
    }
    std::ranges::sort(result, {}, &Symbol::name);
    return result;
}

void SymbolTable::add_alias(std::string_view name, std::string_view target) {
    aliases_.try_emplace(name, target);
}

const Definition* SymbolTable::find(std::string_view name) const {
    // 別名が輪になっていても止まるように、たどる回数を限る。
    for (std::size_t step = 0; step <= aliases_.size() + weak_.size(); ++step) {
        if (const auto it = definitions_.find(name); it != definitions_.end()) return &it->second;
        if (const auto alias = aliases_.find(name); alias != aliases_.end()) {
            name = alias->second;
            continue;
        }
        const auto weak = weak_.find(name);
        if (weak == weak_.end()) return nullptr;
        const Symbol& target = *weak->second.symbol;
        if (target.storage_class == coff::kClassStatic) return &weak->second;
        name = target.name;
    }
    return nullptr;
}

Definition resolve(std::size_t object_index, const ObjectFile& object, const Symbol& symbol,
                   const SymbolTable& symbols) {
    // 外部シンボルは、自分の中に定義があっても表で探す。
    // COMDATでは、別のオブジェクトの定義が選ばれていることがある。
    if (symbol.is_global()) {
        const Definition* definition = symbols.find(symbol.name);
        return definition ? *definition : Definition{};
    }
    return symbol.section_number != 0 ? Definition{object_index, &object, &symbol} : Definition{};
}

DefinitionTable::DefinitionTable(const ObjectList& objects, const SymbolTable& symbols,
                                 unsigned threads)
    : definitions_(objects.size()) {
    // symbols は、もう変わらない。読むだけなら、同時に使ってよい。
    parallel_for(objects.size(), threads, [&](std::size_t i) {
        const ObjectFile& object = *objects[i];
        std::vector<Definition>& definitions = definitions_[i];
        if (!object.symbols.empty()) definitions.resize(object.symbols.back().index + 1);
        for (const Symbol& symbol : object.symbols) {
            definitions[symbol.index] = resolve(i, object, symbol, symbols);
        }
    });
}

}  // namespace minilink
