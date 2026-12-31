#pragma once

#include <cstddef>
#include <cstdint>
#include <deque>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "minilink_core/diagnostics.h"
#include "minilink_core/file_data.h"
#include "minilink_core/relocation.h"

namespace minilink {

struct Section {
    std::string name;
    std::uint32_t size = 0;             // .bss のように、中身がなくても大きさはある
    std::uint32_t file_offset = 0;      // 中身の位置。中身がなければ0
    std::uint32_t characteristics = 0;  // coff::kSection... の組み合わせ
    std::span<const std::byte> data;    // ObjectFile::bytes の一部を指す
    std::vector<Relocation> relocations;
    bool live = true;  // 出力に入れるか。シンボル解決で、不要と分かれば false にする

    // 要求するアラインメント。指定がなければ0。
    std::uint32_t alignment() const;
};

// 補助レコードの内容。セクションを表すシンボルに付く。
struct SectionDefinition {
    std::uint32_t length = 0;
    std::uint32_t relocation_count = 0;
    std::uint32_t checksum = 0;
    std::uint32_t associated_section = 0;  // COMDATで使う
    std::uint8_t selection = 0;            // COMDATの選択方法。0はCOMDATではない
};

// 弱い外部シンボルに付く。
struct WeakExternal {
    std::uint32_t target_index = 0;  // 代わりに使うシンボルの番号
    std::uint32_t search = 0;
};

// .file シンボルに付く。
struct SourceFile {
    std::string name;
};

struct Symbol {
    std::string_view name;    // ObjectFile の bytes か owned_names の中を指す
    std::uint32_t index = 0;  // シンボル表での番号。補助レコードも数えるので、連続しない
    std::uint32_t value = 0;
    std::int32_t section_number = 0;  // 1から始まる番号か、coff::kSymbol... の値
    std::uint16_t type = 0;
    std::uint8_t storage_class = 0;
    std::variant<std::monostate, SectionDefinition, WeakExternal, SourceFile> aux;

    // ほかのオブジェクトの定義を参照することがあるか。
    bool is_global() const;

    // C言語の仮定義など、大きさだけが決まっている外部シンボルか。大きさは value に入る。
    bool is_common() const;
};

// 解析済みのオブジェクトファイル。
struct ObjectFile {
    std::string path;
    std::uint16_t machine = 0;  // x64か、機種を問わない（0）
    bool big = false;           // /bigobj の形式だったか
    FileData bytes;
    std::vector<Section> sections;
    std::vector<Symbol> symbols;  // index の小さい順
    // ファイルから読んだのではない名前。deque は、後ろに加えても要素の番地が変わらない。
    std::deque<std::string> owned_names;

    ObjectFile() = default;
    // data と name は中身を指すので、複製を禁止する。移動しても中身の番地は変わらない。
    ObjectFile(ObjectFile&&) = default;
    ObjectFile& operator=(ObjectFile&&) = default;

    // シンボル表での番号から探す。番号が範囲外か、補助レコードを指すなら nullptr。
    const Symbol* find_symbol(std::uint32_t index) const;
};

// リンクする全オブジェクト。1つずつ別に確保するので、後から増やしても番地が変わらない。
using ObjectList = std::vector<std::unique_ptr<ObjectFile>>;

// bytes をCOFFオブジェクトとして解析する。形式に誤りがあれば diagnostics に加え、値を返さない。
std::optional<ObjectFile> parse_object(std::string path, FileData bytes, Diagnostics& diagnostics);

}  // namespace minilink
