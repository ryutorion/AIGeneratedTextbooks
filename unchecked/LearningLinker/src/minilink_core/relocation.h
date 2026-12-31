#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>

namespace minilink {

// 再配置：番地が決まった後に、セクションの中身を書き換える指示。
struct Relocation {
    std::uint32_t offset = 0;        // 書き換える位置。セクションの先頭から数える
    std::uint32_t symbol_index = 0;  // 行き先のシンボルの番号
    std::uint16_t type = 0;          // coff::kRel... の値
};

struct RelocationInfo {
    std::string_view name;
    std::uint32_t width;  // 書き換えるバイト数
};

// 再配置タイプの名前と幅。知らないタイプなら nullptr。
const RelocationInfo* find_relocation_info(std::uint16_t type);

// 書き換える位置に、あらかじめ入っている値（加数）を読む。
// 幅が0か、知らないタイプなら0を返す。位置は data の範囲内であること。
std::int64_t read_addend(std::span<const std::byte> data, const Relocation& relocation);

enum class RelocationResult {
    Applied,
    OutOfReach,   // 計算した値が、書き込む幅に収まらない
    Unsupported,  // 対応していないタイプ
};

// 再配置の行き先。
struct RelocationTarget {
    std::uint64_t rva = 0;
    std::uint16_t section_number = 0;     // 出力セクションの番号。1から始まる
    std::uint64_t offset_in_section = 0;  // 出力セクションの先頭からの距離
    bool absolute = false;                // イメージを別の番地に置いても変わらない値か
};

// data はセクションの中身、section_rva はその先頭のRVA。
RelocationResult apply_relocation(std::span<std::byte> data, const Relocation& relocation,
                                  std::uint32_t section_rva, const RelocationTarget& target,
                                  std::uint64_t image_base);

}  // namespace minilink
