#pragma once

#include <cstddef>
#include <cstdint>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "minilink_core/object_file.h"

namespace minilink {

// 1つのCOMDATセクション。
struct Comdat {
    std::size_t section_index = 0;
    std::uint8_t selection = 0;            // coff::kSelect... の値
    const Symbol* leader = nullptr;        // 同じものかどうかを決めるシンボル
    std::uint32_t associated_section = 0;  // ASSOCIATIVE で従う相手の番号
};

// オブジェクトの中のCOMDATセクションを、シンボル表での順に集める。
std::vector<Comdat> find_comdats(const ObjectFile& object);

// 同じ名前のCOMDATセクションから、1つを選ぶ。選ばれなかったセクションの live を false にする。
class ComdatSelector {
public:
    void add_object(ObjectFile& object, Diagnostics& diagnostics);

private:
    struct Chosen {
        ObjectFile* object = nullptr;
        std::size_t section_index = 0;
        std::uint8_t selection = 0;

        Section& section() const { return object->sections[section_index]; }
    };

    void select(Chosen& current, const Chosen& next, std::string_view name,
                Diagnostics& diagnostics);

    std::unordered_map<std::string_view, Chosen> chosen_;
};

// 従う相手が捨てられた ASSOCIATIVE のセクションの live を false にする。
// すべてのオブジェクトの選択が終わってから呼ぶ。
void drop_associated_sections(ObjectFile& object, Diagnostics& diagnostics);

}  // namespace minilink
