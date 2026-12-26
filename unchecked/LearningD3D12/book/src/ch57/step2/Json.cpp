#include "Json.h"

#include <charconv>
#include <cmath>
#include <cstdint>
#include <format>
#include <stdexcept>

// 先頭から1文字ずつ読み進める。値の中に値があれば、同じ関数を呼び直す。
class JsonParser
{
public:
    explicit JsonParser(std::string_view text) : text_(text) {}

    Json ParseAll()
    {
        Json value = ParseValue(0);
        SkipSpace();
        if (position_ != text_.size())
        {
            Fail("余分な文字があります");
        }
        return value;
    }

private:
    [[noreturn]] void Fail(std::string_view reason) const
    {
        throw std::runtime_error(std::format("JSONの{}文字目: {}", position_, reason));
    }

    void SkipSpace()
    {
        while (position_ < text_.size() && std::string_view(" \t\r\n").contains(text_[position_]))
        {
            ++position_;
        }
    }

    char Peek() const
    {
        if (position_ == text_.size())
        {
            Fail("途中で終わっています");
        }
        return text_[position_];
    }

    bool TryRead(std::string_view expected)
    {
        if (!text_.substr(position_).starts_with(expected))
        {
            return false;
        }
        position_ += expected.size();
        return true;
    }

    void Expect(std::string_view expected)
    {
        if (!TryRead(expected))
        {
            Fail(std::format("「{}」が必要です", expected));
        }
    }

    Json ParseValue(int depth)
    {
        if (depth > 64) // 壊れたファイルで、スタックを使い切らないようにする
        {
            Fail("入れ子が深すぎます");
        }
        SkipSpace();
        Json value;
        switch (Peek())
        {
        case '{': value.value_ = ParseObject(depth); break;
        case '[': value.value_ = ParseArray(depth); break;
        case '"': value.value_ = ParseString(); break;
        case 't': Expect("true"); value.value_ = true; break;
        case 'f': Expect("false"); value.value_ = false; break;
        case 'n': Expect("null"); value.value_ = nullptr; break;
        default: value.value_ = ParseNumber(); break;
        }
        return value;
    }

    Json::Object ParseObject(int depth)
    {
        Json::Object object;
        Expect("{");
        SkipSpace();
        if (TryRead("}"))
        {
            return object;
        }
        do
        {
            SkipSpace();
            std::string key = ParseString();
            SkipSpace();
            Expect(":");
            object.emplace_back(std::move(key), ParseValue(depth + 1));
            SkipSpace();
        } while (TryRead(","));
        Expect("}");
        return object;
    }

    Json::Array ParseArray(int depth)
    {
        Json::Array items;
        Expect("[");
        SkipSpace();
        if (TryRead("]"))
        {
            return items;
        }
        do
        {
            items.push_back(ParseValue(depth + 1));
            SkipSpace();
        } while (TryRead(","));
        Expect("]");
        return items;
    }

    double ParseNumber()
    {
        double value = 0.0;
        const char* const begin = text_.data() + position_;
        const auto [end, error] = std::from_chars(begin, text_.data() + text_.size(), value);
        if (error != std::errc{} || !std::isfinite(value))
        {
            Fail("値として読めません");
        }
        position_ += static_cast<std::size_t>(end - begin);
        return value;
    }

    std::string ParseString()
    {
        std::string result;
        Expect("\"");
        while (Peek() != '"')
        {
            const char c = text_[position_++];
            if (c != '\\')
            {
                result += c;
                continue;
            }
            const char escaped = Peek();
            ++position_;
            switch (escaped)
            {
            case '"':
            case '\\':
            case '/': result += escaped; break;
            case 'b': result += '\b'; break;
            case 'f': result += '\f'; break;
            case 'n': result += '\n'; break;
            case 'r': result += '\r'; break;
            case 't': result += '\t'; break;
            case 'u': AppendUtf8(result, ParseCodePoint()); break;
            default: Fail("知らないエスケープです");
            }
        }
        ++position_;
        return result;
    }

    std::uint32_t ParseHex4()
    {
        std::uint32_t value = 0;
        const std::string_view digits = text_.substr(position_, 4);
        const auto [end, error] = std::from_chars(digits.data(), digits.data() + digits.size(), value, 16);
        if (digits.size() != 4 || error != std::errc{} || end != digits.data() + digits.size())
        {
            Fail("\\uの後ろには、16進数が4桁必要です");
        }
        position_ += 4;
        return value;
    }

    // \\uの続き。絵文字などは、2つ組（サロゲートペア）で書かれる。
    std::uint32_t ParseCodePoint()
    {
        const std::uint32_t high = ParseHex4();
        if (high < 0xD800 || high > 0xDFFF)
        {
            return high;
        }
        Expect("\\u");
        const std::uint32_t low = ParseHex4();
        if (high > 0xDBFF || low < 0xDC00 || low > 0xDFFF)
        {
            Fail("サロゲートペアの組み合わせが不正です");
        }
        return 0x10000 + ((high - 0xD800) << 10) + (low - 0xDC00);
    }

    static void AppendUtf8(std::string& text, std::uint32_t c)
    {
        const auto tail = [&](int shift) { text += static_cast<char>(0x80 | ((c >> shift) & 0x3F)); };
        if (c < 0x80)
        {
            text += static_cast<char>(c);
        }
        else if (c < 0x800)
        {
            text += static_cast<char>(0xC0 | (c >> 6));
            tail(0);
        }
        else if (c < 0x10000)
        {
            text += static_cast<char>(0xE0 | (c >> 12));
            tail(6);
            tail(0);
        }
        else
        {
            text += static_cast<char>(0xF0 | (c >> 18));
            tail(12);
            tail(6);
            tail(0);
        }
    }

    std::string_view text_;
    std::size_t position_ = 0;
};

namespace
{
template <typename T, typename Variant> const T& Get(const Variant& value, std::string_view kind)
{
    const T* const found = std::get_if<T>(&value);
    if (!found)
    {
        throw std::runtime_error(std::format("JSONの値が、{}ではありません", kind));
    }
    return *found;
}
} // namespace

Json Json::Parse(std::string_view text)
{
    return JsonParser(text).ParseAll();
}

const std::string& Json::String() const
{
    return Get<std::string>(value_, "文字列");
}

double Json::Number() const
{
    return Get<double>(value_, "数値");
}

std::size_t Json::Index() const
{
    const double number = Number();
    if (number < 0.0 || number > 4294967295.0 || number != std::floor(number))
    {
        throw std::runtime_error(std::format("JSONの値{}は、番号や個数として使えません", number));
    }
    return static_cast<std::size_t>(number);
}

const Json::Array& Json::Items() const
{
    return Get<Array>(value_, "配列");
}

const Json::Object& Json::Members() const
{
    return Get<Object>(value_, "オブジェクト");
}

const Json* Json::Find(std::string_view key) const
{
    for (const auto& [name, value] : Get<Object>(value_, "オブジェクト"))
    {
        if (name == key)
        {
            return &value;
        }
    }
    return nullptr;
}

const Json& Json::operator[](std::string_view key) const
{
    const Json* const found = Find(key);
    if (!found)
    {
        throw std::runtime_error(std::format("JSONに「{}」がありません", key));
    }
    return *found;
}

const Json& Json::operator[](std::size_t index) const
{
    const Array& items = Items();
    if (index >= items.size())
    {
        throw std::runtime_error(std::format("JSONの配列に、{}番がありません（{}個）", index, items.size()));
    }
    return items[index];
}
