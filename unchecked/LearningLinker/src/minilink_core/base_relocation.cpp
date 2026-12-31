#include "minilink_core/base_relocation.h"

#include <algorithm>

#include "minilink_core/byte_reader.h"
#include "minilink_core/pe.h"

namespace minilink {

std::vector<std::byte> make_base_relocations(std::vector<std::uint32_t> rvas) {
    constexpr std::uint32_t kPageMask = 0xFFF;
    constexpr std::size_t kHeaderSize = sizeof(pe::BaseRelocationBlock);
    std::ranges::sort(rvas);
    std::vector<std::byte> out;
    for (auto it = rvas.begin(); it != rvas.end();) {
        // 同じページの分をまとめて、1つのブロックにする。
        const std::uint32_t page = *it & ~kPageMask;
        const auto end = std::find_if(
            it, rvas.end(), [&](std::uint32_t rva) { return (rva & ~kPageMask) != page; });
        const auto count = static_cast<std::size_t>(end - it);
        // 項目は2バイト。ブロックの大きさを4の倍数にするため、奇数なら0の項目を1つ加える。
        const std::size_t size = kHeaderSize + (count + count % 2) * sizeof(std::uint16_t);
        const std::size_t start = out.size();
        out.resize(start + size);
        const auto block = std::span(out).subspan(start);
        store_le(block, offsetof(pe::BaseRelocationBlock, page_rva), page);
        store_le(block, offsetof(pe::BaseRelocationBlock, size), static_cast<std::uint32_t>(size));
        for (std::size_t offset = kHeaderSize; it != end; ++it, offset += sizeof(std::uint16_t)) {
            const auto entry =
                static_cast<std::uint16_t>(pe::kBaseRelocationDir64 << 12 | (*it & kPageMask));
            store_le(block, offset, entry);
        }
    }
    return out;
}

}  // namespace minilink
