#include "CrashContext.h"
#include "Json.h"

#include <CppUnitTest.h>

#include <string>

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

    TEST_METHOD(KeepsLatestContext)
    {
        UpdateCrashContext({.frame = 1});
        UpdateCrashContext({.frame = 2});
        Assert::IsTrue(LatestCrashContext().frame == 2);
    }
};
