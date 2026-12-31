#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "minilink_core/diagnostics.h"
#include "minilink_core/export.h"
#include "minilink_core/object_file.h"

namespace minilink {

// name の定義がどこにもないとき、substitute を代わりに使う。
struct AlternateName {
    std::string name;
    std::string substitute;
};

struct SectionMerge {
    std::string from;
    std::string to;
};

struct SectionAccess {
    std::string name;
    std::uint32_t access = 0;  // coff::kSectionRead、Write、Execute の組み合わせ
};

struct MismatchCheck {
    std::string key;
    std::string value;
};

// コマンドラインにも、オブジェクトの .drectve セクションにも書ける指示。
struct Directives {
    std::vector<std::string> default_libraries;     // /DEFAULTLIB
    std::vector<std::string> no_default_libraries;  // /NODEFAULTLIB:name
    bool no_default_library = false;                // /NODEFAULTLIB
    std::vector<AlternateName> alternate_names;     // /ALTERNATENAME:name=substitute
    std::vector<std::string> includes;              // /INCLUDE
    std::vector<SectionMerge> merges;               // /MERGE:from=to
    std::vector<SectionAccess> section_access;      // /SECTION:name,attributes
    std::vector<MismatchCheck> mismatch_checks;     // /FAILIFMISMATCH:key=value
    std::vector<std::string> disallowed_libraries;  // /DISALLOWLIB
    std::vector<Export> exports;                    // /EXPORT
};

// 1つの指示を解釈し、directives に加える。知らない指示なら false を返す。
bool parse_directive(std::string_view arg, Directives& directives, Diagnostics& diagnostics);

struct ObjectDirectives {
    Directives directives;
    std::vector<std::string> unknown;  // 対応していない指示
};

// オブジェクトに埋め込まれた指示を読む。
ObjectDirectives read_directives(const ObjectFile& object, Diagnostics& diagnostics);

// ライブラリの名前をそろえる。拡張子がなければ .lib を付ける。
std::string library_name(std::string_view name);

}  // namespace minilink
