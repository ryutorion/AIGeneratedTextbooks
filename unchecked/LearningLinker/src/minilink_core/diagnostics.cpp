#include "minilink_core/diagnostics.h"

#include <format>
#include <utility>

namespace minilink {

std::string to_string(const Diagnostic& diagnostic) {
    const char* severity = diagnostic.severity == Severity::Error ? "error" : "warning";
    return std::format("{} ML{:04}: {}", severity, std::to_underlying(diagnostic.code),
                       diagnostic.message);
}

std::string Diagnostics::display_name(std::string_view name) const {
    const std::string text(name);
    if (demangler_) {
        const std::string readable = demangler_(text);
        if (readable != text) return std::format("'{}' ({})", text, readable);
    }
    return std::format("'{}'", text);
}

void Diagnostics::error(DiagCode code, std::string message) {
    items_.push_back({Severity::Error, code, std::move(message)});
    ++error_count_;
}

void Diagnostics::warning(DiagCode code, std::string message) {
    items_.push_back({Severity::Warning, code, std::move(message)});
}

void Diagnostics::append(Diagnostics other) {
    items_.append_range(std::move(other.items_));
    error_count_ += other.error_count_;
    verbose_text_ += other.verbose_text_;
}

}  // namespace minilink
