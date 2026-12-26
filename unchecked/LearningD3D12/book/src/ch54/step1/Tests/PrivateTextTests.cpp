#include "PrivateText.h"

#include <CppUnitTest.h>

#include <array>
#include <string>

using namespace Microsoft::VisualStudio::CppUnitTestFramework;

TEST_CLASS(PrivateTextTests)
{
public:
    TEST_METHOD(HidesFolderBeforeName)
    {
        const std::array words{
            PrivateWord{R"(C:\Users\hanako)", "<HOME>"},
            PrivateWord{"hanako", "<USER>"},
        };
        Assert::AreEqual(std::string(R"(<HOME>\a.log, <HOME>\b, <USER>)"),
                         HidePrivateText(R"(C:\Users\hanako\a.log, c:\users\HANAKO\b, Hanako)", words));
    }

    TEST_METHOD(DoesNotLoopOnItsOwnResult)
    {
        const std::array words{PrivateWord{"pc", "my pc"}};
        Assert::AreEqual(std::string("my pc my pc"), HidePrivateText("PC pc", words));
    }

    TEST_METHOD(IgnoresEmptyWord)
    {
        const std::array words{PrivateWord{"", "x"}};
        Assert::AreEqual(std::string("abc"), HidePrivateText("abc", words));
    }
};
