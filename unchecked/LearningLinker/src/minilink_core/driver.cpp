#include "minilink_core/driver.h"

#include <format>
#include <iterator>
#include <memory>
#include <optional>
#include <span>
#include <utility>
#include <vector>

#include "minilink_core/archive.h"
#include "minilink_core/command_line.h"
#include "minilink_core/content_hash.h"
#include "minilink_core/debug_directory.h"
#include "minilink_core/diagnostics.h"
#include "minilink_core/dump.h"
#include "minilink_core/file_kind.h"
#include "minilink_core/import_library.h"
#include "minilink_core/library_path.h"
#include "minilink_core/linker.h"
#include "minilink_core/map_file.h"
#include "minilink_core/msf.h"
#include "minilink_core/object_file.h"
#include "minilink_core/parallel.h"
#include "minilink_core/pdb.h"
#include "minilink_core/resolver.h"
#include "minilink_core/stage_timer.h"
#include "minilink_core/text.h"

namespace minilink {
namespace {

constexpr const char* kHelp =
    "usage: minilink [options] files... [@response-file]\n"
    "  /OUT:file         output file name\n"
    "  /ENTRY:function   where execution starts\n"
    "  /SUBSYSTEM:name   CONSOLE or WINDOWS\n"
    "  /DLL              make a DLL\n"
    "  /EXPORT:name[=symbol][,@ordinal[,NONAME]][,DATA][,PRIVATE]\n"
    "                    let other programs use this function or variable\n"
    "  /IMPLIB:file      name of the import library\n"
    "  /NOENTRY          make a DLL without an entry point\n"
    "  /BASE:address     preferred load address\n"
    "  /DYNAMICBASE[:NO] allow (default) or forbid loading at a random address\n"
    "  /FIXED            same as /DYNAMICBASE:NO\n"
    "  /OPT:REF|NOREF    discard (default) or keep unreferenced functions\n"
    "  /OPT:ICF|NOICF    merge (default) or keep identical functions\n"
    "  /DEBUG            write debug information to a PDB file\n"
    "  /PDB:file         name of the PDB file\n"
    "  /MAP[:file]       write a map file that shows what is in the output\n"
    "  /LIBPATH:folder   where to look for libraries, before the LIB variable\n"
    "  /DEFAULTLIB:name  search this library after the others\n"
    "  /NODEFAULTLIB[:name]\n"
    "                    ignore default libraries\n"
    "  /INCLUDE:symbol   load the library member that defines this symbol\n"
    "  /ALTERNATENAME:name=substitute\n"
    "                    use the substitute if the name is not defined\n"
    "  /MERGE:from=to    put one section into another\n"
    "  /SECTION:name,ERW set access rights of an output section\n"
    "  /DUMP             print the contents of object files\n"
    "  /VERBOSE          show which library members are loaded and why\n"
    "  /TIME             show the time spent in each stage\n"
    "  /THREADS:number   number of threads to use\n"
    "  /NOLOGO           accepted for compatibility\n"
    "  /HELP, /?         show this help\n";

// 1つの入力を読んだ結果。
struct LoadedInput {
    std::optional<Archive> archive;
    std::optional<ObjectFile> object;
    std::string dump;
    Diagnostics diagnostics;
};

LoadedInput load_input(const std::string& path, const Options& options, FileSystem& files) {
    LoadedInput result;
    auto file = find_file(files, options.library_folders, path);
    if (!file) {
        result.diagnostics.error(DiagCode::CannotReadFile,
                                 std::format("cannot read '{}': {}", path, describe(file.error())));
    } else if (identify_file(file->bytes) == FileKind::Archive) {
        result.archive = parse_archive(path, std::move(file->bytes), result.diagnostics);
        if (options.dump && result.archive) result.dump = dump_archive(*result.archive);
    } else {
        result.object = parse_object(path, std::move(file->bytes), result.diagnostics);
        if (options.dump && result.object) result.dump = dump_object(*result.object);
    }
    return result;
}

// 入力をすべて読んで解析し、resolver に渡す。誤りがあった入力は、報告して飛ばす。
// /DUMP が指定されていれば、表示する内容を入力の順に並べて返す。
std::string load_inputs(const Options& options, FileSystem& files, Resolver& resolver,
                        StageTimer& timer, Diagnostics& diagnostics) {
    timer.start("read and parse");
    std::vector<LoadedInput> inputs(options.inputs.size());
    parallel_for(inputs.size(), choose_thread_count(options.threads),
                 [&](std::size_t i) { inputs[i] = load_input(options.inputs[i], options, files); });

    // ここからは、必ず入力の順に処理する。シンボル解決の結果は、順序で変わる。
    timer.start("resolve symbols");
    std::string dump;
    for (LoadedInput& input : inputs) {
        diagnostics.append(std::move(input.diagnostics));
        if (options.dump) {
            if (!dump.empty() && !input.dump.empty()) dump += '\n';
            dump += input.dump;
        } else if (input.archive) {
            resolver.add_archive(std::move(*input.archive));
        } else if (input.object) {
            resolver.add_object(std::make_unique<ObjectFile>(std::move(*input.object)));
        }
    }
    return dump;
}

RunResult finish(std::string output, const Diagnostics& diagnostics) {
    std::string errors;
    for (const Diagnostic& diagnostic : diagnostics.items()) {
        std::format_to(std::back_inserter(errors), "minilink: {}\n", to_string(diagnostic));
    }
    return {diagnostics.has_errors() ? 1 : 0, std::move(output), std::move(errors)};
}

}  // namespace

RunResult run(std::span<const std::string> args, FileSystem& files, Environment environment) {
    Diagnostics diagnostics;
    diagnostics.set_demangler(std::move(environment.demangler));
    Options options = parse_command_line(args, files, diagnostics);
    options.library_folders.append_range(split_folders(environment.library_folders));
    if (options.show_help) return finish(kHelp, diagnostics);

    diagnostics.set_verbose(options.verbose);
    Resolver resolver(options, files, diagnostics);
    StageTimer timer;
    std::string dump = load_inputs(options, files, resolver, timer, diagnostics);
    if (options.dump) return finish(std::move(dump), diagnostics);

    if (diagnostics.has_errors()) return finish("", diagnostics);
    std::optional<LinkResult> result = link_objects(resolver, options, timer, diagnostics);
    if (!result) return finish(diagnostics.verbose_text(), diagnostics);

    auto write = [&](const std::string& path, std::span<const std::byte> bytes) {
        if (const auto written = files.write(path, bytes); !written) {
            diagnostics.error(DiagCode::CannotWriteFile, std::format("cannot write '{}': {}", path,
                                                                     describe(written.error())));
        }
    };
    if (options.debug) {
        timer.start("write PDB");
        Pdb pdb = make_pdb(result->image, result->layout, resolver.objects(), resolver.symbols(),
                           diagnostics);
        // 日時や乱数を使わず、内容から決める。同じ入力なら、同じ値になる。
        // EXEが同じでもPDBが違えば、違う値にする。
        ContentHash hash;
        hash.add(write_image(result->image));
        for (const auto& stream : pdb.streams) hash.add(stream);
        const Guid guid = hash.finish();
        set_pdb_guid(result->image, guid);
        pdb.set_guid(guid);
        if (const auto bytes = write_msf(pdb.streams)) {
            write(options.pdb, *bytes);
        } else {
            diagnostics.error(DiagCode::CannotWriteFile,
                              std::format("cannot write '{}': {}", options.pdb, bytes.error()));
        }
    }
    timer.start("write files");
    write(options.output, write_image(result->image));
    if (options.make_map) {
        const std::string map = make_map(std::string(file_name(options.output)), result->image,
                                         result->layout, resolver.objects(), resolver.symbols());
        write(options.map, std::as_bytes(std::span(map)));
    }
    if (const auto exports = resolver.exports(); !exports.empty()) {
        write(options.import_library,
              make_import_library(std::string(file_name(options.output)), exports));
    }
    std::string output = diagnostics.verbose_text();
    if (options.show_time) output += timer.report();
    return finish(std::move(output), diagnostics);
}

}  // namespace minilink
