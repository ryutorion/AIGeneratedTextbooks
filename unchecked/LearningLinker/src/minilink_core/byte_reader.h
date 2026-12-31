#pragma once

#include <bit>
#include <cassert>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <expected>
#include <span>

namespace minilink {

// ファイルの外を読もうとしたことを表す。
struct OutOfRange {
    std::uint64_t offset;
    std::uint64_t size;
};

// リトルエンディアンの整数を取り出す。範囲は呼び出す側が検査しておく。
template <std::unsigned_integral T>
T load_le(std::span<const std::byte> bytes, std::size_t offset) {
    assert(offset <= bytes.size() && sizeof(T) <= bytes.size() - offset);
    T value;
    std::memcpy(&value, bytes.data() + offset, sizeof(T));
    if constexpr (std::endian::native == std::endian::big) value = std::byteswap(value);
    return value;
}

// リトルエンディアンで整数を書き込む。範囲は呼び出す側が検査しておく。
template <std::unsigned_integral T>
void store_le(std::span<std::byte> bytes, std::size_t offset, T value) {
    assert(offset <= bytes.size() && sizeof(T) <= bytes.size() - offset);
    if constexpr (std::endian::native == std::endian::big) value = std::byteswap(value);
    std::memcpy(bytes.data() + offset, &value, sizeof(T));
}

// 信頼できないバイト列から、範囲を検査しながら一部を取り出す。
class ByteReader {
public:
    explicit ByteReader(std::span<const std::byte> bytes) : bytes_(bytes) {}

    std::uint64_t size() const { return bytes_.size(); }

    std::expected<std::span<const std::byte>, OutOfRange> slice(std::uint64_t offset,
                                                                std::uint64_t size) const {
        // offset + size は桁あふれし得るので、引き算で比べる。
        if (offset > bytes_.size() || size > bytes_.size() - offset) {
            return std::unexpected(OutOfRange{offset, size});
        }
        return bytes_.subspan(static_cast<std::size_t>(offset), static_cast<std::size_t>(size));
    }

private:
    std::span<const std::byte> bytes_;
};

}  // namespace minilink
