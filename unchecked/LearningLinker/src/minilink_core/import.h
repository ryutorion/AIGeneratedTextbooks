#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>

#include "minilink_core/diagnostics.h"
#include "minilink_core/object_file.h"

namespace minilink {

enum class ImportType : std::uint8_t { Code = 0, Data = 1, Const = 2 };

// 短縮インポートの内容。「symbol は、dll の name という関数のこと」を表す。
struct Import {
    std::string symbol;  // リンク時の名前。__imp_ は付かない
    std::string dll;
    std::string name;           // DLLの中での名前。空なら、序数で探す
    std::uint16_t ordinal = 0;  // name があるときは、探し始める位置のヒント
    ImportType type = ImportType::Code;
};

// path は診断に使う。形式に誤りがあれば diagnostics に加え、値を返さない。
std::optional<Import> parse_import(std::string_view path, std::span<const std::byte> bytes,
                                   Diagnostics& diagnostics);

// インポート表は、次の3種類のオブジェクトを並べて作る。順番は、セクション名の $ より後ろで決まる。
// dll_number は、DLLごとに違う番号。

// __imp_X と X を定義するオブジェクト。
std::unique_ptr<ObjectFile> make_import_object(const std::string& path, const Import& import,
                                               std::size_t dll_number);
// 1つのDLLのディスクリプター。
std::unique_ptr<ObjectFile> make_import_descriptor(const std::string& dll, std::size_t dll_number);
// 表の終わりの印。
std::unique_ptr<ObjectFile> make_import_end();

// "KERNEL32.dll: WriteFile (hint 1589, code)" の形にする。
std::string describe(const Import& import);

}  // namespace minilink
