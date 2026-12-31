#include "minilink_core/object_writer.h"

#include <cassert>
#include <cstdint>
#include <cstring>
#include <string>
#include <variant>

#include "minilink_core/bytes.h"
#include "minilink_core/coff.h"

namespace minilink {
namespace {

class StringTable {
public:
    // 8文字までの名前はそのまま書き、長い名前は、文字列テーブルでの位置を書く。
    void set_name(char (&field)[8], std::string_view name) {
        if (name.size() <= sizeof(field)) {
            std::memcpy(field, name.data(), name.size());
            return;
        }
        const auto offset = static_cast<std::uint32_t>(sizeof(std::uint32_t) + text_.size());
        std::memcpy(field + 4, &offset, sizeof(offset));
        append_string(text_, name);
    }
    void write(std::vector<std::byte>& out) const {
        append(out, static_cast<std::uint32_t>(sizeof(std::uint32_t) + text_.size()));
        out.append_range(text_);
    }

private:
    std::vector<std::byte> text_;
};

}  // namespace

std::vector<std::byte> write_object(const ObjectFile& object) {
    // セクションごとに、中身と再配置を続けて置く。
    std::size_t offset =
        sizeof(coff::FileHeader) + object.sections.size() * sizeof(coff::SectionHeader);
    std::vector<std::byte> headers;
    std::vector<std::byte> contents;
    for (const Section& section : object.sections) {
        assert(section.name.size() <= 8 && section.relocations.size() < 0xFFFF);
        coff::SectionHeader header{
            .size_of_raw_data = static_cast<std::uint32_t>(section.data.size()),
            .pointer_to_raw_data = static_cast<std::uint32_t>(offset),
            .pointer_to_relocations = static_cast<std::uint32_t>(offset + section.data.size()),
            .number_of_relocations = static_cast<std::uint16_t>(section.relocations.size()),
            .characteristics = section.characteristics,
        };
        std::memcpy(header.name, section.name.data(), section.name.size());
        append(headers, header);

        contents.append_range(section.data);
        for (const Relocation& relocation : section.relocations) {
            append(contents, relocation.offset);
            append(contents, relocation.symbol_index);
            append(contents, relocation.type);
        }
        offset = sizeof(coff::FileHeader) + object.sections.size() * sizeof(coff::SectionHeader) +
                 contents.size();
    }

    std::vector<std::byte> out;
    append(out, coff::FileHeader{
                    .machine = object.machine,
                    .number_of_sections = static_cast<std::uint16_t>(object.sections.size()),
                    .pointer_to_symbol_table = static_cast<std::uint32_t>(offset),
                    .number_of_symbols = static_cast<std::uint32_t>(object.symbols.size()),
                });
    out.append_range(headers);
    out.append_range(contents);

    StringTable strings;
    for (const Symbol& symbol : object.symbols) {
        assert(std::holds_alternative<std::monostate>(symbol.aux));
        coff::SymbolRecord record{
            .value = symbol.value,
            .section_number = static_cast<std::int16_t>(symbol.section_number),
            .type = symbol.type,
            .storage_class = symbol.storage_class,
        };
        strings.set_name(record.name, symbol.name);
        out.append_range(std::as_bytes(std::span(&record, 1)));
    }
    strings.write(out);
    return out;
}

}  // namespace minilink
