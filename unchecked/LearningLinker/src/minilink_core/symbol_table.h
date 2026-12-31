#pragma once

#include <cstddef>
#include <cstdint>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "minilink_core/comdat.h"
#include "minilink_core/object_file.h"

namespace minilink {

// シンボルが定義されている場所。
struct Definition {
    std::size_t object_index = 0;
    const ObjectFile* object = nullptr;
    const Symbol* symbol = nullptr;
};

// すべてのオブジェクトに共通のシンボル表。名前から定義を探す。
class SymbolTable {
public:
    // object の外部シンボルのうち、定義のあるものを登録する。
    // 同じ名前がすでにあれば、重複として報告する。ただし、COMMONは普通の定義に譲り、
    // COMMON同士なら大きいほうを残す。
    // COMDATは1つを選び、選ばれなかったセクションの live を false にする。
    // 名前とシンボルは object の中を指すので、object は表より長く残しておく。
    void add_object(std::size_t object_index, ObjectFile& object, Diagnostics& diagnostics);

    // name の定義がないときは、target の定義を使う。どちらの文字列も、表より長く残しておく。
    void add_alias(std::string_view name, std::string_view target);

    // 別名や弱い外部シンボルではない、本来の定義があるか。
    bool is_defined(std::string_view name) const { return definitions_.contains(name); }

    // 本来の定義がなければ、別名、弱い外部シンボルの順に代わりを探す。
    // 見つからなければ nullptr。
    const Definition* find(std::string_view name) const;

    // 普通の定義がなく、まだ場所の決まっていないCOMMONシンボル。名前順。
    std::vector<const Symbol*> commons() const;

private:
    ComdatSelector comdats_;
    // 並び順が毎回同じとは限らないので、順にたどった結果を出力に使ってはいけない。
    std::unordered_map<std::string_view, Definition> definitions_;
    std::unordered_map<std::string_view, std::string_view> aliases_;
    std::unordered_map<std::string_view, Definition> weak_;  // 名前から、代わりに使うシンボルへ
};

// あるオブジェクトから見たシンボルの、定義を探す。見つからなければ symbol が nullptr になる。
Definition resolve(std::size_t object_index, const ObjectFile& object, const Symbol& symbol,
                   const SymbolTable& symbols);

// 全オブジェクトの全シンボルについて、定義を1回だけ探しておく表。
// オブジェクトとシンボルが増えなくなってから作る。
class DefinitionTable {
public:
    DefinitionTable(const ObjectList& objects, const SymbolTable& symbols, unsigned threads);

    // symbol_index は、再配置に書かれている番号。定義がなければ symbol は nullptr。
    // 種類が ABS の再配置は何もしないので、番号が範囲外のこともある。
    const Definition& at(std::size_t object_index, std::uint32_t symbol_index) const {
        static const Definition kNone;
        const std::vector<Definition>& definitions = definitions_[object_index];
        return symbol_index < definitions.size() ? definitions[symbol_index] : kNone;
    }

private:
    // [オブジェクト][シンボル表での番号]。補助レコードの場所は、使わないまま残す。
    std::vector<std::vector<Definition>> definitions_;
};

}  // namespace minilink
