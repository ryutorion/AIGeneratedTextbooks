#include "minilink_core/image.h"

#include <algorithm>
#include <cassert>
#include <cstring>

#include "minilink_core/align.h"
#include "minilink_core/bytes.h"
#include "minilink_core/coff.h"

namespace minilink {
namespace {

constexpr char kPeSignature[4] = {'P', 'E', '\0', '\0'};

std::uint32_t align32(std::uint64_t value, std::uint32_t alignment) {
    const std::uint64_t result = align_up(value, alignment);
    assert(result <= UINT32_MAX);
    return static_cast<std::uint32_t>(result);
}

coff::FileHeader make_file_header(const Image& image) {
    return {
        .machine = coff::kMachineAmd64,
        .number_of_sections = static_cast<std::uint16_t>(image.sections.size()),
        .time_date_stamp = image.time_date_stamp,
        .size_of_optional_header = sizeof(pe::OptionalHeader),
        .characteristics = static_cast<std::uint16_t>(
            pe::kFileExecutable | pe::kFileLargeAddressAware |
            (image.dynamic_base ? 0 : pe::kFileRelocsStripped) | (image.dll ? pe::kFileDll : 0)),
    };
}

pe::OptionalHeader make_optional_header(const Image& image) {
    pe::OptionalHeader header{
        .magic = pe::kMagicPe32Plus,
        .address_of_entry_point = image.entry_rva,
        .image_base = image.base,
        .section_alignment = kSectionAlignment,
        .file_alignment = kFileAlignment,
        .major_os_version = 6,
        .major_subsystem_version = 6,
        .size_of_headers = headers_size(image.sections.size()),
        .subsystem = image.subsystem,
        .dll_characteristics = static_cast<std::uint16_t>(
            pe::kDllNxCompatible | (image.dll ? 0 : pe::kDllTerminalServerAware) |
            (image.dynamic_base ? pe::kDllDynamicBase | pe::kDllHighEntropyVa : 0)),
        .size_of_stack_reserve = 0x100000,
        .size_of_stack_commit = 0x1000,
        .size_of_heap_reserve = 0x100000,
        .size_of_heap_commit = 0x1000,
        .number_of_rva_and_sizes = 16,
    };
    std::ranges::copy(image.directories, header.directories);

    std::uint64_t end = first_section_rva(image.sections.size());
    for (const ImageSection& section : image.sections) {
        const std::uint32_t raw_size = align32(section.data.size(), kFileAlignment);
        if (section.characteristics & coff::kSectionCode) {
            if (header.size_of_code == 0) header.base_of_code = section.rva;
            header.size_of_code += raw_size;
        } else if (section.characteristics & coff::kSectionInitializedData) {
            header.size_of_initialized_data += raw_size;
        } else if (section.characteristics & coff::kSectionUninitializedData) {
            header.size_of_uninitialized_data += align32(section.virtual_size, kFileAlignment);
        }
        end = std::uint64_t{section.rva} + section.virtual_size;
    }
    header.size_of_image = align32(end, kSectionAlignment);
    return header;
}

}  // namespace

std::uint32_t headers_size(std::size_t section_count) {
    return align32(sizeof(pe::DosHeader) + sizeof(kPeSignature) + sizeof(coff::FileHeader) +
                       sizeof(pe::OptionalHeader) + section_count * sizeof(coff::SectionHeader),
                   kFileAlignment);
}

std::uint32_t first_section_rva(std::size_t section_count) {
    return align32(headers_size(section_count), kSectionAlignment);
}

std::uint32_t section_file_offset(const Image& image, std::size_t index) {
    std::uint32_t offset = headers_size(image.sections.size());
    for (std::size_t i = 0; i < index; ++i) {
        offset += align32(image.sections[i].data.size(), kFileAlignment);
    }
    return offset;
}

std::vector<std::byte> make_section_headers(const Image& image) {
    std::vector<std::byte> out;
    std::uint32_t file_offset = headers_size(image.sections.size());
    for (const ImageSection& section : image.sections) {
        assert(section.rva % kSectionAlignment == 0);
        assert(section.data.size() <= section.virtual_size);
        const std::uint32_t raw_size = align32(section.data.size(), kFileAlignment);

        coff::SectionHeader header{
            .virtual_size = section.virtual_size,
            .virtual_address = section.rva,
            .size_of_raw_data = raw_size,
            .pointer_to_raw_data = raw_size == 0 ? 0 : file_offset,
            .characteristics = section.characteristics,
        };
        // 実行可能ファイルには文字列テーブルがないので、長い名前は8バイトで切る。
        std::memcpy(header.name, section.name.data(),
                    std::min(section.name.size(), sizeof(header.name)));
        append(out, header);
        file_offset += raw_size;
    }
    return out;
}

std::vector<std::byte> write_image(const Image& image) {
    std::vector<std::byte> out;
    append(out, pe::DosHeader{.magic = {'M', 'Z'}, .pe_offset = sizeof(pe::DosHeader)});
    append(out, kPeSignature);
    append(out, make_file_header(image));
    append(out, make_optional_header(image));
    out.append_range(make_section_headers(image));

    // ヘッダーと各セクションの後ろは、次の区切りまで0で埋める。
    out.resize(headers_size(image.sections.size()));
    for (const ImageSection& section : image.sections) {
        out.append_range(section.data);
        out.resize(align_up(out.size(), kFileAlignment));
    }
    return out;
}

}  // namespace minilink
