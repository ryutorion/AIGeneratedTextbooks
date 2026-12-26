#include "DumpOptions.h"

#include <CppUnitTest.h>

#include <array>
#include <string>
#include <string_view>

using namespace Microsoft::VisualStudio::CppUnitTestFramework;

TEST_CLASS(DumpOptionsTests)
{
public:
    TEST_METHOD(ReadsArguments)
    {
        const std::array<std::string_view, 4> arguments{"stable", "dump=medium", "dump=markers", "dump=unknown"};
        const DumpOptions options = ParseDumpOptions(arguments);
        Assert::AreEqual(std::string("no+medium+markers"), DescribeOptions(options.driver));
        Assert::IsTrue(options.markers);
    }

    TEST_METHOD(UsesNoOverheadByDefault)
    {
        const DumpOptions options = ParseDumpOptions({});
        Assert::AreEqual(std::string("no"), DescribeOptions(options.driver));
        Assert::IsFalse(options.markers);
    }

    TEST_METHOD(DropsUnsupportedOptions)
    {
        const auto wanted = D3D12_DUMP_FILE_DRIVER_OPTION_NO_OVERHEAD | D3D12_DUMP_FILE_DRIVER_OPTION_SHADER_REGISTERS;
        constexpr UINT mask = 0x6F; // 0x10がない
        Assert::AreEqual(std::string("no"), DescribeOptions(SupportedOptions(wanted, mask)));
        Assert::AreEqual(std::string("なし"), DescribeOptions(SupportedOptions(wanted, 0)));
    }
};
