#include "CrashContext.h"
#include "Files.h"
#include "Json.h"

#include <windows.h>
#include <CppUnitTest.h>

#include <array>
#include <stdexcept>
#include <string>
#include <vector>

using namespace Microsoft::VisualStudio::CppUnitTestFramework;

TEST_CLASS(CrashContextTests)
{
public:
    TEST_METHOD(WritesReadableJson)
    {
        const CrashContext context{.frame = 1234, .width = 1280, .camera = {1.5f, 2.0f, -4.0f}, .gpuLoad = 2};
        const Json json = Json::Parse(DescribeContext(context, "ABCD1234"));
        Assert::AreEqual(std::string("ABCD1234"), json["executable"].String());
        Assert::AreEqual(std::size_t{1234}, json["frame"].Index());
        Assert::AreEqual(-4.0, json["camera"][2].Number());
        Assert::AreEqual(std::size_t{2}, json["gpuLoad"].Index());
    }

    TEST_METHOD(FileAndMemoryHaveSameId)
    {
        std::array<wchar_t, 1024> path{};
        GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size())); // テストを動かしているEXE
        Assert::AreEqual(ExecutableId(), ExecutableIdOf(ReadFileBytes(path.data())));
    }

    TEST_METHOD(RejectsOtherFiles)
    {
        const std::vector<std::byte> bytes(100);
        Assert::ExpectException<std::runtime_error>([&] { ExecutableIdOf(bytes); });
    }

    TEST_METHOD(KeepsLatestContext)
    {
        UpdateCrashContext({.frame = 1});
        UpdateCrashContext({.frame = 2});
        Assert::IsTrue(LatestCrashContext().frame == 2);
    }
};
