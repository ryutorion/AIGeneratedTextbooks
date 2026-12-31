#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

// COFFオブジェクトのファイル上の形。大きさと位置を示すための定義で、
// ファイルの内容をこの型として直接参照することはしない。
namespace minilink::coff {

struct FileHeader {
    std::uint16_t machine;
    std::uint16_t number_of_sections;
    std::uint32_t time_date_stamp;
    std::uint32_t pointer_to_symbol_table;
    std::uint32_t number_of_symbols;
    std::uint16_t size_of_optional_header;
    std::uint16_t characteristics;
};
static_assert(sizeof(FileHeader) == 20);
static_assert(offsetof(FileHeader, pointer_to_symbol_table) == 8);
static_assert(offsetof(FileHeader, size_of_optional_header) == 16);

// 匿名ヘッダー。先頭の2つの欄で、FileHeader と区別する。
struct AnonymousHeader {
    std::uint16_t sig1;  // 0
    std::uint16_t sig2;  // 0xFFFF
    std::uint16_t version;
    std::uint16_t machine;
    std::uint32_t time_date_stamp;
    std::byte class_id[16];  // 続きの形式を表す番号
    std::uint32_t size_of_data;
};
static_assert(sizeof(AnonymousHeader) == 32);
static_assert(offsetof(AnonymousHeader, class_id) == 12);

// /bigobj のファイルヘッダー。
struct BigFileHeader {
    AnonymousHeader anonymous;
    std::uint32_t flags;
    std::uint32_t metadata_size;
    std::uint32_t metadata_offset;
    std::uint32_t number_of_sections;
    std::uint32_t pointer_to_symbol_table;
    std::uint32_t number_of_symbols;
};
static_assert(sizeof(BigFileHeader) == 56);
static_assert(offsetof(BigFileHeader, number_of_sections) == 44);

// 短縮インポート。この後に、シンボル名とDLL名が続く。
struct ImportHeader {
    std::uint16_t sig1;  // 0
    std::uint16_t sig2;  // 0xFFFF
    std::uint16_t version;
    std::uint16_t machine;
    std::uint32_t time_date_stamp;
    std::uint32_t size_of_data;
    std::uint16_t ordinal_or_hint;
    std::uint16_t flags;  // 種類（2ビット）と、名前の種類（3ビット）
};
static_assert(sizeof(ImportHeader) == 20);
static_assert(offsetof(ImportHeader, size_of_data) == 12);

// 短縮インポートの種類
inline constexpr std::uint16_t kImportCode = 0;
inline constexpr std::uint16_t kImportData = 1;
inline constexpr std::uint16_t kImportConst = 2;

// 短縮インポートの、名前の種類
inline constexpr std::uint16_t kImportOrdinal = 0;         // 序数で探す
inline constexpr std::uint16_t kImportName = 1;            // シンボル名と同じ
inline constexpr std::uint16_t kImportNameNoPrefix = 2;    // 先頭の ? @ _ を除く
inline constexpr std::uint16_t kImportNameUndecorate = 3;  // さらに、@ から後ろも除く
inline constexpr std::uint16_t kImportNameExportAs = 4;    // DLL名の後に書いてある

// {D1BAA1C7-BAEE-4BA9-AF20-FAF66AA4DCB8}
inline constexpr std::array kBigObjectClassId = {
    std::byte{0xC7}, std::byte{0xA1}, std::byte{0xBA}, std::byte{0xD1},
    std::byte{0xEE}, std::byte{0xBA}, std::byte{0xA9}, std::byte{0x4B},
    std::byte{0xAF}, std::byte{0x20}, std::byte{0xFA}, std::byte{0xF6},
    std::byte{0x6A}, std::byte{0xA4}, std::byte{0xDC}, std::byte{0xB8}};
// {0CB3FE38-D9A5-4DAB-AC9B-D6B6222653C2}
inline constexpr std::array kLtcgClassId = {
    std::byte{0x38}, std::byte{0xFE}, std::byte{0xB3}, std::byte{0x0C},
    std::byte{0xA5}, std::byte{0xD9}, std::byte{0xAB}, std::byte{0x4D},
    std::byte{0xAC}, std::byte{0x9B}, std::byte{0xD6}, std::byte{0xB6},
    std::byte{0x22}, std::byte{0x26}, std::byte{0x53}, std::byte{0xC2}};

struct SectionHeader {
    char name[8];
    std::uint32_t virtual_size;
    std::uint32_t virtual_address;
    std::uint32_t size_of_raw_data;
    std::uint32_t pointer_to_raw_data;
    std::uint32_t pointer_to_relocations;
    std::uint32_t pointer_to_line_numbers;
    std::uint16_t number_of_relocations;
    std::uint16_t number_of_line_numbers;
    std::uint32_t characteristics;
};
static_assert(sizeof(SectionHeader) == 40);
static_assert(offsetof(SectionHeader, size_of_raw_data) == 16);
static_assert(offsetof(SectionHeader, number_of_relocations) == 32);
static_assert(offsetof(SectionHeader, characteristics) == 36);

// 境界にそろわない位置に置かれるので、詰め物を入れない。
#pragma pack(push, 1)
struct SymbolRecord {
    char name[8];
    std::uint32_t value;
    std::int16_t section_number;
    std::uint16_t type;
    std::uint8_t storage_class;
    std::uint8_t number_of_aux_symbols;
};
static_assert(sizeof(SymbolRecord) == 18);

// /bigobj のシンボルレコード。セクション番号が32ビットになる。
struct BigSymbolRecord {
    char name[8];
    std::uint32_t value;
    std::int32_t section_number;
    std::uint16_t type;
    std::uint8_t storage_class;
    std::uint8_t number_of_aux_symbols;
};
static_assert(sizeof(BigSymbolRecord) == 20);

struct AuxSectionDefinition {
    std::uint32_t length;
    std::uint16_t number_of_relocations;
    std::uint16_t number_of_line_numbers;
    std::uint32_t checksum;
    std::uint16_t number;
    std::uint8_t selection;
    std::uint8_t reserved;
    std::uint16_t number_high;  // /bigobj だけで使う、number の上位16ビット
};
static_assert(sizeof(AuxSectionDefinition) == sizeof(SymbolRecord));

struct AuxWeakExternal {
    std::uint32_t tag_index;
    std::uint32_t characteristics;
    std::uint8_t unused[10];
};
static_assert(sizeof(AuxWeakExternal) == sizeof(SymbolRecord));

struct RelocationRecord {
    std::uint32_t virtual_address;
    std::uint32_t symbol_table_index;
    std::uint16_t type;
};
static_assert(sizeof(RelocationRecord) == 10);
#pragma pack(pop)

// 通常の形式で使えるセクション番号の最大値。これより大きい16ビットの値は、負の数とみなす。
inline constexpr std::uint16_t kMaxSectionNumber16 = 0xFEFF;

// シンボルの section_number の特別な値
inline constexpr std::int32_t kSymbolUndefined = 0;
inline constexpr std::int32_t kSymbolAbsolute = -1;
inline constexpr std::int32_t kSymbolDebug = -2;

// シンボルの storage_class
inline constexpr std::uint8_t kClassExternal = 2;
inline constexpr std::uint8_t kClassStatic = 3;
inline constexpr std::uint8_t kClassLabel = 6;
inline constexpr std::uint8_t kClassFile = 103;
inline constexpr std::uint8_t kClassSection = 104;
inline constexpr std::uint8_t kClassWeakExternal = 105;

// 弱い外部シンボルの検索方法
inline constexpr std::uint32_t kWeakSearchNoLibrary = 1;  // ライブラリを探さない
inline constexpr std::uint32_t kWeakSearchLibrary = 2;
inline constexpr std::uint32_t kWeakSearchAlias = 3;

// COMDATの選択方法
inline constexpr std::uint8_t kSelectNoDuplicates = 1;
inline constexpr std::uint8_t kSelectAny = 2;
inline constexpr std::uint8_t kSelectSameSize = 3;
inline constexpr std::uint8_t kSelectExactMatch = 4;
inline constexpr std::uint8_t kSelectAssociative = 5;
inline constexpr std::uint8_t kSelectLargest = 6;

inline constexpr std::uint16_t kMachineUnknown = 0;  // どの機種にも使える
inline constexpr std::uint16_t kMachineAmd64 = 0x8664;

// セクションの属性（characteristics）
inline constexpr std::uint32_t kSectionCode = 0x00000020;
inline constexpr std::uint32_t kSectionInitializedData = 0x00000040;
inline constexpr std::uint32_t kSectionUninitializedData = 0x00000080;
inline constexpr std::uint32_t kSectionInfo = 0x00000200;
inline constexpr std::uint32_t kSectionRemove = 0x00000800;
inline constexpr std::uint32_t kSectionComdat = 0x00001000;
inline constexpr std::uint32_t kSectionAlignMask = 0x00F00000;
inline constexpr std::uint32_t kSectionRelocOverflow = 0x01000000;
inline constexpr std::uint32_t kSectionDiscardable = 0x02000000;
inline constexpr std::uint32_t kSectionExecute = 0x20000000;
inline constexpr std::uint32_t kSectionRead = 0x40000000;
inline constexpr std::uint32_t kSectionWrite = 0x80000000;

// x64の再配置タイプ
inline constexpr std::uint16_t kRelAbsolute = 0x0;  // 何もしない
inline constexpr std::uint16_t kRelAddr64 = 0x1;
inline constexpr std::uint16_t kRelAddr32 = 0x2;
inline constexpr std::uint16_t kRelAddr32Nb = 0x3;
inline constexpr std::uint16_t kRelRel32 = 0x4;  // REL32_1〜REL32_5 は 0x5〜0x9
inline constexpr std::uint16_t kRelSection = 0xA;
inline constexpr std::uint16_t kRelSecRel = 0xB;

}  // namespace minilink::coff
