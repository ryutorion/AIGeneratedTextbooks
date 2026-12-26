#include "CrashBucket.h"

#include <format>

namespace
{
bool IsDigit(char c)
{
    return c >= '0' && c <= '9';
}

bool IsHexDigit(char c)
{
    return IsDigit(c) || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
}
} // namespace

std::string RemoveChangingNumbers(std::string_view text)
{
    std::string result;
    std::size_t i = 0;
    while (i < text.size())
    {
        if (!IsDigit(text[i]))
        {
            result += text[i++];
            continue;
        }
        const bool hex = text.substr(i).starts_with("0x");
        i += hex ? 2 : 0;
        while (i < text.size() && (hex ? IsHexDigit(text[i]) : IsDigit(text[i])))
        {
            ++i;
        }
        result += '#';
    }
    return result;
}

std::string MakeBucketKey(const CrashFacts& facts)
{
    const auto orUnknown = [](const std::string& text) { return text.empty() ? std::string("不明") : text; };
    // シェーダーの名前には数字が付くことがある（MaterialPS12など）。これは区別に必要なので、残す。
    return std::format("{}|{}|{}|{}", facts.errorCode, orUnknown(RemoveChangingNumbers(facts.pixBucket)),
                       orUnknown(facts.shader), orUnknown(RemoveChangingNumbers(facts.marker)));
}
