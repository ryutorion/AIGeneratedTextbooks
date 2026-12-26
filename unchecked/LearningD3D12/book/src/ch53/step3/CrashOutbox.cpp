#include "CrashOutbox.h"

#include <algorithm>
#include <chrono>
#include <format>
#include <fstream>
#include <string>
#include <vector>

namespace
{
constexpr std::string_view Prefix = "crash-"; // 自分で作ったフォルダーだけを消すための目印

void RemoveOldest(const std::filesystem::path& outbox, std::size_t keep)
{
    std::vector<std::filesystem::path> folders;
    for (const auto& entry : std::filesystem::directory_iterator(outbox))
    {
        if (entry.is_directory() && entry.path().filename().string().starts_with(Prefix))
        {
            folders.push_back(entry.path());
        }
    }
    std::ranges::sort(folders); // 名前に日時が入っているので、古い順になる
    for (std::size_t i = 0; i + keep < folders.size(); ++i)
    {
        std::filesystem::remove_all(folders[i]);
    }
}
} // namespace

std::filesystem::path KeepCrashFiles(const std::filesystem::path& outbox, const std::filesystem::path& dump,
                                     std::string_view log, std::size_t keep)
{
    const auto now = std::chrono::floor<std::chrono::milliseconds>(std::chrono::system_clock::now());
    const std::filesystem::path folder = outbox / std::format("{}{:%Y%m%d-%H%M%S}", Prefix, now);
    std::filesystem::create_directories(folder);
    std::filesystem::copy_file(dump, folder / dump.filename(), std::filesystem::copy_options::overwrite_existing);
    std::ofstream(folder / "log.txt", std::ios::binary) << log;
    RemoveOldest(outbox, keep);
    return folder;
}

SessionMark::SessionMark(const std::filesystem::path& file) : file_(file), previousFailed_(std::filesystem::exists(file))
{
    std::ofstream(file_, std::ios::trunc) << "running";
}

void SessionMark::Finish()
{
    std::error_code error; // 消せなくても、終了を止めない
    std::filesystem::remove(file_, error);
}
