#pragma once

#include <cstddef>
#include <span>

namespace minilink {

// 入力ファイルの種類。中身の先頭だけで見分け、拡張子は使わない。
enum class FileKind {
    Object,            // 通常のCOFFオブジェクト。ほかのどれでもない場合もこれとする
    BigObject,         // /bigobj で作られたオブジェクト
    LtcgObject,        // /GL で作られたオブジェクト。中身は機械語ではない
    ShortImport,       // インポートライブラリの中の、短いインポート情報
    UnknownAnonymous,  // 匿名ヘッダーを持つが、上のどれでもない
    Archive,           // ライブラリ（.lib）
    Image,             // EXEかDLL
    Resource,          // リソース（.res）
};

FileKind identify_file(std::span<const std::byte> bytes);

}  // namespace minilink
