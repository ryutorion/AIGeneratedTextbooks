#pragma once

#include <cstddef>
#include <cstdint>

// .debug$S と、PDBのモジュールストリームで使う形式。
namespace minilink::cv {

inline constexpr std::uint32_t kSignature = 4;  // どちらも、この値で始まる

// .debug$S は、種類と大きさの付いた部分に分かれている。
struct SubsectionHeader {
    std::uint32_t kind;
    std::uint32_t size;
};
static_assert(sizeof(SubsectionHeader) == 8);
inline constexpr std::uint32_t kSymbols = 0xF1;
inline constexpr std::uint32_t kLines = 0xF2;
inline constexpr std::uint32_t kStrings = 0xF3;
inline constexpr std::uint32_t kFiles = 0xF4;

// シンボルのレコード。size は、この欄を除いた大きさ。
struct RecordHeader {
    std::uint16_t size;
    std::uint16_t kind;
};
static_assert(sizeof(RecordHeader) == 4);
inline constexpr std::uint16_t kEnd = 0x0006;
inline constexpr std::uint16_t kObjectName = 0x1101;
inline constexpr std::uint16_t kThunk = 0x1102;
inline constexpr std::uint16_t kBlock = 0x1103;
inline constexpr std::uint16_t kWith = 0x1104;
inline constexpr std::uint16_t kLocalProc = 0x110F;
inline constexpr std::uint16_t kGlobalProc = 0x1110;
inline constexpr std::uint16_t kProcRef = 0x1125;
inline constexpr std::uint16_t kLocalProcRef = 0x1127;
inline constexpr std::uint16_t kSeparatedCode = 0x1132;
inline constexpr std::uint16_t kCompile3 = 0x113C;
inline constexpr std::uint16_t kLocalProcId = 0x1146;
inline constexpr std::uint16_t kGlobalProcId = 0x1147;
inline constexpr std::uint16_t kInlineSite = 0x114D;
inline constexpr std::uint16_t kInlineSiteEnd = 0x114E;
inline constexpr std::uint16_t kProcIdEnd = 0x114F;
inline constexpr std::uint16_t kInlineSite2 = 0x115D;

// 関数のレコード。先頭からの位置。最後に名前が続く。
inline constexpr std::size_t kProcParent = 4;
inline constexpr std::size_t kProcEnd = 8;
inline constexpr std::size_t kProcNext = 12;
inline constexpr std::size_t kProcType = 28;
inline constexpr std::size_t kProcSection = 36;
inline constexpr std::size_t kProcName = 39;

// 行番号の部分の先頭。後ろに、ファイルごとの表が続く。
struct LinesHeader {
    std::uint32_t offset;
    std::uint16_t section;
    std::uint16_t flags;
    std::uint32_t code_size;
};
static_assert(sizeof(LinesHeader) == 12);

// ファイルの部分は、この6バイトとチェックサムの繰り返し。4の倍数に揃える。
inline constexpr std::size_t kFileHeaderSize = 6;

}  // namespace minilink::cv
