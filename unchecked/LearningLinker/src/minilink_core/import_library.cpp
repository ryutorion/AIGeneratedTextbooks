#include "minilink_core/import_library.h"

#include <algorithm>
#include <cstdint>
#include <utility>

#include "minilink_core/archive_writer.h"
#include "minilink_core/bytes.h"
#include "minilink_core/coff.h"
#include "minilink_core/object_writer.h"
#include "minilink_core/pe.h"
#include "minilink_core/synthetic.h"

namespace minilink {
namespace {

constexpr std::uint32_t kData =
    coff::kSectionInitializedData | coff::kSectionRead | coff::kSectionWrite;
constexpr const char* kNullDescriptor = "__NULL_IMPORT_DESCRIPTOR";

// 次の3つのオブジェクトは、link.exe がインポート表を組み立てるときの部品になる。
// minilinkは表を自分で作るので使わない。

// DLLのディスクリプターと名前。残りの2つを参照して、一緒に取り込ませる。
std::vector<std::byte> descriptor(const std::string& dll, const std::string& symbol,
                                  const std::string& null_thunk) {
    using Descriptor = pe::ImportDescriptor;
    SyntheticObject object(dll);
    const int table = object.add_section(".idata$2", kData | alignment_flag(4),
                                         std::vector<std::byte>(sizeof(Descriptor)));
    std::vector<std::byte> text;
    append_string(text, dll);
    const int name = object.add_section(".idata$6", kData | alignment_flag(2), std::move(text));
    object.add_symbol(symbol, table, 0);
    object.add_relocation(table, offsetof(Descriptor, name),
                          object.add_symbol(".idata$6", name, 0, coff::kClassStatic),
                          coff::kRelAddr32Nb);
    // 「このDLLの .idata$4 と .idata$5 の先頭」を、セクションの名前で参照する。
    object.add_relocation(table, offsetof(Descriptor, lookup_table),
                          object.add_symbol(".idata$4", 0, kData, coff::kClassSection),
                          coff::kRelAddr32Nb);
    object.add_relocation(table, offsetof(Descriptor, address_table),
                          object.add_symbol(".idata$5", 0, kData, coff::kClassSection),
                          coff::kRelAddr32Nb);
    object.add_symbol(kNullDescriptor, 0, 0);
    object.add_symbol(null_thunk, 0, 0);
    return write_object(*object.finish());
}

// ディスクリプターの並びの、終わりの印。
std::vector<std::byte> null_descriptor(const std::string& dll) {
    SyntheticObject object(dll);
    const int section = object.add_section(".idata$3", kData | alignment_flag(4),
                                           std::vector<std::byte>(sizeof(pe::ImportDescriptor)));
    object.add_symbol(kNullDescriptor, section, 0);
    return write_object(*object.finish());
}

// ILTとIATの、終わりの印。
std::vector<std::byte> null_thunk_data(const std::string& dll, const std::string& symbol) {
    SyntheticObject object(dll);
    const int address = object.add_section(".idata$5", kData | alignment_flag(8),
                                           std::vector<std::byte>(sizeof(std::uint64_t)));
    object.add_section(".idata$4", kData | alignment_flag(8),
                       std::vector<std::byte>(sizeof(std::uint64_t)));
    object.add_symbol(symbol, address, 0);
    return write_object(*object.finish());
}

std::vector<std::byte> short_import(const std::string& dll, const Export& e, std::uint16_t hint) {
    const std::uint16_t type = e.is_data ? coff::kImportData : coff::kImportCode;
    const std::uint16_t name_type = e.no_name ? coff::kImportOrdinal : coff::kImportName;
    std::vector<std::byte> text;
    append_string(text, e.name);
    append_string(text, dll);
    std::vector<std::byte> out;
    append(out, coff::ImportHeader{.sig2 = 0xFFFF,
                                   .machine = coff::kMachineAmd64,
                                   .size_of_data = static_cast<std::uint32_t>(text.size()),
                                   .ordinal_or_hint = e.no_name ? e.ordinal : hint,
                                   .flags = static_cast<std::uint16_t>(type | name_type << 2)});
    out.append_range(text);
    return out;
}

}  // namespace

std::vector<std::byte> make_import_library(const std::string& dll,
                                           std::span<const Export> exports) {
    const std::string stem = dll.substr(0, dll.rfind('.'));
    const std::string descriptor_symbol = "__IMPORT_DESCRIPTOR_" + stem;
    const std::string null_thunk = "\x7F" + stem + "_NULL_THUNK_DATA";
    std::vector<NewMember> members = {
        {dll, descriptor(dll, descriptor_symbol, null_thunk), {descriptor_symbol}},
        {dll, null_descriptor(dll), {kNullDescriptor}},
        {dll, null_thunk_data(dll, null_thunk), {null_thunk}},
    };

    std::vector<Export> sorted(exports.begin(), exports.end());
    std::ranges::sort(sorted, {}, &Export::name);
    std::uint16_t hint = 0;  // 名前の表での位置
    for (const Export& e : sorted) {
        const std::uint16_t current = e.no_name ? hint : hint++;
        if (e.is_private) continue;
        NewMember member{dll, short_import(dll, e, current), {"__imp_" + e.name}};
        if (!e.is_data) member.symbols.push_back(e.name);
        members.push_back(std::move(member));
    }
    return write_archive(members);
}

}  // namespace minilink
