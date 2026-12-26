#include "Log.h"

#include "Files.h"
#include "Text.h"

#include <windows.h>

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
        path_ = LogPath();
        std::error_code error; // 初めての起動では、前回の物がない
        std::filesystem::rename(path_, path_.parent_path() / L"Renderer.previous.log", error);
        // 実行中でもほかのアプリで読めるように、FILE_SHARE_READを付ける。前回の物は、名前を変えて1つだけ残す。
        file_ = CreateFileW(path_.c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr, CREATE_ALWAYS,
                            FILE_ATTRIBUTE_NORMAL, nullptr);
        Write("ログ          : " + (file_ != INVALID_HANDLE_VALUE ? ToUtf8(path_.native()) : "作れません"));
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
    std::filesystem::path path_;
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

std::filesystem::path LogPath()
{
#ifdef _DEBUG
    return ExecutableFolder() / L"Renderer.log"; // 開発中は、見つけやすさを優先する
#else
    return UserDataFolder() / L"Renderer.log"; // 配布先のフォルダーには、書き込めないことがある
#endif
}
