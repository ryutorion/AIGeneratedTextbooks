#include "Log.h"

#include "Text.h"

#include <windows.h>

#include <array>
#include <cstdio>
#include <filesystem>
#include <mutex>
#include <print>
#include <string>

namespace
{
class LogFile
{
public:
    LogFile()
    {
        std::array<wchar_t, 1024> exe{};
        const DWORD length = GetModuleFileNameW(nullptr, exe.data(), static_cast<DWORD>(exe.size()));
        if (length == 0 || length == exe.size())
        {
            return;
        }
        const std::filesystem::path path = std::filesystem::path(exe.data()).replace_extension(L".log");
        // 実行中でもほかのアプリで読めるように、FILE_SHARE_READを付ける。前回の内容は消す。
        file_ = CreateFileW(path.c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr, CREATE_ALWAYS,
                            FILE_ATTRIBUTE_NORMAL, nullptr);
        Write("ログ          : " + (file_ != INVALID_HANDLE_VALUE ? ToUtf8(path.native()) : "作れません"));
    }

    ~LogFile()
    {
        if (file_ != INVALID_HANDLE_VALUE)
        {
            CloseHandle(file_);
        }
    }

    LogFile(const LogFile&) = delete;
    LogFile& operator=(const LogFile&) = delete;

    void Write(std::string_view line)
    {
        const std::string text = std::string(line) + '\n';
        const std::scoped_lock lock(mutex_);
        recent_ += text;
        if (recent_.size() > RecentBytes)
        {
            // 半分より前の行を捨てる。行の途中では切らない。
            recent_.erase(0, recent_.find('\n', recent_.size() - RecentBytes / 2) + 1);
        }
        // ためずにOSへ渡す。この直後にアプリが落ちても、渡した行は残る。
        if (file_ != INVALID_HANDLE_VALUE)
        {
            DWORD written = 0;
            WriteFile(file_, text.data(), static_cast<DWORD>(text.size()), &written, nullptr);
        }
        std::print("{}", text);
        std::fflush(stdout);
    }

    std::string Recent()
    {
        const std::scoped_lock lock(mutex_);
        return recent_;
    }

private:
    static constexpr std::size_t RecentBytes = 16 * 1024;

    std::mutex mutex_;
    std::string recent_;
    HANDLE file_ = INVALID_HANDLE_VALUE;
};
LogFile& Instance()
{
    static LogFile log;
    return log;
}
} // namespace

void WriteLog(std::string_view line) noexcept
{
    try
    {
        Instance().Write(line);
    }
    catch (...)
    {
        // 記録に失敗しても、本来の処理は止めない。
    }
}

std::string RecentLog()
{
    return Instance().Recent();
}
