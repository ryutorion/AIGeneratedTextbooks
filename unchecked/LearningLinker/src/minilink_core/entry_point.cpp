#include "minilink_core/entry_point.h"

#include "minilink_core/pe.h"

namespace minilink {
namespace {

struct Candidate {
    const char* function;  // 利用者が書く関数
    const char* startup;   // それを呼び出す、CRTの関数
    std::uint16_t subsystem;
};

constexpr Candidate kCandidates[] = {
    {"main", "mainCRTStartup", pe::kSubsystemConsole},
    {"wmain", "wmainCRTStartup", pe::kSubsystemConsole},
    {"WinMain", "WinMainCRTStartup", pe::kSubsystemWindows},
    {"wWinMain", "wWinMainCRTStartup", pe::kSubsystemWindows},
};

}  // namespace

std::optional<EntryPoint> choose_entry_point(const Options& options, const SymbolTable& symbols,
                                             Diagnostics& diagnostics) {
    const std::uint16_t default_subsystem =
        options.dll ? pe::kSubsystemWindows : pe::kSubsystemConsole;
    const std::uint16_t subsystem = options.subsystem.value_or(default_subsystem);
    if (options.no_entry) return EntryPoint{"", subsystem};
    if (!options.entry.empty()) return EntryPoint{options.entry, subsystem};
    if (options.dll) return EntryPoint{"_DllMainCRTStartup", subsystem};
    const Candidate* fallback = nullptr;
    for (const Candidate& candidate : kCandidates) {
        if (options.subsystem && *options.subsystem != candidate.subsystem) continue;
        if (symbols.find(candidate.function) || symbols.find(candidate.startup)) {
            return EntryPoint{candidate.startup, candidate.subsystem};
        }
        if (!fallback) fallback = &candidate;
    }
    // サブシステムが分かれば、main はライブラリの中にあるとみなす。
    if (options.subsystem) return EntryPoint{fallback->startup, fallback->subsystem};
    diagnostics.error(DiagCode::InvalidEntryPoint,
                      "cannot choose an entry point; define main or WinMain, or specify "
                      "/ENTRY or /SUBSYSTEM");
    return std::nullopt;
}

}  // namespace minilink
