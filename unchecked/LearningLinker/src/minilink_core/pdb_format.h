#pragma once

#include <cstdint>

// PDBの中で使う構造体。どれもリトルエンディアンで、すき間なく並ぶ。
namespace minilink::pdb {

// 番号が決まっているストリーム
inline constexpr std::uint16_t kStreamInfo = 1;
inline constexpr std::uint16_t kStreamTypes = 2;
inline constexpr std::uint16_t kStreamDebugInfo = 3;
inline constexpr std::uint16_t kStreamIds = 4;
inline constexpr std::uint16_t kNoStream = 0xFFFF;

struct InfoHeader {
    std::uint32_t version;    // kInfoVersion
    std::uint32_t signature;  // 作成した日時
    std::uint32_t age;
    std::uint8_t guid[16];
};
static_assert(sizeof(InfoHeader) == 28);
inline constexpr std::uint32_t kInfoVersion = 20000404;
inline constexpr std::uint32_t kFeatureVc140 = 20140508;

struct TypesHeader {
    std::uint32_t version;  // kTypesVersion
    std::uint32_t header_size;
    std::uint32_t first_index;
    std::uint32_t end_index;
    std::uint32_t record_bytes;
    std::uint16_t hash_stream;
    std::uint16_t hash_aux_stream;
    std::uint32_t hash_key_size;
    std::uint32_t bucket_count;
    std::uint32_t hash_values[2];  // 位置と大きさ
    std::uint32_t index_offsets[2];
    std::uint32_t hash_adjusters[2];
};
static_assert(sizeof(TypesHeader) == 56);
inline constexpr std::uint32_t kTypesVersion = 20040203;
inline constexpr std::uint32_t kFirstTypeIndex = 0x1000;

struct DebugInfoHeader {
    std::int32_t signature;  // -1
    std::uint32_t version;   // kDebugInfoVersion
    std::uint32_t age;
    std::uint16_t globals_stream;
    std::uint16_t build_number;
    std::uint16_t publics_stream;
    std::uint16_t dll_version;
    std::uint16_t symbols_stream;
    std::uint16_t dll_build;
    std::uint32_t modules_size;  // ここから、後ろに続く7つの部分の大きさ
    std::uint32_t contributions_size;
    std::uint32_t section_map_size;
    std::uint32_t files_size;
    std::uint32_t type_servers_size;
    std::uint32_t mfc_type_server;  // これだけは大きさではない
    std::uint32_t streams_size;
    std::uint32_t edit_names_size;
    std::uint16_t flags;
    std::uint16_t machine;
    std::uint32_t reserved;
};
static_assert(sizeof(DebugInfoHeader) == 64);
inline constexpr std::uint32_t kDebugInfoVersion = 19990903;

// 出力のどこが、どのモジュールから来たか。
struct Contribution {
    std::uint16_t section;  // 1から始まる
    std::uint16_t padding1;
    std::uint32_t offset;
    std::uint32_t size;
    std::uint32_t characteristics;
    std::uint16_t module_index;
    std::uint16_t padding2;
    std::uint32_t data_crc;
    std::uint32_t relocation_crc;
};
static_assert(sizeof(Contribution) == 28);
inline constexpr std::uint32_t kContributionsVersion = 0xEFFE0000 + 19970605;

// この後ろに、モジュール名とオブジェクトファイル名が続く。
struct ModuleHeader {
    std::uint32_t reserved1;
    Contribution first;
    std::uint16_t flags;
    std::uint16_t stream;  // なければ kNoStream
    std::uint32_t symbols_size;
    std::uint32_t old_lines_size;
    std::uint32_t lines_size;
    std::uint16_t file_count;
    std::uint16_t padding;
    std::uint32_t reserved2;
    std::uint32_t source_name;
    std::uint32_t pdb_name;
};
static_assert(sizeof(ModuleHeader) == 64);

struct SectionMapEntry {
    std::uint16_t flags;
    std::uint16_t overlay;
    std::uint16_t group;
    std::uint16_t frame;
    std::uint16_t section_name;
    std::uint16_t class_name;
    std::uint32_t offset;
    std::uint32_t length;
};
static_assert(sizeof(SectionMapEntry) == 20);

struct PublicsHeader {
    std::uint32_t hash_size;
    std::uint32_t address_map_size;
    std::uint32_t thunk_count;
    std::uint32_t thunk_size;
    std::uint16_t thunk_section;
    std::uint16_t padding;
    std::uint32_t thunk_offset;
    std::uint32_t section_count;
};
static_assert(sizeof(PublicsHeader) == 28);

struct SymbolHashHeader {
    std::uint32_t signature;  // 0xFFFFFFFF
    std::uint32_t version;    // kSymbolHashVersion
    std::uint32_t records_size;
    std::uint32_t buckets_size;
};
static_assert(sizeof(SymbolHashHeader) == 16);
inline constexpr std::uint32_t kSymbolHashVersion = 0xEFFE0000 + 19990810;

// 公開シンボル。この後ろに名前が続く。
struct PublicSymbol {
    std::uint16_t length;  // この欄を除いた大きさ
    std::uint16_t kind;    // kSymbolPublic
    std::uint32_t flags;
    std::uint32_t offset;
    std::uint16_t section;
};
// 最後の名前まで詰めて書くので、構造体の末尾の詰め物は書かない。
inline constexpr std::size_t kPublicSymbolSize = 14;
inline constexpr std::uint16_t kSymbolPublic = 0x110E;
inline constexpr std::uint32_t kPublicFunction = 2;

// モジュールの中にある、関数のレコードへの参照。この後ろに名前が続く。
struct ProcRef {
    std::uint16_t length;
    std::uint16_t kind;  // cv::kProcRef か cv::kLocalProcRef
    std::uint32_t name_sum;
    std::uint32_t symbol_offset;
    std::uint16_t module_number;  // 1から始まる
};
inline constexpr std::size_t kProcRefSize = 14;

}  // namespace minilink::pdb
