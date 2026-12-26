#include "CrashOutbox.h"

#include <CppUnitTest.h>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>
#include <thread>

using namespace Microsoft::VisualStudio::CppUnitTestFramework;

TEST_CLASS(CrashOutboxTests)
{
public:
    TEST_METHOD_INITIALIZE(MakeFolder)
    {
        folder_ = std::filesystem::temp_directory_path() / L"CrashOutboxTests";
        std::filesystem::remove_all(folder_);
        std::filesystem::create_directories(folder_);
        std::ofstream(folder_ / L"a.dxdmp") << "dump";
    }

    TEST_METHOD_CLEANUP(RemoveFolder) { std::filesystem::remove_all(folder_); }

    TEST_METHOD(CopiesDumpAndLog)
    {
        const std::filesystem::path kept = KeepCrashFiles(folder_ / L"out", folder_ / L"a.dxdmp", "log text", 5);
        Assert::IsTrue(std::filesystem::exists(kept / L"a.dxdmp"));
        std::ifstream log(kept / L"log.txt");
        Assert::AreEqual(std::string("log text"), std::string(std::istreambuf_iterator<char>(log), {}));
        Assert::IsTrue(std::filesystem::exists(folder_ / L"a.dxdmp")); // 元の物は、消さない
    }

    TEST_METHOD(KeepsOnlyNewFolders)
    {
        std::filesystem::create_directories(folder_ / L"out" / L"other"); // 自分で作った物ではない
        std::filesystem::path last;
        for (int i = 0; i < 4; ++i)
        {
            last = KeepCrashFiles(folder_ / L"out", folder_ / L"a.dxdmp", "", 2);
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        int count = 0;
        for ([[maybe_unused]] const auto& entry : std::filesystem::directory_iterator(folder_ / L"out"))
        {
            ++count;
        }
        Assert::AreEqual(3, count); // 2個と、other
        Assert::IsTrue(std::filesystem::exists(last));
    }

    TEST_METHOD(NoticesUnfinishedSession)
    {
        {
            SessionMark first(folder_ / L"mark");
            Assert::IsFalse(first.PreviousFailed());
        } // Finishを呼ばずに終わる
        SessionMark second(folder_ / L"mark");
        Assert::IsTrue(second.PreviousFailed());
        second.Finish();
        Assert::IsFalse(SessionMark(folder_ / L"mark").PreviousFailed());
    }

private:
    std::filesystem::path folder_;
};
