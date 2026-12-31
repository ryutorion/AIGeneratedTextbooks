#include "minilink_core/tls.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>

#include "minilink_core/byte_reader.h"
#include "minilink_core/coff.h"
#include "minilink_core/pe.h"

namespace minilink {

void set_tls_directory(const SymbolTable& symbols, const Layout& layout, Image& image) {
    const Definition* definition = symbols.find("_tls_used");
    if (!definition || definition->symbol->section_number <= 0) return;
    const Placement& placement =
        layout.placements[definition->object_index][definition->symbol->section_number - 1];
    if (placement.section_number == 0) return;

    ImageSection& section = image.sections[placement.section_number - 1];
    const std::uint64_t offset = std::uint64_t{placement.offset} + definition->symbol->value;
    if (offset + sizeof(pe::TlsDirectory) > section.data.size()) return;
    image.directories[pe::kDirectoryTls] = {.rva = section.rva + static_cast<std::uint32_t>(offset),
                                            .size = sizeof(pe::TlsDirectory)};

    // テンプレートのアラインメントを知っているのはリンカーだけなので、CRTは0のままにしている。
    std::uint32_t alignment = 0;
    for (const OutputSection& output : layout.sections) {
        for (const PlacedSection& input : output.inputs) {
            if (!input.section->name.starts_with(".tls")) continue;
            alignment =
                std::max(alignment, input.section->characteristics & coff::kSectionAlignMask);
        }
    }
    const auto field =
        std::span(section.data)
            .subspan(offset + offsetof(pe::TlsDirectory, characteristics), sizeof(std::uint32_t));
    store_le(field, 0, load_le<std::uint32_t>(field, 0) | alignment);
}

}  // namespace minilink
