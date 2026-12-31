#include "minilink_core/import.h"

#include <cstring>
#include <format>
#include <utility>
#include <vector>

#include "minilink_core/byte_reader.h"
#include "minilink_core/bytes.h"
#include "minilink_core/coff.h"
#include "minilink_core/pe.h"
#include "minilink_core/synthetic.h"

namespace minilink {
namespace {

// 使われないインポートを捨てられるように、COMDATの印を付ける。
constexpr std::uint32_t kReadOnlyData =
    coff::kSectionInitializedData | coff::kSectionRead | coff::kSectionComdat;
constexpr const char* kEndSymbol = "__minilink_import_end";
constexpr std::uint64_t kOrdinalFlag = std::uint64_t{1} << 63;

template <typename T>
std::vector<std::byte> bytes_of(const T& value) {
    std::vector<std::byte> bytes(sizeof(T));
    std::memcpy(bytes.data(), &value, sizeof(T));
    return bytes;
}

std::vector<std::byte> bytes_of(const std::string& text) {
    std::vector<std::byte> bytes;
    append_string(bytes, text);
    return bytes;
}

std::string descriptor_symbol(std::size_t dll_number) {
    return std::format("__minilink_import_{:04}", dll_number);
}

// 「section を残すなら、target も残す」という関係を表す。種類が ABS の再配置は、何も書き換えない。
void keep_together(SyntheticObject& object, int section, std::uint32_t target) {
    object.add_relocation(section, 0, target, coff::kRelAbsolute);
}

// NULで終わる文字列を1つ取り出し、text を次の位置へ進める。
std::optional<std::string> take_string(std::string_view& text) {
    const std::size_t end = text.find('\0');
    if (end == std::string_view::npos || end == 0) return std::nullopt;
    std::string result(text.substr(0, end));
    text.remove_prefix(end + 1);
    return result;
}

// シンボル名から、DLLの中での名前を作る。
std::string export_name(std::string_view symbol, std::uint16_t name_type) {
    if (name_type == coff::kImportName) return std::string(symbol);
    if (symbol.find_first_of("?@_") == 0) symbol.remove_prefix(1);
    if (name_type == coff::kImportNameUndecorate) symbol = symbol.substr(0, symbol.find('@'));
    return std::string(symbol);
}

}  // namespace

std::optional<Import> parse_import(std::string_view path, std::span<const std::byte> bytes,
                                   Diagnostics& diagnostics) {
    using Header = coff::ImportHeader;
    auto malformed = [&](std::string_view message) {
        diagnostics.error(DiagCode::MalformedImport, std::format("{}: {}", path, message));
        return std::nullopt;
    };
    if (bytes.size() < sizeof(Header)) return malformed("the import header is truncated");
    const auto machine = load_le<std::uint16_t>(bytes, offsetof(Header, machine));
    if (machine != coff::kMachineAmd64) {
        diagnostics.error(DiagCode::UnsupportedMachine,
                          std::format("{}: machine type 0x{:04X} is not supported "
                                      "(expected x64, 0x8664)",
                                      path, machine));
        return std::nullopt;
    }
    const auto size = load_le<std::uint32_t>(bytes, offsetof(Header, size_of_data));
    if (size > bytes.size() - sizeof(Header)) return malformed("the import data is truncated");

    // 下位2ビットが種類、続く3ビットが名前の種類。
    const auto flags = load_le<std::uint16_t>(bytes, offsetof(Header, flags));
    const std::uint16_t type = flags & 3;
    const std::uint16_t name_type = (flags >> 2) & 7;
    if (type > 2 || name_type > coff::kImportNameExportAs) {
        return malformed(std::format("unknown import flags 0x{:X}", flags));
    }

    const auto data = bytes.subspan(sizeof(Header), size);
    std::string_view text(reinterpret_cast<const char*>(data.data()), data.size());
    auto symbol = take_string(text);
    auto dll = take_string(text);
    if (!symbol || !dll) return malformed("the import has no symbol name or DLL name");

    Import import{.symbol = std::move(*symbol),
                  .dll = std::move(*dll),
                  .ordinal = load_le<std::uint16_t>(bytes, offsetof(Header, ordinal_or_hint)),
                  .type = static_cast<ImportType>(type)};
    if (name_type == coff::kImportNameExportAs) {
        auto name = take_string(text);
        if (!name) return malformed("the import has no export name");
        import.name = std::move(*name);
    } else if (name_type != coff::kImportOrdinal) {
        import.name = export_name(import.symbol, name_type);
    }
    return import;
}

std::unique_ptr<ObjectFile> make_import_object(const std::string& path, const Import& import,
                                               std::size_t dll_number) {
    SyntheticObject object(path);
    // ILTとIATの項目。ファイル上では同じ内容で、IATのほうだけをローダーが番地に書き換える。
    const bool by_name = !import.name.empty();
    const auto entry = bytes_of(by_name ? std::uint64_t{0} : kOrdinalFlag | import.ordinal);
    const int lookup = object.add_section(std::format(".idata$4${:04}$i", dll_number),
                                          kReadOnlyData | alignment_flag(8), entry);
    const int address = object.add_section(std::format(".idata$5${:04}$i", dll_number),
                                           kReadOnlyData | alignment_flag(8), entry);
    const std::uint32_t slot = object.add_symbol("__imp_" + import.symbol, address, 0);
    // ILTとIATは同じ並びでなければならないので、必ず一緒に残す。
    keep_together(object, address, object.add_symbol("lookup", lookup, 0, coff::kClassStatic));
    keep_together(object, address, object.add_symbol(descriptor_symbol(dll_number), 0, 0));
    if (by_name) {
        std::vector<std::byte> hint_name = bytes_of(import.ordinal);
        hint_name.append_range(bytes_of(import.name));
        const int section =
            object.add_section(".idata$6", kReadOnlyData | alignment_flag(2), std::move(hint_name));
        const std::uint32_t name = object.add_symbol("hint_name", section, 0, coff::kClassStatic);
        object.add_relocation(lookup, 0, name, coff::kRelAddr32Nb);
        object.add_relocation(address, 0, name, coff::kRelAddr32Nb);
    }
    if (import.type != ImportType::Data) {
        constexpr std::uint32_t kCode =
            coff::kSectionCode | coff::kSectionExecute | coff::kSectionRead | coff::kSectionComdat;
        constexpr std::uint8_t kJump[6] = {0xFF, 0x25};  // jmp qword ptr [rip + ...]
        const int thunk =
            object.add_section(".text$mn", kCode | alignment_flag(2), bytes_of(kJump));
        object.add_symbol(import.symbol, thunk, 0);
        object.add_relocation(thunk, 2, slot, coff::kRelRel32);
    }
    return object.finish();
}

std::unique_ptr<ObjectFile> make_import_descriptor(const std::string& dll, std::size_t dll_number) {
    SyntheticObject object(dll);
    // 2つの表の先頭に0を1つ置く。前のDLLの表の、終わりの印になる。
    auto add_table = [&](const char* format) {
        const int section =
            object.add_section(std::vformat(format, std::make_format_args(dll_number)),
                               kReadOnlyData | alignment_flag(8), std::vector<std::byte>(8));
        return object.add_symbol("table", section, 8, coff::kClassStatic);
    };
    const std::uint32_t lookup = add_table(".idata$4${:04}");
    const std::uint32_t address = add_table(".idata$5${:04}");
    const int name =
        object.add_section(".idata$7", kReadOnlyData | alignment_flag(1), bytes_of(dll));
    const std::uint32_t name_symbol = object.add_symbol("name", name, 0, coff::kClassStatic);

    using Descriptor = pe::ImportDescriptor;
    const int section = object.add_section(".idata$2", kReadOnlyData | alignment_flag(4),
                                           std::vector<std::byte>(sizeof(Descriptor)));
    object.add_relocation(section, offsetof(Descriptor, lookup_table), lookup, coff::kRelAddr32Nb);
    object.add_relocation(section, offsetof(Descriptor, name), name_symbol, coff::kRelAddr32Nb);
    object.add_relocation(section, offsetof(Descriptor, address_table), address,
                          coff::kRelAddr32Nb);
    object.add_symbol(descriptor_symbol(dll_number), section, 0);
    keep_together(object, section, object.add_symbol(kEndSymbol, 0, 0));
    return object.finish();
}

std::unique_ptr<ObjectFile> make_import_end() {
    SyntheticObject object("import table end");
    const int end = object.add_section(".idata$2$end", kReadOnlyData | alignment_flag(4),
                                       std::vector<std::byte>(sizeof(pe::ImportDescriptor)));
    object.add_symbol(kEndSymbol, end, 0);
    for (const char* name : {".idata$4$end", ".idata$5$end"}) {
        const int section =
            object.add_section(name, kReadOnlyData | alignment_flag(8), std::vector<std::byte>(8));
        keep_together(object, end, object.add_symbol("end", section, 0, coff::kClassStatic));
    }
    return object.finish();
}

std::string describe(const Import& import) {
    static constexpr const char* kTypes[] = {"code", "data", "const"};
    const char* type = kTypes[std::to_underlying(import.type)];
    if (import.name.empty()) {
        return std::format("{}: ordinal {} ({})", import.dll, import.ordinal, type);
    }
    return std::format("{}: {} (hint {}, {})", import.dll, import.name, import.ordinal, type);
}

}  // namespace minilink
