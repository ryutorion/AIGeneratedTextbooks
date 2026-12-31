#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "minilink_core/coff.h"
#include "minilink_core/object_file.h"

namespace minilink {

// シンボルのセクション番号に使う、本書独自の値。値がイメージの先頭からの距離（RVA）を表す。
inline constexpr std::int32_t kSymbolImage = -100;

// リンカーが自分で作るオブジェクト。ファイルから読んだものと同じように、配置と再配置ができる。
class SyntheticObject {
public:
    explicit SyntheticObject(std::string name);

    // セクションを加え、1から始まる番号を返す。characteristics にはアラインメントも含める。
    int add_section(std::string name, std::uint32_t characteristics, std::vector<std::byte> data);

    // 中身を持たないセクションを加える。
    int add_uninitialized_section(std::string name, std::uint32_t characteristics,
                                  std::uint32_t size);

    // シンボルを加え、番号を返す。section が0なら、別のオブジェクトの定義を参照する。
    std::uint32_t add_symbol(std::string name, int section, std::uint32_t value,
                             std::uint8_t storage_class = coff::kClassExternal);

    void add_relocation(int section, std::uint32_t offset, std::uint32_t symbol,
                        std::uint16_t type);

    std::unique_ptr<ObjectFile> finish();

private:
    std::unique_ptr<ObjectFile> object_;
    std::vector<std::vector<std::byte>> contents_;  // object_->sections と同じ順
};

// アラインメント（2のべき乗、8192以下）を、characteristics の値にする。
std::uint32_t alignment_flag(std::uint32_t alignment);

}  // namespace minilink
