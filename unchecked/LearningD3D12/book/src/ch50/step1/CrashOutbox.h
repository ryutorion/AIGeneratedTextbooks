#pragma once

#include <cstddef>
#include <filesystem>
#include <string_view>

// ダンプとログを、outboxの中の新しいフォルダーへ写す。古い物は、keep個だけ残して消す。戻り値は、写した先。
// ここから外へは送らない。送るかどうかは、利用者が中身を見て決める。
std::filesystem::path KeepCrashFiles(const std::filesystem::path& outbox, const std::filesystem::path& dump,
                                     std::string_view log, std::size_t keep);

// 起動してから、正しく終わるまでの印。前回が正しく終わったかを知るために使う。
class SessionMark
{
public:
    explicit SessionMark(const std::filesystem::path& file);

    SessionMark(const SessionMark&) = delete;
    SessionMark& operator=(const SessionMark&) = delete;

    bool PreviousFailed() const { return previousFailed_; }

    // 正しく終わるときに呼ぶ。呼ばずに終わると、次の起動で分かる。
    void Finish();

private:
    std::filesystem::path file_;
    bool previousFailed_ = false;
};
