#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "minilink_core/diagnostics.h"
#include "minilink_core/object_file.h"
#include "minilink_core/pe.h"

namespace minilink {

// 出力セクションの中に置いた、1つの入力セクション。
struct PlacedSection {
    const Section* section = nullptr;
    std::size_t object_index = 0;
    std::size_t section_index = 0;
    std::uint32_t offset = 0;  // 出力セクションの先頭からの距離
};

struct OutputSection {
    std::string name;
    std::uint32_t characteristics = 0;
    std::uint32_t rva = 0;
    std::uint32_t virtual_size = 0;
    std::vector<PlacedSection> inputs;
};

// 入力セクションを置いた場所。
struct Placement {
    std::uint32_t rva = 0;
    std::uint32_t offset = 0;          // 出力セクションの先頭からの距離
    std::uint16_t section_number = 0;  // 出力セクションの番号。1から始まり、0は出力しない印
};

struct Layout {
    std::vector<OutputSection> sections;
    // placements[オブジェクトの番号][セクション番号 - 1]
    std::vector<std::vector<Placement>> placements;
};

// 名前が prefix で始まる入力セクションを置いた範囲。なければ、どちらも0。
pe::DataDirectory find_range(const Layout& layout, std::string_view prefix);

// 出力セクションのまとめ方。
class LayoutRules {
public:
    // from を to にまとめる。同じ from が2回あれば、先のほうを使う。
    void add_merge(const std::string& from, const std::string& to) {
        merges_.try_emplace(from, to);
    }
    // 出力セクション name の保護属性を決める。
    void set_access(const std::string& name, std::uint32_t access) { access_[name] = access; }

    // 入力セクションの名前から、出力セクションの名前を決める。輪になっていれば空を返す。
    std::string_view output_name(std::string_view input_name) const;
    // 指定がなければ default_access を返す。
    std::uint32_t access(std::string_view output_name, std::uint32_t default_access) const;

private:
    std::map<std::string, std::string, std::less<>> merges_;
    std::map<std::string, std::uint32_t, std::less<>> access_;
};

// 入力セクションを名前ごとにまとめ、番地を決める。objects は結果より長く残しておく。
std::optional<Layout> make_layout(const ObjectList& objects, Diagnostics& diagnostics,
                                  const LayoutRules& rules = {});

}  // namespace minilink
