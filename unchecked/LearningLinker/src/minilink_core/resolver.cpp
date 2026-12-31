#include "minilink_core/resolver.h"

#include <algorithm>
#include <format>
#include <string>
#include <utility>

#include "minilink_core/coff.h"
#include "minilink_core/file_kind.h"
#include "minilink_core/library_path.h"
#include "minilink_core/linker_symbols.h"
#include "minilink_core/synthetic.h"
#include "minilink_core/text.h"

namespace minilink {

void Resolver::add_object(std::unique_ptr<ObjectFile> object) {
    add_object(std::move(object), 0);
}

void Resolver::add_archive(Archive archive) {
    const std::size_t count = archive.members.size();
    libraries_.push_back({std::make_unique<Archive>(std::move(archive)), std::vector<bool>(count)});
}

void Resolver::require(const std::string& name, const std::string& requester) {
    SyntheticObject object(requester);
    object.add_symbol(name, 0, 0);
    add_object(object.finish());
    roots_.push_back(name);
}

void Resolver::add_object(std::unique_ptr<ObjectFile> object, std::size_t first_library) {
    const ObjectDirectives embedded = read_directives(*object, diagnostics_);
    merges_.append_range(embedded.directives.merges);
    section_access_.append_range(embedded.directives.section_access);
    exports_.append_range(embedded.directives.exports);
    for (const std::string& arg : embedded.unknown) {
        std::string name(split_option(arg).name);
        std::ranges::transform(name, name.begin(), to_upper_ascii);
        if (!unknown_directives_.insert(name).second) continue;  // 警告は種類ごとに1回だけ
        diagnostics_.warning(
            DiagCode::UnknownDirective,
            std::format("{}: ignored unsupported directive '{}'", object->path, arg));
    }

    symbols_.add_object(objects_.size(), *object, diagnostics_);
    for (const Symbol& symbol : object->symbols) {
        if (!symbol.is_global() || symbol.section_number != 0 || symbol.value != 0) continue;
        const auto* weak = std::get_if<WeakExternal>(&symbol.aux);
        if (weak && weak->search == coff::kWeakSearchNoLibrary) continue;
        pending_.push_back({symbol.name, object->path, first_library});
    }
    objects_.push_back(std::move(object));
    apply_directives(embedded.directives, objects_.back()->path);
}

LayoutRules Resolver::layout_rules() const {
    LayoutRules rules;
    for (const SectionMerge& m : options_.directives.merges) rules.add_merge(m.from, m.to);
    for (const SectionMerge& m : merges_) rules.add_merge(m.from, m.to);
    for (const char* name : {".00cfg", ".edata", ".idata", ".xdata"}) {
        rules.add_merge(name, ".rdata");
    }
    rules.add_merge(".bss", ".data");
    rules.set_access(".rsrc", coff::kSectionRead);  // cvtres は書き込み可能にしている

    for (const SectionAccess& s : section_access_) rules.set_access(s.name, s.access);
    for (const SectionAccess& s : options_.directives.section_access) {
        rules.set_access(s.name, s.access);
    }
    return rules;
}

std::vector<Export> Resolver::exports() const {
    std::vector<Export> all = options_.directives.exports;  // コマンドラインを優先する
    all.append_range(exports_);
    return assign_ordinals(std::move(all), diagnostics_);
}

void Resolver::apply_directives(const Directives& directives, const std::string& source) {
    for (const AlternateName& alternate : directives.alternate_names) {
        alternate_names_.try_emplace(alternate.name, alternate.substitute);
    }
    for (const std::string& name : directives.includes) require(name, "/INCLUDE in " + source);
    for (const Export& e : directives.exports) {
        if (!e.symbol.empty()) require(e.symbol, "/EXPORT in " + source);
    }
    for (const MismatchCheck& check : directives.mismatch_checks) check_mismatch(check, source);
    for (const std::string& name : directives.disallowed_libraries) {
        disallowed_libraries_.try_emplace(name, source);
    }
    for (const std::string& name : directives.default_libraries) {
        const auto same = [&](const std::string& other) { return equals_ignore_case(name, other); };
        if (options_.directives.no_default_library ||
            std::ranges::any_of(options_.directives.no_default_libraries, same) ||
            std::ranges::any_of(default_libraries_, same)) {
            continue;
        }
        default_libraries_.push_back(name);
    }
}

void Resolver::check_mismatch(const MismatchCheck& check, const std::string& source) {
    const auto [it, added] = mismatch_checks_.try_emplace(check.key, check.value, source);
    if (added || it->second.value == check.value) return;
    diagnostics_.error(
        DiagCode::MismatchDetected,
        std::format("mismatch detected for '{}'\n    '{}' in {}\n    '{}' in {}", check.key,
                    it->second.value, it->second.source, check.value, source));
}

void Resolver::report_conflicting_libraries() {
    for (const auto& [name, source] : disallowed_libraries_) {
        for (const Library& library : libraries_) {
            const std::string_view path = library.archive->path;
            if (!equals_ignore_case(file_name(path), name)) continue;
            diagnostics_.warning(
                DiagCode::ConflictingLibrary,
                std::format("library '{}' must not be used with {}", path, source));
        }
    }
}

bool Resolver::open_default_libraries() {
    if (opened_default_libraries_ == default_libraries_.size()) return false;
    while (opened_default_libraries_ < default_libraries_.size()) {
        const std::string& name = default_libraries_[opened_default_libraries_++];
        auto file = find_file(files_, options_.library_folders, name);
        if (!file) {
            diagnostics_.error(
                DiagCode::CannotReadFile,
                std::format("cannot read default library '{}': {}", name, describe(file.error())));
            continue;
        }
        diagnostics_.verbose([&] { return "default library " + file->path; });
        auto archive = parse_archive(name, std::move(file->bytes), diagnostics_);
        if (archive) add_archive(std::move(*archive));
    }
    return true;
}

void Resolver::load_members() {
    apply_directives(options_.directives, "the command line");
    open_default_libraries();
    // ロード構成はどこからも参照されないので、リンカーが探す。なくてもエラーにはしない。
    pending_.push_back({"_load_config_used", "minilink", 0});
    do {
        load_pending();
    } while (use_alternate_names());
    add_linker_symbols();
    report_conflicting_libraries();
}

// リンカーが定義すべき名前のうち、定義が見つからなかったものだけを定義する。
void Resolver::add_linker_symbols() {
    std::vector<std::string_view> names;
    for (const Reference& reference : unresolved_) {
        if (is_linker_symbol(reference.name) && !std::ranges::contains(names, reference.name)) {
            names.push_back(reference.name);
        }
    }
    if (!names.empty()) add_object(define_linker_symbols(names));
}

// 代わりの名前を使うのは、すべてのライブラリを探しても見つからなかったときだけ。
bool Resolver::use_alternate_names() {
    bool added = false;
    for (const Reference& reference : std::exchange(unresolved_, {})) {
        if (symbols_.find(reference.name)) continue;
        const auto it = alternate_names_.find(reference.name);
        if (it == alternate_names_.end()) {
            unresolved_.push_back(reference);  // 後から指示が見つかることがある
            continue;
        }
        diagnostics_.verbose(
            [&] { return std::format("using '{}' for '{}'", it->second, it->first); });
        symbols_.add_alias(it->first, it->second);
        pending_.push_back({it->second, reference.requester, reference.first_library});
        added = true;
    }
    return added;
}

void Resolver::load_pending() {
    while (!pending_.empty()) {
        const Reference reference = pending_.front();
        pending_.pop_front();
        if (symbols_.is_defined(reference.name)) continue;
        if (is_function_override(reference.name) || !load(reference)) {
            unresolved_.push_back(reference);
        }
        // 取り込んだメンバーが、新しい既定のライブラリを指定していることがある。
        // その中にあるかもしれないので、見つからなかったものを探し直す。
        if (open_default_libraries()) pending_.append_range(std::exchange(unresolved_, {}));
    }
}

bool Resolver::load(const Reference& reference) {
    // 参照元のライブラリから始めて、後ろへ進み、最後まで来たら先頭に戻る。
    for (std::size_t i = 0; i < libraries_.size(); ++i) {
        const std::size_t number = (reference.first_library + i) % libraries_.size();
        Library& library = libraries_[number];
        const ArchiveSymbol* found = library.archive->find(reference.name);
        if (!found || library.loaded[found->member_index]) continue;
        library.loaded[found->member_index] = true;

        const ArchiveMember& member = library.archive->members[found->member_index];
        // メンバーの名前には、作ったときのフォルダーが付いていることがある。
        const std::string path =
            std::format("{}({})", library.archive->path, file_name(member.name));
        diagnostics_.verbose([&] {
            return std::format("loaded {}\n    for {}\n    referenced by {}", path,
                               diagnostics_.display_name(reference.name), reference.requester);
        });
        if (identify_file(member.data) == FileKind::ShortImport) {
            if (auto import = parse_import(path, member.data, diagnostics_)) {
                diagnostics_.verbose([&] { return "    imports " + describe(*import); });
                add_import(path, *import, number);
            }
            return true;
        }
        auto object = parse_object(path, library.archive->bytes.share(member.data), diagnostics_);
        if (object) add_object(std::make_unique<ObjectFile>(std::move(*object)), number);
        return true;
    }
    return false;
}

void Resolver::add_import(const std::string& path, const Import& import,
                          std::size_t first_library) {
    // DLLの名前は、大文字と小文字を区別しない。
    const auto it = std::ranges::find_if(
        dlls_, [&](const std::string& dll) { return equals_ignore_case(dll, import.dll); });
    const auto dll_number = static_cast<std::size_t>(it - dlls_.begin());
    if (it == dlls_.end()) {
        if (dlls_.empty()) add_object(make_import_end());
        add_object(make_import_descriptor(import.dll, dll_number));
        dlls_.push_back(import.dll);
    }
    add_object(make_import_object(path, import, dll_number), first_library);
}

}  // namespace minilink
