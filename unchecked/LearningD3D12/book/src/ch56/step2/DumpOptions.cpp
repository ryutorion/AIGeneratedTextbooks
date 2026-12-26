#include "DumpOptions.h"

#include <algorithm>
#include <array>

namespace
{
struct Option
{
    std::string_view argument;
    D3D12_DUMP_FILE_DRIVER_OPTIONS flag;
};

// 負荷の軽い順。
constexpr std::array Options{
    Option{"no", D3D12_DUMP_FILE_DRIVER_OPTION_NO_OVERHEAD},
    Option{"medium", D3D12_DUMP_FILE_DRIVER_OPTION_MEDIUM_OVERHEAD},
    Option{"high", D3D12_DUMP_FILE_DRIVER_OPTION_HIGH_OVERHEAD},
    Option{"registers", D3D12_DUMP_FILE_DRIVER_OPTION_SHADER_REGISTERS},
    Option{"resources", D3D12_DUMP_FILE_DRIVER_OPTION_RESOURCES},
    Option{"markers", D3D12_DUMP_FILE_DRIVER_OPTION_EVENT_MARKERS},
};
} // namespace

DumpOptions ParseDumpOptions(std::span<const std::string_view> arguments)
{
    constexpr std::string_view prefix = "dump=";
    DumpOptions options;
    for (const std::string_view argument : arguments)
    {
        if (!argument.starts_with(prefix))
        {
            continue;
        }
        const auto found = std::ranges::find(Options, argument.substr(prefix.size()), &Option::argument);
        if (found != Options.end())
        {
            options.driver |= found->flag;
            options.markers |= found->flag == D3D12_DUMP_FILE_DRIVER_OPTION_EVENT_MARKERS;
        }
    }
    return options;
}

D3D12_DUMP_FILE_DRIVER_OPTIONS SupportedOptions(D3D12_DUMP_FILE_DRIVER_OPTIONS options, UINT mask)
{
    return options & static_cast<D3D12_DUMP_FILE_DRIVER_OPTIONS>(mask);
}

std::string DescribeOptions(D3D12_DUMP_FILE_DRIVER_OPTIONS options)
{
    std::string text;
    for (const Option& option : Options)
    {
        if (options & option.flag)
        {
            text += (text.empty() ? "" : "+") + std::string(option.argument);
        }
    }
    return text.empty() ? "なし" : text;
}
