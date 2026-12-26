#pragma once

#include <cstddef>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

// JSONの値1つ。種類が違うものとして読むと、例外を投げる。
class Json
{
public:
    using Array = std::vector<Json>;
    using Object = std::vector<std::pair<std::string, Json>>; // 項目は少ないので、順に探せば足りる

    // 文字列の全体を1つの値として読む。
    static Json Parse(std::string_view text);

    const std::string& String() const;
    double Number() const;
    std::size_t Index() const; // 0以上の整数
    const Array& Items() const;
    const Object& Members() const; // 書いてある順

    const Json* Find(std::string_view key) const;     // なければnullptr
    const Json& operator[](std::string_view key) const; // なければ例外
    const Json& operator[](std::size_t index) const;    // 範囲外なら例外

private:
    friend class JsonParser;
    std::variant<std::nullptr_t, bool, double, std::string, Array, Object> value_;
};
