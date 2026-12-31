#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "minilink_core/layout.h"
#include "minilink_core/object_file.h"

namespace minilink {

// 文字列を重複なく集めた表。PDBの /names ストリームになる。
class DebugStrings {
public:
    DebugStrings() { add(""); }

    // 文字列の位置を返す。
    std::uint32_t add(std::string_view text);
    // ハッシュ表を付けた形にする。
    std::vector<std::byte> build() const;
    const std::vector<std::byte>& data() const { return data_; }

private:
    std::unordered_map<std::string, std::uint32_t> offsets_;
    std::vector<std::byte> data_;
};

struct DebugFunction {
    std::string name;
    std::uint32_t offset = 0;  // ModuleDebugInfo::symbols の中での、レコードの位置
    bool is_global = false;
};

// 1つのオブジェクトの .debug$S から取り出した、PDBに入れる情報。
struct ModuleDebugInfo {
    std::vector<std::byte> symbols;
    std::vector<std::byte> lines;  // 行番号とファイルの表
    std::vector<std::string> files;
    std::vector<DebugFunction> functions;
    bool malformed = false;  // 読めない部分があったか
};

// 出力に入った関数の名前と行番号を集める。
ModuleDebugInfo read_debug_info(const ObjectFile& object, const std::vector<Placement>& placements,
                                DebugStrings& strings);

}  // namespace minilink
