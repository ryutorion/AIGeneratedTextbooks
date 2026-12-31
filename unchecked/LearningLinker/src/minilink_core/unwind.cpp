#include "minilink_core/unwind.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <format>
#include <vector>

#include "minilink_core/byte_reader.h"
#include "minilink_core/pe.h"

namespace minilink {

void set_exception_directory(const Layout& layout, Image& image, Diagnostics& diagnostics) {
    using Function = pe::RuntimeFunction;
    const pe::DataDirectory range = find_range(layout, ".pdata");
    if (range.size == 0) return;
    if (range.size % sizeof(Function) != 0) {
        diagnostics.error(DiagCode::MalformedUnwindInfo,
                          std::format("section .pdata has 0x{:X} bytes, not a multiple of {}",
                                      range.size, sizeof(Function)));
        return;
    }
    const auto section = std::ranges::find_if(image.sections, [&](const ImageSection& s) {
        return range.rva >= s.rva && range.rva - s.rva < s.virtual_size;
    });
    // 「初期値のないデータ」という属性があると、大きさだけがあって、中身がない。
    const std::size_t offset_in_section = range.rva - section->rva;
    if (offset_in_section + range.size > section->data.size()) {
        diagnostics.error(DiagCode::MalformedUnwindInfo, "section .pdata has no contents");
        return;
    }
    const auto bytes = std::span(section->data).subspan(offset_in_section, range.size);

    std::vector<Function> functions;
    for (std::size_t i = 0; i < bytes.size(); i += sizeof(Function)) {
        functions.push_back({.begin = load_le<std::uint32_t>(bytes, i),
                             .end = load_le<std::uint32_t>(bytes, i + 4),
                             .unwind_info = load_le<std::uint32_t>(bytes, i + 8)});
    }
    std::ranges::stable_sort(functions, {}, &Function::begin);
    for (std::size_t i = 0; i < functions.size(); ++i) {
        const std::size_t offset = i * sizeof(Function);
        store_le(bytes, offset, functions[i].begin);
        store_le(bytes, offset + 4, functions[i].end);
        store_le(bytes, offset + 8, functions[i].unwind_info);
    }
    image.directories[pe::kDirectoryException] = range;
}

}  // namespace minilink
