#include "gmem/Assert.h"

#include <Windows.h>

#include <atomic>
#include <cstdio>
#include <cstdlib>

namespace gmem {
namespace {

std::atomic<AssertHandler> g_assertHandler{&DefaultAssertHandler};

} // namespace

AssertAction DefaultAssertHandler(const AssertInfo& info)
{
    std::fprintf(stderr, "%s(%u): アサートに失敗しました: %s\n", info.location.file_name(),
                 static_cast<unsigned>(info.location.line()), info.expression);
    if (info.message != nullptr)
    {
        std::fprintf(stderr, "  メッセージ: %s\n", info.message);
    }
    std::fprintf(stderr, "  関数: %s\n", info.location.function_name());
    std::fflush(stderr);

    return ::IsDebuggerPresent() ? AssertAction::Break : AssertAction::Abort;
}

AssertHandler SetAssertHandler(AssertHandler handler) noexcept
{
    if (handler == nullptr)
    {
        handler = &DefaultAssertHandler;
    }
    return g_assertHandler.exchange(handler);
}

AssertHandler GetAssertHandler() noexcept
{
    return g_assertHandler.load();
}

namespace detail {

bool HandleAssertFailure(const char* expression, const char* message, std::source_location location)
{
    const AssertInfo info{expression, message, location};
    switch (GetAssertHandler()(info))
    {
    case AssertAction::Break:
        return true;
    case AssertAction::Continue:
        return false;
    case AssertAction::Abort:
    default:
        std::abort();
    }
}

} // namespace detail
} // namespace gmem
