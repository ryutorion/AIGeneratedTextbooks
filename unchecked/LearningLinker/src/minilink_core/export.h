#pragma once

#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "minilink_core/diagnostics.h"
#include "minilink_core/object_file.h"

namespace minilink {

// ほかのプログラムに公開する、1つの関数か変数。
struct Export {
    std::string name;           // 公開する名前
    std::string symbol;         // リンク時の名前。転送なら空
    std::string forward;        // 転送先。"KERNEL32.Beep" のように書く
    std::uint16_t ordinal = 0;  // 番号。0なら、assign_ordinals が決める
    bool no_name = false;       // 名前を載せず、番号だけで公開する
    bool is_data = false;
    bool is_private = false;  // インポートライブラリに載せない
};

// "name[=symbol][,@ordinal[,NONAME]][,DATA][,PRIVATE]" を解釈する。
std::optional<Export> parse_export(std::string_view text);

// 同じ名前が2回あれば、先のほうを残す。番号のないものに番号を付け、番号の順に並べて返す。
std::vector<Export> assign_ordinals(std::vector<Export> exports, Diagnostics& diagnostics);

// エクスポート表を持つオブジェクトを作る。exports は1つ以上で、番号の順。
std::unique_ptr<ObjectFile> make_export_table(const std::string& dll,
                                              std::span<const Export> exports);

}  // namespace minilink
