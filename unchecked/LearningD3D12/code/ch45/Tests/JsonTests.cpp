#include "Json.h"

#include <CppUnitTest.h>

#include <stdexcept>
#include <string>

using namespace Microsoft::VisualStudio::CppUnitTestFramework;

TEST_CLASS(JsonTests)
{
public:
    TEST_METHOD(ReadsNestedValues)
    {
        const Json json = Json::Parse(R"( { "name" : "vase", "sizes" : [ 1, -2.5, 3e2 ], "empty" : {} } )");
        Assert::AreEqual(std::string("vase"), json["name"].String());
        Assert::AreEqual(std::size_t{3}, json["sizes"].Items().size());
        Assert::AreEqual(-2.5, json["sizes"][1].Number());
        Assert::AreEqual(300.0, json["sizes"][2].Number());
        Assert::IsNull(json.Find("missing"));
    }

    TEST_METHOD(DecodesEscapes)
    {
        Assert::AreEqual(std::string("a\"\n\xE5\xA3\xBA"), Json::Parse(R"("a\"\n\u58fa")").String()); // 壺
        Assert::AreEqual(std::string("\xF0\x9F\x98\x80"), Json::Parse(R"("\uD83D\uDE00")").String());
    }

    TEST_METHOD(RejectsBrokenText)
    {
        for (const char* const text : {"", "{", "[1,]", "[1 2]", "{\"a\" 1}", "\"abc", "\"\\uD83D\"", "1 2", "nul"})
        {
            Assert::ExpectException<std::runtime_error>([text] { Json::Parse(text); });
        }
        Assert::ExpectException<std::runtime_error>([] { Json::Parse(std::string(1000, '[')); });
    }

    TEST_METHOD(RejectsWrongKind)
    {
        const Json json = Json::Parse(R"({"a": -1, "b": 1.5})");
        Assert::ExpectException<std::runtime_error>([&] { json["a"].String(); });
        Assert::ExpectException<std::runtime_error>([&] { json["a"].Index(); });
        Assert::ExpectException<std::runtime_error>([&] { json["b"].Index(); });
        Assert::ExpectException<std::runtime_error>([&] { json["c"]; });
    }
};
