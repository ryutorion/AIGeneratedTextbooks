#include "minilink_core/debug_directory.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <span>
#include <utility>
#include <vector>

#include "minilink_core/byte_reader.h"
#include "minilink_core/bytes.h"
#include "minilink_core/coff.h"
#include "minilink_core/pe.h"
#include "minilink_core/synthetic.h"

namespace minilink {
namespace {

constexpr const char* kSymbol = "__minilink_debug_directory";
constexpr std::uint32_t kRecordOffset = sizeof(pe::DebugDirectory);  // RSDSレコードの位置

}  // namespace

std::unique_ptr<ObjectFile> make_debug_directory(std::string_view pdb_path) {
    std::vector<std::byte> data;
    append(data, pe::DebugDirectory{.type = pe::kDebugTypeCodeView,
                                    .size_of_data = static_cast<std::uint32_t>(
                                        sizeof(pe::CodeViewRecord) + pdb_path.size() + 1)});
    append(data, pe::CodeViewRecord{.signature = {'R', 'S', 'D', 'S'}, .age = 1});
    append_string(data, pdb_path);

    SyntheticObject object("minilink debug directory");
    const int section = object.add_section(
        ".rdata$debug", coff::kSectionInitializedData | coff::kSectionRead | alignment_flag(4),
        std::move(data));
    object.add_symbol(kSymbol, section, 0);
    const std::uint32_t record =
        object.add_symbol("RSDS", section, kRecordOffset, coff::kClassStatic);
    object.add_relocation(section, offsetof(pe::DebugDirectory, address_of_raw_data), record,
                          coff::kRelAddr32Nb);
    return object.finish();
}

void set_debug_directory(const SymbolTable& symbols, const Layout& layout, Image& image) {
    const Definition* definition = symbols.find(kSymbol);
    if (!definition) return;
    const Placement& placement =
        layout.placements[definition->object_index][definition->symbol->section_number - 1];
    image.directories[pe::kDirectoryDebug] = {.rva = placement.rva,
                                              .size = sizeof(pe::DebugDirectory)};
    // デバッガーは、イメージを読み込まずに、ファイルから直接読むことがある。
    const std::size_t index = placement.section_number - 1u;
    store_le(std::span(image.sections[index].data),
             placement.offset + offsetof(pe::DebugDirectory, pointer_to_raw_data),
             section_file_offset(image, index) + placement.offset + kRecordOffset);
}

void set_pdb_guid(Image& image, const Guid& guid) {
    const std::uint32_t rva = image.directories[pe::kDirectoryDebug].rva;
    if (rva == 0) return;
    image.time_date_stamp = load_le<std::uint32_t>(guid, 0);
    for (ImageSection& section : image.sections) {
        if (rva < section.rva || rva - section.rva >= section.data.size()) continue;
        const std::size_t offset =
            rva - section.rva + kRecordOffset + offsetof(pe::CodeViewRecord, guid);
        std::ranges::copy(guid, section.data.begin() + static_cast<std::ptrdiff_t>(offset));
        store_le(std::span(section.data),
                 rva - section.rva + offsetof(pe::DebugDirectory, time_date_stamp),
                 image.time_date_stamp);
    }
}

}  // namespace minilink
