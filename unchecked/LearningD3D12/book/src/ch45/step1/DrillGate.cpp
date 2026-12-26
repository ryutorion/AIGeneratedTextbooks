#include "DrillGate.h"

#include "Files.h"
#include "Log.h"

#include <windows.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>

namespace
{
// Windowsは、1分間に何度もGPUが止まると、画面を止めてPCを再起動する。余裕を持って間隔を空ける。
constexpr std::chrono::seconds MinimumInterval = std::chrono::minutes(5);

// 前の演習の時刻を、ファイルの更新時刻として残す。
std::chrono::seconds SinceLastDrill(const std::filesystem::path& path)
{
    std::error_code error;
    const auto last = std::filesystem::last_write_time(path, error);
    if (error)
    {
        return MinimumInterval; // まだ一度もしていない
    }
    return std::chrono::duration_cast<std::chrono::seconds>(std::filesystem::file_time_type::clock::now() - last);
}
} // namespace

std::chrono::seconds RemainingWait(std::chrono::seconds sinceLast)
{
    return std::clamp(MinimumInterval - sinceLast, std::chrono::seconds(0), MinimumInterval);
}

bool ConfirmGpuHang()
{
    // 入力がファイルやほかのプログラムにつながっていれば、人が見ているとは限らない。
    DWORD mode = 0;
    if (!GetConsoleMode(GetStdHandle(STD_INPUT_HANDLE), &mode))
    {
        Log("演習          : 中止。コンソールから起動してください");
        return false;
    }
    const std::filesystem::path stamp = ExecutableFolder() / L"drill.time";
    if (const std::chrono::seconds wait = RemainingWait(SinceLastDrill(stamp)); wait.count() > 0)
    {
        Log("演習          : 中止。前の演習から間もないので、あと{}秒待ってください", wait.count());
        return false;
    }

    Log("【注意】これからGPUを止めます。数秒間、画面が黒くなったり固まったりします。");
    Log("ほかのアプリの作業を保存し、動画、ゲーム、計算などGPUを使うアプリを閉じてください。");
    Log("準備ができたら hang と入力してください。ほかの入力なら、何もせずに終わります。");
    std::string answer;
    if (!std::getline(std::cin, answer) || answer != "hang")
    {
        Log("演習          : 中止");
        return false;
    }
    std::ofstream(stamp, std::ios::trunc) << "drill"; // 更新時刻を残す
    return true;
}
