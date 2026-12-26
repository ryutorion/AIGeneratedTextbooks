#pragma once

#include <span>
#include <string>
#include <string_view>
#include <vector>

// 隠したい文字と、代わりに書く文字。
struct PrivateWord
{
    std::string text;
    std::string replacement;
};

// textの中の、隠したい文字をすべて置き換える。英字の大文字と小文字は区別しない。
std::string HidePrivateText(std::string_view text, std::span<const PrivateWord> words);

// このPCで隠すべき文字。利用者のフォルダー、利用者の名前、PCの名前。長い順に並べる。
std::vector<PrivateWord> FindPrivateWords();
