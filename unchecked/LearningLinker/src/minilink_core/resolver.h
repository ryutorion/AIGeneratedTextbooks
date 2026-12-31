#pragma once

#include <cstddef>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "minilink_core/archive.h"
#include "minilink_core/command_line.h"
#include "minilink_core/diagnostics.h"
#include "minilink_core/directive.h"
#include "minilink_core/file_system.h"
#include "minilink_core/import.h"
#include "minilink_core/layout.h"
#include "minilink_core/object_file.h"
#include "minilink_core/symbol_table.h"

namespace minilink {

// 入力を集め、未定義のシンボルがなくなるまで、ライブラリからメンバーを取り込む。
class Resolver {
public:
    // options と files は、Resolver より長く残しておく。
    Resolver(const Options& options, FileSystem& files, Diagnostics& diagnostics)
        : options_(options), files_(files), diagnostics_(diagnostics) {}

    // コマンドラインに書かれた順に加える。
    void add_object(std::unique_ptr<ObjectFile> object);
    void add_archive(Archive archive);
    // 短縮インポートを加える。first_library は、それが入っていたライブラリの番号。
    void add_import(const std::string& path, const Import& import, std::size_t first_library);

    // name を必要なシンボルに加える。requester は、必要とするものの名前で、診断に使う。
    void require(const std::string& name, const std::string& requester);

    // 既定のライブラリを開き、必要なメンバーを取り込む。
    // 新しく取り込んだメンバーが必要とするものも、続けて探す。
    void load_members();

    ObjectList& objects() { return objects_; }
    SymbolTable& symbols() { return symbols_; }

    // 出力セクションのまとめ方。コマンドライン、オブジェクト、既定値の順に優先する。
    LayoutRules layout_rules() const;

    // require で加えた名前。参照されていなくても、捨ててはいけない。
    const std::vector<std::string>& roots() const { return roots_; }

    // 公開するもの。番号の順。
    std::vector<Export> exports() const;

private:
    struct Library {
        std::unique_ptr<Archive> archive;
        std::vector<bool> loaded;  // メンバーごとの、取り込み済みの印
    };
    // まだ定義が見つかっていない参照。
    struct Reference {
        std::string_view name;
        std::string_view requester;  // 参照しているオブジェクトの名前
        std::size_t first_library;   // 最初に探すライブラリの番号
    };

    void add_object(std::unique_ptr<ObjectFile> object, std::size_t first_library);
    void apply_directives(const Directives& directives, const std::string& source);
    void load_pending();
    bool use_alternate_names();     // 新しく探すものがあれば true
    bool open_default_libraries();  // 新しく開いたものがあれば true
    void add_linker_symbols();
    void check_mismatch(const MismatchCheck& check, const std::string& source);
    void report_conflicting_libraries();
    bool load(const Reference& reference);  // 見つからなければ false

    const Options& options_;
    FileSystem& files_;
    Diagnostics& diagnostics_;
    ObjectList objects_;
    std::vector<Library> libraries_;
    std::vector<std::string> dlls_;  // 取り込んだ順。添字がDLLの番号になる
    SymbolTable symbols_;
    std::deque<Reference> pending_;      // 見つけた順に処理する
    std::vector<Reference> unresolved_;  // 開いたライブラリの中になかったもの
    std::map<std::string, std::string, std::less<>> alternate_names_;
    std::vector<std::string> default_libraries_;  // 指定された順
    std::size_t opened_default_libraries_ = 0;    // このうち、開き終えた数
    std::set<std::string> unknown_directives_;    // 警告済みのもの
    struct Origin {
        std::string value;
        std::string source;  // 指定したオブジェクトの名前
    };
    std::map<std::string, Origin> mismatch_checks_;            // キーごとに、最初に見つけた値
    std::map<std::string, std::string> disallowed_libraries_;  // 名前と、禁止したオブジェクト
    std::vector<SectionMerge> merges_;                         // オブジェクトに埋め込まれたもの
    std::vector<SectionAccess> section_access_;                // 同上
    std::vector<Export> exports_;                              // 同上
    std::vector<std::string> roots_ = {"_load_config_used"};
};

}  // namespace minilink
