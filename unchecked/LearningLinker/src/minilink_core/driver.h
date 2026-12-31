#pragma once

#include <span>
#include <string>

#include "minilink_core/diagnostics.h"
#include "minilink_core/file_system.h"

namespace minilink {

struct RunResult {
    int exit_code;
    std::string output;  // 標準出力へ書く内容
    std::string errors;  // 標準エラー出力へ書く内容
};

// 実行環境から受け取るもの。
struct Environment {
    Demangler demangler;          // 診断に書く名前を、読める形に戻す
    std::string library_folders;  // 環境変数 LIB の値。; で区切る
};

// minilinkの処理全体。args にプログラム名は含めない。
RunResult run(std::span<const std::string> args, FileSystem& files, Environment environment = {});

}  // namespace minilink
