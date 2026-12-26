#pragma once

#include <cstdint>
#include <expected>
#include <string_view>

namespace gmem {

// 初期化や OS の呼び出しなど、失敗の理由を呼び出し側に伝えたい処理のエラー
enum class MemoryError : std::uint8_t
{
    InvalidArgument,   // 引数が不正（大きさが 0、アライメントが 2 のべき乗でない など）
    OutOfMemory,       // メモリ（コミットできる量）が足りない
    OutOfAddressSpace, // 予約したアドレス空間が足りない
    LimitExceeded,     // 個数や予算などの上限を超えた
    SystemCallFailed,  // OS の呼び出しが、上記以外の理由で失敗した
};

[[nodiscard]] constexpr std::string_view ToString(MemoryError error) noexcept
{
    switch (error)
    {
    case MemoryError::InvalidArgument:
        return "InvalidArgument";
    case MemoryError::OutOfMemory:
        return "OutOfMemory";
    case MemoryError::OutOfAddressSpace:
        return "OutOfAddressSpace";
    case MemoryError::LimitExceeded:
        return "LimitExceeded";
    case MemoryError::SystemCallFailed:
        return "SystemCallFailed";
    }
    return "Unknown";
}

// 成功なら T、失敗なら MemoryError を持つ結果の型
template <class T>
using MemoryResult = std::expected<T, MemoryError>;

} // namespace gmem
