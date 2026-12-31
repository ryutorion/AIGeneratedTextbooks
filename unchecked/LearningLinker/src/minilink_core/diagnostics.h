#pragma once

#include <cstddef>
#include <functional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace minilink {

enum class Severity { Warning, Error };

// 診断の番号。千の位が処理の段階を表す
// （1xxx：コマンドライン、2xxx：入力の読み込み、3xxx：リンク、4xxx：書き出し）。
enum class DiagCode {
    UnknownOption = 1001,
    MissingOptionValue = 1002,
    NoInputFiles = 1003,
    UnterminatedQuote = 1004,
    NestedResponseFile = 1005,
    UnsupportedEncoding = 1006,
    InvalidOptionValue = 1007,
    CannotReadFile = 2001,
    MalformedObject = 2002,
    UnsupportedMachine = 2003,
    UnsupportedFileKind = 2004,
    MalformedArchive = 2005,
    MalformedImport = 2006,
    UnknownDirective = 2007,
    MalformedDebugInfo = 2008,
    InvalidEntryPoint = 3001,
    ImageTooLarge = 3002,
    TooManySections = 3003,
    UndefinedSymbol = 3004,
    DiscardedSection = 3005,
    RelocationOutOfReach = 3006,
    UnsupportedRelocation = 3007,
    DuplicateSymbol = 3008,
    ComdatMismatch = 3009,
    WritableCode = 3010,
    CircularMerge = 3011,
    MalformedUnwindInfo = 3012,
    MismatchDetected = 3013,
    ConflictingLibrary = 3014,
    InvalidExport = 3015,
    MultipleResources = 3016,
    CannotWriteFile = 4001,
    NotImplemented = 9001,
};

struct Diagnostic {
    Severity severity;
    DiagCode code;
    std::string message;
};

// "error ML1001: unknown option '/FOO'" の形にする。
std::string to_string(const Diagnostic& diagnostic);

// 修飾された名前を、読める形に戻す関数。戻せなければ、元の名前を返す。
using Demangler = std::function<std::string(const std::string&)>;

// 処理中に見つかった診断を、見つけた順に集める。
class Diagnostics {
public:
    void set_demangler(Demangler demangler) { demangler_ = std::move(demangler); }

    // 診断に書くシンボル名。"'?f@@YAHXZ' (int __cdecl f(void))" の形にする。
    std::string display_name(std::string_view name) const;

    void error(DiagCode code, std::string message);
    void warning(DiagCode code, std::string message);

    // ほかで集めた診断を、後ろに加える。
    // Diagnostics は同時に使えないので、並列に処理するときは、仕事ごとに作ってから集める。
    void append(Diagnostics other);

    // /VERBOSE が指定されているときだけ、make_text を呼んで記録する。
    void set_verbose(bool verbose) { verbose_ = verbose; }
    void verbose(const std::function<std::string()>& make_text) {
        if (verbose_) verbose_text_ += make_text() + '\n';
    }
    const std::string& verbose_text() const { return verbose_text_; }

    bool has_errors() const { return error_count_ != 0; }
    std::size_t error_count() const { return error_count_; }
    std::span<const Diagnostic> items() const { return items_; }

private:
    std::vector<Diagnostic> items_;
    std::size_t error_count_ = 0;
    Demangler demangler_;
    bool verbose_ = false;
    std::string verbose_text_;
};

}  // namespace minilink
