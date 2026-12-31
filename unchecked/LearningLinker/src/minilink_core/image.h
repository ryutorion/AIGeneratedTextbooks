#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "minilink_core/pe.h"

namespace minilink {

inline constexpr std::uint64_t kDefaultExeBase = 0x140000000;
inline constexpr std::uint64_t kDefaultDllBase = 0x180000000;
inline constexpr std::uint32_t kSectionAlignment = 0x1000;  // メモリー上の間隔
inline constexpr std::uint64_t kMaxImageSize = 0x80000000;  // 2GB
inline constexpr std::uint32_t kFileAlignment = 0x200;      // ファイル上の間隔

struct ImageSection {
    std::string name;
    std::uint32_t characteristics = 0;
    std::uint32_t rva = 0;           // イメージの先頭からの距離
    std::uint32_t virtual_size = 0;  // メモリー上の大きさ
    std::vector<std::byte> data;     // virtual_size より短ければ、残りは0になる
};

// 書き出す直前の実行可能ファイル。
struct Image {
    std::uint64_t base = kDefaultExeBase;  // できれば置いてほしい番地
    bool dynamic_base = false;             // 別の番地に置かれても動くか
    bool dll = false;
    std::uint16_t subsystem = pe::kSubsystemConsole;
    std::uint32_t entry_rva = 0;        // 0なら、実行を始める場所がない
    std::uint32_t time_date_stamp = 0;  // 日時の代わりに、内容から決めた値を入れる
    std::array<pe::DataDirectory, 16> directories{};
    std::vector<ImageSection> sections;  // rva の小さい順
};

// ヘッダー全体の大きさ。kFileAlignment の倍数に切り上げる。
std::uint32_t headers_size(std::size_t section_count);

// 最初のセクションを置ける位置。
std::uint32_t first_section_rva(std::size_t section_count);

// セクションヘッダーを並べたもの。ファイルにあるものと同じ内容になる。
std::vector<std::byte> make_section_headers(const Image& image);

// sections[index] の中身を書く、ファイル上の位置。
std::uint32_t section_file_offset(const Image& image, std::size_t index);

// PE32+のバイト列を作る。
std::vector<std::byte> write_image(const Image& image);

}  // namespace minilink
