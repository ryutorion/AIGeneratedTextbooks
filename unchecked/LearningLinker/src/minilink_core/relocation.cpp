#include "minilink_core/relocation.h"

#include <concepts>
#include <iterator>
#include <utility>

#include "minilink_core/byte_reader.h"
#include "minilink_core/coff.h"

namespace minilink {

const RelocationInfo* find_relocation_info(std::uint16_t type) {
    // 添字がタイプの値と一致するように並べる。
    static constexpr RelocationInfo kTable[] = {
        {"ABS", 0},     {"ADDR64", 8},  {"ADDR32", 4},  {"ADDR32NB", 4},
        {"REL32", 4},   {"REL32_1", 4}, {"REL32_2", 4}, {"REL32_3", 4},
        {"REL32_4", 4}, {"REL32_5", 4}, {"SECTION", 2}, {"SECREL", 4},
    };
    static_assert(std::size(kTable) == coff::kRelSecRel + 1);
    return type < std::size(kTable) ? &kTable[type] : nullptr;
}

std::int64_t read_addend(std::span<const std::byte> data, const Relocation& relocation) {
    const RelocationInfo* info = find_relocation_info(relocation.type);
    if (!info) return 0;
    switch (info->width) {
        case 2:
            return static_cast<std::int16_t>(load_le<std::uint16_t>(data, relocation.offset));
        case 4:
            return static_cast<std::int32_t>(load_le<std::uint32_t>(data, relocation.offset));
        case 8:
            return static_cast<std::int64_t>(load_le<std::uint64_t>(data, relocation.offset));
        default:
            return 0;
    }
}

RelocationResult apply_relocation(std::span<std::byte> data, const Relocation& relocation,
                                  std::uint32_t section_rva, const RelocationTarget& target,
                                  std::uint64_t image_base) {
    const std::uint16_t type = relocation.type;
    const std::int64_t addend = read_addend(data, relocation);
    const std::int64_t rva = static_cast<std::int64_t>(target.rva) + addend;

    // 値が収まるときだけ、T の幅で書き込む。
    auto store = [&]<std::unsigned_integral T>(std::int64_t value, T) {
        if (!std::in_range<T>(value)) return RelocationResult::OutOfReach;
        store_le(data, relocation.offset, static_cast<T>(value));
        return RelocationResult::Applied;
    };

    switch (type) {
        case coff::kRelAbsolute:
            return RelocationResult::Applied;
        case coff::kRelAddr64:
            return store(static_cast<std::int64_t>(image_base) + rva, std::uint64_t{});
        case coff::kRelAddr32:
            return store(static_cast<std::int64_t>(image_base) + rva, std::uint32_t{});
        case coff::kRelAddr32Nb:
            return store(rva, std::uint32_t{});
        case coff::kRelSection:
            return store(target.section_number + addend, std::uint16_t{});
        case coff::kRelSecRel:
            return store(static_cast<std::int64_t>(target.offset_in_section) + addend,
                         std::uint32_t{});
        default:
            break;
    }
    if (type < coff::kRelRel32 || type > coff::kRelRel32 + 5) return RelocationResult::Unsupported;

    // CPUは、次の命令の先頭から数える。REL32_n では、空欄の後ろにさらにnバイトある。
    const std::int64_t place = std::int64_t{section_rva} + relocation.offset;
    const std::int64_t value = rva - (place + 4 + (type - coff::kRelRel32));
    if (!std::in_range<std::int32_t>(value)) return RelocationResult::OutOfReach;
    store_le(data, relocation.offset, static_cast<std::uint32_t>(value));
    return RelocationResult::Applied;
}

}  // namespace minilink
