#pragma once

#include <format>
#include <string_view>
#include <utility>

// 1行を、コンソールとログファイルの両方に書く。どのスレッドから呼んでもよい。失敗しても例外を投げない。
void WriteLog(std::string_view line) noexcept;

template <typename... Args>
void Log(std::format_string<Args...> text, Args&&... args)
{
    WriteLog(std::format(text, std::forward<Args>(args)...));
}
