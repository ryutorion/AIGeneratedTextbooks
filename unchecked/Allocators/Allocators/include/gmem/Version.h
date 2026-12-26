#pragma once

#include <string_view>

namespace gmem {

inline constexpr int kVersionMajor = 0;
inline constexpr int kVersionMinor = 1;

// ライブラリのバージョンを "0.1" のような文字列で返す。
// ビルド構成の確認用（Tests と Benchmarks からライブラリをリンクできることを確かめる）。
std::string_view GetVersionString() noexcept;

} // namespace gmem
