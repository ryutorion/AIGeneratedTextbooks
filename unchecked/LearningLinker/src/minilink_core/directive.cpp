#include "minilink_core/directive.h"

#include <format>
#include <optional>
#include <utility>

#include "minilink_core/coff.h"
#include "minilink_core/text.h"

namespace minilink {

namespace {

// "a=b" を分ける。どちらかが空なら false。
bool split_pair(std::string_view value, std::string& first, std::string& second) {
    const std::size_t equal = value.find('=');
    if (equal == std::string_view::npos || equal == 0 || equal + 1 == value.size()) return false;
    first = value.substr(0, equal);
    second = value.substr(equal + 1);
    return true;
}

// "name,RW" を解釈する。
std::optional<SectionAccess> parse_section(std::string_view value) {
    const std::size_t comma = value.find(',');
    if (comma == std::string_view::npos || comma == 0) return std::nullopt;
    SectionAccess result{.name = std::string(value.substr(0, comma))};
    for (const char c : value.substr(comma + 1)) {
        switch (to_upper_ascii(c)) {
            case 'R':
                result.access |= coff::kSectionRead;
                break;
            case 'W':
                result.access |= coff::kSectionWrite;
                break;
            case 'E':
                result.access |= coff::kSectionExecute;
                break;
            default:
                return std::nullopt;
        }
    }
    return result.access != 0 ? std::optional(result) : std::nullopt;
}

}  // namespace

bool parse_directive(std::string_view arg, Directives& directives, Diagnostics& diagnostics) {
    const auto [name, value] = split_option(arg);
    auto require_value = [&](std::string_view what) {
        if (!value.empty()) return true;
        diagnostics.error(DiagCode::MissingOptionValue,
                          std::format("option '{}' requires {}", arg, what));
        return false;
    };
    auto invalid = [&](std::string_view what) {
        diagnostics.error(DiagCode::InvalidOptionValue,
                          std::format("option '{}' requires {}", arg, what));
    };
    if (equals_ignore_case(name, "DEFAULTLIB")) {
        if (require_value("a library name")) {
            directives.default_libraries.push_back(library_name(value));
        }
    } else if (equals_ignore_case(name, "NODEFAULTLIB")) {
        if (value.empty()) {
            directives.no_default_library = true;
        } else {
            directives.no_default_libraries.push_back(library_name(value));
        }
    } else if (equals_ignore_case(name, "ALTERNATENAME")) {
        AlternateName alternate;
        if (split_pair(value, alternate.name, alternate.substitute)) {
            directives.alternate_names.push_back(std::move(alternate));
        } else {
            invalid("name=substitute");
        }
    } else if (equals_ignore_case(name, "MERGE")) {
        SectionMerge merge;
        if (split_pair(value, merge.from, merge.to)) {
            directives.merges.push_back(std::move(merge));
        } else {
            invalid("from=to");
        }
    } else if (equals_ignore_case(name, "FAILIFMISMATCH")) {
        MismatchCheck check;
        if (split_pair(value, check.key, check.value)) {
            directives.mismatch_checks.push_back(std::move(check));
        } else {
            invalid("key=value");
        }
    } else if (equals_ignore_case(name, "DISALLOWLIB")) {
        if (require_value("a library name")) {
            directives.disallowed_libraries.push_back(library_name(value));
        }
    } else if (equals_ignore_case(name, "EXPORT")) {
        if (auto item = parse_export(value)) {
            directives.exports.push_back(std::move(*item));
        } else {
            invalid("name[=symbol][,@ordinal[,NONAME]][,DATA][,PRIVATE]");
        }
    } else if (equals_ignore_case(name, "SECTION")) {
        if (auto section = parse_section(value)) {
            directives.section_access.push_back(std::move(*section));
        } else {
            invalid("name,attributes; supported attributes are E, R and W");
        }
    } else if (equals_ignore_case(name, "GUARDSYM") || equals_ignore_case(name, "THROWINGNEW")) {
        // CFGの表を作らず、new の最適化もしないので、することがない。
    } else if (equals_ignore_case(name, "INCLUDE")) {
        if (require_value("a symbol name")) directives.includes.emplace_back(value);
    } else {
        return false;
    }
    return true;
}

ObjectDirectives read_directives(const ObjectFile& object, Diagnostics& diagnostics) {
    ObjectDirectives result;
    for (const Section& section : object.sections) {
        if (section.name != ".drectve") continue;
        const std::string_view text(reinterpret_cast<const char*>(section.data.data()),
                                    section.data.size());
        const auto args = split_arguments(text);
        if (!args) {
            diagnostics.error(
                DiagCode::MalformedObject,
                std::format("{}: missing closing quote in section .drectve", object.path));
            continue;
        }
        for (const std::string& arg : *args) {
            const bool is_option = arg.starts_with('/') || arg.starts_with('-');
            if (!is_option || !parse_directive(arg, result.directives, diagnostics)) {
                result.unknown.push_back(arg);
            }
        }
    }
    return result;
}

std::string library_name(std::string_view name) {
    const std::size_t slash = name.find_last_of("/\\");
    const std::string_view file = slash == std::string_view::npos ? name : name.substr(slash + 1);
    return std::string(name) + (file.contains('.') ? "" : ".lib");
}

}  // namespace minilink
