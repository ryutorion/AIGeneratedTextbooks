#include "CrashContext.h"

#include <windows.h>

#include <cstddef>
#include <format>
#include <mutex>

namespace
{
std::mutex contextMutex;
CrashContext latest;
} // namespace

void UpdateCrashContext(const CrashContext& context)
{
    const std::scoped_lock lock(contextMutex);
    latest = context;
}

CrashContext LatestCrashContext()
{
    const std::scoped_lock lock(contextMutex);
    return latest;
}

std::string DescribeContext(const CrashContext& context, std::string_view executable)
{
    return std::format(R"({{"executable":"{}","frame":{},"seconds":{:.3f},"width":{},"height":{},)"
                       R"("camera":[{:.3f},{:.3f},{:.3f}],"asyncCompute":{},"gpuLoad":{},"vramUsage":{}}})",
                       executable, context.frame, context.seconds, context.width, context.height, context.camera[0],
                       context.camera[1], context.camera[2], context.asyncCompute, context.gpuLoad, context.vramUsage);
}

std::string ExecutableId()
{
    const auto* base = reinterpret_cast<const std::byte*>(GetModuleHandleW(nullptr));
    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(base + dos->e_lfanew);
    return std::format("{:08X}{:x}", nt->FileHeader.TimeDateStamp, nt->OptionalHeader.SizeOfImage);
}
