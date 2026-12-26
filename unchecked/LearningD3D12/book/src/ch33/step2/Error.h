#pragma once

#include <windows.h>

#include <format>
#include <source_location>
#include <stdexcept>
#include <string_view>

// 失敗した箇所と値を文字列にして投げる。受け取るのはmainだけとする。
[[noreturn]] inline void ThrowError(HRESULT hr, std::string_view api, const std::source_location& where)
{
    throw std::runtime_error(std::format("{}({}): {} HRESULT=0x{:08X}", where.file_name(), where.line(), api,
                                         static_cast<unsigned>(hr)));
}

inline void ThrowIfFailed(HRESULT hr, std::string_view api,
                          const std::source_location& where = std::source_location::current())
{
    if (FAILED(hr))
    {
        ThrowError(hr, api, where);
    }
}

// GetLastErrorで理由を返すAPI用。失敗を見つけたら、ほかのAPIを呼ぶ前に使う。
[[noreturn]] inline void ThrowLastError(std::string_view api,
                                        const std::source_location& where = std::source_location::current())
{
    const DWORD error = GetLastError();
    ThrowError(error == ERROR_SUCCESS ? E_FAIL : HRESULT_FROM_WIN32(error), api, where);
}
