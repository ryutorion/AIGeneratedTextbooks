#include "minilink_core/linker_symbols.h"

#include <algorithm>
#include <cstdint>
#include <string>

#include "minilink_core/byte_reader.h"
#include "minilink_core/synthetic.h"

namespace minilink {
namespace {

// 制御フローガード（CFG）などの表の場所と件数。
// minilinkは表を作らないので、すべて「なし」を表す0にする。
constexpr std::string_view kZeroSymbols[] = {
    "__enclave_config",      "__guard_eh_cont_count", "__guard_eh_cont_table", "__guard_fids_count",
    "__guard_fids_table",    "__guard_flags",         "__guard_iat_count",     "__guard_iat_table",
    "__guard_longjmp_count", "__guard_longjmp_table", "__volatile_metadata",
};

}  // namespace

bool is_linker_symbol(std::string_view name) {
    return name == "__ImageBase" || std::ranges::contains(kZeroSymbols, name);
}

std::unique_ptr<ObjectFile> define_linker_symbols(std::span<const std::string_view> names) {
    SyntheticObject object("minilink");
    for (const std::string_view name : names) {
        const bool is_image = name == "__ImageBase";
        object.add_symbol(std::string(name), is_image ? kSymbolImage : coff::kSymbolAbsolute, 0);
    }
    return object.finish();
}

pe::DataDirectory find_load_config(const SymbolTable& symbols, const Layout& layout) {
    const Definition* definition = symbols.find("_load_config_used");
    if (!definition || definition->symbol->section_number <= 0) return {};
    const std::size_t index = definition->symbol->section_number - 1;
    const Placement& placement = layout.placements[definition->object_index][index];
    const std::uint32_t offset = definition->symbol->value;
    // 構造体の先頭の4バイトが、構造体の大きさ。
    const auto size =
        ByteReader(definition->object->sections[index].data).slice(offset, sizeof(std::uint32_t));
    if (placement.section_number == 0 || !size) return {};
    return {.rva = placement.rva + offset, .size = load_le<std::uint32_t>(*size, 0)};
}

}  // namespace minilink
