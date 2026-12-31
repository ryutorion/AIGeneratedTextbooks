#include "minilink_core/synthetic.h"

#include <bit>
#include <cassert>
#include <span>
#include <utility>

namespace minilink {

SyntheticObject::SyntheticObject(std::string name) : object_(std::make_unique<ObjectFile>()) {
    object_->path = std::move(name);
    object_->machine = coff::kMachineAmd64;
}

int SyntheticObject::add_section(std::string name, std::uint32_t characteristics,
                                 std::vector<std::byte> data) {
    object_->sections.push_back({.name = std::move(name),
                                 .size = static_cast<std::uint32_t>(data.size()),
                                 .characteristics = characteristics});
    contents_.push_back(std::move(data));
    return static_cast<int>(object_->sections.size());
}

int SyntheticObject::add_uninitialized_section(std::string name, std::uint32_t characteristics,
                                               std::uint32_t size) {
    const int number = add_section(std::move(name), characteristics, {});
    object_->sections.back().size = size;
    return number;
}

std::uint32_t SyntheticObject::add_symbol(std::string name, int section, std::uint32_t value,
                                          std::uint8_t storage_class) {
    const auto index = static_cast<std::uint32_t>(object_->symbols.size());
    object_->symbols.push_back({.name = object_->owned_names.emplace_back(std::move(name)),
                                .index = index,
                                .value = value,
                                .section_number = section,
                                .storage_class = storage_class});
    return index;
}

void SyntheticObject::add_relocation(int section, std::uint32_t offset, std::uint32_t symbol,
                                     std::uint16_t type) {
    object_->sections[section - 1].relocations.push_back(
        {.offset = offset, .symbol_index = symbol, .type = type});
}

std::unique_ptr<ObjectFile> SyntheticObject::finish() {
    // 中身を1つにつなげてから、各セクションにその一部を指させる。
    std::vector<std::byte> bytes;
    for (const auto& content : contents_) bytes.append_range(content);
    object_->bytes = std::move(bytes);
    const std::span<const std::byte> all = object_->bytes;
    std::size_t offset = 0;
    for (std::size_t i = 0; i < contents_.size(); ++i) {
        object_->sections[i].data = all.subspan(offset, contents_[i].size());
        offset += contents_[i].size();
    }
    return std::move(object_);
}

std::uint32_t alignment_flag(std::uint32_t alignment) {
    assert(std::has_single_bit(alignment) && alignment <= 8192);
    return (static_cast<std::uint32_t>(std::countr_zero(alignment)) + 1) << 20;
}

}  // namespace minilink
