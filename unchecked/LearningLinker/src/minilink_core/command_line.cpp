#include "minilink_core/command_line.h"

#include <charconv>
#include <format>
#include <ranges>
#include <utility>

#include "minilink_core/bytes.h"
#include "minilink_core/text.h"

namespace minilink {
namespace {

void parse_subsystem(const std::string& arg, std::string_view value, Options& options,
                     Diagnostics& diagnostics) {
    if (equals_ignore_case(value, "CONSOLE")) {
        options.subsystem = pe::kSubsystemConsole;
    } else if (equals_ignore_case(value, "WINDOWS")) {
        options.subsystem = pe::kSubsystemWindows;
    } else {
        diagnostics.error(DiagCode::InvalidOptionValue,
                          std::format("option '{}' requires CONSOLE or WINDOWS", arg));
    }
}

void parse_threads(const std::string& arg, std::string_view value, Options& options,
                   Diagnostics& diagnostics) {
    constexpr unsigned kMaxThreads = 256;
    const char* const end = value.data() + value.size();
    const auto [last, error] = std::from_chars(value.data(), end, options.threads);
    if (error != std::errc{} || last != end || options.threads == 0 ||
        options.threads > kMaxThreads) {
        diagnostics.error(DiagCode::InvalidOptionValue,
                          std::format("'{}' must be a number from 1 to {}", arg, kMaxThreads));
    }
}

// "/BASE:0x180000000" の値を読む。0x がなければ10進数とみなす。
void parse_base(const std::string& arg, std::string_view value, Options& options,
                Diagnostics& diagnostics) {
    const bool hex = value.starts_with("0x") || value.starts_with("0X");
    if (hex) value.remove_prefix(2);
    std::uint64_t base = 0;
    const char* const end = value.data() + value.size();
    const auto [last, error] = std::from_chars(value.data(), end, base, hex ? 16 : 10);
    constexpr std::uint64_t kLimit = 0x7FFF'0000'0000;  // 利用者のプログラムが使える範囲
    if (error != std::errc{} || last != end || base == 0 || base % 0x10000 != 0 || base > kLimit) {
        diagnostics.error(DiagCode::InvalidOptionValue,
                          std::format("option '{}' requires a multiple of 64 KB", arg));
        return;
    }
    options.image_base = base;
}

// "/NAME" なら true、"/NAME:NO" なら false を設定する。
void parse_switch(const std::string& arg, std::string_view value, bool& result,
                  Diagnostics& diagnostics) {
    if (value.empty()) {
        result = true;
    } else if (equals_ignore_case(value, "NO")) {
        result = false;
    } else {
        diagnostics.error(DiagCode::InvalidOptionValue,
                          std::format("option '{}' accepts only NO", arg));
    }
}

// "/OPT:REF" など。コンマで区切って、いくつでも書ける。
void parse_opt(const std::string& arg, std::string_view value, Options& options,
               Diagnostics& diagnostics) {
    for (const auto part : std::views::split(value, ',')) {
        const std::string_view word(part);
        const bool on = !(word.starts_with("NO") || word.starts_with("no"));
        const std::string_view kind = word.substr(on ? 0 : 2);
        if (equals_ignore_case(kind, "REF")) {
            options.discard_unreferenced = on;
            options.ref_specified = true;
        } else if (equals_ignore_case(kind, "ICF")) {
            options.fold_identical = on;
            options.icf_specified = true;
        } else {
            diagnostics.error(DiagCode::InvalidOptionValue,
                              std::format("option '{}' accepts REF, NOREF, ICF and NOICF", arg));
        }
    }
}

// パスから、フォルダーと拡張子を除いた名前を取り出す。
std::string_view stem(std::string_view path) {
    path = file_name(path);
    return path.substr(0, path.rfind('.'));
}

// 指定されなかった値を決める。
void set_defaults(Options& options) {
    if (options.output.empty() && !options.inputs.empty()) {
        options.output =
            std::string(stem(options.inputs.front())) + (options.dll ? ".dll" : ".exe");
    }
    const std::string_view name = file_name(options.output);
    const std::string base =
        options.output.substr(0, options.output.size() - name.size()) + std::string(stem(name));
    if (options.import_library.empty()) options.import_library = base + ".lib";
    if (options.map.empty()) options.map = base + ".map";
    if (options.pdb.empty()) options.pdb = base + ".pdb";
    // デバッグ中は、使わない関数も残し、同じ関数もまとめない。
    if (options.debug && !options.ref_specified) options.discard_unreferenced = false;
    if (options.debug && !options.icf_specified) options.fold_identical = false;
}

// 何もしなくても結果が正しい、link.exe のオプション。Visual Studioからのビルドで渡される。
bool is_accepted_and_ignored(std::string_view name, std::string_view value) {
    if (equals_ignore_case(name, "NOLOGO")) return true;  // 著作権表示は、もともと出さない
    if (equals_ignore_case(name, "NXCOMPAT")) return value.empty();  // いつも有効
    if (equals_ignore_case(name, "MACHINE")) return equals_ignore_case(value, "X64");
    if (equals_ignore_case(name, "MANIFEST")) return equals_ignore_case(value, "NO");
    if (equals_ignore_case(name, "INCREMENTAL")) return true;  // いつも全体をリンクする
    if (equals_ignore_case(name, "ILK")) return true;          // インクリメンタルリンクの記録
    if (equals_ignore_case(name, "ERRORREPORT")) return true;  // 異常終了の報告方法
    return equals_ignore_case(name, "TLBID");                  // COMの型ライブラリの番号
}

void parse_option(const std::string& arg, Options& options, Diagnostics& diagnostics) {
    if (parse_directive(arg, options.directives, diagnostics)) return;
    const auto [name, value] = split_option(arg);
    const std::string_view body = std::string_view(arg).substr(arg.starts_with("--") ? 2 : 1);

    if (equals_ignore_case(name, "LIBPATH")) {
        if (value.empty()) {
            diagnostics.error(DiagCode::MissingOptionValue,
                              std::format("option '{}' requires a folder name", arg));
            return;
        }
        options.library_folders.emplace_back(value);
    } else if (equals_ignore_case(name, "OUT")) {
        if (value.empty()) {
            diagnostics.error(DiagCode::MissingOptionValue,
                              std::format("option '{}' requires a file name", arg));
            return;
        }
        options.output = value;
    } else if (equals_ignore_case(name, "IMPLIB")) {
        if (value.empty()) {
            diagnostics.error(DiagCode::MissingOptionValue,
                              std::format("option '{}' requires a file name", arg));
            return;
        }
        options.import_library = value;
    } else if (equals_ignore_case(name, "DEBUG")) {
        options.debug = value.empty() || equals_ignore_case(value, "FULL");
        if (!options.debug && !equals_ignore_case(value, "NONE")) {
            diagnostics.error(DiagCode::InvalidOptionValue,
                              std::format("option '{}' accepts FULL and NONE", arg));
        }
    } else if (equals_ignore_case(name, "PDB")) {
        if (value.empty()) {
            diagnostics.error(DiagCode::MissingOptionValue,
                              std::format("option '{}' requires a file name", arg));
            return;
        }
        options.pdb = value;
    } else if (equals_ignore_case(name, "ENTRY")) {
        if (value.empty()) {
            diagnostics.error(DiagCode::MissingOptionValue,
                              std::format("option '{}' requires a function name", arg));
            return;
        }
        options.entry = value;
    } else if (equals_ignore_case(body, "DLL")) {
        options.dll = true;
    } else if (equals_ignore_case(body, "NOENTRY")) {
        options.no_entry = true;
    } else if (equals_ignore_case(name, "SUBSYSTEM")) {
        parse_subsystem(arg, value, options, diagnostics);
    } else if (equals_ignore_case(name, "BASE")) {
        parse_base(arg, value, options, diagnostics);
    } else if (equals_ignore_case(name, "THREADS")) {
        parse_threads(arg, value, options, diagnostics);
    } else if (equals_ignore_case(name, "DYNAMICBASE")) {
        parse_switch(arg, value, options.dynamic_base, diagnostics);
    } else if (equals_ignore_case(name, "MAP")) {
        options.make_map = true;
        options.map = value;
    } else if (equals_ignore_case(name, "OPT")) {
        parse_opt(arg, value, options, diagnostics);
    } else if (equals_ignore_case(name, "FIXED")) {
        bool fixed = false;
        parse_switch(arg, value, fixed, diagnostics);
        options.dynamic_base = !fixed;
    } else if (equals_ignore_case(body, "VERBOSE")) {
        options.verbose = true;
    } else if (equals_ignore_case(body, "TIME")) {
        options.show_time = true;
    } else if (equals_ignore_case(body, "HELP") || body == "?") {
        options.show_help = true;
    } else if (equals_ignore_case(body, "DUMP")) {
        options.dump = true;
    } else if (!is_accepted_and_ignored(name, value)) {
        diagnostics.error(DiagCode::UnknownOption, std::format("unknown option '{}'", arg));
    }
}

std::vector<std::string> read_response_file(const std::string& path, FileSystem& files,
                                            Diagnostics& diagnostics) {
    const auto file = files.read(path);
    if (!file) {
        diagnostics.error(
            DiagCode::CannotReadFile,
            std::format("cannot read response file '{}': {}", path, describe(file.error())));
        return {};
    }

    std::string_view text = as_text(*file);
    std::string converted;
    if (text.starts_with("\xFF\xFE") || text.starts_with("\xFE\xFF")) {
        auto utf8 = utf16_to_utf8(*file);
        if (!utf8) {
            diagnostics.error(DiagCode::UnsupportedEncoding,
                              std::format("response file '{}' is not valid UTF-16", path));
            return {};
        }
        converted = std::move(*utf8);
        text = converted;
    }
    auto args = split_arguments(text);
    if (!args) {
        diagnostics.error(DiagCode::UnterminatedQuote,
                          std::format("missing closing quote in response file '{}'", path));
        return {};
    }
    return std::move(*args);
}

}  // namespace

Options parse_command_line(std::span<const std::string> args, FileSystem& files,
                           Diagnostics& diagnostics) {
    Options options;

    auto parse_argument = [&](const std::string& arg) {
        if (arg.starts_with('/') || arg.starts_with('-')) {
            parse_option(arg, options, diagnostics);
        } else if (arg.contains('*')) {
            const std::vector<std::string> found = files.list(arg);
            if (found.empty()) {
                diagnostics.error(DiagCode::CannotReadFile,
                                  std::format("no files match '{}'", arg));
            }
            options.inputs.append_range(found);
        } else {
            options.inputs.push_back(arg);
        }
    };

    for (const std::string& arg : args) {
        if (!arg.starts_with('@')) {
            parse_argument(arg);
            continue;
        }
        const std::string path = arg.substr(1);
        for (const std::string& inner : read_response_file(path, files, diagnostics)) {
            if (inner.starts_with('@')) {
                diagnostics.error(
                    DiagCode::NestedResponseFile,
                    std::format("response file '{}' cannot contain another response file '{}'",
                                path, inner));
            } else {
                parse_argument(inner);
            }
        }
    }

    if (options.inputs.empty() && !options.show_help && !diagnostics.has_errors()) {
        diagnostics.error(DiagCode::NoInputFiles, "no input files");
    }
    if (options.no_entry && !options.dll) {
        diagnostics.error(DiagCode::InvalidOptionValue, "option '/NOENTRY' requires /DLL");
    }
    set_defaults(options);
    return options;
}

}  // namespace minilink
