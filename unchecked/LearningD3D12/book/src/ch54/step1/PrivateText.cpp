#include "PrivateText.h"

#include "Text.h"

#include <windows.h>

#include <algorithm>
#include <array>

namespace
{
char Lower(char c)
{
    return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
}

bool SameIgnoringCase(char a, char b)
{
    return Lower(a) == Lower(b);
}
} // namespace

std::string HidePrivateText(std::string_view text, std::span<const PrivateWord> words)
{
    std::string result(text);
    for (const PrivateWord& word : words)
    {
        if (word.text.empty())
        {
            continue;
        }
        std::size_t position = 0;
        while (true)
        {
            const auto found = std::search(result.begin() + static_cast<std::ptrdiff_t>(position), result.end(),
                                           word.text.begin(), word.text.end(), SameIgnoringCase);
            if (found == result.end())
            {
                break;
            }
            position = static_cast<std::size_t>(found - result.begin());
            result.replace(position, word.text.size(), word.replacement);
            position += word.replacement.size(); // 置き換えた文字の中は、もう探さない
        }
    }
    return result;
}

std::vector<PrivateWord> FindPrivateWords()
{
    constexpr std::array<std::pair<const wchar_t*, const char*>, 3> sources{{
        {L"USERPROFILE", "<利用者のフォルダー>"},
        {L"USERNAME", "<利用者>"},
        {L"COMPUTERNAME", "<PC>"},
    }};
    constexpr std::size_t shortest = 3; // 短すぎる名前を置き換えると、関係ない言葉まで壊れる

    std::vector<PrivateWord> words;
    for (const auto& [name, replacement] : sources)
    {
        std::array<wchar_t, 1024> value{};
        const DWORD length = GetEnvironmentVariableW(name, value.data(), static_cast<DWORD>(value.size()));
        if (length >= shortest && length < value.size())
        {
            words.push_back({.text = ToUtf8(std::wstring_view(value.data(), length)), .replacement = replacement});
        }
    }
    // フォルダーの中に名前が含まれるので、長い物から先に置き換える。
    std::ranges::sort(words, std::ranges::greater{}, [](const PrivateWord& word) { return word.text.size(); });
    return words;
}
