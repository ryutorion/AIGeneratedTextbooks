#pragma once

#include <cstddef>
#include <cstdint>

// PE（EXEやDLL）のファイル上の形。
// COFFファイルヘッダーとセクションヘッダーは、coff.h の定義をそのまま使う。
namespace minilink::pe {

// MS-DOSのヘッダー。Windowsが使うのは最初と最後の欄だけ。
struct DosHeader {
    char magic[2];  // "MZ"
    std::uint16_t unused[29];
    std::uint32_t pe_offset;  // PEシグネチャーの位置
};
static_assert(sizeof(DosHeader) == 64);
static_assert(offsetof(DosHeader, pe_offset) == 0x3C);

struct DataDirectory {
    std::uint32_t rva;
    std::uint32_t size;
};

// デバッグディレクトリーの1項目。
struct DebugDirectory {
    std::uint32_t characteristics;
    std::uint32_t time_date_stamp;
    std::uint16_t major_version;
    std::uint16_t minor_version;
    std::uint32_t type;
    std::uint32_t size_of_data;
    std::uint32_t address_of_raw_data;  // RVA
    std::uint32_t pointer_to_raw_data;  // ファイルの先頭からの距離
};
static_assert(sizeof(DebugDirectory) == 28);

inline constexpr std::uint32_t kDebugTypeCodeView = 2;

// type が CodeView のときのデータ。この後ろに、PDBのパスがUTF-8で続く。
struct CodeViewRecord {
    char signature[4];  // "RSDS"
    std::byte guid[16];
    std::uint32_t age;
};
static_assert(sizeof(CodeViewRecord) == 24);

// データディレクトリーの番号
inline constexpr std::size_t kDirectoryImport = 1;
inline constexpr std::size_t kDirectoryExport = 0;
inline constexpr std::size_t kDirectoryResource = 2;
inline constexpr std::size_t kDirectoryException = 3;
inline constexpr std::size_t kDirectoryBaseRelocation = 5;
inline constexpr std::size_t kDirectoryDebug = 6;
inline constexpr std::size_t kDirectoryTls = 9;
inline constexpr std::size_t kDirectoryLoadConfig = 10;
inline constexpr std::size_t kDirectoryImportAddressTable = 12;

// 1つのDLLから取り込むものを表す。値はすべてRVA。最後に、すべて0のものを置く。
struct ImportDescriptor {
    std::uint32_t lookup_table;  // ILT
    std::uint32_t time_date_stamp;
    std::uint32_t forwarder_chain;
    std::uint32_t name;           // DLLの名前
    std::uint32_t address_table;  // IAT
};
static_assert(sizeof(ImportDescriptor) == 20);

// スレッドごとの変数の、初期値の場所など。値はRVAではなく、番地そのもの。
struct TlsDirectory {
    std::uint64_t template_start;
    std::uint64_t template_end;
    std::uint64_t index;      // _tls_index の番地。ローダーがここに番号を書く
    std::uint64_t callbacks;  // スレッドの開始と終了のときに呼ぶ関数の表
    std::uint32_t zero_fill;
    std::uint32_t characteristics;  // テンプレートのアラインメント
};
static_assert(sizeof(TlsDirectory) == 40);

// エクスポート表の先頭。name から後ろの4つの場所は、すべてRVA。
struct ExportDirectory {
    std::uint32_t characteristics;
    std::uint32_t time_date_stamp;
    std::uint16_t major_version;
    std::uint16_t minor_version;
    std::uint32_t name;           // DLLの名前
    std::uint32_t ordinal_base;   // 番地の表の、最初の項目の番号
    std::uint32_t address_count;  // 番地の表の項目の数
    std::uint32_t name_count;     // 名前の表と、番号の表の項目の数
    std::uint32_t addresses;
    std::uint32_t names;
    std::uint32_t name_ordinals;
};
static_assert(sizeof(ExportDirectory) == 40);

// 1つの関数の範囲と、そのアンワインド情報の場所。値はすべてRVA。
struct RuntimeFunction {
    std::uint32_t begin;
    std::uint32_t end;  // 最後の命令の次
    std::uint32_t unwind_info;
};
static_assert(sizeof(RuntimeFunction) == 12);

// .reloc は、ページごとのブロックの並び。この後に2バイトの項目が続く。
struct BaseRelocationBlock {
    std::uint32_t page_rva;
    std::uint32_t size;  // この8バイトと項目を合わせた大きさ
};
static_assert(sizeof(BaseRelocationBlock) == 8);

// 項目の上位4ビット。64ビットの番地に、ずれた距離を足す
inline constexpr std::uint16_t kBaseRelocationDir64 = 10;

// PE32+（64ビット）のオプショナルヘッダー。
struct OptionalHeader {
    std::uint16_t magic;
    std::uint8_t major_linker_version;
    std::uint8_t minor_linker_version;
    std::uint32_t size_of_code;
    std::uint32_t size_of_initialized_data;
    std::uint32_t size_of_uninitialized_data;
    std::uint32_t address_of_entry_point;
    std::uint32_t base_of_code;
    std::uint64_t image_base;
    std::uint32_t section_alignment;
    std::uint32_t file_alignment;
    std::uint16_t major_os_version;
    std::uint16_t minor_os_version;
    std::uint16_t major_image_version;
    std::uint16_t minor_image_version;
    std::uint16_t major_subsystem_version;
    std::uint16_t minor_subsystem_version;
    std::uint32_t win32_version_value;
    std::uint32_t size_of_image;
    std::uint32_t size_of_headers;
    std::uint32_t checksum;
    std::uint16_t subsystem;
    std::uint16_t dll_characteristics;
    std::uint64_t size_of_stack_reserve;
    std::uint64_t size_of_stack_commit;
    std::uint64_t size_of_heap_reserve;
    std::uint64_t size_of_heap_commit;
    std::uint32_t loader_flags;
    std::uint32_t number_of_rva_and_sizes;
    DataDirectory directories[16];
};
static_assert(sizeof(OptionalHeader) == 240);
static_assert(offsetof(OptionalHeader, address_of_entry_point) == 16);
static_assert(offsetof(OptionalHeader, image_base) == 24);
static_assert(offsetof(OptionalHeader, size_of_image) == 56);
static_assert(offsetof(OptionalHeader, subsystem) == 68);
static_assert(offsetof(OptionalHeader, directories) == 112);

inline constexpr std::uint16_t kMagicPe32Plus = 0x20B;

// COFFファイルヘッダーの characteristics
inline constexpr std::uint16_t kFileRelocsStripped = 0x0001;
inline constexpr std::uint16_t kFileExecutable = 0x0002;
inline constexpr std::uint16_t kFileLargeAddressAware = 0x0020;
inline constexpr std::uint16_t kFileDll = 0x2000;

// オプショナルヘッダーの dll_characteristics
inline constexpr std::uint16_t kDllHighEntropyVa = 0x0020;  // 4GBより上のどこに置いてもよい
inline constexpr std::uint16_t kDllDynamicBase = 0x0040;    // 起動のたびに置き場所を変えてよい
inline constexpr std::uint16_t kDllNxCompatible = 0x0100;
inline constexpr std::uint16_t kDllTerminalServerAware = 0x8000;

inline constexpr std::uint16_t kSubsystemWindows = 2;
inline constexpr std::uint16_t kSubsystemConsole = 3;

}  // namespace minilink::pe
