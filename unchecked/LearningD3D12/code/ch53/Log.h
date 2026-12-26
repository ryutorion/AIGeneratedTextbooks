#pragma once

#include <filesystem>
#include <format>
#include <string>
#include <string_view>
#include <utility>

// 1行を、コンソールとログファイルの両方に書く。どのスレッドから呼んでもよい。失敗しても例外を投げない。
void WriteLog(std::string_view line) noexcept;

// 最近の行を、古い順につないで返す。全体で、およそ16KBまで。
std::string RecentLog();

// ログファイルの場所。
std::filesystem::path LogPath();

template <typename... Args>
void Log(std::format_string<Args...> text, Args&&... args)
{
    WriteLog(std::format(text, std::forward<Args>(args)...));
}
