#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "minilink_core/diagnostics.h"
#include "minilink_core/directive.h"
#include "minilink_core/file_system.h"
#include "minilink_core/image.h"
#include "minilink_core/pe.h"

namespace minilink {

struct Options {
    std::vector<std::string> inputs;           // 指定された順
    std::string output;                        // /OUT。指定がなければ、最初の入力の名前から決める
    std::string entry;                         // /ENTRY。空なら、リンクするときに決める
    std::optional<std::uint16_t> subsystem;    // /SUBSYSTEM。同上
    bool dll = false;                          // /DLL
    bool no_entry = false;                     // /NOENTRY
    std::string import_library;                // /IMPLIB。指定がなければ /OUT から決める
    bool make_map = false;                     // /MAP
    std::string map;                           // /MAP:file。指定がなければ /OUT から決める
    bool debug = false;                        // /DEBUG
    std::string pdb;                           // /PDB。指定がなければ /OUT から決める
    std::optional<std::uint64_t> image_base;   // /BASE
    bool dynamic_base = true;                  // /DYNAMICBASE。/FIXED なら false
    bool discard_unreferenced = true;          // /OPT:REF。/DEBUG なら既定は false
    bool fold_identical = true;                // /OPT:ICF。同上
    bool ref_specified = false;                // /OPT:REF か /OPT:NOREF があったか
    bool icf_specified = false;                // /OPT:ICF か /OPT:NOICF があったか
    std::vector<std::string> library_folders;  // /LIBPATH と、環境変数 LIB
    Directives directives;                     // オブジェクトにも書ける指示
    bool verbose = false;                      // /VERBOSE
    bool show_time = false;                    // /TIME
    unsigned threads = 0;                      // /THREADS。0ならCPUに合わせる
    bool show_help = false;                    // /HELP または /?
    bool dump = false;                         // /DUMP または --dump
};

// 引数を解釈する。誤りがあっても最後まで調べ、すべて diagnostics に加える。
Options parse_command_line(std::span<const std::string> args, FileSystem& files,
                           Diagnostics& diagnostics);

}  // namespace minilink
