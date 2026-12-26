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
        // ためずにOSへ渡す。この直後にアプリが落ちても、渡した行は残る。
        if (file_ != INVALID_HANDLE_VALUE)
        {
            DWORD written = 0;
            WriteFile(file_, text.data(), static_cast<DWORD>(text.size()), &written, nullptr);
        }
        std::print("{}", text);
        std::fflush(stdout);
    }

private:
    std::mutex mutex_;
    HANDLE file_ = INVALID_HANDLE_VALUE;
};
} // namespace

void WriteLog(std::string_view line) noexcept
{
    try
    {
        static LogFile log;
        log.Write(line);
    }
    catch (...)
    {
        // 記録に失敗しても、本来の処理は止めない。
    }
}
