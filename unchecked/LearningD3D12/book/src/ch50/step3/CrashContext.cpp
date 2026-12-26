#include "CrashContext.h"

#include <windows.h>

#include <cstddef>
#include <cstring>
#include <format>
#include <mutex>
#include <stdexcept>

namespace
{
std::mutex contextMutex;
CrashContext latest;

std::string FormatId(const IMAGE_NT_HEADERS& nt)
{
    return std::format("{:08X}{:x}", nt.FileHeader.TimeDateStamp, nt.OptionalHeader.SizeOfImage);
}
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
    return FormatId(*reinterpret_cast<const IMAGE_NT_HEADERS*>(base + dos->e_lfanew));
}

std::string ExecutableIdOf(std::span<const std::byte> file)
{
    IMAGE_DOS_HEADER dos{};
    IMAGE_NT_HEADERS nt{};
    if (file.size() < sizeof(dos))
    {
        throw std::runtime_error("EXEのファイルではありません");
    }
    std::memcpy(&dos, file.data(), sizeof(dos));
    const auto offset = static_cast<std::size_t>(dos.e_lfanew);
    if (dos.e_magic != IMAGE_DOS_SIGNATURE || offset > file.size() || file.size() - offset < sizeof(nt))
    {
        throw std::runtime_error("EXEのファイルではありません");
    }
    std::memcpy(&nt, file.data() + offset, sizeof(nt));
    return FormatId(nt);
}
