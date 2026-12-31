#include "minilink_core/dump.h"

#include <cstdint>
#include <format>
#include <iterator>
#include <utility>
#include <variant>

#include "minilink_core/coff.h"
#include "minilink_core/file_kind.h"
#include "minilink_core/import.h"

namespace minilink {
namespace {

std::string section_flags(std::uint32_t characteristics) {
    static constexpr std::pair<std::uint32_t, const char*> kNames[] = {
        {coff::kSectionCode, "code"},
        {coff::kSectionInitializedData, "data"},
        {coff::kSectionUninitializedData, "bss"},
        {coff::kSectionInfo, "info"},
        {coff::kSectionRemove, "remove"},
        {coff::kSectionComdat, "comdat"},
        {coff::kSectionDiscardable, "discard"},
        {coff::kSectionExecute, "execute"},
        {coff::kSectionRead, "read"},
        {coff::kSectionWrite, "write"},
    };
    std::string text;
    for (const auto& [bit, name] : kNames) {
        if (!(characteristics & bit)) continue;
        if (!text.empty()) text += ' ';
        text += name;
    }
    return text;
}

void dump_sections(const ObjectFile& object, std::string& out) {
    auto it = std::back_inserter(out);
    std::format_to(it, "\nsections: {}\n", object.sections.size());
    std::format_to(it, "{:>4}  {:<16} {:>8} {:>8} {:>5}  {}\n", "#", "name", "size", "offset",
                   "align", "flags");
    for (std::size_t i = 0; i < object.sections.size(); ++i) {
        const Section& section = object.sections[i];
        std::format_to(it, "{:>4X}  {:<16} {:>8X} {:>8X} {:>5}  {}\n", i + 1, section.name,
                       section.size, section.file_offset, section.alignment(),
                       section_flags(section.characteristics));
    }
}

std::string section_text(std::int32_t number) {
    switch (number) {
        case coff::kSymbolUndefined:
            return "UNDEF";
        case coff::kSymbolAbsolute:
            return "ABS";
        case coff::kSymbolDebug:
            return "DEBUG";
        default:
            return std::format("{:X}", number);
    }
}

std::string storage_class_text(std::uint8_t storage_class) {
    switch (storage_class) {
        case coff::kClassExternal:
            return "external";
        case coff::kClassStatic:
            return "static";
        case coff::kClassLabel:
            return "label";
        case coff::kClassFile:
            return "file";
        case coff::kClassSection:
            return "section";
        case coff::kClassWeakExternal:
            return "weak";
        default:
            return std::format("({})", storage_class);
    }
}

void dump_symbols(const ObjectFile& object, std::string& out) {
    if (object.symbols.empty()) return;
    auto it = std::back_inserter(out);
    std::format_to(it, "\nsymbols: {}\n", object.symbols.size());
    std::format_to(it, "{:>4}  {:<8} {:>5} {:>4}  {:<8}  {}\n", "#", "value", "sect", "type",
                   "class", "name");
    for (const Symbol& symbol : object.symbols) {
        std::format_to(it, "{:>4X}  {:08X} {:>5} {:>4X}  {:<8}  {}\n", symbol.index, symbol.value,
                       section_text(symbol.section_number), symbol.type,
                       storage_class_text(symbol.storage_class), symbol.name);
        if (const auto* s = std::get_if<SectionDefinition>(&symbol.aux)) {
            std::format_to(it, "      + length {:X}, relocations {:X}, checksum {:08X}", s->length,
                           s->relocation_count, s->checksum);
            if (s->selection != 0) {
                std::format_to(it, ", selection {}, associated {:X}", s->selection,
                               s->associated_section);
            }
            out += '\n';
        } else if (const auto* w = std::get_if<WeakExternal>(&symbol.aux)) {
            std::format_to(it, "      + default #{:X}, search {}\n", w->target_index, w->search);
        } else if (const auto* f = std::get_if<SourceFile>(&symbol.aux)) {
            std::format_to(it, "      + {}\n", f->name);
        }
    }
}

void dump_relocations(const ObjectFile& object, std::string& out) {
    auto it = std::back_inserter(out);
    for (std::size_t i = 0; i < object.sections.size(); ++i) {
        const Section& section = object.sections[i];
        if (section.relocations.empty()) continue;
        std::format_to(it, "\nrelocations of #{:X} {}: {}\n", i + 1, section.name,
                       section.relocations.size());
        std::format_to(it, "  {:<8}  {:<8} {:>8}  {}\n", "offset", "type", "addend", "symbol");
        for (const Relocation& r : section.relocations) {
            const RelocationInfo* info = find_relocation_info(r.type);
            const Symbol* symbol = object.find_symbol(r.symbol_index);
            std::format_to(it, "  {:08X}  {:<8} {:>8X}  #{:X} {}\n", r.offset,
                           info ? std::string(info->name) : std::format("({:X})", r.type),
                           read_addend(section.data, r), r.symbol_index,
                           symbol ? symbol->name : "");
        }
    }
}

}  // namespace

std::string dump_object(const ObjectFile& object) {
    std::string out =
        std::format("{}: {} COFF object{}, {} bytes\n", object.path,
                    object.machine == coff::kMachineAmd64 ? "x64" : "machine-independent",
                    object.big ? " (/bigobj)" : "", object.bytes.size());
    dump_sections(object, out);
    dump_symbols(object, out);
    dump_relocations(object, out);
    return out;
}

std::string dump_archive(const Archive& archive) {
    std::string out = std::format("{}: library, {} bytes\n", archive.path, archive.bytes.size());
    auto it = std::back_inserter(out);
    std::format_to(it, "\nmembers: {}\n{:>8} {:>8}  {}\n", archive.members.size(), "offset", "size",
                   "name");
    for (const ArchiveMember& member : archive.members) {
        std::format_to(it, "{:>8X} {:>8X}  {}\n", member.offset, member.data.size(), member.name);
        if (identify_file(member.data) != FileKind::ShortImport) continue;
        Diagnostics ignored;  // 壊れたインポートは、中身を表示しないだけにする
        if (const auto import = parse_import(member.name, member.data, ignored)) {
            std::format_to(it, "                   import {}\n", describe(*import));
        }
    }
    std::format_to(it, "\nindex: {}\n{:>8}  {}\n", archive.symbols.size(), "member", "symbol");
    for (const ArchiveSymbol& symbol : archive.symbols) {
        std::format_to(it, "{:>8X}  {}\n", archive.members[symbol.member_index].offset,
                       symbol.name);
    }
    return out;
}

}  // namespace minilink
